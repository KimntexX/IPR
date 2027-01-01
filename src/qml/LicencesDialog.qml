import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The licence texts installed with IPR, read in the interface: the files on the left, the chosen
// text on the right.
StandardDialog {
    id: root
    // The facts of the application (ApplicationInfoObject); null when the host provides none.
    property var info: null
    readonly property var files: info ? info.licenceFiles : []
    property int current: 0
    readonly property string currentText: info && current >= 0 && current < files.length
                                          ? info.licenceText(files[current]) : ""
    title: qsTr("Licences")
    width: Math.min(parent ? parent.width - 40 : 900, 900)
    height: Math.min(parent ? parent.height - 40 : 640, 640)
    onOpened: current = 0
    buttons: [
        PreferenceButton {
            objectName: "closeLicencesButton"
            text: qsTr("Fermer")
            onClicked: root.close()
        }
    ]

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
                        color: root.preferences.theme.text
                        elide: Text.ElideMiddle
                    }
                    background: Rectangle {
                        color: parent.highlighted ? root.midColor : "transparent"
                        radius: 3
                    }
                    onClicked: root.current = index
                }
            }
            PreferenceScrollView {
                objectName: "licenceScroller"
                Layout.fillWidth: true
                Layout.fillHeight: true
                background: Rectangle { color: root.fieldColor; radius: 3 }
                TextArea {
                    objectName: "licenceText"
                    readOnly: true
                    selectByMouse: true
                    wrapMode: TextEdit.Wrap
                    textFormat: TextEdit.PlainText
                    font.family: Qt.platform.os === "windows" ? "Consolas" : "monospace"
                    font.pointSize: 10
                    color: root.preferences.theme.text
                    background: null
                    text: root.currentText.length > 0 ? root.currentText
                                                      : qsTr("Ce texte ne peut pas être affiché.")
                }
            }
        }
    }
}
