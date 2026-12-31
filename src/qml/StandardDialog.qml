import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts

// The frame every IPR dialog shares: the theme, the margins, the title, the text size and a body
// text, with the buttons in the footer. A dialog gives its title, its text (or its own
// contentItem) and its buttons:
//
//     StandardDialog {
//         preferences: uiPreferences
//         title: qsTr("…")
//         text: qsTr("…")
//         buttons: [ PreferenceButton { text: qsTr("Fermer"); onClicked: close() } ]
//     }
//
// buttons sit on the right, leadingButtons on the left, wrapping onto a second line when the
// window is too narrow (they size themselves: no Layout properties there). A dialog whose footer
// is not a row of buttons may replace footer; it keeps the margin by placing its content
// root.margin from the edges.
Basic.Dialog {
    id: root
    required property var preferences
    // The body when the dialog keeps the default contentItem.
    property string text: ""
    // The footer's buttons, laid out from left to right: on the right, and on the left.
    property alias buttons: buttonRow.data
    property alias leadingButtons: leadingRow.data
    // One margin around the title, the body and the buttons.
    readonly property int margin: 20
    readonly property int titleSize: 14
    // Computed from the theme, not read back from the palette it is part of, which loops (#96).
    readonly property color midColor: Qt.tint(preferences.theme.panel, Qt.rgba(
        preferences.theme.text.r, preferences.theme.text.g, preferences.theme.text.b, 0.25))
    // The fields' and buttons' background. Children read these colours, or the theme's, rather
    // than root.palette, whose bindings loop when read back from inside the dialog.
    readonly property color fieldColor: Qt.darker(preferences.theme.panel, 1.10)

    anchors.centerIn: Overlay.overlay
    width: Math.min(parent ? parent.width - 2 * margin : 480, 480)
    modal: true
    padding: margin
    topPadding: 12
    bottomPadding: 12
    standardButtons: Dialog.NoButton
    font.pointSize: 12
    palette.window: preferences.theme.panel
    palette.windowText: preferences.theme.text
    palette.text: preferences.theme.text
    palette.buttonText: preferences.theme.text
    palette.base: fieldColor
    palette.button: fieldColor
    palette.mid: midColor
    palette.highlight: midColor
    palette.highlightedText: preferences.theme.text
    background: Rectangle { color: root.preferences.theme.panel; border.color: root.midColor; radius: 6 }
    header: Label {
        text: root.title
        visible: text.length > 0
        padding: root.margin
        bottomPadding: 0
        font.bold: true
        font.pointSize: root.titleSize
        color: root.preferences.theme.text
        wrapMode: Text.WordWrap
    }
    contentItem: Label {
        text: root.text
        wrapMode: Text.WordWrap
        lineHeight: 1.4
        color: root.preferences.theme.text
    }
    footer: Item {
        implicitHeight: leadingRow.children.length + buttonRow.children.length > 0
                        ? Math.max(leadingRow.implicitHeight, buttonRow.implicitHeight) + root.margin + 8 : 0
        Flow {
            id: leadingRow
            anchors.left: parent.left
            anchors.leftMargin: root.margin
            anchors.right: buttonRow.left
            anchors.rightMargin: 8
            anchors.bottom: parent.bottom
            anchors.bottomMargin: root.margin
            spacing: 8
        }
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
