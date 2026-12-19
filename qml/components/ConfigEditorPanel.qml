import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import MeoUI

// Reusable `meo-config/v1` + auto-discovered graphical configuration editor.
// Embedded inside ApplicationsPage (per-app details) and SystemCenterPage
// (system configs & direct OmniStore deep links) so both share one UI.
Column {
    id: editor
    spacing: 14 * MeoTheme.globalScale

    property string configId: ""
    property var candidateIds: []
    property bool showHeader: true
    property string emptyTitle: ""
    property string emptyMessage: ""

    property var currentConfig: ({})
    property var currentSections: []
    property var fieldValues: ({})
    property bool showRawEditor: false
    property string rawDraft: ""
    property string bannerText: ""
    property string bannerTone: "info"

    function loadConfig(id) {
        if (!id) {
            configId = ""
            currentConfig = ({})
            currentSections = []
            fieldValues = ({})
            rawDraft = ""
            showRawEditor = false
            return
        }
        emptyTitle = ""
        emptyMessage = ""
        configId = id
        currentConfig = ConfigBackend.read(id)
        fieldValues = ConfigBackend.readFields(id)
        currentSections = ConfigBackend.schemaSections(id)
        rawDraft = currentConfig.content || ""
        showRawEditor = (currentConfig.supported === false)
        bannerText = ""
    }

    function loadForApp(appId, appName, hintPaths) {
        const res = ConfigBackend.openAppConfig(appId || "", appName || "", hintPaths || [])
        if (res && res.found) {
            candidateIds = res.ids || [res.id]
            loadConfig(res.id)
        } else {
            candidateIds = []
            loadConfig("")
            emptyTitle = qsTr("No configuration files found for %1").arg((res && res.appName) || appName || appId || qsTr("this app"))
            emptyMessage = (res && res.message)
                ? res.message
                : qsTr("No editable configuration files were found in ~/.config or /etc.")
        }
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
            : ConfigBackend.composeFromFields(configId, fieldValues)
        const ok = ConfigBackend.applyDirect(configId, content)
        bannerTone = ok ? "info" : "error"
        bannerText = ok
            ? ConfigBackend.statusMessage
            : (ConfigBackend.error || ConfigBackend.statusMessage || qsTr("Failed to save configuration."))
        if (ok) {
            currentConfig = ConfigBackend.read(configId)
            fieldValues = ConfigBackend.readFields(configId)
            rawDraft = currentConfig.content || ""
        }
    }

    function restoreCurrentBackup() {
        const ok = ConfigBackend.restoreBackup(configId)
        bannerTone = ok ? "info" : "error"
        bannerText = ok
            ? ConfigBackend.statusMessage
            : (ConfigBackend.error || ConfigBackend.statusMessage || qsTr("Failed to restore backup."))
        if (ok)
            loadConfig(configId)
    }

    function choiceLabels(options) {
        const out = []
        const arr = options || []
        for (let i = 0; i < arr.length; ++i)
            out.push(String(arr[i].label || arr[i].value || ""))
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

    MeoBanner {
        width: parent.width
        visible: editor.bannerText !== ""
        title: editor.bannerTone === "error"
               ? qsTr("Action failed")
               : (editor.bannerTone === "warning" ? qsTr("Not supported") : qsTr("Applied"))
        text: editor.bannerText
        tone: editor.bannerTone
    }

    MeoEmptyState {
        width: parent.width
        height: 220 * MeoTheme.globalScale
        visible: editor.configId === "" && editor.emptyMessage !== ""
        icon: "folder_off"
        title: editor.emptyTitle
        description: editor.emptyMessage
    }

    // Multi-file switcher when an app owns multiple config files
    Flow {
        width: parent.width
        visible: editor.configId !== "" && editor.candidateIds.length > 1
        spacing: 8 * MeoTheme.globalScale
        Repeater {
            model: editor.candidateIds
            delegate: MeoChip {
                required property string modelData
                readonly property var cfg: ConfigBackend.read(modelData)
                type: "filter"
                label: cfg.title || modelData
                selected: editor.configId === modelData
                onClicked: editor.loadConfig(modelData)
            }
        }
    }

    // Config header
    Column {
        width: parent.width
        visible: editor.configId !== "" && editor.showHeader
        spacing: 4 * MeoTheme.globalScale
        RowLayout {
            width: parent.width
            MeoText {
                Layout.fillWidth: true
                text: editor.currentConfig.title || ""
                typeRole: "title"
                typeSize: "medium"
                emphasized: true
                color: MeoTheme.contentOnSurface
            }
            MeoText {
                text: editor.currentConfig.source === "discovered"
                      ? qsTr("Auto-detected · %1").arg(String(editor.currentConfig.format || "").toUpperCase())
                      : qsTr("Schema · %1").arg(String(editor.currentConfig.format || "").toUpperCase())
                typeRole: "label"
                typeSize: "medium"
                color: MeoTheme.primary
            }
        }
        MeoText {
            width: parent.width
            text: (editor.currentConfig.subtitle || "") + (editor.currentConfig.path ? " · " + editor.currentConfig.path : "")
            typeRole: "body"
            typeSize: "small"
            color: MeoTheme.contentOnSurfaceVariant
            wrapMode: Text.WordWrap
        }
    }

    // Explicit warning when format is unsupported for graphical editing
    MeoBanner {
        width: parent.width
        visible: editor.configId !== "" && editor.currentConfig.supported === false
        title: qsTr("Graphical editing is not supported for this format")
        text: editor.currentConfig.unsupportedReason
              || qsTr("This configuration format is not supported for graphical form editing. You can inspect or edit the raw file below with automatic backup.")
        tone: "warning"
    }

    // Dynamic sections rendered from schema OR auto-synthesized from INI/JSON/ENV
    Repeater {
        model: (editor.configId !== "" && editor.currentConfig.supported !== false) ? editor.currentSections : []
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
                            readonly property bool isTextType: fType !== "toggle" && fType !== "slider" && fType !== "choice"
                            readonly property var fVal: editor.fieldValues[fKey] !== undefined
                                                        ? editor.fieldValues[fKey]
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
                                        editor.setField(fieldRow.fKey, v)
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
                                            editor.setField(fieldRow.fKey, Math.round(value))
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
                                    model: editor.choiceLabels(fieldRow.modelData.options)
                                    text: editor.currentChoiceLabel(fieldRow.modelData.options, fieldRow.fVal)
                                    onSelected: (idx) => {
                                        const opts = fieldRow.modelData.options || []
                                        if (fieldRow.fType === "choice" && idx >= 0 && idx < opts.length)
                                            editor.setField(fieldRow.fKey, opts[idx].value)
                                    }
                                }
                            }

                            Column {
                                id: textCol
                                visible: fieldRow.isTextType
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
                                        if (!fieldRow.isTextType || activeFocus)
                                            return
                                        const next = String(fieldRow.fVal === undefined || fieldRow.fVal === null ? "" : fieldRow.fVal)
                                        if (text !== next)
                                            text = next
                                    }
                                    Component.onCompleted: syncFromModel()
                                    Connections {
                                        target: editor
                                        function onFieldValuesChanged() { valueField.syncFromModel() }
                                        function onConfigIdChanged() { valueField.syncFromModel() }
                                    }
                                    onTextChanged: {
                                        if (fieldRow.isTextType && activeFocus)
                                            editor.setField(fieldRow.fKey, text)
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
        visible: editor.configId !== ""
        spacing: 8 * MeoTheme.globalScale

        MeoButton {
            text: editor.currentConfig.privileged
                  ? qsTr("Save & apply (admin)")
                  : (editor.showRawEditor ? qsTr("Save raw file") : qsTr("Save configuration"))
            icon.name: "save"
            type: "filled"
            enabled: editor.currentConfig.supported !== false || editor.showRawEditor
            onClicked: editor.saveCurrentConfig()
        }
        MeoButton {
            text: editor.showRawEditor ? qsTr("Hide raw file") : qsTr("View / edit raw file")
            icon.name: "code"
            type: "outlined"
            onClicked: {
                if (!editor.showRawEditor && editor.currentConfig.supported !== false)
                    editor.rawDraft = ConfigBackend.composeFromFields(editor.configId, editor.fieldValues)
                editor.showRawEditor = !editor.showRawEditor
            }
        }
        MeoButton {
            visible: editor.currentConfig.hasBackup === true
            text: qsTr("Restore backup")
            icon.name: "history"
            type: "tonal"
            onClicked: editor.restoreCurrentBackup()
        }
    }

    // Raw file editor
    MeoCard {
        width: parent.width
        visible: editor.configId !== "" && editor.showRawEditor
        type: "outlined"
        padding: 12 * MeoTheme.globalScale

        Column {
            width: parent.width
            spacing: 8 * MeoTheme.globalScale
            MeoText {
                text: qsTr("Raw file (%1)").arg(editor.currentConfig.path || "")
                typeRole: "label"
                typeSize: "medium"
                color: MeoTheme.contentOnSurfaceVariant
            }
            ScrollView {
                width: parent.width
                height: 240 * MeoTheme.globalScale
                TextArea {
                    text: editor.rawDraft
                    font.family: "monospace"
                    font.pixelSize: 13 * MeoTheme.globalScale
                    color: MeoTheme.contentOnSurface
                    wrapMode: TextArea.NoWrap
                    onTextChanged: editor.rawDraft = text
                }
            }
        }
    }
}
