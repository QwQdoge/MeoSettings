import QtQuick
import QtQuick.Controls
import MeoUI
import MeoKDE 1.0

ApplicationWindow {
    id: root

    width: 1280 * MeoTheme.globalScale
    height: 820 * MeoTheme.globalScale
    minimumWidth: 420 * MeoTheme.globalScale
    minimumHeight: 560 * MeoTheme.globalScale
    visible: true
    title: qsTr("Meo Settings")
    // Solid by default; a thin tint over KWin's blur when the user enables
    // Frosted blur (Appearance settings / SurfaceBlur in meo-shellrc).
    // Keep the page visibly tonal; grouped rows and cards supply their own
    // surfaces one step above this background.
    color: MeoTheme.surfaceContainerLow

    Behavior on color {
        enabled: !MeoTheme.reduceMotion
        ColorAnimation {
            duration: MeoTheme.motionDurationShort4
            easing.type: Easing.BezierSpline
            easing.bezierCurve: MeoTheme.motionEasingStandard
        }
    }

    AppWindowBlur { window: root }

    // Standard App Shell shortcuts (MeoUI APP_SHELL.md).
    Shortcut { sequences: [StandardKey.Quit]; onActivated: Qt.quit() }

    property string currentRoute: "home"
    property string lastLoadedRoute: ""
    property var navigationHistory: []
    // A Settings session is required to consume the complete platform HCT
    // palette before it shows content.  Fixed MeoUI colors remain available
    // only for non-session previews, not as a silent product fallback.
    readonly property bool dynamicThemeReady: MeoShellTheme.ready
                                             && MeoTheme.colorSchemeMode === "dynamic"
                                             && MeoTheme.hasCompleteColorScheme(MeoTheme.dynamicColorScheme)
    readonly property string dynamicThemeMode: MeoTheme.colorSchemeMode
    // A page is ready for route-by-route validation only once its visual
    // handoff has committed. `readyPageKey` is intentionally earlier: it
    // acknowledges that a Loader constructed an item while the old page may
    // still be animating out. Advancing a smoke navigator at that point can
    // coalesce a new request into the active handoff and make the result
    // depend on frame timing rather than route correctness.
    readonly property bool pageContentReady: pageHost.initialized
                                            && pageHost.currentItem !== null
                                            && pageHost.currentPageKey === currentRoute
                                            && !pageHost.loading
                                            && !pageHost.transitioning
    readonly property bool usesDesktopSettingsIndex: rootMetrics.isExpandedWidth
                                                     || rootMetrics.isLargeWidth
                                                     || rootMetrics.isExtraLargeWidth
    readonly property bool desktopDetailRoute: usesDesktopSettingsIndex
                                                && currentRoute !== "home"
                                                && !currentRoute.startsWith("category:")
    signal pageReady(string route)

    MeoWindowMetrics {
        id: rootMetrics
        availableWidth: root.width
        availableHeight: root.height
    }

    // "page#section" opens a page scrolled to one of its sections (used for
    // settings that are hosted inside another page, such as the window and
    // surface styles shown on Appearance).
    function baseRoute(route) {
        const text = String(route || "")
        const hash = text.indexOf("#")
        return hash > 0 ? text.slice(0, hash) : text
    }

    function routeSection(route) {
        const text = String(route || "")
        const hash = text.indexOf("#")
        return hash > 0 ? text.slice(hash + 1) : ""
    }

    function entryForRoute(route) {
        return SettingsRegistry.entry(baseRoute(route))
    }

    function categoryIdForRoute(route) {
        if (route.startsWith("category:"))
            return route.slice("category:".length)
        const entry = entryForRoute(route)
        return entry.categoryId || ""
    }

    function sidebarIndexForRoute(route) {
        if (route === "home")
            return 0
        if (route === "about")
            return SettingsRegistry.sidebarEntries.length - 1

        const categoryId = categoryIdForRoute(route)
        const entries = SettingsRegistry.sidebarEntries
        for (let index = 0; index < entries.length; ++index) {
            if (entries[index].route === "category:" + categoryId)
                return index
        }
        return 0
    }

    function capabilityAvailable(capability) {
        switch (capability || "") {
        case "wifi": return Capabilities.wifi
        case "bluetooth": return Capabilities.bluetooth
        case "audio": return Capabilities.audio
        case "display": return Capabilities.display
        default: return true
        }
    }

    function navigationRouteFor(route) {
        if (route === "home" || route === "about")
            return route
        const categoryId = categoryIdForRoute(route)
        return categoryId !== "" ? "category:" + categoryId : "home"
    }

    function sidebarCategoryRow(categoryId) {
        const category = SettingsRegistry.category(categoryId)
        return {
            "title": category.title || "",
            "subtitle": category.description || "",
            "leadingIcon": category.icon || "settings",
            "leadingTone": category.tone || "primary",
            "leadingStyle": "tonal",
            "route": category.route || "home",
            "trailingKind": "navigation"
        }
    }

    function sidebarEntryRow(entryId, titleOverride, subtitleOverride) {
        const entry = SettingsRegistry.entry(entryId)
        const route = String(entry.route || "")
        const kcmRoute = route.startsWith("kcm:")
        const available = !kcmRoute || KcmBridge.isAvailable(route.slice(4))
        return {
            "title": titleOverride || entry.title || "",
            "subtitle": available
                        ? (subtitleOverride || entry.description || "")
                        : qsTr("This system setting is not installed"),
            "leadingIcon": entry.icon || "settings",
            "leadingTone": entry.tone || "primary",
            "leadingStyle": "tonal",
            "route": route,
            "enabled": available,
            "trailingKind": kcmRoute ? "choice" : "navigation",
            "trailingText": kcmRoute ? qsTr("Advanced") : ""
        }
    }

    function desktopSelectionRoute(route) {
        for (let groupIndex = 0; groupIndex < desktopSidebarGroups.length; ++groupIndex) {
            const rows = desktopSidebarGroups[groupIndex].rows || []
            for (let rowIndex = 0; rowIndex < rows.length; ++rowIndex) {
                if (String(rows[rowIndex].route || "") === route)
                    return route
            }
        }
        return navigationRouteFor(route)
    }

    function activationRoute(entry) {
        if (!entry)
            return ""
        // Some registry entries intentionally share a native implementation.
        // Keep their identity when navigating so the destination can present
        // the requested section instead of dropping users at a generic page.
        if (entry.id === "night-light" || entry.id === "app-permissions")
            return entry.id
        return entry.route || entry.id || ""
    }

    // Desktop follows Caelestia Nexus' search-first, connected-group rhythm:
    // a small set of high-signal destinations stays visible, while the full
    // registry remains available through category pages and search. Nothing is
    // removed from SettingsRegistry; this is only the primary information
    // architecture for the wide layout.
    readonly property var desktopSidebarGroups: [
        {
            "title": "",
            "rows": [{
                "title": qsTr("Overview"),
                "subtitle": qsTr("Account, connected devices, and system status"),
                "leadingIcon": "home",
                "leadingTone": "primary",
                "leadingStyle": "tonal",
                "route": "home",
                "trailingKind": "navigation"
            }]
        },
        {
            "title": "",
            "rows": [
                sidebarCategoryRow("personalization")
            ]
        },
        {
            "title": "",
            "rows": [
                sidebarCategoryRow("network"),
                sidebarCategoryRow("devices"),
                sidebarEntryRow("sound", qsTr("Audio"), qsTr("App volumes, sound devices, and microphone")),
                sidebarEntryRow("display", qsTr("Displays"), qsTr("Brightness, Night Light, layout, HDR, and scaling"))
            ]
        },
        {
            "title": "",
            "rows": [
                sidebarEntryRow("power"),
                sidebarEntryRow("updates"),
                sidebarCategoryRow("storage"),
                sidebarCategoryRow("privacy"),
                sidebarCategoryRow("accessibility")
            ]
        },
        {
            "title": "",
            "rows": [
                sidebarEntryRow("shell", qsTr("Desktop & shell"),
                                qsTr("Shelf, Launcher, panels, notification surfaces, and Time Center")),
                sidebarEntryRow("control-center", qsTr("Quick Settings"),
                                qsTr("Top-bar status and Quick Settings tile layout")),
                sidebarCategoryRow("apps"),
                sidebarCategoryRow("accounts"),
                sidebarCategoryRow("system"),
                sidebarEntryRow("system-center", qsTr("System config & services"),
                                qsTr("Pacman, GRUB, AUR, GameMode, and systemd services")),
                sidebarEntryRow("language", qsTr("Language & region"),
                                qsTr("UI language, locale, formats, and regional settings"))
            ]
        },
        {
            "title": "",
            "rows": [{
                "title": qsTr("About"),
                "subtitle": qsTr("MeoArch, hardware, and runtime information"),
                "leadingIcon": "info",
                "leadingTone": "neutral",
                "leadingStyle": "tonal",
                "route": "about",
                "trailingKind": "navigation"
            }]
        }
    ]

    readonly property var desktopSearchRows: {
        if (!navigation || navigation.searchText.trim() === "")
            return []
        const rows = []
        const results = SettingsRegistry.search(navigation.searchText)
        for (let index = 0; index < results.length; ++index) {
            const entry = results[index]
            if (!root.capabilityAvailable(entry.capability))
                continue
            const route = root.activationRoute(entry)
            const kcmRoute = String(route).startsWith("kcm:")
            const available = !kcmRoute || KcmBridge.isAvailable(String(route).slice(4))
            rows.push({
                "title": entry.title,
                "subtitle": available ? entry.category + " · " + entry.description
                                      : qsTr("Advanced system tool is not installed"),
                "leadingIcon": entry.icon,
                "leadingTone": entry.tone || "primary",
                "leadingStyle": "tonal",
                "route": route,
                "enabled": available,
                "trailingKind": kcmRoute ? "choice" : "navigation",
                "trailingText": kcmRoute ? qsTr("Advanced") : ""
            })
        }
        return rows
    }

    function pageSource(route) {
        route = baseRoute(route)
        if (route === "category:privacy" || route === "privacy" || route === "app-permissions")
            return Qt.resolvedUrl("pages/PrivacyPage.qml")
        if (route.startsWith("category:"))
            return Qt.resolvedUrl("pages/CategoryPage.qml")
        switch (route) {
        case "mobile-hotspot": return Qt.resolvedUrl("pages/HotspotPage.qml")
        case "proxy": return Qt.resolvedUrl("pages/ProxyPage.qml")
        case "input-method": return Qt.resolvedUrl("pages/InputMethodsPage.qml")
        case "home": return Qt.resolvedUrl("pages/HomePage.qml")
        case "network-advanced": return Qt.resolvedUrl("pages/NetworkConnectionsPage.qml")
        case "wifi": return Qt.resolvedUrl("pages/WifiPage.qml")
        case "bluetooth": return Qt.resolvedUrl("pages/BluetoothPage.qml")
        case "sound": return Qt.resolvedUrl("pages/SoundPage.qml")
        case "keyboard": return Qt.resolvedUrl("pages/KeyboardPage.qml")
        case "mouse":
        case "touchpad": return Qt.resolvedUrl("pages/InputDevicesPage.qml")
        case "display":
        case "night-light": return Qt.resolvedUrl("pages/DisplayPage.qml")
        case "power": return Qt.resolvedUrl("pages/PowerPage.qml")
        case "performance": return Qt.resolvedUrl("pages/PerformancePage.qml")
        case "date-time": return Qt.resolvedUrl("pages/DateTimePage.qml")
        case "language-region": return Qt.resolvedUrl("pages/LanguageRegionPage.qml")
        case "accessibility": return Qt.resolvedUrl("pages/AccessibilityPage.qml")
        case "wallpaper": return Qt.resolvedUrl("pages/WallpaperPage.qml")
        case "autostart": return Qt.resolvedUrl("pages/AutostartPage.qml")
        case "cursors": return Qt.resolvedUrl("pages/CursorsPage.qml")
        case "fonts": return Qt.resolvedUrl("pages/FontsPage.qml")
        case "appearance": return Qt.resolvedUrl("pages/AppearancePage.qml")
        case "notifications": return Qt.resolvedUrl("pages/NotificationsPage.qml")
        case "default-apps":
        case "filetypes": return Qt.resolvedUrl("pages/DefaultAppsPage.qml")
        case "applications": return Qt.resolvedUrl("pages/ApplicationsPage.qml")
        case "accounts": return Qt.resolvedUrl("pages/AccountsPage.qml")
        case "screen-lock": return Qt.resolvedUrl("pages/ScreenLockPage.qml")
        case "session-entry": return Qt.resolvedUrl("pages/SessionEntryPage.qml")
        case "control-center": return Qt.resolvedUrl("pages/ControlCenterPage.qml")
        case "shell": return Qt.resolvedUrl("pages/ShellPage.qml")
        case "desktop-integration": return Qt.resolvedUrl("pages/DesktopIntegrationPage.qml")
        case "storage": return Qt.resolvedUrl("pages/StoragePage.qml")
        case "updates": return Qt.resolvedUrl("pages/UpdatesPage.qml")
        case "hardware": return Qt.resolvedUrl("pages/HardwarePage.qml")
        case "recovery": return Qt.resolvedUrl("pages/RecoveryPage.qml")
        case "system-center": return Qt.resolvedUrl("pages/SystemCenterPage.qml")
        case "window-behavior":
        case "desktop-effects":
        case "screen-edges":
        case "virtual-desktops":
        case "search-indexing":
        case "startup-session":
        case "spell-checking":
        case "workspace":
        case "automount":
        case "wallet": return Qt.resolvedUrl("pages/ConfigSchemaPage.qml")
        case "about": return Qt.resolvedUrl("pages/AboutPage.qml")
        default:
            return route.startsWith("kcm:")
                   ? Qt.resolvedUrl("pages/KcmPage.qml")
                   : Qt.resolvedUrl("pages/HomePage.qml")
        }
    }

    function pageProperties(route) {
        const common = {
            "navigateTo": root.navigate,
            "rootMetrics": rootMetrics
        }
        const section = routeSection(route)
        route = baseRoute(route)
        if (section !== "") common.focusSection = section
        if (route === "filetypes") common.fileTypesOnly = true
        if (KdeConfigBackend.hasSchema(route)) common.schemaId = route
        if (route === "mouse") {
            // The registry labels this route “Mouse & touchpad”, so show both
            // families instead of silently filtering the touchpad out.
            common.deviceFilter = "all"
        } else if (route === "touchpad") {
            common.deviceFilter = "touchpad"
        } else if (route === "night-light") {
            common.focusSection = "night-light"
        } else if (route === "app-permissions") {
            common.focusSection = "app-permissions"
        } else if (route === "applications") {
            common.requestedAppId = requestedApplicationId
            common.requestedAppName = requestedApplicationName
            common.requestedSection = requestedApplicationSection
        } else if (route === "system-center") {
            if (section === "" && (requestedApplicationId !== "" || requestedApplicationName !== "")) {
                common.requestedAppId = requestedApplicationId
                common.requestedAppName = requestedApplicationName
            }
        } else if (route.startsWith("category:") && route !== "category:privacy") {
            common.categoryId = route.slice("category:".length)
        } else if (route.startsWith("kcm:")) {
            const entry = entryForRoute(route)
            common.moduleId = route.slice(4)
            common.pageTitle = entry.title || common.moduleId
            common.pageDescription = entry.description || qsTr("Open this KDE settings module")
        }
        return common
    }

    function titleForRoute(route) {
        if (route.startsWith("category:")) {
            const category = SettingsRegistry.category(route.slice("category:".length))
            return category.title || qsTr("Settings")
        }
        const entry = entryForRoute(route)
        return entry.title || qsTr("Meo Settings")
    }

    function parentRouteFor(route) {
        if (route === "home")
            return ""
        // Privacy is a top-level category page, not a second copy of itself.
        // Its direct route is used by search and the sidebar alike.
        if (route === "privacy")
            return "home"
        if (route === "about")
            return "home"
        if (route.startsWith("category:"))
            return "home"
        const entry = entryForRoute(route)
        return entry.categoryId ? "category:" + entry.categoryId : "home"
    }

    function navigateBack() {
        if (navigationHistory.length > 0) {
            const previousRoute = navigationHistory[navigationHistory.length - 1]
            navigationHistory = navigationHistory.slice(0, navigationHistory.length - 1)
            navigate(previousRoute, false)
            return
        }
        const parentRoute = parentRouteFor(currentRoute)
        if (parentRoute)
            navigate(parentRoute, false)
    }

    function navigate(route, recordHistory) {
        if (!route)
            return
        const shouldRecordHistory = recordHistory === undefined ? true : Boolean(recordHistory)
        const targetRoute = pageSource(route) === Qt.resolvedUrl("pages/HomePage.qml") && route !== "home"
                            ? "home" : route
        if (targetRoute === currentRoute && pageHost.initialized)
            return

        if (shouldRecordHistory && currentRoute !== targetRoute) {
            const nextHistory = navigationHistory.slice(0)
            if (nextHistory.length === 0 || nextHistory[nextHistory.length - 1] !== currentRoute)
                nextHistory.push(currentRoute)
            // Settings navigation should stay bounded even during long search
            // sessions; old entries are no longer useful after many hops.
            navigationHistory = nextHistory.slice(Math.max(0, nextHistory.length - 32))
        }

        const previousIndex = sidebarIndexForRoute(currentRoute)
        const nextIndex = sidebarIndexForRoute(targetRoute)
        currentRoute = targetRoute
        pageHost.showPage(pageSource(targetRoute), pageProperties(targetRoute),
                          nextIndex >= previousIndex ? 1 : -1, targetRoute)
    }

    // Settings pages share a predictable title-and-groups frame. Declaring
    // those positions lets MeoPageHost acknowledge navigation immediately
    // without showing an empty viewport while an asynchronous page compiles.
    Component {
        id: settingsPageLoadingPlaceholder

        Rectangle {
            color: MeoTheme.surfaceContainerLow

            Column {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.leftMargin: rootMetrics.isCompactWidth ? MeoTheme.space24 : MeoTheme.space48
                anchors.rightMargin: anchors.leftMargin
                anchors.topMargin: MeoTheme.space40
                spacing: MeoTheme.space16

                MeoSkeleton { type: "text"; width: Math.min(parent.width * 0.42, 280 * MeoTheme.globalScale); height: 28 * MeoTheme.globalScale }
                MeoSkeleton { type: "text"; width: Math.min(parent.width * 0.72, 520 * MeoTheme.globalScale) }
                Item { width: 1; height: MeoTheme.space8 }
                MeoSkeleton { type: "card"; width: parent.width; height: 104 * MeoTheme.globalScale; radius: MeoTheme.shapeExtraLarge }
                MeoSkeleton { type: "card"; width: parent.width; height: 168 * MeoTheme.globalScale; radius: MeoTheme.shapeExtraLarge }
                MeoSkeleton { type: "card"; width: parent.width; height: 104 * MeoTheme.globalScale; radius: MeoTheme.shapeExtraLarge }
            }
        }
    }

    MeoNavigationSuite {
        id: navigation
        anchors.left: parent.left
        anchors.top: parent.top
        width: isCompact ? parent.width : implicitWidth
        height: parent.height
        visible: true
        availableWidth: root.width
        model: SettingsRegistry.sidebarEntries
        currentIndex: root.sidebarIndexForRoute(root.currentRoute)
        selectedRoute: root.desktopSelectionRoute(root.currentRoute)
        groups: root.desktopSidebarGroups
        sidebarTitle: qsTr("Settings")
        showSidebarTitle: false
        searchResults: root.desktopSearchRows
        compactNavigationLimit: 5
        compactPresentation: "sidebar"
        // A medium-width rail is deliberately icon-first. It avoids squeezing
        // category labels such as “Privacy & security” into an 80 dp column;
        // the full searchable sidebar returns at the expanded window class.
        labelType: rootMetrics.isMediumWidth ? "none" : "always"
        onClicked: (index) => root.navigate(SettingsRegistry.sidebarEntries[index].route)
        onRouteActivated: (route, row) => {
            root.navigate(route)
            if (navigation.searchText.trim() !== "")
                navigation.searchText = ""
        }
    }

    Item {
        id: contentHost
        anchors.left: parent.left
        anchors.leftMargin: root.usesDesktopSettingsIndex ? navigation.width
                                                         : (navigation.isCompact ? 0 : navigation.width)
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.bottomMargin: navigation.compactNavigationHeight
        clip: true

        function askMeoAi() {
            const title = root.titleForRoute(root.currentRoute)
            const prompt = root.currentRoute === "home"
                ? qsTr("Help me configure my MeoArch system settings.")
                : qsTr("Help me with MeoArch Settings (%1).").arg(title)
            Qt.openUrlExternally("meoai://ask?prompt=" + encodeURIComponent(prompt))
        }

        Component {
            id: askAiAction
            MeoIconButton {
                icon.name: "auto_awesome"
                Accessible.name: qsTr("Ask Meo AI")
                toolTipText: qsTr("Ask Meo AI")
                onClicked: contentHost.askMeoAi()
            }
        }

        MeoTopAppBar {
            id: compactTopBar
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            visible: navigation.isCompact || rootMetrics.isMediumWidth
            title: root.currentRoute === "home" ? qsTr("Settings")
                  : (root.currentRoute === "display" ? qsTr("Display & touch")
                                                      : root.titleForRoute(root.currentRoute))
            type: "small"
            actions: [askAiAction]
            navigationIcon: Component {
                MeoIconButton {
                    icon.name: root.currentRoute === "home" ? "menu" : "arrow_back"
                    Accessible.name: root.currentRoute === "home"
                                     ? qsTr("Open settings categories")
                                     : qsTr("Back")
                    onClicked: {
                        if (root.currentRoute === "home")
                            navigation.openSidebar()
                        else
                            root.navigateBack()
                    }
                }
            }
        }

        // Wide layouts retain the persistent sidebar, but a detail page still
        // needs an explicit way to leave its second-level context. Animate the
        // container height and opacity instead of toggling visibility abruptly
        // so pageHost glides smoothly instead of jumping vertically mid-handoff.
        Item {
            id: desktopBackBarContainer
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            height: root.desktopDetailRoute ? desktopBackBar.implicitHeight : 0
            opacity: root.desktopDetailRoute ? 1 : 0
            visible: height > 0.5
            clip: true

            Behavior on height {
                enabled: !MeoTheme.reduceMotion
                NumberAnimation {
                    duration: MeoTheme.motionDurationShort4
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: MeoTheme.motionEasingEmphasizedDecelerate
                }
            }

            Behavior on opacity {
                enabled: !MeoTheme.reduceMotion
                NumberAnimation {
                    duration: MeoTheme.motionDurationShort3
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: MeoTheme.motionEasingStandard
                }
            }

            MeoTopAppBar {
                id: desktopBackBar
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                title: root.titleForRoute(root.parentRouteFor(root.currentRoute))
                type: "small"
                actions: [askAiAction]
                navigationIcon: Component {
                    MeoIconButton {
                        icon.name: "arrow_back"
                        Accessible.name: qsTr("Back")
                        onClicked: root.navigateBack()
                    }
                }
            }
        }

        MeoPageHost {
            id: pageHost
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: compactTopBar.visible ? compactTopBar.bottom
                         : desktopBackBarContainer.bottom
            anchors.bottom: parent.bottom
            transitionDistance: 24 * MeoTheme.globalScale
            loadingPlaceholder: settingsPageLoadingPlaceholder
            onPageLoaded: (item) => {
                // Rapid navigation can change currentRoute while the previous
                // asynchronous page is still completing. Acknowledge the
                // exact route constructed by MeoPageHost instead of labelling
                // that page with the newest sidebar selection.
                root.lastLoadedRoute = pageHost.readyPageKey
                root.pageReady(pageHost.readyPageKey)
            }
        }

        MeoIconButton {
            visible: !compactTopBar.visible && !root.desktopDetailRoute
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.topMargin: MeoTheme.space12
            anchors.rightMargin: MeoTheme.space16
            z: 5
            type: "tonal"
            icon.name: "auto_awesome"
            Accessible.name: qsTr("Ask Meo AI")
            toolTipText: qsTr("Ask Meo AI")
            onClicked: contentHost.askMeoAi()
        }
    }

    Component.onCompleted: {
        // The bridge only reads the active KDE theme; it never applies or
        // rewrites desktop colors from Settings.
        MeoShellTheme.sync()
        navigate("home", false)
    }
}
