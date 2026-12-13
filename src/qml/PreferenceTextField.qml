import QtQuick
import QtQuick.Controls.Basic as Basic

// A one-line text field of the dialogs: the height, frame and colours of PreferenceComboBox and
// PreferenceButton beside it.
Basic.TextField {
    id: control
    implicitHeight: 30
    leftPadding: 8
    rightPadding: 8
    topPadding: 4
    bottomPadding: 4
    verticalAlignment: Text.AlignVCenter
    selectByMouse: true
    color: palette.text
    selectionColor: palette.highlight
    selectedTextColor: palette.highlightedText
    placeholderTextColor: Qt.rgba(palette.text.r, palette.text.g, palette.text.b, 0.5)
    opacity: enabled ? 1 : 0.45
    background: Rectangle {
        color: control.palette.base
        radius: 4
        border.color: control.activeFocus ? control.palette.text : control.palette.mid
        border.width: control.activeFocus ? 2 : 1
    }
}
