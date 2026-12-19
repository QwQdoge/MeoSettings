import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import MeoUI

Item {
    id: root
    property var navigateTo: function(route) {}
    property var rootMetrics: null
    property string focusSection: ""
    property string requestedAppId: ""
    property string requestedAppName: ""

    property string activeTab: "configs" // "configs" | "systemd"
    property string configFilter: "all"  // "all" | "schema" | "discovered"
    property string configSearch: ""
    property string activeConfigId: ""   // empty => software list; non-empty => editor view
    property var appCandidateIds: []
    property string missingAppName: ""
    property string missingAppMessage: ""

    property var currentConfig: ({})
    property var currentSections: []
    property var fieldValues: ({})
    property bool showRawEditor: false
    property string rawDraft: ""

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

    function filteredConfigList(sourceFilter) {
        const _rev = ConfigBackend.revision
        const list = ConfigBackend.configurations || []
        const q = configSearch.trim().toLowerCase()
        const out = []
        for (let i = 0; i < list.length; ++i) {
            const c = list[i]
            const src = String(c.source || "schema")
            if (sourceFilter !== "" && src !== sourceFilter)
                continue
            if (configFilter !== "all" && src !== configFilter)
                continue
            if (q !== "") {
                const hay = (String(c.title || "") + " " + String(c.id || "") + " "
                             + String(c.appId || "") + " " + String(c.path || "") + " "
                             + String(c.subtitle || "")).toLowerCase()
                if (hay.indexOf(q) < 0)
                    continue
            }
            out.push({
                "configId": c.id,
                "title": c.title || c.id,
                "subtitle": (c.subtitle ? c.subtitle + " · " : "") + (c.path || ""),
                "icon": c.icon || (src === "schema" ? "tune" : "description"),
                "tone": c.supported === false ? "neutral" : (src === "schema" ? "primary" : "secondary"),
                "trailingKind": "status",
                "trailingText": formatBadge(c),
                "statusShowsChevron": true,
                "interactive": true
            })
        }
        return out
    }

    function loadConfig(id) {
        if (!id) return
        missingAppName = ""
        missingAppMessage = ""
        activeConfigId = id
        currentConfig = ConfigBackend.read(id)
        fieldValues = ConfigBackend.readFields(id)
        currentSections = ConfigBackend.schemaSections(id)
        rawDraft = currentConfig.content || ""
        showRawEditor = (currentConfig.supported === false)
        bannerText = ""
    }

    function openByAppRequest(appId, appName) {
        const res = ConfigBackend.openAppConfig(appId || "", appName || "", [])
        if (res && res.found) {
            appCandidateIds = res.ids || [res.id]
            loadConfig(res.id)
        } else {
            activeConfigId = ""
            appCandidateIds = []
            missingAppName = (res && res.appName) ? res.appName : (appName || appId)
            missingAppMessage = (res && res.message)
                ? res.message
                : qsTr("No editable configuration files were found for this application.")
        }
    }

    function backToSoftwareList() {
        activeConfigId = ""
        appCandidateIds = []
        missingAppName = ""
        missingAppMessage = ""
        bannerText = ""
        showRawEditor = false
    }

    function setField(key, value) {
        const copy = Object.assign({}, fieldValues)
        copy[key] = value
        fieldValues = copy
    }

    function saveCurrentConfig() {
        if (currentConfig.supported === false && !showRawEditor) {
            bannerTone = "warning"
            bannerText = currentConfig.unsupportedReason || qsTr("This format is not supported for graphical editing.")
            return
        }
        const content = showRawEditor
            ? rawDraft
            : ConfigBackend.composeFromFields(activeConfigId, fieldValues)
        const ok = ConfigBackend.applyDirect(activeConfigId, content)
        bannerTone = ok ? "info" : "error"
        bannerText = ok ? ConfigBackend.statusMessage : (ConfigBackend.error || ConfigBackend.statusMessage || qsTr("Failed to save configuration."))
        if (ok) {
            currentConfig = ConfigBackend.read(activeConfigId)
            fieldValues = ConfigBackend.readFields(activeConfigId)
            rawDraft = currentConfig.content || ""
        }
    }

    function restoreCurrentBackup() {
        const ok = ConfigBackend.restoreBackup(activeConfigId)
        bannerTone = ok ? "info" : "error"
        bannerText = ok ? ConfigBackend.statusMessage : (ConfigBackend.error || ConfigBackend.statusMessage || qsTr("Failed to restore backup."))
        if (ok) loadConfig(activeConfigId)
    }

    function runUnitAction(unitName, actionName) {
        const ok = ConfigBackend.controlUnit(unitName, actionName, unitScope)
        bannerTone = ok ? "info" : "error"
        bannerText = ok ? ConfigBackend.statusMessage : (ConfigBackend.error || ConfigBackend.statusMessage || qsTr("Service action failed."))
    }

    function ensureSystemdLoaded() {
        if (!systemdLoaded) {
            systemdLoaded = true
            ConfigBackend.refreshSystemdUnits(unitScope)
        }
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
                    appCandidateIds = [focusSection]
                    loadConfig(focusSection)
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

    function choiceLabels(options) {
        const out = []
        const arr = options || []
        for (let i = 0; i < arr.length; ++i) out.push(String(arr[i].label || arr[i].value || ""))
        return out
    }

    function currentChoiceLabel(options, value) {
        const arr = options || []
        const target = String(value === undefined || value === null ? "" : value)
        for (let i = 0; i < arr.length; ++i) {
            if (String(arr[i].value) === target)
                return String(arr[i].label || arr[i].value)
        }
        return arr.length > 0 ? String(arr[0].label || arr[0].value) : target
    }

    Component.onCompleted: applyInitialFocus()

    MeoPageLayout {
        anchors.fill: parent
        metricsOverride: root.rootMetrics
        title: qsTr("System Config & Services")
        subtitle: qsTr("Browse and edit system or application configurations (meo-config/v1 + auto-detected configs) and systemd services with automatic backups.")

        // Top mode switcher
        Flow {
            width: parent.width
            spacing: 8 * MeoTheme.globalScale

            MeoButton {
                text: qsTr("App & system configs")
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
                    if (root.activeConfigId !== "")
                        root.loadConfig(root.activeConfigId)
                    root.bannerTone = "info"
                    root.bannerText = qsTr("Reloaded %1 configuration provider(s).").arg((ConfigBackend.configurations || []).length)
                }
            }
        }

        MeoBanner {
            width: parent.width
            visible: root.bannerText !== ""
            title: root.bannerTone === "error"
                   ? qsTr("Action failed")
                   : (root.bannerTone === "warning" ? qsTr("Not supported") : qsTr("Applied"))
            text: root.bannerText
            tone: root.bannerTone
        }

        // ============================================================
        // TAB 1A: CONFIGURABLE SOFTWARE LIST (default entry from menu)
        // ============================================================
        Column {
            width: parent.width
            visible: root.activeTab === "configs" && root.activeConfigId === "" && root.missingAppMessage === ""
            spacing: 16 * MeoTheme.globalScale

            MeoSearchBar {
                width: parent.width
                placeholder: qsTr("Search configurable software, packages, or config paths…")
                trailingIcon: ""
                visualStyle: "settings"
                text: root.configSearch
                onTextChanged: root.configSearch = text
            }

            MeoSegmentedButtons {
                size: "s"
                model: [
                    qsTr("All (%1)").arg((ConfigBackend.configurations || []).length),
                    qsTr("System & Schemas"),
                    qsTr("Detected Apps")
                ]
                currentIndex: root.configFilter === "schema" ? 1 : (root.configFilter === "discovered" ? 2 : 0)
                onSelected: (idx) => {
                    root.configFilter = idx === 1 ? "schema" : (idx === 2 ? "discovered" : "all")
                }
            }

            MeoSettingsGroup {
                width: parent.width
                readonly property var rows: root.filteredConfigList("schema")
                visible: rows.length > 0
                title: qsTr("System & curated app schemas")
                subtitle: qsTr("Powered by meo-config/v1 packages. Click any item to edit graphically.")
                model: rows
                onRowActivated: (index, row) => {
                    root.appCandidateIds = [row.configId]
                    root.loadConfig(row.configId)
                }
            }

            MeoSettingsGroup {
                width: parent.width
                readonly property var rows: root.filteredConfigList("discovered")
                visible: rows.length > 0
                title: qsTr("Detected application configurations")
                subtitle: qsTr("Auto-discovered from ~/.config. Structured INI, JSON, and ENV files open as graphical forms; unsupported formats open as raw view only.")
                model: rows
                onRowActivated: (index, row) => {
                    root.appCandidateIds = [row.configId]
                    root.loadConfig(row.configId)
                }
            }

            MeoEmptyState {
                width: parent.width
                height: 220 * MeoTheme.globalScale
                visible: root.filteredConfigList("").length === 0
                icon: "search_off"
                title: qsTr("No matching configurations")
                description: qsTr("Try another app name or reload schemas.")
            }
        }

        // ============================================================
        // TAB 1B: HONEST EMPTY STATE WHEN AN APP HAS NO CONFIG FILES
        // ============================================================
        Column {
            width: parent.width
            visible: root.activeTab === "configs" && root.activeConfigId === "" && root.missingAppMessage !== ""
            spacing: 12 * MeoTheme.globalScale

            MeoButton {
                text: qsTr("All configurable software")
                icon.name: "arrow_back"
                type: "tonal"
                onClicked: root.backToSoftwareList()
            }

            MeoEmptyState {
                width: parent.width
                height: 260 * MeoTheme.globalScale
                icon: "folder_off"
                title: qsTr("No configuration files found for %1").arg(root.missingAppName || qsTr("this app"))
                description: root.missingAppMessage
            }
        }

        // ============================================================
        // TAB 1C: GRAPHICAL CONFIG EDITOR FOR SELECTED SOFTWARE
        // ============================================================
        Column {
            width: parent.width
            visible: root.activeTab === "configs" && root.activeConfigId !== ""
            spacing: 16 * MeoTheme.globalScale

            RowLayout {
                width: parent.width
                spacing: 8 * MeoTheme.globalScale
                MeoButton {
                    text: qsTr("Back to software list")
                    icon.name: "arrow_back"
                    type: "tonal"
                    onClicked: root.backToSoftwareList()
                }
                Item { Layout.fillWidth: true }
                MeoText {
                    text: root.currentConfig.source === "discovered"
                          ? qsTr("Auto-detected · %1").arg(String(root.currentConfig.format || "").toUpperCase())
                          : qsTr("Schema · %1").arg(String(root.currentConfig.format || "").toUpperCase())
                    typeRole: "label"
                    typeSize: "medium"
                    color: MeoTheme.primary
                }
            }

            // Multi-file switcher when an app has multiple config files
            Flow {
                width: parent.width
                visible: root.appCandidateIds.length > 1
                spacing: 8 * MeoTheme.globalScale
                Repeater {
                    model: root.appCandidateIds
                    delegate: MeoChip {
                        required property string modelData
                        readonly property var cfg: ConfigBackend.read(modelData)
                        type: "filter"
                        label: cfg.title || modelData
                        selected: root.activeConfigId === modelData
                        onClicked: root.loadConfig(modelData)
                    }
                }
            }

            // Selected config header
            Column {
                width: parent.width
                spacing: 4 * MeoTheme.globalScale
                MeoText {
                    text: root.currentConfig.title || ""
                    typeRole: "title"
                    typeSize: "medium"
                    emphasized: true
                    color: MeoTheme.contentOnSurface
                }
                MeoText {
                    width: parent.width
                    text: (root.currentConfig.subtitle || "") + (root.currentConfig.path ? " · " + root.currentConfig.path : "")
                    typeRole: "body"
                    typeSize: "small"
                    color: MeoTheme.contentOnSurfaceVariant
                    wrapMode: Text.WordWrap
                }
            }

            // Explicit warning when format is unsupported for graphical editing
            MeoBanner {
                width: parent.width
                visible: root.currentConfig.supported === false
                title: qsTr("Graphical editing is not supported for this format")
                text: root.currentConfig.unsupportedReason
                      || qsTr("This configuration format is not supported for graphical form editing. You can still inspect or edit the raw file below with automatic backup.")
                tone: "warning"
            }

            // Dynamic sections rendered from schema OR auto-synthesized from INI/JSON/ENV
            Repeater {
                model: root.currentConfig.supported === false ? [] : root.currentSections
                delegate: Column {
                    id: sectionBlock
                    required property var modelData
                    width: parent.width
                    spacing: 8 * MeoTheme.globalScale

                    MeoText {
                        width: parent.width
                        text: sectionBlock.modelData.title || ""
                        visible: text !== ""
                        typeRole: "title"
                        typeSize: "small"
                        emphasized: true
                        color: MeoTheme.primary
                    }

                    Rectangle {
                        width: parent.width
                        implicitHeight: sectionFieldsCol.implicitHeight
                        radius: MeoTheme.connectedGroupOuterRadius
                        color: MeoTheme.surfaceContainerLowest
                        clip: true

                        Column {
                            id: sectionFieldsCol
                            width: parent.width
                            spacing: 0

                            Repeater {
                                model: sectionBlock.modelData.fields || []
                                delegate: Item {
                                    id: fieldRow
                                    required property var modelData
                                    required property int index
                                    readonly property string fKey: String(modelData.key || "")
                                    readonly property string fType: String(modelData.type || "text")
                                    readonly property var fVal: root.fieldValues[fKey] !== undefined
                                                                ? root.fieldValues[fKey]
                                                                : modelData["default"]
                                    width: parent.width
                                    implicitHeight: fType === "toggle"
                                                    ? toggleRow.implicitHeight
                                                    : (fType === "slider"
                                                       ? sliderCol.implicitHeight + 28 * MeoTheme.globalScale
                                                       : (fType === "choice"
                                                          ? choiceCol.implicitHeight + 28 * MeoTheme.globalScale
                                                          : textCol.implicitHeight + 28 * MeoTheme.globalScale))

                                    Rectangle {
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.leftMargin: 16 * MeoTheme.globalScale
                                        anchors.rightMargin: 16 * MeoTheme.globalScale
                                        anchors.top: parent.top
                                        height: 1
                                        visible: fieldRow.index > 0
                                        color: MeoTheme.outlineVariant
                                        opacity: 0.35
                                    }

                                    MeoSettingsRow {
                                        id: toggleRow
                                        anchors.fill: parent
                                        visible: fieldRow.fType === "toggle"
                                        title: fieldRow.modelData.label || fieldRow.fKey
                                        subtitle: fieldRow.modelData.description || ""
                                        leadingIcon: fieldRow.modelData.icon || "tune"
                                        trailingKind: "toggle"
                                        checked: Boolean(fieldRow.fVal)
                                        onToggled: (v) => {
                                            if (fieldRow.fType === "toggle")
                                                root.setField(fieldRow.fKey, v)
                                        }
                                    }

                                    Column {
                                        id: sliderCol
                                        visible: fieldRow.fType === "slider"
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.verticalCenter: parent.verticalCenter
                                        anchors.leftMargin: 16 * MeoTheme.globalScale
                                        anchors.rightMargin: 16 * MeoTheme.globalScale
                                        spacing: 8 * MeoTheme.globalScale

                                        RowLayout {
                                            width: parent.width
                                            spacing: 12 * MeoTheme.globalScale
                                            MeoIcon {
                                                icon: fieldRow.modelData.icon || "tune"
                                                size: 20 * MeoTheme.globalScale
                                                color: MeoTheme.contentOnSurfaceVariant
                                            }
                                            Column {
                                                Layout.fillWidth: true
                                                MeoText {
                                                    text: fieldRow.modelData.label || fieldRow.fKey
                                                    typeRole: "title"
                                                    typeSize: "small"
                                                    color: MeoTheme.contentOnSurface
                                                }
                                                MeoText {
                                                    text: fieldRow.modelData.description || ""
                                                    visible: text !== ""
                                                    typeRole: "body"
                                                    typeSize: "small"
                                                    color: MeoTheme.contentOnSurfaceVariant
                                                }
                                            }
                                            MeoText {
                                                text: String(Math.round(Number(fieldRow.fVal || 0)))
                                                      + (fieldRow.modelData.unit ? " " + fieldRow.modelData.unit : "")
                                                typeRole: "label"
                                                typeSize: "medium"
                                                color: MeoTheme.contentOnSurfaceVariant
                                            }
                                        }

                                        MeoSlider {
                                            width: parent.width
                                            expressive: true
                                            size: "s"
                                            from: Number(fieldRow.modelData.min !== undefined ? fieldRow.modelData.min : 0)
                                            to: Number(fieldRow.modelData.max !== undefined ? fieldRow.modelData.max : 100)
                                            stepSize: Number(fieldRow.modelData.step !== undefined ? fieldRow.modelData.step : 1)
                                            value: Number(fieldRow.fVal !== undefined ? fieldRow.fVal : from)
                                            onMoved: {
                                                if (fieldRow.fType === "slider")
                                                    root.setField(fieldRow.fKey, Math.round(value))
                                            }
                                        }
                                    }

                                    Column {
                                        id: choiceCol
                                        visible: fieldRow.fType === "choice"
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.verticalCenter: parent.verticalCenter
                                        anchors.leftMargin: 16 * MeoTheme.globalScale
                                        anchors.rightMargin: 16 * MeoTheme.globalScale
                                        spacing: 8 * MeoTheme.globalScale

                                        RowLayout {
                                            width: parent.width
                                            spacing: 12 * MeoTheme.globalScale
                                            MeoIcon {
                                                icon: fieldRow.modelData.icon || "tune"
                                                size: 20 * MeoTheme.globalScale
                                                color: MeoTheme.contentOnSurfaceVariant
                                            }
                                            Column {
                                                Layout.fillWidth: true
                                                MeoText {
                                                    text: fieldRow.modelData.label || fieldRow.fKey
                                                    typeRole: "title"
                                                    typeSize: "small"
                                                    color: MeoTheme.contentOnSurface
                                                }
                                                MeoText {
                                                    text: fieldRow.modelData.description || ""
                                                    visible: text !== ""
                                                    typeRole: "body"
                                                    typeSize: "small"
                                                    color: MeoTheme.contentOnSurfaceVariant
                                                }
                                            }
                                        }

                                        MeoExposedDropdown {
                                            width: parent.width
                                            type: "outlined"
                                            model: root.choiceLabels(fieldRow.modelData.options)
                                            text: root.currentChoiceLabel(fieldRow.modelData.options, fieldRow.fVal)
                                            onSelected: (idx) => {
                                                const opts = fieldRow.modelData.options || []
                                                if (fieldRow.fType === "choice" && idx >= 0 && idx < opts.length)
                                                    root.setField(fieldRow.fKey, opts[idx].value)
                                            }
                                        }
                                    }

                                    Column {
                                        id: textCol
                                        visible: fieldRow.fType !== "toggle" && fieldRow.fType !== "slider" && fieldRow.fType !== "choice"
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.verticalCenter: parent.verticalCenter
                                        anchors.leftMargin: 16 * MeoTheme.globalScale
                                        anchors.rightMargin: 16 * MeoTheme.globalScale
                                        spacing: 8 * MeoTheme.globalScale

                                        Column {
                                            width: parent.width
                                            spacing: 2 * MeoTheme.globalScale
                                            MeoText {
                                                text: fieldRow.modelData.label || fieldRow.fKey
                                                typeRole: "title"
                                                typeSize: "small"
                                                color: MeoTheme.contentOnSurface
                                            }
                                            MeoText {
                                                text: fieldRow.modelData.description || ""
                                                visible: text !== "" && text !== (fieldRow.modelData.label || fieldRow.fKey)
                                                typeRole: "body"
                                                typeSize: "small"
                                                color: MeoTheme.contentOnSurfaceVariant
                                            }
                                        }

                                        MeoTextField {
                                            id: valueField
                                            width: parent.width
                                            type: "outlined"
                                            placeholder: String(fieldRow.modelData.placeholder || "")
                                            function syncFromModel() {
                                                if (!textCol.visible || activeFocus)
                                                    return
                                                const next = String(fieldRow.fVal === undefined || fieldRow.fVal === null ? "" : fieldRow.fVal)
                                                if (text !== next)
                                                    text = next
                                            }
                                            Component.onCompleted: syncFromModel()
                                            Connections {
                                                target: root
                                                function onFieldValuesChanged() { valueField.syncFromModel() }
                                                function onActiveConfigIdChanged() { valueField.syncFromModel() }
                                            }
                                            onTextChanged: {
                                                if (textCol.visible && activeFocus)
                                                    root.setField(fieldRow.fKey, text)
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // Action buttons
            Flow {
                width: parent.width
                spacing: 8 * MeoTheme.globalScale

                MeoButton {
                    text: root.currentConfig.privileged
                          ? qsTr("Save & apply (admin)")
                          : (root.showRawEditor ? qsTr("Save raw file") : qsTr("Save configuration"))
                    icon.name: "save"
                    type: "filled"
                    enabled: root.currentConfig.supported !== false || root.showRawEditor
                    onClicked: root.saveCurrentConfig()
                }
                MeoButton {
                    text: root.showRawEditor ? qsTr("Hide raw file") : qsTr("View / edit raw file")
                    icon.name: "code"
                    type: "outlined"
                    onClicked: {
                        if (!root.showRawEditor && root.currentConfig.supported !== false)
                            root.rawDraft = ConfigBackend.composeFromFields(root.activeConfigId, root.fieldValues)
                        root.showRawEditor = !root.showRawEditor
                    }
                }
                MeoButton {
                    visible: root.currentConfig.hasBackup === true
                    text: qsTr("Restore backup")
                    icon.name: "history"
                    type: "tonal"
                    onClicked: root.restoreCurrentBackup()
                }
            }

            // Raw file editor
            MeoCard {
                width: parent.width
                visible: root.showRawEditor
                type: "outlined"
                padding: 12 * MeoTheme.globalScale

                Column {
                    width: parent.width
                    spacing: 8 * MeoTheme.globalScale
                    MeoText {
                        text: qsTr("Raw file (%1)").arg(root.currentConfig.path || "")
                        typeRole: "label"
                        typeSize: "medium"
                        color: MeoTheme.contentOnSurfaceVariant
                    }
                    ScrollView {
                        width: parent.width
                        height: 260 * MeoTheme.globalScale
                        TextArea {
                            text: root.rawDraft
                            font.family: "monospace"
                            font.pixelSize: 13 * MeoTheme.globalScale
                            color: MeoTheme.contentOnSurface
                            wrapMode: TextArea.NoWrap
                            onTextChanged: root.rawDraft = text
                        }
                    }
                }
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
                delegate: MeoCard {
                    required property var modelData
                    width: parent.width
                    type: "filled"
                    padding: 12 * MeoTheme.globalScale

                    RowLayout {
                        width: parent.width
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
