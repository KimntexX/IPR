import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The clicks that guide the model (Refine, an object chosen by clicks), numbered as on the photo.
// Each one can be taken back; the row under the pointer names the click whose marker stands out.
ColumnLayout {
    id: list

    property var clicks: []         // [x, y, positive] on the canvas
    property color textColor: "#edf2f8"
    // The click whose row is under the pointer, -1 for none.
    property int highlighted: -1
    readonly property alias count: rows.count
    signal removeRequested(int index)

    spacing: 2
    onClicksChanged: highlighted = -1

    Repeater {
        id: rows
        model: list.clicks
        RowLayout {
            id: clickRow
            required property var modelData
            required property int index
            readonly property bool positive: modelData[2] === true
            objectName: "refineClick_" + index
            Layout.fillWidth: true
            spacing: 6
            HoverHandler {
                onHoveredChanged: {
                    if (hovered)
                        list.highlighted = clickRow.index
                    else if (list.highlighted === clickRow.index)
                        list.highlighted = -1
                }
            }
            Rectangle {
                Layout.preferredWidth: 14
                Layout.preferredHeight: 14
                radius: 7
                color: clickRow.positive ? "#2e9b4f" : "#c8423b"
                border.color: "#ffffff"
            }
            Label {
                objectName: "refineClickLabel_" + clickRow.index
                Layout.fillWidth: true
                text: (clickRow.positive ? qsTr("Clic %1 : ajout") : qsTr("Clic %1 : retrait")).arg(clickRow.index + 1)
                color: list.textColor
                font.bold: list.highlighted === clickRow.index
                elide: Text.ElideRight
            }
            PreferenceButton {
                objectName: "refineClickRemove_" + clickRow.index
                text: "✕"
                Layout.preferredWidth: 30
                Accessible.name: qsTr("Retirer le clic %1").arg(clickRow.index + 1)
                HelpTip { text: parent.ToolTip.text }
                ToolTip.text: qsTr("Retire ce clic et recalcule la proposition.")
                hoverEnabled: true
                onClicked: list.removeRequested(clickRow.index)
            }
        }
    }
}
