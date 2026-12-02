import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts

// While an AI model works (neural denoising, detection model), the interface waits for it: a large
// modal window covers it and says which model works, so nothing else can be asked meanwhile. It
// shows after a short delay, so that a quick answer does not flash it, and closes by itself.
Basic.Popup {
    id: root
    objectName: "aiActivityPopup"

    property var editor: null
    readonly property string activity: editor ? editor.aiActivity : ""
    // An answer quicker than this never shows the window.
    property int delayMilliseconds: 300

    anchors.centerIn: parent
    width: parent ? Math.min(parent.width - 48, 560) : 560
    modal: true
    dim: true
    focus: true
    closePolicy: Basic.Popup.NoAutoClose
    padding: 28

    onActivityChanged: {
        if (activity.length === 0) {
            delay.stop()
            close()
        } else if (!visible && !delay.running) {
            delay.start()
        }
    }

    Timer {
        id: delay
        interval: root.delayMilliseconds
        onTriggered: if (root.activity.length > 0) root.open()
    }

    background: Rectangle {
        radius: 6
        color: root.palette.window
        border.color: root.palette.mid
        border.width: 1
    }

    contentItem: ColumnLayout {
        spacing: 16
        Accessible.role: Accessible.AlertMessage
        Accessible.name: root.activity
        Basic.BusyIndicator {
            Layout.alignment: Qt.AlignHCenter
            running: root.visible
        }
        Basic.Label {
            objectName: "aiActivityText"
            Layout.fillWidth: true
            text: root.activity
            color: root.palette.windowText
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            font.pointSize: 14
            font.bold: true
        }
        Basic.Label {
            Layout.fillWidth: true
            text: qsTr("L'interface attend la fin de ce traitement. Il peut durer plusieurs secondes sans carte graphique.")
            color: root.palette.windowText
            opacity: 0.75
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            font.pointSize: 11
        }
    }
}
