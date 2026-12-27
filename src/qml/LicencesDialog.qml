import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts

// The licence texts installed with IPR, read in the interface: the files on the left, the chosen
// text on the right.
Basic.Dialog {
    id: root
    required property var preferences
    // The facts of the application (ApplicationInfoObject); null when the host provides none.
    property var info: null
    readonly property var files: info ? info.licenceFiles : []
    property int current: 0
    readonly property string currentText: info && current >= 0 && current < files.length
                                          ? info.licenceText(files[current]) : ""
    title: qsTr("Licences")
    anchors.centerIn: Overlay.overlay
    width: Math.min(parent ? parent.width - 40 : 900, 900)
    height: Math.min(parent ? parent.height - 40 : 640, 640)
    padding: 14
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
        preferences.theme.text.r, preferences.theme.text.g, preferences.theme.text.b, 0.18))
    palette.highlightedText: preferences.theme.text
    font.pointSize: 11
    background: Rectangle { color: root.palette.window; border.color: root.palette.mid; radius: 6 }
    header: Label {
        text: root.title
        padding: 14
        bottomPadding: 0
        font.bold: true
        font.pointSize: 14
        color: root.palette.text
    }
    onOpened: current = 0

    contentItem: ColumnLayout {
        spacing: 10
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 10
            ListView {
                id: fileList
                objectName: "licenceFileList"
                Layout.preferredWidth: 240
                Layout.fillHeight: true
                clip: true
                model: root.files
                currentIndex: root.current
                ScrollBar.vertical: PanelScrollBar { }
                delegate: ItemDelegate {
                    required property int index
                    required property string modelData
                    width: fileList.width
                    padding: 6
                    highlighted: index === root.current
                    contentItem: Label {
                        text: parent.modelData
                        color: root.palette.text
                        elide: Text.ElideMiddle
                    }
                    background: Rectangle {
                        color: parent.highlighted ? root.palette.highlight : "transparent"
                        radius: 3
                    }
                    onClicked: root.current = index
                }
            }
            PreferenceScrollView {
                objectName: "licenceScroller"
                Layout.fillWidth: true
                Layout.fillHeight: true
                background: Rectangle { color: root.palette.base; radius: 3 }
                TextArea {
                    objectName: "licenceText"
                    readOnly: true
                    selectByMouse: true
                    wrapMode: TextEdit.Wrap
                    textFormat: TextEdit.PlainText
                    font.family: Qt.platform.os === "windows" ? "Consolas" : "monospace"
                    font.pointSize: 10
                    color: root.palette.text
                    background: null
                    text: root.currentText.length > 0 ? root.currentText
                                                      : qsTr("Ce texte ne peut pas être affiché.")
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Item { Layout.fillWidth: true }
            PreferenceButton {
                objectName: "closeLicencesButton"
                text: qsTr("Fermer")
                onClicked: root.close()
            }
        }
    }
}
