import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import MeoUI
import Meo.System 1.0

Item {
    id: root
    property var navigateTo: function(route) {}
    property var rootMetrics: null
    property var selectedIds: []
    property string configuredKey: InputMethods.currentGroup + JSON.stringify(InputMethods.activeInputMethods)
    readonly property var activeIds: InputMethods.activeInputMethods.map(method => String(method.id || ""))
    readonly property bool hasPendingChanges: JSON.stringify(root.selectedIds) !== JSON.stringify(root.activeIds)

    function findEntry(id) {
        const inventory = InputMethods.availableInputMethods || []
        for (let i = 0; i < inventory.length; ++i) {
            if (String(inventory[i].id || "") === id)
                return inventory[i]
        }
        return ({})
    }

    function methodDisplayName(id) {
        const entry = findEntry(id)
        const nativeName = String(entry.nativeName || "").trim()
        const name = String(entry.name || "").trim()
        const label = String(entry.label || "").trim()
        return nativeName || name || label || id
    }

    function methodSubtitle(id) {
        const entry = findEntry(id)
        const lang = String(entry.language || "").trim()
        return lang ? qsTr("%1 · %2").arg(lang, id) : id
    }

    readonly property var choices: {
        const q = methodSearch.text.trim().toLowerCase()
        return (InputMethods.availableInputMethods || []).filter(method => {
            const id = String(method.id || "")
            if (root.selectedIds.indexOf(id) >= 0)
                return false
            if (q === "")
                return true
            const hay = ((method.nativeName || "") + " " + (method.name || "") + " " + (method.label || "") + " " + id + " " + (method.language || "")).toLowerCase()
            return hay.includes(q)
        })
    }

    function syncSelection() {
        selectedIds = InputMethods.activeInputMethods.map(method => String(method.id || "")).filter(id => id !== "")
    }

    onConfiguredKeyChanged: syncSelection()
    Component.onCompleted: { syncSelection(); InputMethods.refresh() }

    MeoPageLayout {
        anchors.fill: parent
        metricsOverride: root.rootMetrics
        title: qsTr("Input methods")
        subtitle: qsTr("Manage Fcitx 5 input groups, engine order, and active keyboard input")

        MeoBanner {
            width: parent.width
            visible: InputMethods.lastError !== ""
            title: qsTr("Input method needs attention")
            text: InputMethods.lastError
            tone: "error"
        }

        MeoEmptyState {
            width: parent.width
            visible: !InputMethods.available
            icon: "language"
            title: qsTr("Input method service unavailable")
            description: qsTr("Fcitx 5 must be running in this desktop session.")
        }

        MeoCard {
            width: parent.width
            type: "filled"
            visible: InputMethods.available

            Column {
                width: parent.width
                spacing: MeoTheme.space12

                MeoText {
                    width: parent.width
                    text: qsTr("Active session")
                    typeRole: "title"
                    typeSize: "small"
                    emphasized: true
                    color: MeoTheme.contentOnSurface
                }

                MeoExposedDropdown {
                    width: parent.width
                    label: qsTr("Input group")
                    model: InputMethods.groups
                    text: InputMethods.currentGroup
                    enabled: InputMethods.available && !InputMethods.busy
                    onSelected: (index, value) => InputMethods.switchGroup(value)
                }

                MeoExposedDropdown {
                    width: parent.width
                    label: qsTr("Active input method")
                    model: InputMethods.activeInputMethods.map(method => root.methodDisplayName(String(method.id || "")))
                    text: InputMethods.currentInputMethod ? root.methodDisplayName(InputMethods.currentInputMethod) : ""
                    enabled: InputMethods.available && !InputMethods.busy && InputMethods.activeInputMethods.length > 0
                    onSelected: (index, value) => InputMethods.setCurrentInputMethod(InputMethods.activeInputMethods[index].id)
                }
            }
        }

        MeoCard {
            width: parent.width
            type: "outlined"
            visible: InputMethods.available

            Column {
                width: parent.width
                spacing: MeoTheme.space12

                MeoText {
                    width: parent.width
                    text: qsTr("Methods in this group")
                    typeRole: "title"
                    typeSize: "small"
                    emphasized: true
                    color: MeoTheme.contentOnSurface
                }

                MeoText {
                    width: parent.width
                    visible: root.hasPendingChanges
                    text: qsTr("You have unsaved changes to this input-method group.")
                    typeRole: "label"
                    typeSize: "medium"
                    color: MeoTheme.primary
                    wrapMode: Text.WordWrap
                }

                Repeater {
                    model: root.selectedIds
                    delegate: Column {
                        id: methodRow
                        required property string modelData
                        required property int index
                        width: parent.width
                        spacing: MeoTheme.space4

                        MeoText {
                            width: parent.width
                            text: root.methodDisplayName(methodRow.modelData)
                            typeRole: "body"
                            typeSize: "large"
                            emphasized: true
                            color: MeoTheme.contentOnSurface
                        }

                        MeoText {
                            width: parent.width
                            text: root.methodSubtitle(methodRow.modelData)
                            typeRole: "label"
                            typeSize: "small"
                            color: MeoTheme.contentOnSurfaceVariant
                        }

                        Flow {
                            width: parent.width
                            spacing: MeoTheme.space8

                            MeoButton {
                                text: qsTr("Move up")
                                type: "text"
                                enabled: methodRow.index > 0 && !InputMethods.busy
                                onClicked: {
                                    const ids = root.selectedIds.slice()
                                    const i = methodRow.index
                                    const id = ids.splice(i, 1)[0]
                                    ids.splice(i - 1, 0, id)
                                    root.selectedIds = ids
                                }
                            }
                            MeoButton {
                                text: qsTr("Move down")
                                type: "text"
                                enabled: methodRow.index < root.selectedIds.length - 1 && !InputMethods.busy
                                onClicked: {
                                    const ids = root.selectedIds.slice()
                                    const i = methodRow.index
                                    const id = ids.splice(i, 1)[0]
                                    ids.splice(i + 1, 0, id)
                                    root.selectedIds = ids
                                }
                            }
                            MeoButton {
                                text: qsTr("Remove")
                                type: "text"
                                enabled: root.selectedIds.length > 1 && !InputMethods.busy
                                onClicked: {
                                    const ids = root.selectedIds.slice()
                                    ids.splice(methodRow.index, 1)
                                    root.selectedIds = ids
                                }
                            }
                        }
                    }
                }

                Flow {
                    width: parent.width
                    spacing: MeoTheme.space8

                    MeoButton {
                        text: qsTr("Apply input methods")
                        type: "filled"
                        enabled: InputMethods.available && !InputMethods.busy && root.selectedIds.length > 0 && root.hasPendingChanges
                        onClicked: InputMethods.configureMethods(root.selectedIds)
                    }

                    MeoButton {
                        text: qsTr("Discard changes")
                        type: "text"
                        visible: root.hasPendingChanges
                        enabled: !InputMethods.busy
                        onClicked: root.syncSelection()
                    }
                }
            }
        }

        MeoCard {
            width: parent.width
            type: "filled"
            visible: InputMethods.available

            Column {
                width: parent.width
                spacing: MeoTheme.space12

                MeoText {
                    width: parent.width
                    text: qsTr("Add input method")
                    typeRole: "title"
                    typeSize: "small"
                    emphasized: true
                    color: MeoTheme.contentOnSurface
                }

                MeoTextField {
                    id: methodSearch
                    width: parent.width
                    label: qsTr("Find an input method")
                    placeholder: qsTr("Search by language, name or identifier")
                }

                MeoExposedDropdown {
                    width: parent.width
                    label: qsTr("Available input methods (%1)").arg(root.choices.length)
                    model: root.choices.map(method => {
                        const name = method.nativeName || method.name || method.label || method.id
                        const lang = method.language ? (" · " + method.language) : ""
                        return name + lang
                    })
                    enabled: InputMethods.available && !InputMethods.busy && root.choices.length > 0
                    onSelected: (index, value) => {
                        const id = String(root.choices[index].id || "")
                        if (id !== "" && root.selectedIds.indexOf(id) < 0)
                            root.selectedIds = root.selectedIds.concat([id])
                    }
                }
            }
        }

        Flow {
            width: parent.width
            spacing: MeoTheme.space8

            MeoButton {
                text: qsTr("Refresh")
                type: "tonal"
                icon.name: "refresh"
                enabled: !InputMethods.busy
                onClicked: InputMethods.refresh()
            }

            MeoButton {
                text: qsTr("Reload configuration")
                type: "tonal"
                icon.name: "sync"
                enabled: InputMethods.available && !InputMethods.busy
                onClicked: InputMethods.reload()
            }

            MeoButton {
                visible: InputMethods.canRestart
                text: qsTr("Restart Fcitx")
                type: "text"
                icon.name: "restart_alt"
                enabled: !InputMethods.busy
                onClicked: InputMethods.restart()
            }

            MeoButton {
                text: qsTr("Advanced engine options")
                type: "text"
                icon.name: "tune"
                onClicked: root.navigateTo("kcm:kcm_fcitx5")
            }
        }
    }
}
