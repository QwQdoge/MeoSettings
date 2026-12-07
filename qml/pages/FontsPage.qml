import QtQuick
import QtQuick.Layouts
import MeoUI

Item {
    id: root
    property var navigateTo: function(route) {}
    property var rootMetrics: null
    readonly property var filteredFamilies: {
        const q = fontSearch.text.trim().toLowerCase()
        const all = FontSettingsBackend.families || []
        if (q === "")
            return all
        return all.filter(name => String(name || "").toLowerCase().includes(q))
    }
    ApplyToast { id: toast }
    MeoPageLayout {
        anchors.fill: parent
        metricsOverride: root.rootMetrics
        title: qsTr("Fonts")
        subtitle: qsTr("Typefaces and sizes used across the desktop and applications")
        PageHero { anchors.horizontalCenter: parent.horizontalCenter; icon: "text_fields"; tone: "tertiary"; shapeA: "Clover8Leaf"; shapeB: "Cookie12Sided"; artSize: 112 * MeoTheme.globalScale }
        MeoEmptyState { width: parent.width; visible: FontSettingsBackend.fonts.length === 0; icon: "text_fields"; title: qsTr("No font settings available"); description: qsTr("The font configuration could not be read on this device.") }
        MeoBanner { width: parent.width; visible: FontSettingsBackend.error !== ""; title: qsTr("Font setting needs attention"); text: FontSettingsBackend.error; tone: "error" }
        MeoTextField {
            id: fontSearch
            width: parent.width
            visible: FontSettingsBackend.fonts.length > 0
            label: qsTr("Filter font families")
            placeholder: qsTr("Search installed typefaces (e.g. Noto, Roboto, JetBrains)")
        }
        Repeater {
            model: FontSettingsBackend.fonts
            delegate: MeoCard {
                id: card
                required property var modelData
                width: parent.width
                type: "filled"

                Column {
                    id: entry
                    width: parent.width
                    spacing: MeoTheme.space12
                    property string chosenFamily: card.modelData.family
                    property string chosenStyle: card.modelData.style
                    property var availableStyles: FontSettingsBackend.styles(chosenFamily)

                    MeoText {
                        width: parent.width
                        text: card.modelData.label
                        typeRole: "title"
                        typeSize: "small"
                        emphasized: true
                        color: MeoTheme.contentOnSurface
                    }

                    MeoExposedDropdown {
                        width: parent.width; label: qsTr("Font family")
                        model: root.filteredFamilies.length > 0 ? root.filteredFamilies : FontSettingsBackend.families
                        text: entry.chosenFamily
                        onSelected: (index, value) => {
                            entry.chosenFamily = value
                            const nextStyles = FontSettingsBackend.styles(value) || []
                            entry.chosenStyle = nextStyles[0] || ""
                        }
                    }
                    MeoExposedDropdown {
                        width: parent.width; label: qsTr("Style")
                        model: entry.availableStyles; text: entry.chosenStyle
                        onSelected: (index, value) => entry.chosenStyle = value
                    }
                    MeoTextField {
                        id: sizeField; width: parent.width; label: qsTr("Size in points")
                        text: String(card.modelData.points)
                        validator: DoubleValidator { bottom: 6; top: 72; decimals: 1; locale: "C" }
                    }
                    MeoButton {
                        text: qsTr("Apply %1 font").arg(card.modelData.label)
                        type: "tonal"; enabled: sizeField.acceptableInput && entry.chosenStyle !== ""
                        onClicked: { FontSettingsBackend.setFont(card.modelData.id, entry.chosenFamily, entry.chosenStyle, Number(sizeField.text)); toast.show(qsTr("%1 font applied").arg(card.modelData.label)) }
                    }
                }
            }
        }
        MeoButton { text: qsTr("Advanced font rendering"); type: "text"; onClicked: root.navigateTo("kcm:kcm_fonts") }
    }
}
