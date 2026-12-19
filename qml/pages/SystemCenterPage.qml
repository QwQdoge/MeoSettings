import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import MeoUI

Item {
    id: root
    property var navigateTo: function(route) {}
    property var rootMetrics: null
    property string focusSection: ""

    property string activeTab: "configs" // "configs" | "systemd"
    property string selectedConfigId: ""
    property var fields: ({})
    property string rawText: ""
    property bool showRawEditor: false
    property string serviceSearch: ""
    property var selectedUnit: ({})
    property string selectedUnitLogs: ""

    readonly property var selectedConfigMeta: {
        ConfigBackend.revision
        const list = ConfigBackend.configurations || []
        for (let i = 0; i < list.length; ++i)
            if (list[i].id === selectedConfigId)
                return list[i]
        return list.length > 0 ? list[0] : ({})
    }

    readonly property var activeSections: {
        ConfigBackend.revision
        return ConfigBackend.schemaSections(selectedConfigId) || []
    }

    function loadConfig(id) {
        const list = ConfigBackend.configurations || []
        let target = id
        if (!target && list.length > 0)
            target = list[0].id
        selectedConfigId = target
        fields = Object.assign({}, ConfigBackend.readFields(target))
        rawText = ConfigBackend.read(target).content || ""
    }

    function updateField(key, val) {
        const next = Object.assign({}, fields)
        next[key] = val
        fields = next
        rawText = ConfigBackend.composeFromFields(selectedConfigId, fields)
    }

    function rowModelForSection(section) {
        const out = []
        const list = section.fields || []
        for (let i = 0; i < list.length; ++i) {
            const f = list[i]
            if (f.type === "text")
                continue
            const item = {
                "id": f.key,
                "title": f.label || f.key,
                "subtitle": f.description || "",
                "icon": f.icon || "tune",
                "tone": i % 3 === 0 ? "primary" : (i % 3 === 1 ? "secondary" : "tertiary")
            }
            const val = root.fields[f.key] !== undefined ? root.fields[f.key] : f.default
            if (f.type === "toggle") {
                item.trailingKind = "toggle"
                item.checked = val === true
            } else if (f.type === "slider") {
                item.trailingKind = "slider"
                item.from = f.min !== undefined ? f.min : 0
                item.to = f.max !== undefined ? f.max : 100
                item.stepSize = f.step !== undefined ? f.step : 1
                item.value = Number(val !== undefined ? val : item.from)
                item.valueSuffix = f.suffix || ""
            } else if (f.type === "choice") {
                item.trailingKind = "dropdown"
                item.options = f.options || []
                let idx = 0
                for (let j = 0; j < item.options.length; ++j) {
                    if (String(item.options[j].value) === String(val)) {
                        idx = j
                        break
                    }
                }
                item.currentIndex = idx
            }
            out.push(item)
        }
        return out
    }

    function textFieldsForSection(section) {
        const out = []
        const list = section.fields || []
        for (let i = 0; i < list.length; ++i)
            if (list[i].type === "text")
                out.push(list[i])
        return out
    }

    readonly property var filteredUnits: {
        ConfigBackend.revision
        const q = serviceSearch.trim().toLowerCase()
        const all = ConfigBackend.systemdUnits || []
        const out = []
        for (let i = 0; i < all.length; ++i) {
            const u = all[i]
            if (q !== "" && String(u.unit).toLowerCase().indexOf(q) < 0
                    && String(u.description || "").toLowerCase().indexOf(q) < 0)
                continue
            out.push({
                "title": u.unit,
                "subtitle": u.description !== "" ? u.description : qsTr("State: %1 · %2").arg(u.activeState).arg(u.enabledState),
                "icon": u.tier === "critical" ? "security" : (u.active ? "play_circle" : "stop_circle"),
                "tone": u.tier === "critical" ? "error" : (u.active ? "primary" : "neutral"),
                "trailingKind": "status",
                "trailingText": u.active ? qsTr("Running") : qsTr("Stopped"),
                "unitData": u
            })
            if (out.length >= 60)
                break
        }
        return out
    }

    Component.onCompleted: {
        loadConfig(focusSection || "")
    }

    ApplyToast { id: toast }

    MeoPageLayout {
        id: page
        anchors.fill: parent
        metricsOverride: root.rootMetrics
        title: qsTr("System Config & Services")
        subtitle: qsTr("Schema-driven configuration manager (meo-config/v1) and systemd service control with automatic backups.")

        Row {
            spacing: MeoTheme.space8
            MeoButton {
                text: qsTr("System configs")
                type: root.activeTab === "configs" ? "filled" : "outlined"
                icon.name: "tune"
                onClicked: root.activeTab = "configs"
            }
            MeoButton {
                text: qsTr("Systemd services")
                type: root.activeTab === "systemd" ? "filled" : "outlined"
                icon.name: "settings_applications"
                onClicked: {
                    root.activeTab = "systemd"
                    if ((ConfigBackend.systemdUnits || []).length === 0)
                        ConfigBackend.refreshSystemdUnits(ConfigBackend.systemdScope)
                }
            }
            MeoButton {
                text: qsTr("Reload schemas")
                type: "text"
                icon.name: "refresh"
                visible: root.activeTab === "configs"
                onClicked: {
                    ConfigBackend.reloadSchemas()
                    root.loadConfig(root.selectedConfigId)
                    toast.show(qsTr("Reloaded installed meo-config/v1 schemas"))
                }
            }
        }

        MeoBanner {
            width: parent.width
            visible: ConfigBackend.error !== ""
            title: qsTr("Configuration action needs attention")
            text: ConfigBackend.error
            icon: "error"
            tone: "error"
        }

        // ==================== TAB 1: DYNAMIC SCHEMA CONFIG ENGINE ====================
        Column {
            width: parent.width
            visible: root.activeTab === "configs"
            spacing: MeoTheme.space16

            Flow {
                width: parent.width
                spacing: MeoTheme.space8
                Repeater {
                    model: ConfigBackend.configurations
                    delegate: MeoButton {
                        required property var modelData
                        text: modelData.title
                        type: root.selectedConfigId === modelData.id ? "tonal" : "outlined"
                        size: "s"
                        icon.name: modelData.icon || "tune"
                        onClicked: root.loadConfig(modelData.id)
                    }
                }
            }

            MeoCard {
                width: parent.width
                type: "elevated"
                Column {
                    width: parent.width
                    spacing: MeoTheme.space6
                    MeoText {
                        width: parent.width
                        text: root.selectedConfigMeta.title || root.selectedConfigId
                        typeRole: "title"
                        typeSize: "small"
                        emphasized: true
                        color: MeoTheme.contentOnSurface
                    }
                    MeoText {
                        width: parent.width
                        text: (root.selectedConfigMeta.subtitle || "") + " · " + (root.selectedConfigMeta.path || "")
                        typeRole: "body"
                        typeSize: "small"
                        color: MeoTheme.contentOnSurfaceVariant
                        wrapMode: Text.WordWrap
                    }
                }
            }

            // Explicitly state when a schema format is unsupported
            MeoBanner {
                width: parent.width
                visible: root.selectedConfigMeta.supported === false
                title: qsTr("Graphical editing is not supported for this configuration")
                text: root.selectedConfigMeta.unsupportedReason || qsTr("This schema format is not supported by the current engine.")
                icon: "warning"
                tone: "warning"
            }

            // Dynamic sections generated directly from meo-config/v1 JSON schemas
            Repeater {
                model: root.selectedConfigMeta.supported !== false ? root.activeSections : []
                delegate: Column {
                    id: secBlock
                    required property var modelData
                    readonly property var groupRows: root.rowModelForSection(modelData)
                    readonly property var textFields: root.textFieldsForSection(modelData)
                    width: parent.width
                    spacing: MeoTheme.space12

                    MeoSettingsGroup {
                        width: parent.width
                        visible: secBlock.groupRows.length > 0
                        title: secBlock.modelData.title || ""
                        model: secBlock.groupRows
                        onRowToggled: (index, checked, row) => root.updateField(row.id, checked)
                        onRowSliderMoved: (index, value, row) => root.updateField(row.id, Math.round(value))
                        onRowDropdownSelected: (index, optionIndex, value, row) => {
                            if (row.options && optionIndex >= 0 && optionIndex < row.options.length)
                                root.updateField(row.id, String(row.options[optionIndex].value))
                        }
                    }

                    MeoCard {
                        width: parent.width
                        visible: secBlock.textFields.length > 0
                        type: "elevated"
                        Column {
                            width: parent.width
                            spacing: MeoTheme.space12
                            Repeater {
                                model: secBlock.textFields
                                delegate: MeoTextField {
                                    required property var modelData
                                    width: parent.width
                                    label: modelData.label || modelData.key
                                    supportingText: modelData.description || ""
                                    text: String(root.fields[modelData.key] !== undefined ? root.fields[modelData.key] : (modelData.default || ""))
                                    onTextEdited: root.updateField(modelData.key, text)
                                }
                            }
                        }
                    }
                }
            }

            Flow {
                width: parent.width
                visible: root.selectedConfigMeta.supported !== false
                spacing: MeoTheme.space8
                MeoButton {
                    text: root.selectedConfigMeta.privileged ? qsTr("Save & apply (admin)") : qsTr("Save configuration")
                    type: "filled"
                    icon.name: "save"
                    onClicked: {
                        if (ConfigBackend.applyDirect(root.selectedConfigId, root.rawText)) {
                            root.loadConfig(root.selectedConfigId)
                            toast.show(ConfigBackend.statusMessage)
                        }
                    }
                }
                MeoButton {
                    text: root.showRawEditor ? qsTr("Hide raw file") : qsTr("View / edit raw file")
                    type: "outlined"
                    icon.name: "code"
                    onClicked: root.showRawEditor = !root.showRawEditor
                }
                MeoButton {
                    text: qsTr("Rollback backup")
                    type: "tonal"
                    visible: { ConfigBackend.revision; return ConfigBackend.hasBackup(root.selectedConfigId) }
                    icon.name: "history"
                    onClicked: {
                        if (ConfigBackend.restoreBackup(root.selectedConfigId)) {
                            root.loadConfig(root.selectedConfigId)
                            toast.show(ConfigBackend.statusMessage)
                        }
                    }
                }
            }

            MeoCard {
                width: parent.width
                visible: root.showRawEditor
                type: "outlined"
                Column {
                    width: parent.width
                    spacing: MeoTheme.space8
                    MeoText {
                        text: qsTr("Raw configuration (%1)").arg(root.selectedConfigMeta.path || "")
                        typeRole: "label"
                        typeSize: "large"
                        emphasized: true
                        color: MeoTheme.contentOnSurface
                    }
                    MeoTextArea {
                        width: parent.width
                        height: 220 * MeoTheme.globalScale
                        text: root.rawText
                        onTextChanged: root.rawText = text
                    }
                }
            }
        }

        // ==================== TAB 2: SYSTEMD SERVICES & LOGS ====================
        Column {
            width: parent.width
            visible: root.activeTab === "systemd"
            spacing: MeoTheme.space12

            Flow {
                width: parent.width
                spacing: MeoTheme.space8
                MeoButton {
                    text: qsTr("System services")
                    type: ConfigBackend.systemdScope === "system" ? "tonal" : "outlined"
                    size: "s"
                    onClicked: ConfigBackend.refreshSystemdUnits("system")
                }
                MeoButton {
                    text: qsTr("User services")
                    type: ConfigBackend.systemdScope === "user" ? "tonal" : "outlined"
                    size: "s"
                    onClicked: ConfigBackend.refreshSystemdUnits("user")
                }
                MeoButton {
                    text: qsTr("Refresh")
                    type: "text"
                    size: "s"
                    icon.name: "refresh"
                    onClicked: ConfigBackend.refreshSystemdUnits(ConfigBackend.systemdScope)
                }
            }

            MeoTextField {
                width: parent.width
                label: qsTr("Filter services")
                placeholder: qsTr("e.g. bluetooth, NetworkManager, pipewire…")
                text: root.serviceSearch
                onTextEdited: root.serviceSearch = text
            }

            MeoSettingsGroup {
                width: parent.width
                title: qsTr("Services (%1)").arg(root.filteredUnits.length)
                subtitle: qsTr("Click any service to inspect journal logs or start, stop, restart, and toggle autostart. Critical core services are protected.")
                model: root.filteredUnits
                onRowActivated: (index, row) => {
                    root.selectedUnit = row.unitData || ({})
                    root.selectedUnitLogs = ConfigBackend.readUnitLogs(root.selectedUnit.unit || "", ConfigBackend.systemdScope)
                    unitSheet.open()
                }
            }
        }

        RepairEntry {
            category: "general"
            entryTitle: qsTr("Troubleshoot system services")
        }
    }

    MeoSettingsTaskSheet {
        id: unitSheet
        popupParent: Overlay.overlay
        title: root.selectedUnit.unit || qsTr("Service")
        subtitle: root.selectedUnit.tier === "critical"
                  ? qsTr("Critical core service (read-only protection active).")
                  : qsTr("State: %1 · Autostart: %2").arg(root.selectedUnit.activeState || "").arg(root.selectedUnit.enabledState || "")
        rejectText: qsTr("Close")
        content: Component {
            Column {
                width: parent.width
                spacing: MeoTheme.space12

                Flow {
                    width: parent.width
                    spacing: MeoTheme.space8
                    visible: root.selectedUnit.editable === true
                    MeoButton {
                        text: root.selectedUnit.active ? qsTr("Stop") : qsTr("Start")
                        type: "filled"
                        size: "s"
                        onClicked: {
                            const act = root.selectedUnit.active ? "stop" : "start"
                            if (ConfigBackend.controlUnit(root.selectedUnit.unit, act, ConfigBackend.systemdScope)) {
                                toast.show(ConfigBackend.statusMessage)
                                unitSheet.close()
                            }
                        }
                    }
                    MeoButton {
                        text: qsTr("Restart")
                        type: "tonal"
                        size: "s"
                        onClicked: {
                            if (ConfigBackend.controlUnit(root.selectedUnit.unit, "restart", ConfigBackend.systemdScope)) {
                                toast.show(ConfigBackend.statusMessage)
                                unitSheet.close()
                            }
                        }
                    }
                    MeoButton {
                        text: root.selectedUnit.enabled ? qsTr("Disable autostart") : qsTr("Enable autostart")
                        type: "outlined"
                        size: "s"
                        onClicked: {
                            const act = root.selectedUnit.enabled ? "disable" : "enable"
                            if (ConfigBackend.controlUnit(root.selectedUnit.unit, act, ConfigBackend.systemdScope)) {
                                toast.show(ConfigBackend.statusMessage)
                                unitSheet.close()
                            }
                        }
                    }
                }

                MeoText {
                    width: parent.width
                    text: qsTr("Recent journal logs")
                    typeRole: "label"
                    typeSize: "large"
                    emphasized: true
                    color: MeoTheme.contentOnSurface
                }

                MeoCard {
                    width: parent.width
                    type: "outlined"
                    MeoText {
                        width: parent.width
                        text: root.selectedUnitLogs
                        typeRole: "body"
                        typeSize: "small"
                        color: MeoTheme.contentOnSurfaceVariant
                        wrapMode: Text.WrapAnywhere
                    }
                }
            }
        }
    }
}
