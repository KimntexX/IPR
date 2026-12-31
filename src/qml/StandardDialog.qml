import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts

// The frame every IPR dialog shares: the theme, the margins, the title and a body text, with
// the buttons on the right of the footer. A dialog gives its title, its text (or its own
// contentItem) and its buttons:
//
//     StandardDialog {
//         preferences: uiPreferences
//         title: qsTr("…")
//         text: qsTr("…")
//         buttons: [ PreferenceButton { text: qsTr("Fermer"); onClicked: close() } ]
//     }
Basic.Dialog {
    id: root
    required property var preferences
    // The body when the dialog keeps the default contentItem.
    property string text: ""
    // The footer's buttons, laid out from left to right and aligned on the right.
    property alias buttons: buttonRow.data
    // One margin around the title, the body and the buttons.
    readonly property int margin: 20
    readonly property int titleSize: 16

    anchors.centerIn: Overlay.overlay
    width: Math.min(parent ? parent.width - 2 * margin : 480, 480)
    modal: true
    padding: margin
    topPadding: 12
    bottomPadding: 12
    standardButtons: Dialog.NoButton
    palette.window: preferences.theme.panel
    palette.windowText: preferences.theme.text
    palette.text: preferences.theme.text
    palette.buttonText: preferences.theme.text
    palette.button: Qt.darker(preferences.theme.panel, 1.10)
    palette.mid: Qt.tint(preferences.theme.panel, Qt.rgba(
        preferences.theme.text.r, preferences.theme.text.g, preferences.theme.text.b, 0.25))
    background: Rectangle { color: root.palette.window; border.color: root.palette.mid; radius: 6 }
    header: Label {
        text: root.title
        visible: text.length > 0
        padding: root.margin
        bottomPadding: 0
        font.bold: true
        font.pixelSize: root.titleSize
        color: root.palette.text
        wrapMode: Text.WordWrap
    }
    contentItem: Label {
        text: root.text
        wrapMode: Text.WordWrap
        lineHeight: 1.4
        color: root.palette.text
    }
    footer: Item {
        implicitHeight: buttonRow.children.length > 0 ? buttonRow.implicitHeight + root.margin + 8 : 0
        RowLayout {
            id: buttonRow
            anchors.right: parent.right
            anchors.rightMargin: root.margin
            anchors.bottom: parent.bottom
            anchors.bottomMargin: root.margin
            spacing: 8
        }
    }
}
