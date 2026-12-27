import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts

// A colour chosen in IPR's own window, drawn as the Preferences: a saturation and brightness square
// for the hue chosen below it, the hexadecimal code, and the colour before and after. accepted() is
// emitted with selectedColor set; Annuler leaves it as it was.
Basic.Dialog {
    id: root
    objectName: "colorPickerDialog"
    required property var preferences
    property color selectedColor: "white"
    // The colour being chosen, as hue, saturation and value from 0 to 1. The hue is kept apart: a
    // grey has none, and moving through one must not lose it.
    property real hue: 0
    property real saturation: 0
    property real brightness: 1
    readonly property color chosen: Qt.hsva(hue, saturation, brightness, 1)

    anchors.centerIn: Overlay.overlay
    width: 360
    padding: 20
    modal: true
    standardButtons: Dialog.NoButton

    palette.window: preferences.theme.panel
    palette.windowText: preferences.theme.text
    palette.text: preferences.theme.text
    palette.buttonText: preferences.theme.text
    palette.base: Qt.darker(preferences.theme.panel, 1.10)
    palette.button: Qt.darker(preferences.theme.panel, 1.10)
    palette.mid: Qt.tint(preferences.theme.panel, Qt.rgba(
        preferences.theme.text.r, preferences.theme.text.g, preferences.theme.text.b, 0.25))
    palette.highlight: Qt.tint(preferences.theme.panel, Qt.rgba(
        preferences.theme.text.r, preferences.theme.text.g, preferences.theme.text.b, 0.25))
    palette.highlightedText: preferences.theme.text
    font.pointSize: 12
    background: Rectangle { color: root.palette.window; border.color: root.palette.mid; radius: 6 }
    header: Label {
        text: root.title
        padding: 20
        bottomPadding: 0
        font.bold: true
        font.pointSize: 14
        color: root.palette.text
        background: Item { }
    }
    footer: RowLayout {
        spacing: 8
        Item { Layout.fillWidth: true }
        PreferenceButton {
            Layout.bottomMargin: 16
            text: qsTr("Annuler")
            onClicked: root.reject()
        }
        PreferenceButton {
            objectName: "acceptColorButton"
            Layout.rightMargin: 20
            Layout.bottomMargin: 16
            Layout.preferredWidth: 90
            text: qsTr("Choisir")
            onClicked: {
                root.selectedColor = root.chosen
                root.accept()
            }
        }
    }

    // Shows a colour: its hue only when it has one.
    function show(color) {
        const value = Qt.color(color)
        if (value.hsvSaturation > 0 && value.hsvHue >= 0)
            hue = value.hsvHue
        saturation = Math.max(0, value.hsvSaturation)
        brightness = value.hsvValue
    }
    function hexOf(color) {
        const channel = (value) => ("0" + Math.round(value * 255).toString(16)).slice(-2)
        return "#" + channel(color.r) + channel(color.g) + channel(color.b)
    }

    onAboutToShow: show(selectedColor)

    contentItem: ColumnLayout {
        spacing: 12

        // Saturation from left to right, brightness from bottom to top, for the hue below.
        Item {
            id: square
            objectName: "colorSquare"
            Layout.fillWidth: true
            Layout.preferredHeight: 200
            Rectangle {
                anchors.fill: parent
                radius: 4
                color: Qt.hsva(root.hue, 1, 1, 1)
            }
            Rectangle {
                anchors.fill: parent
                radius: 4
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: "white" }
                    GradientStop { position: 1; color: "transparent" }
                }
            }
            Rectangle {
                anchors.fill: parent
                radius: 4
                border.color: root.palette.mid
                gradient: Gradient {
                    GradientStop { position: 0; color: "transparent" }
                    GradientStop { position: 1; color: "black" }
                }
            }
            Rectangle {
                x: root.saturation * square.width - width / 2
                y: (1 - root.brightness) * square.height - height / 2
                width: 14
                height: 14
                radius: 7
                color: "transparent"
                border.width: 2
                border.color: root.brightness > 0.55 && root.saturation < 0.45 ? "black" : "white"
            }
            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.CrossCursor
                function pick(mouse) {
                    root.saturation = Math.max(0, Math.min(1, mouse.x / width))
                    root.brightness = Math.max(0, Math.min(1, 1 - mouse.y / height))
                }
                onPressed: (mouse) => pick(mouse)
                onPositionChanged: (mouse) => pick(mouse)
            }
        }

        // The hue.
        Item {
            id: hueBar
            objectName: "hueBar"
            Layout.fillWidth: true
            Layout.preferredHeight: 16
            Rectangle {
                anchors.fill: parent
                anchors.topMargin: 3
                anchors.bottomMargin: 3
                radius: height / 2
                border.color: root.palette.mid
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0 / 6; color: "#ff0000" }
                    GradientStop { position: 1 / 6; color: "#ffff00" }
                    GradientStop { position: 2 / 6; color: "#00ff00" }
                    GradientStop { position: 3 / 6; color: "#00ffff" }
                    GradientStop { position: 4 / 6; color: "#0000ff" }
                    GradientStop { position: 5 / 6; color: "#ff00ff" }
                    GradientStop { position: 6 / 6; color: "#ff0000" }
                }
            }
            Rectangle {
                x: root.hue * (hueBar.width - width)
                anchors.verticalCenter: parent.verticalCenter
                width: 12
                height: 12
                radius: 6
                color: root.palette.text
                border.color: "#566474"
            }
            MouseArea {
                anchors.fill: parent
                function pick(mouse) { root.hue = Math.max(0, Math.min(1, mouse.x / width)) }
                onPressed: (mouse) => pick(mouse)
                onPositionChanged: (mouse) => pick(mouse)
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            PreferenceTextField {
                id: hexField
                objectName: "colorHexField"
                Layout.fillWidth: true
                Accessible.name: qsTr("Code de la couleur")
                validator: RegularExpressionValidator { regularExpression: /#?[0-9A-Fa-f]{0,6}/ }
                onTextEdited: {
                    const code = text.startsWith("#") ? text : "#" + text
                    if (code.length === 7) root.show(code)
                }
                // The code follows the square and the bar, and comes back whole once typed.
                onEditingFinished: text = root.hexOf(root.chosen)
                Connections {
                    target: root
                    function onChosenChanged() {
                        if (!hexField.activeFocus) hexField.text = root.hexOf(root.chosen)
                    }
                }
                Component.onCompleted: text = root.hexOf(root.chosen)
                HelpTip { text: qsTr("Le code hexadécimal de la couleur, par exemple #ffffff pour le blanc.") }
            }
            // The colour before, then the one chosen.
            Rectangle {
                implicitWidth: 30
                implicitHeight: 30
                radius: 4
                color: root.selectedColor
                border.color: root.palette.mid
                Accessible.name: qsTr("Couleur actuelle")
            }
            Rectangle {
                objectName: "chosenColorSwatch"
                implicitWidth: 30
                implicitHeight: 30
                radius: 4
                color: root.chosen
                border.color: root.palette.mid
                Accessible.name: qsTr("Nouvelle couleur")
            }
        }
    }
}
