import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import MeoUI

Item {
    id: root
    property var navigateTo: function(route) {}
    property var rootMetrics: null

    property string activeTab: "configs" // "configs" | "systemd"
    property string selectedConfigId: "pacman.conf"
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
        return ({})
    }

    function loadConfig(id) {
        selectedConfigId = id
        fields = Object.assign({}, ConfigBackend.readFields(id))
        rawText = ConfigBackend.read(id).content || ""
    }

    function updateField(key, val) {
        const next = Object.assign({}, fields)
        next[key] = val
        fields = next
        rawText = ConfigBackend.composeFromFields(selectedConfigId, fields)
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
        loadConfig("pacman.conf")
        ConfigBackend.refreshSystemdUnits("system")
    }

    ApplyToast { id: toast }

    MeoPageLayout {
        id: page
        anchors.fill: parent
        metricsOverride: root.rootMetrics
        title: qsTr("System Config & Services")
        subtitle: qsTr("Manage Pacman, GRUB, AUR helpers, OmniStore sources, NVIDIA options, and systemd services with backup and rollback.")

        // Top tab switcher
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
        }

        MeoBanner {
            width: parent.width
            visible: ConfigBackend.error !== ""
            title: qsTr("Configuration action needs attention")
            text: ConfigBackend.error
            icon: "error"
            tone: "error"
        }

        // ==================== TAB 1: UNIFIED CONFIG MANAGER ====================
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

            // Config header card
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

            // Structured graphical controls per config provider
            MeoSettingsGroup {
                width: parent.width
                visible: root.selectedConfigId === "pacman.conf"
                title: qsTr("Pacman options")
                model: [
                    { "id": "multilib", "title": qsTr("Enable [multilib] repository"), "subtitle": qsTr("Required for Steam and 32-bit gaming libraries"), "icon": "sports_esports", "tone": "primary", "trailingKind": "toggle", "checked": root.fields.multilib === true },
                    { "id": "color", "title": qsTr("Color output"), "subtitle": qsTr("Highlight package names and progress in terminal"), "icon": "palette", "tone": "secondary", "trailingKind": "toggle", "checked": root.fields.color === true },
                    { "id": "verbosePkgLists", "title": qsTr("Verbose package lists"), "subtitle": qsTr("Show old/new versions in a clean table"), "icon": "list", "tone": "neutral", "trailingKind": "toggle", "checked": root.fields.verbosePkgLists === true },
                    { "id": "iLoveCandy", "title": qsTr("Pac-Man progress bar (ILoveCandy)"), "subtitle": qsTr("Classic Pac-Man progress indicator"), "icon": "auto_awesome", "tone": "tertiary", "trailingKind": "toggle", "checked": root.fields.iLoveCandy === true },
                    { "id": "parallelDownloads", "title": qsTr("Parallel downloads"), "subtitle": qsTr("Number of concurrent package downloads"), "icon": "download", "tone": "primary", "trailingKind": "slider", "from": 1, "to": 16, "stepSize": 1, "value": root.fields.parallelDownloads || 5 }
                ]
                onRowToggled: (index, checked, row) => root.updateField(row.id, checked)
                onRowSliderMoved: (index, value, row) => root.updateField(row.id, Math.round(value))
            }

            Column {
                width: parent.width
                visible: root.selectedConfigId === "grub.default"
                spacing: MeoTheme.space12
                MeoSettingsGroup {
                    width: parent.width
                    title: qsTr("GRUB boot timeout")
                    model: [
                        { "id": "grubTimeout", "title": qsTr("Menu timeout"), "subtitle": qsTr("Seconds to wait before booting the default entry (0 skips menu)"), "icon": "timer", "tone": "primary", "trailingKind": "slider", "from": 0, "to": 30, "stepSize": 1, "value": root.fields.grubTimeout !== undefined ? root.fields.grubTimeout : 5, "valueSuffix": " s" }
                    ]
                    onRowSliderMoved: (index, value, row) => root.updateField("grubTimeout", Math.round(value))
                }
                MeoCard {
                    width: parent.width
                    type: "elevated"
                    Column {
                        width: parent.width
                        spacing: MeoTheme.space12
                        MeoTextField {
                            width: parent.width
                            label: qsTr("Default boot entry (GRUB_DEFAULT)")
                            text: String(root.fields.grubDefault || "0")
                            onTextEdited: root.updateField("grubDefault", text)
                        }
                        MeoTextField {
                            width: parent.width
                            label: qsTr("Kernel parameters (GRUB_CMDLINE_LINUX_DEFAULT)")
                            text: String(root.fields.cmdlineDefault || "")
                            onTextEdited: root.updateField("cmdlineDefault", text)
                        }
                    }
                }
            }

            MeoSettingsGroup {
                width: parent.width
                visible: root.selectedConfigId === "paru.conf"
                title: qsTr("Paru AUR helper options")
                model: [
                    { "id": "bottomUp", "title": qsTr("Bottom-up search results"), "subtitle": qsTr("Show closest matches at the bottom near the prompt"), "icon": "sort", "tone": "primary", "trailingKind": "toggle", "checked": root.fields.bottomUp === true },
                    { "id": "sudoLoop", "title": qsTr("Keep sudo alive (SudoLoop)"), "subtitle": qsTr("Avoid repeated password prompts during long AUR builds"), "icon": "lock_open", "tone": "secondary", "trailingKind": "toggle", "checked": root.fields.sudoLoop === true },
                    { "id": "cleanAfter", "title": qsTr("Clean build files after install"), "subtitle": qsTr("Remove temporary source files once built"), "icon": "cleaning_services", "tone": "tertiary", "trailingKind": "toggle", "checked": root.fields.cleanAfter === true },
                    { "id": "devel", "title": qsTr("Check -git / development packages"), "subtitle": qsTr("Include VCS packages during updates"), "icon": "code", "tone": "neutral", "trailingKind": "toggle", "checked": root.fields.devel === true }
                ]
                onRowToggled: (index, checked, row) => root.updateField(row.id, checked)
            }

            MeoSettingsGroup {
                width: parent.width
                visible: root.selectedConfigId === "yay.json"
                title: qsTr("Yay AUR helper options")
                model: [
                    { "id": "bottomup", "title": qsTr("Bottom-up search results"), "subtitle": qsTr("Show closest matches at the bottom"), "icon": "sort", "tone": "primary", "trailingKind": "toggle", "checked": root.fields.bottomup === true },
                    { "id": "sudoloop", "title": qsTr("Keep sudo alive (sudoloop)"), "subtitle": qsTr("Refresh sudo credentials during long builds"), "icon": "lock_open", "tone": "secondary", "trailingKind": "toggle", "checked": root.fields.sudoloop === true },
                    { "id": "cleanAfter", "title": qsTr("Clean build files after install"), "subtitle": qsTr("Remove cached build sources after installing"), "icon": "cleaning_services", "tone": "tertiary", "trailingKind": "toggle", "checked": root.fields.cleanAfter === true },
                    { "id": "devel", "title": qsTr("Check development (-git) updates"), "subtitle": qsTr("Track VCS packages during upgrades"), "icon": "code", "tone": "neutral", "trailingKind": "toggle", "checked": root.fields.devel === true }
                ]
                onRowToggled: (index, checked, row) => root.updateField(row.id, checked)
            }

            MeoSettingsGroup {
                width: parent.width
                visible: root.selectedConfigId === "omnistore.config"
                title: qsTr("OmniStore package sources")
                model: [
                    { "id": "pacman", "title": qsTr("Pacman (Arch & Meo repositories)"), "subtitle": qsTr("Search and install native system packages"), "icon": "inventory_2", "tone": "primary", "trailingKind": "toggle", "checked": root.fields.pacman !== false },
                    { "id": "aur", "title": qsTr("AUR (Arch User Repository)"), "subtitle": qsTr("Include community-maintained AUR packages"), "icon": "extension", "tone": "secondary", "trailingKind": "toggle", "checked": root.fields.aur !== false },
                    { "id": "flatpak", "title": qsTr("Flatpak (Flathub)"), "subtitle": qsTr("Sandboxed desktop applications"), "icon": "apps", "tone": "tertiary", "trailingKind": "toggle", "checked": root.fields.flatpak !== false },
                    { "id": "appimage", "title": qsTr("AppImage"), "subtitle": qsTr("Portable single-file Linux apps"), "icon": "archive", "tone": "neutral", "trailingKind": "toggle", "checked": root.fields.appimage === true }
                ]
                onRowToggled: (index, checked, row) => root.updateField(row.id, checked)
            }

            MeoSettingsGroup {
                width: parent.width
                visible: root.selectedConfigId === "nvidia.modprobe"
                title: qsTr("NVIDIA kernel module options")
                model: [
                    { "id": "modeset", "title": qsTr("Enable DRM kernel modesetting (modeset=1)"), "subtitle": qsTr("Required for Wayland compositors on NVIDIA GPUs"), "icon": "memory", "tone": "primary", "trailingKind": "toggle", "checked": root.fields.modeset === true },
                    { "id": "fbdev", "title": qsTr("Enable framebuffer device (fbdev=1)"), "subtitle": qsTr("Improves early boot console & Wayland handoff"), "icon": "desktop_windows", "tone": "secondary", "trailingKind": "toggle", "checked": root.fields.fbdev === true }
                ]
                onRowToggled: (index, checked, row) => root.updateField(row.id, checked)
            }

            // Action bar
            Flow {
                width: parent.width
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
