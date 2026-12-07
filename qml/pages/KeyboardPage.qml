import QtQuick
import MeoUI
import Meo.System 1.0

Item {
    id: root
    property var navigateTo: function(route) {}
    property var rootMetrics: null
    property var selectedIds: []
    readonly property bool hasPendingChanges: JSON.stringify(root.selectedIds) !== JSON.stringify(InputDevices.configuredLayouts)
    readonly property var choices: {
        const q = layoutSearch.text.trim().toLowerCase()
        return (InputDevices.layoutChoices || []).filter(choice => {
            const id = String(choice.id || "")
            if (root.selectedIds.indexOf(id) >= 0)
                return false
            if (q === "")
                return true
            return (String(choice.label || "") + " " + id).toLowerCase().includes(q)
        })
    }
    function syncSelection() { selectedIds = InputDevices.configuredLayouts.slice() }
    Component.onCompleted: syncSelection()
    property string configuredKey: JSON.stringify(InputDevices.configuredLayouts)
    onConfiguredKeyChanged: syncSelection()
    ApplyToast { id: toast }
    MeoPageLayout {
        anchors.fill: parent
        metricsOverride: root.rootMetrics
        title: qsTr("Keyboard")
        subtitle: qsTr("Typing layouts, key repeat, and the active input language")
        PageHero { anchors.horizontalCenter: parent.horizontalCenter; icon: "keyboard"; tone: "secondary"; shapeA: "Square"; shapeB: "Clover4Leaf"; artSize: 112 * MeoTheme.globalScale }
        MeoBanner { width: parent.width; visible: InputDevices.error !== ""; title: qsTr("Keyboard setting needs attention"); text: InputDevices.error; tone: "error" }
        MeoEmptyState { width: parent.width; visible: InputDevices.keyboardLayouts.length === 0 && !InputDevices.keyRepeat.available; icon: "keyboard"; title: qsTr("Keyboard controls unavailable"); description: qsTr("These controls need the KDE Wayland input service, which is not running in this session.") }

        MeoCard {
            width: parent.width
            type: "filled"
            visible: InputDevices.keyRepeat.available

            Column {
                id: repeatSection
                width: parent.width
                spacing: MeoTheme.space12
                property string repeatMode: InputDevices.keyRepeat.mode

                MeoText {
                    width: parent.width
                    text: qsTr("Key repeat")
                    typeRole: "title"
                    typeSize: "small"
                    emphasized: true
                    color: MeoTheme.contentOnSurface
                }

                MeoExposedDropdown {
                    width: parent.width; label: qsTr("When holding a key")
                    model: [qsTr("Repeat the character"), qsTr("Do not repeat")].concat(InputDevices.keyRepeat.accentAvailable ? [qsTr("Use the input method's accent menu")] : [])
                    text: model[["repeat", "none", "accent"].indexOf(repeatSection.repeatMode)] || repeatSection.repeatMode
                    enabled: InputDevices.keyRepeat.writable && !InputDevices.busy
                    onSelected: (index, value) => repeatSection.repeatMode = ["repeat", "none", "accent"][index]
                }
                MeoTextField {
                    id: repeatDelay; width: parent.width; label: qsTr("Repeat delay (milliseconds)")
                    text: String(InputDevices.keyRepeat.delay)
                    validator: IntValidator { bottom: 100; top: 5000 }
                }
                MeoTextField {
                    id: repeatRate; width: parent.width; label: qsTr("Repeat rate (characters per second)")
                    text: String(InputDevices.keyRepeat.rate)
                    validator: DoubleValidator { bottom: 0.2; top: 200; decimals: 1; locale: "C" }
                }
                MeoButton {
                    text: qsTr("Apply key repeat"); type: "tonal"
                    enabled: InputDevices.keyRepeat.writable && !InputDevices.busy && repeatDelay.acceptableInput && repeatRate.acceptableInput
                    onClicked: { InputDevices.configureKeyRepeat(repeatSection.repeatMode, Number(repeatDelay.text), Number(repeatRate.text)); toast.show(qsTr("Key repeat applied")) }
                }
            }
        }

        MeoCard {
            width: parent.width
            type: "outlined"

            Column {
                width: parent.width
                spacing: MeoTheme.space12

                MeoText {
                    width: parent.width
                    text: qsTr("Keyboard layouts")
                    typeRole: "title"
                    typeSize: "small"
                    emphasized: true
                    color: MeoTheme.contentOnSurface
                }

                MeoExposedDropdown {
                    width: parent.width
                    label: qsTr("Active layout")
                    model: InputDevices.keyboardLayouts.map(layout => layout.label)
                    text: InputDevices.keyboardLayouts[InputDevices.activeKeyboardLayout]?.label || ""
                    enabled: !InputDevices.busy && InputDevices.keyboardLayouts.length > 0
                    onSelected: (index, value) => InputDevices.activateKeyboardLayout(index)
                }

                MeoText {
                    width: parent.width
                    visible: root.hasPendingChanges
                    text: qsTr("You have unsaved layout changes.")
                    typeRole: "label"
                    typeSize: "medium"
                    color: MeoTheme.primary
                    wrapMode: Text.WordWrap
                }

                MeoSettingsGroup {
                    width: parent.width
                    title: qsTr("Configured layouts")
                    model: root.selectedIds.map(id => ({
                        "id": id,
                        "title": InputDevices.layoutChoices.find(choice => choice.id === id)?.label || id,
                        "trailingKind": "chevron",
                        "subtitle": root.selectedIds.length > 1 ? qsTr("Select to remove") : qsTr("At least one layout is required"),
                        "enabled": root.selectedIds.length > 1 && !InputDevices.busy
                    }))
                    onRowActivated: (index, row) => {
                        if (root.selectedIds.length <= 1)
                            return
                        const ids = root.selectedIds.slice()
                        ids.splice(index, 1)
                        root.selectedIds = ids
                    }
                }

                MeoTextField { id: layoutSearch; width: parent.width; label: qsTr("Find a layout"); placeholder: qsTr("Search language or layout") }
                MeoExposedDropdown {
                    width: parent.width
                    label: qsTr("Add layout (%1)").arg(root.choices.length)
                    model: root.choices.map(choice => choice.label)
                    enabled: !InputDevices.busy && root.selectedIds.length < 4 && root.choices.length > 0
                    onSelected: (index, value) => {
                        const id = String(root.choices[index].id || "")
                        if (id !== "" && root.selectedIds.indexOf(id) < 0) root.selectedIds = root.selectedIds.concat([id])
                    }
                }

                Flow {
                    width: parent.width
                    spacing: MeoTheme.space8

                    MeoButton {
                        text: qsTr("Apply layouts")
                        type: "filled"
                        enabled: !InputDevices.busy && root.selectedIds.length > 0 && root.hasPendingChanges
                        onClicked: { InputDevices.configureKeyboardLayouts(root.selectedIds); toast.show(qsTr("Keyboard layouts applied")) }
                    }
                    MeoButton {
                        text: qsTr("Discard changes")
                        type: "text"
                        visible: root.hasPendingChanges
                        enabled: !InputDevices.busy
                        onClicked: root.syncSelection()
                    }
                }
            }
        }

        Flow {
            width: parent.width
            spacing: MeoTheme.space8
            MeoButton { text: qsTr("Advanced keyboard settings"); type: "text"; onClicked: root.navigateTo("kcm:kcm_keyboard") }
            MeoButton { text: qsTr("Keyboard shortcuts"); type: "text"; onClicked: root.navigateTo("kcm:kcm_keys") }
        }
    }
}
