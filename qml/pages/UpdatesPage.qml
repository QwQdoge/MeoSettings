import QtQuick
import QtQuick.Controls
import MeoUI

Item {
    id: root

    property var navigateTo: function(route) {}
    property var rootMetrics: null
    property var selectedUpdate: ({})
    readonly property bool isCompact: rootMetrics && rootMetrics.isCompactWidth

    function familyTitle(family) {
        switch (family) {
        case "meo": return qsTr("Meo")
        case "kde": return qsTr("KDE & Plasma")
        case "custom": return qsTr("Custom repositories")
        case "flatpak": return qsTr("Flatpak apps")
        case "firmware": return qsTr("Device firmware")
        case "aur": return qsTr("AUR")
        default: return qsTr("System packages")
        }
    }

    function familyIcon(family) {
        switch (family) {
        case "meo": return "auto_awesome"
        case "kde": return "desktop_windows"
        case "custom": return "source"
        case "flatpak": return "apps"
        case "firmware": return "memory"
        case "aur": return "extension"
        default: return "inventory_2"
        }
    }

    function familyTone(family) {
        switch (family) {
        case "meo": return "tertiary"
        case "kde": return "secondary"
        case "custom": return "primary"
        case "flatpak": return "primary"
        case "firmware": return "tertiary"
        case "aur": return "secondary"
        default: return "neutral"
        }
    }

    function updateRowsFor(family, updates) {
        const rows = []
        for (let index = 0; index < updates.length; ++index) {
            const update = updates[index]
            if (update.family !== family)
                continue
            rows.push({
                "title": update.name,
                "subtitle": qsTr("%1 → %2").arg(update.installedVersion).arg(update.availableVersion),
                "icon": root.familyIcon(family),
                "tone": root.familyTone(family),
                "trailingKind": "status",
                "trailingText": update.repository || update.source || qsTr("Unknown source"),
                "update": update
            })
        }
        return rows
    }

    readonly property var meoRows: root.updateRowsFor("meo", UpdatesBackend.updates)
    readonly property var kdeRows: root.updateRowsFor("kde", UpdatesBackend.updates)
    readonly property var customRows: root.updateRowsFor("custom", UpdatesBackend.updates)
    readonly property var systemRows: root.updateRowsFor("system", UpdatesBackend.updates)
    readonly property var flatpakRows: root.updateRowsFor("flatpak", UpdatesBackend.flatpakUpdates)
    readonly property var firmwareRows: root.updateRowsFor("firmware", UpdatesBackend.firmwareUpdates)
    readonly property var aurRows: root.updateRowsFor("aur", UpdatesBackend.aurUpdates)

    readonly property var sourceRows: {
        const list = UpdatesBackend.integratedSources || []
        const rows = []
        for (let i = 0; i < list.length; ++i) {
            const src = list[i]
            rows.push({
                "id": src.id,
                "title": src.title,
                "subtitle": src.tool,
                "icon": src.icon,
                "tone": src.count > 0 ? "primary" : (src.available ? "secondary" : "neutral"),
                "trailingKind": src.id === "aur" && src.available ? "action" : "status",
                "trailingText": src.statusText,
                "actionText": UpdatesBackend.checkingAur ? qsTr("Checking…") : qsTr("Check"),
                "enabled": src.available && !UpdatesBackend.busy,
                "interactive": src.id === "aur" && src.available
            })
        }
        return rows
    }

    readonly property string channelLabel: {
        if (UpdatesBackend.updateChannel === "beta") return qsTr("Beta")
        if (UpdatesBackend.updateChannel === "stable") return qsTr("Stable")
        return qsTr("Not configured")
    }

    readonly property string lastCheckedLabel: {
        if (UpdatesBackend.orchestratorCheckedAt !== "")
            return qsTr("Last checked: %1").arg(UpdatesBackend.orchestratorCheckedAt)
        if (UpdatesBackend.cachedMetadataTimestamp !== "")
            return qsTr("Last synced: %1").arg(UpdatesBackend.cachedMetadataTimestamp)
        return qsTr("Not checked yet")
    }

    function openDetails(row) {
        root.selectedUpdate = row.update || ({})
        updateDetails.open()
    }

    Timer {
        interval: 50
        repeat: false
        running: true
        onTriggered: {
            if (!UpdatesBackend.busy && UpdatesBackend.pacmanAvailable)
                UpdatesBackend.refresh()
        }
    }

    MeoPageLayout {
        id: page
        anchors.fill: parent
        metricsOverride: root.rootMetrics
        compactWidth: 680 * MeoTheme.globalScale
        mediumWidth: 760 * MeoTheme.globalScale
        expandedWidth: 760 * MeoTheme.globalScale
        title: root.isCompact ? "" : qsTr("System Update")
        subtitle: qsTr("Keep MeoArch, applications, Flatpak packages, and device firmware up to date in one place.")

        // Windows-Update style hero status card
        MeoCard {
            width: parent.width
            type: "elevated"
            Accessible.role: Accessible.StatusBar
            Accessible.name: qsTr("Update status")
            Accessible.description: UpdatesBackend.summary

            Column {
                width: parent.width
                spacing: 14 * MeoTheme.globalScale

                Row {
                    width: parent.width
                    spacing: 16 * MeoTheme.globalScale

                    MeoShape {
                        width: 52 * MeoTheme.globalScale
                        height: width
                        type: "circle"
                        color: UpdatesBackend.totalUpdateCount > 0
                               ? MeoTheme.primaryContainer
                               : MeoTheme.secondaryContainer
                        MeoIcon {
                            anchors.centerIn: parent
                            icon: UpdatesBackend.installing
                                  ? "downloading"
                                  : (UpdatesBackend.totalUpdateCount > 0 ? "system_update" : "check_circle")
                            size: 28
                            color: UpdatesBackend.totalUpdateCount > 0
                                   ? MeoTheme.contentOnPrimaryContainer
                                   : MeoTheme.contentOnSecondaryContainer
                        }
                    }

                    Column {
                        width: parent.width - 68 * MeoTheme.globalScale
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 4 * MeoTheme.globalScale

                        MeoText {
                            width: parent.width
                            text: UpdatesBackend.summary
                            typeRole: "title"
                            typeSize: "medium"
                            emphasized: true
                            color: MeoTheme.contentOnSurface
                            wrapMode: Text.WordWrap
                        }
                        MeoText {
                            width: parent.width
                            text: qsTr("%1 · Channel: %2").arg(root.lastCheckedLabel).arg(root.channelLabel)
                            typeRole: "body"
                            typeSize: "small"
                            color: MeoTheme.contentOnSurfaceVariant
                            wrapMode: Text.WordWrap
                        }
                        MeoText {
                            width: parent.width
                            visible: UpdatesBackend.installStatus !== "" && !UpdatesBackend.installing
                            text: UpdatesBackend.installStatus
                            typeRole: "body"
                            typeSize: "small"
                            color: MeoTheme.primary
                            wrapMode: Text.WordWrap
                        }
                    }
                }

                MeoProgressBar {
                    width: parent.width
                    visible: UpdatesBackend.busy && !UpdatesBackend.checkingAur
                    type: "linear"
                    indeterminate: true
                }

                Flow {
                    width: parent.width
                    height: childrenRect.height
                    spacing: 8 * MeoTheme.globalScale

                    // Single primary action: Install all when updates are ready, else Check for updates
                    MeoButton {
                        text: UpdatesBackend.installing
                              ? qsTr("Installing…")
                              : (UpdatesBackend.totalUpdateCount > 0 && UpdatesBackend.canInstallUpdates
                                 ? qsTr("Download & install all")
                                 : qsTr("Check for updates"))
                        type: "filled"
                        icon.name: UpdatesBackend.totalUpdateCount > 0 && UpdatesBackend.canInstallUpdates
                                   ? "download" : "refresh"
                        enabled: !UpdatesBackend.busy
                                 && (UpdatesBackend.totalUpdateCount > 0 && UpdatesBackend.canInstallUpdates
                                     ? true : UpdatesBackend.canCheckOnline)
                        loading: UpdatesBackend.busy && !UpdatesBackend.checkingAur
                        onClicked: {
                            if (UpdatesBackend.totalUpdateCount > 0 && UpdatesBackend.canInstallUpdates)
                                installConfirmation.open()
                            else
                                UpdatesBackend.checkAllUpdates()
                        }
                    }

                    MeoButton {
                        text: qsTr("Check again")
                        type: "tonal"
                        visible: UpdatesBackend.totalUpdateCount > 0
                        enabled: UpdatesBackend.canCheckOnline && !UpdatesBackend.busy
                        onClicked: UpdatesBackend.checkAllUpdates()
                    }

                    MeoButton {
                        text: qsTr("Open OmniStore")
                        type: "outlined"
                        onClicked: OmniStoreAppsBackend.openOmniStore()
                    }
                }
            }
        }

        Column {
            width: parent.width
            visible: UpdatesBackend.error !== ""
            spacing: MeoTheme.space4
            MeoBanner {
                width: parent.width
                title: qsTr("Update check needs attention")
                text: UpdatesBackend.error
                icon: "error"
                tone: "error"
            }
        }

        // Integrated update engines overview (pacman/meo-update, Flatpak, fwupd, AUR)
        MeoSettingsGroup {
            width: parent.width
            title: qsTr("Update sources")
            subtitle: qsTr("All system, app, and firmware update tools unified here.")
            model: root.sourceRows
            onRowActionTriggered: (index, row) => {
                if (row.id === "aur")
                    aurConfirmation.open()
            }
            onRowActivated: (index, row) => {
                if (row.id === "aur")
                    aurConfirmation.open()
            }
        }

        // Pending updates grouped by category
        MeoSettingsGroup {
            width: parent.width
            visible: root.meoRows.length > 0
            title: qsTr("Meo OS updates")
            model: root.meoRows
            onRowActivated: (index, row) => root.openDetails(row)
        }

        MeoSettingsGroup {
            width: parent.width
            visible: root.kdeRows.length > 0
            title: qsTr("KDE & Plasma updates")
            model: root.kdeRows
            onRowActivated: (index, row) => root.openDetails(row)
        }

        MeoSettingsGroup {
            width: parent.width
            visible: root.systemRows.length > 0 || root.customRows.length > 0
            title: qsTr("System & repository packages")
            model: root.customRows.concat(root.systemRows)
            onRowActivated: (index, row) => root.openDetails(row)
        }

        MeoSettingsGroup {
            width: parent.width
            visible: root.flatpakRows.length > 0
            title: qsTr("Flatpak application updates")
            model: root.flatpakRows
            onRowActivated: (index, row) => root.openDetails(row)
        }

        MeoSettingsGroup {
            width: parent.width
            visible: root.firmwareRows.length > 0
            title: qsTr("Device firmware updates")
            model: root.firmwareRows
            onRowActivated: (index, row) => root.openDetails(row)
        }

        MeoSettingsGroup {
            width: parent.width
            visible: root.aurRows.length > 0
            title: qsTr("AUR updates")
            model: root.aurRows
            onRowActivated: (index, row) => root.openDetails(row)
        }

        // Automatic schedule
        MeoSettingsGroup {
            id: scheduleGroup
            width: parent.width
            visible: UpdateScheduleBackend.available
            title: qsTr("Update options")
            subtitle: UpdateScheduleBackend.error !== ""
                      ? UpdateScheduleBackend.error
                      : qsTr("Check in the background and notify you when updates are ready.")
            readonly property var scheduleChoices: UpdateScheduleBackend.choices
            model: [{
                "id": "check-frequency",
                "title": qsTr("Automatic check frequency"),
                "subtitle": UpdateScheduleBackend.intervalHours === 0
                            ? qsTr("Automatic checks are off")
                            : qsTr("Checks run on the selected schedule"),
                "icon": "schedule",
                "tone": "primary",
                "trailingKind": "dropdown",
                "options": scheduleGroup.scheduleChoices,
                "currentIndex": (function() {
                    for (let i = 0; i < scheduleGroup.scheduleChoices.length; ++i)
                        if (scheduleGroup.scheduleChoices[i].value === UpdateScheduleBackend.intervalHours)
                            return i
                    return -1
                })()
            }]
            onRowDropdownSelected: (index, optionIndex, value, row) =>
                UpdateScheduleBackend.setIntervalHours(scheduleGroup.scheduleChoices[optionIndex].value)
            Component.onCompleted: UpdateScheduleBackend.refresh()
        }

        RepairEntry {
            category: "packages"
            entryTitle: qsTr("Troubleshoot updates")
        }
    }

    MeoSettingsTaskSheet {
        id: installConfirmation
        popupParent: Overlay.overlay
        title: qsTr("Download and install all updates?")
        subtitle: qsTr("Applies available system, application, and firmware updates through the unified updater. You may be asked to authorize privileged system changes.")
        acceptText: qsTr("Install now")
        rejectText: qsTr("Cancel")
        onAccepted: UpdatesBackend.installAllUpdates()
    }

    MeoSettingsTaskSheet {
        id: aurConfirmation
        popupParent: Overlay.overlay
        title: qsTr("Check AUR updates?")
        subtitle: qsTr("Asks your installed paru or yay helper to check remote AUR package versions without installing anything.")
        acceptText: qsTr("Check")
        rejectText: qsTr("Cancel")
        onAccepted: UpdatesBackend.refreshAurUpdates()
    }

    MeoSettingsTaskSheet {
        id: updateDetails
        popupParent: Overlay.overlay
        title: root.selectedUpdate.name || qsTr("Package update")
        subtitle: qsTr("Update metadata details.")
        rejectText: qsTr("Close")
        content: Component {
            MeoSettingsGroup {
                width: parent.width
                title: qsTr("Package information")
                model: [
                    { "title": qsTr("Installed version"), "subtitle": root.selectedUpdate.installedVersion || qsTr("Unavailable"), "icon": "history", "tone": "neutral", "trailingKind": "none", "interactive": false },
                    { "title": qsTr("Available version"), "subtitle": root.selectedUpdate.availableVersion || qsTr("Unavailable"), "icon": "system_update", "tone": root.familyTone(root.selectedUpdate.family), "trailingKind": "none", "interactive": false },
                    { "title": qsTr("Category"), "subtitle": root.familyTitle(root.selectedUpdate.family), "icon": root.familyIcon(root.selectedUpdate.family), "tone": root.familyTone(root.selectedUpdate.family), "trailingKind": "none", "interactive": false },
                    { "title": qsTr("Source"), "subtitle": root.selectedUpdate.repository || root.selectedUpdate.source || qsTr("Local metadata"), "icon": "source", "tone": "neutral", "trailingKind": "none", "interactive": false }
                ]
            }
        }
    }
}
