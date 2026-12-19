import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import MeoUI
import "../components"

Item {
    id: root
    property var navigateTo: function(route) {}
    property var rootMetrics: null
    property string focusSection: ""
    property string requestedAppId: ""
    property string requestedAppName: ""

    property string activeTab: "configs" // "configs" | "systemd"
    property string configSearch: ""
    property bool inEditorView: false

    property string unitSearch: ""
    property string unitScope: "system"
    property string selectedLogUnit: ""
    property string selectedLogText: ""
    property bool systemdLoaded: false
    property string bannerText: ""
    property string bannerTone: "info"

    function formatBadge(cfg) {
        const fmt = String(cfg.format || "custom").toUpperCase()
        return cfg.supported === false ? qsTr("%1 · Raw only").arg(fmt) : fmt
    }

    function systemConfigList() {
        const _rev = ConfigBackend.revision
        const list = ConfigBackend.configurations || []
        const q = configSearch.trim().toLowerCase()
        const out = []
        for (let i = 0; i < list.length; ++i) {
            const c = list[i]
            if (c.available === false)
                continue
            if (String(c.source || "schema") !== "schema")
                continue
            if (q !== "") {
                const hay = (String(c.title || "") + " " + String(c.id || "") + " "
                             + String(c.path || "") + " " + String(c.subtitle || "")).toLowerCase()
                if (hay.indexOf(q) < 0)
                    continue
            }
            out.push({
                "configId": c.id,
                "title": c.title || c.id,
                "subtitle": (c.subtitle ? c.subtitle + " · " : "") + (c.path || ""),
                "icon": c.icon || "tune",
                "tone": c.supported === false ? "neutral" : "primary",
                "trailingKind": "status",
                "trailingText": formatBadge(c),
                "statusShowsChevron": true,
                "interactive": true
            })
        }
        return out
    }

    function openConfigId(id) {
        inEditorView = true
        configEditor.candidateIds = [id]
        configEditor.loadConfig(id)
    }

    function openByAppRequest(appId, appName) {
        inEditorView = true
        configEditor.loadForApp(appId || "", appName || "", [])
    }

    function backToList() {
        inEditorView = false
        configEditor.candidateIds = []
        configEditor.loadConfig("")
        bannerText = ""
    }

    function ensureSystemdLoaded() {
        if (!systemdLoaded) {
            systemdLoaded = true
            ConfigBackend.refreshSystemdUnits(unitScope)
        }
    }

    function runUnitAction(unitName, actionName) {
        const ok = ConfigBackend.controlUnit(unitName, actionName, unitScope)
        bannerTone = ok ? "info" : "error"
        bannerText = ok
            ? ConfigBackend.statusMessage
            : (ConfigBackend.error || ConfigBackend.statusMessage || qsTr("Service action failed."))
    }

    function applyInitialFocus() {
        if (requestedAppId !== "" || requestedAppName !== "") {
            activeTab = "configs"
            openByAppRequest(requestedAppId, requestedAppName)
            return
        }
        if (focusSection === "systemd") {
            activeTab = "systemd"
            ensureSystemdLoaded()
            return
        }
        if (focusSection.startsWith("app:")) {
            activeTab = "configs"
            openByAppRequest(focusSection.slice(4), "")
            return
        }
        if (focusSection !== "") {
            const list = ConfigBackend.configurations || []
            for (let i = 0; i < list.length; ++i) {
                if (list[i].id === focusSection) {
                    activeTab = "configs"
                    openConfigId(focusSection)
                    return
                }
            }
            activeTab = "configs"
            openByAppRequest(focusSection, "")
        }
    }

    function filteredUnits() {
        const list = ConfigBackend.systemdUnits || []
        const q = unitSearch.trim().toLowerCase()
        if (q === "") return list.slice(0, 80)
        const out = []
        for (let i = 0; i < list.length && out.length < 80; ++i) {
            const u = list[i]
            if (String(u.unit).toLowerCase().indexOf(q) >= 0 || String(u.description).toLowerCase().indexOf(q) >= 0)
                out.push(u)
        }
        return out
    }

    Component.onCompleted: applyInitialFocus()

    MeoPageLayout {
        anchors.fill: parent
        metricsOverride: root.rootMetrics
        title: qsTr("System Config & Services")
        subtitle: qsTr("Manage core system configurations (meo-config/v1) and systemd services. Per-app configs live in Applications.")

        Flow {
            width: parent.width
            spacing: 8 * MeoTheme.globalScale

            MeoButton {
                text: qsTr("System configs")
                icon.name: "tune"
                type: root.activeTab === "configs" ? "filled" : "outlined"
                onClicked: root.activeTab = "configs"
            }
            MeoButton {
                text: qsTr("Systemd services")
                icon.name: "settings_applications"
                type: root.activeTab === "systemd" ? "filled" : "outlined"
                onClicked: {
                    root.activeTab = "systemd"
                    root.ensureSystemdLoaded()
                }
            }
            MeoButton {
                visible: root.activeTab === "configs"
                text: qsTr("Reload schemas")
                icon.name: "refresh"
                type: "text"
                onClicked: {
                    ConfigBackend.reloadSchemas()
                    if (root.inEditorView && configEditor.configId !== "")
                        configEditor.loadConfig(configEditor.configId)
                    root.bannerTone = "info"
                    root.bannerText = qsTr("Reloaded configuration schemas.")
                }
            }
            MeoButton {
                visible: root.activeTab === "configs" && !root.inEditorView
                text: qsTr("App configs in Applications")
                icon.name: "apps"
                type: "text"
                onClicked: root.navigateTo("applications")
            }
        }

        MeoBanner {
            width: parent.width
            visible: root.bannerText !== ""
            title: root.bannerTone === "error" ? qsTr("Action failed") : qsTr("Applied")
            text: root.bannerText
            tone: root.bannerTone
        }

        // ============================================================
        // TAB 1A: SYSTEM CONFIGS LIST
        // ============================================================
        Column {
            width: parent.width
            visible: root.activeTab === "configs" && !root.inEditorView
            spacing: 14 * MeoTheme.globalScale

            MeoSearchBar {
                width: parent.width
                placeholder: qsTr("Search system configs (Pacman, GRUB, Paru, Yay, GameMode, NVIDIA)…")
                trailingIcon: ""
                visualStyle: "settings"
                text: root.configSearch
                onTextChanged: root.configSearch = text
            }

            MeoSettingsGroup {
                width: parent.width
                readonly property var rows: root.systemConfigList()
                visible: rows.length > 0
                title: qsTr("System & core tool schemas")
                subtitle: qsTr("Powered by meo-config/v1 packages. Click any item to edit graphically with automatic backups.")
                model: rows
                onRowActivated: (index, row) => root.openConfigId(row.configId)
            }

            MeoEmptyState {
                width: parent.width
                height: 220 * MeoTheme.globalScale
                visible: root.systemConfigList().length === 0
                icon: "search_off"
                title: qsTr("No matching system configurations")
                description: qsTr("Try another search term, or open Applications to edit per-app configs.")
            }
        }

        // ============================================================
        // TAB 1B: REUSABLE GRAPHICAL CONFIG EDITOR
        // ============================================================
        Column {
            width: parent.width
            visible: root.activeTab === "configs" && root.inEditorView
            spacing: 12 * MeoTheme.globalScale

            MeoButton {
                text: qsTr("Back to system configs")
                icon.name: "arrow_back"
                type: "tonal"
                onClicked: root.backToList()
            }

            ConfigEditorPanel {
                id: configEditor
                width: parent.width
            }
        }

        // ============================================================
        // TAB 2: GRAPHICAL SYSTEMD SERVICES
        // ============================================================
        Column {
            width: parent.width
            visible: root.activeTab === "systemd"
            spacing: 12 * MeoTheme.globalScale

            Flow {
                width: parent.width
                spacing: 8 * MeoTheme.globalScale
                MeoChip {
                    type: "filter"
                    label: qsTr("System services")
                    selected: root.unitScope === "system"
                    onClicked: {
                        root.unitScope = "system"
                        ConfigBackend.refreshSystemdUnits("system")
                    }
                }
                MeoChip {
                    type: "filter"
                    label: qsTr("User services")
                    selected: root.unitScope === "user"
                    onClicked: {
                        root.unitScope = "user"
                        ConfigBackend.refreshSystemdUnits("user")
                    }
                }
                MeoButton {
                    text: qsTr("Refresh")
                    icon.name: "refresh"
                    type: "text"
                    onClicked: ConfigBackend.refreshSystemdUnits(root.unitScope)
                }
            }

            MeoTextField {
                width: parent.width
                type: "outlined"
                placeholder: qsTr("Filter services (e.g. bluetooth, docker, sshd, NetworkManager)…")
                text: root.unitSearch
                onTextChanged: root.unitSearch = text
            }

            MeoCard {
                width: parent.width
                visible: root.selectedLogUnit !== ""
                type: "outlined"
                padding: 12 * MeoTheme.globalScale
                Column {
                    width: parent.width
                    spacing: 8 * MeoTheme.globalScale
                    RowLayout {
                        width: parent.width
                        MeoText {
                            Layout.fillWidth: true
                            text: qsTr("Journal logs · %1").arg(root.selectedLogUnit)
                            typeRole: "title"
                            typeSize: "small"
                            color: MeoTheme.contentOnSurface
                        }
                        MeoButton {
                            text: qsTr("Close")
                            type: "text"
                            onClicked: root.selectedLogUnit = ""
                        }
                    }
                    ScrollView {
                        width: parent.width
                        height: 180 * MeoTheme.globalScale
                        TextArea {
                            readOnly: true
                            text: root.selectedLogText
                            font.family: "monospace"
                            font.pixelSize: 12 * MeoTheme.globalScale
                            color: MeoTheme.contentOnSurfaceVariant
                            wrapMode: TextArea.WrapAnywhere
                        }
                    }
                }
            }

            Repeater {
                model: root.filteredUnits()
                delegate: Rectangle {
                    required property var modelData
                    width: parent.width
                    implicitHeight: unitRow.implicitHeight + 24 * MeoTheme.globalScale
                    radius: MeoTheme.connectedGroupOuterRadius
                    color: MeoTheme.surfaceContainerLowest

                    RowLayout {
                        id: unitRow
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.margins: 12 * MeoTheme.globalScale
                        spacing: 12 * MeoTheme.globalScale

                        Column {
                            Layout.fillWidth: true
                            spacing: 2 * MeoTheme.globalScale
                            MeoText {
                                text: modelData.unit
                                typeRole: "title"
                                typeSize: "small"
                                emphasized: true
                                color: MeoTheme.contentOnSurface
                            }
                            MeoText {
                                width: parent.width
                                text: modelData.description || ""
                                typeRole: "body"
                                typeSize: "small"
                                color: MeoTheme.contentOnSurfaceVariant
                                elide: Text.ElideRight
                            }
                            MeoText {
                                text: qsTr("State: %1 (%2) · Boot: %3%4")
                                      .arg(modelData.active || "unknown")
                                      .arg(modelData.sub || "-")
                                      .arg(modelData.unitFileState || "static")
                                      .arg(modelData.safetyTier === "core" ? qsTr(" · Core system") : "")
                                typeRole: "label"
                                typeSize: "small"
                                color: modelData.active === "active" ? MeoTheme.primary : MeoTheme.contentOnSurfaceVariant
                            }
                        }

                        Flow {
                            spacing: 6 * MeoTheme.globalScale
                            MeoButton {
                                text: modelData.active === "active" ? qsTr("Restart") : qsTr("Start")
                                type: "tonal"
                                onClicked: root.runUnitAction(modelData.unit, modelData.active === "active" ? "restart" : "start")
                            }
                            MeoButton {
                                visible: modelData.active === "active" && modelData.safetyTier !== "core"
                                text: qsTr("Stop")
                                type: "outlined"
                                onClicked: root.runUnitAction(modelData.unit, "stop")
                            }
                            MeoButton {
                                text: modelData.unitFileState === "enabled" ? qsTr("Disable") : qsTr("Enable")
                                type: "text"
                                visible: modelData.safetyTier !== "core"
                                onClicked: root.runUnitAction(modelData.unit, modelData.unitFileState === "enabled" ? "disable" : "enable")
                            }
                            MeoButton {
                                text: qsTr("Logs")
                                type: "text"
                                onClicked: {
                                    root.selectedLogUnit = modelData.unit
                                    root.selectedLogText = ConfigBackend.readUnitLogs(modelData.unit, root.unitScope)
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
