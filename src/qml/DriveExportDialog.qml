import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts

Basic.Dialog {
    id: root
    required property var destinations
    readonly property bool inProgress: Boolean(destinations && destinations.busy)
    readonly property bool finished: Boolean(destinations && destinations.finished)
    readonly property bool picking: !inProgress && !finished
    readonly property bool lightPalette: palette.window.hslLightness > 0.55
    readonly property color selectedBackground: lightPalette ? "#dae8ff" : "#254579"
    readonly property color selectedText: lightPalette ? "#162e53" : "#f4f8ff"
    readonly property color selectionBorder: lightPalette ? "#31599b" : "#9bc0ff"
    readonly property color actionBackground: lightPalette ? "#2b5292" : "#a7c7ff"
    readonly property color actionText: lightPalette ? "#ffffff" : "#12294f"
    title: qsTr("Envoyer des photos")
    modal: true
    padding: 20
    closePolicy: inProgress ? Popup.NoAutoClose : Popup.CloseOnEscape
    background: Rectangle { color: root.palette.window; border.color: root.palette.mid; radius: 8 }

    header: Label {
        text: root.title
        leftPadding: 20
        topPadding: 18
        font.pixelSize: 22
        font.bold: true
        color: root.palette.windowText
    }

    component ReviewPane: Rectangle {
        id: pane
        required property string heading
        required property string countText
        default property alias entries: paneContent.data
        color: root.palette.button
        border.color: root.palette.mid
        radius: 6
        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 12
            spacing: 10
            RowLayout {
                Layout.fillWidth: true
                Label {
                    Layout.fillWidth: true
                    text: pane.heading
                    font.bold: true
                    color: root.palette.windowText
                }
                Label {
                    text: pane.countText
                    color: root.palette.windowText
                }
            }
            ColumnLayout {
                id: paneContent
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0
            }
        }
    }

    contentItem: ColumnLayout {
        spacing: 16

        RowLayout {
            Layout.fillWidth: true
            visible: root.picking
            spacing: 12
            Label {
                text: qsTr("Drive de destination")
                font.bold: true
            }
            PreferenceComboBox {
                id: drivePicker
                objectName: "drivePicker"
                Layout.fillWidth: true
                Layout.maximumWidth: 520
                Layout.preferredHeight: 40
                model: root.destinations ? root.destinations.accounts : []
                textRole: "label"
                valueRole: "key"
                Accessible.name: qsTr("Drive de destination")
                currentIndex: count > 0 ? Math.max(0, indexOfValue(root.destinations.selectedAccount)) : -1
                indicator: ChevronIcon {
                    anchors.right: parent.right
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    direction: "down"
                    strokeColor: drivePicker.palette.text
                }
                onActivated: root.destinations.selectAccount(currentValue)
                HelpTip { text: qsTr("Choisit parmi les drives connectés à IPR.") }
            }
            Item { Layout.fillWidth: true }
        }
        RowLayout {
            visible: root.picking
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 16

            ReviewPane {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredWidth: 480
                heading: qsTr("Dossiers de destination")
                countText: qsTr("Sélection : %1 / %2").arg(root.destinations ? root.destinations.selectedFolders.length : 0)
                               .arg(folderList.count)

                Label {
                    Layout.fillWidth: true
                    visible: text.length > 0
                    text: root.picking && root.destinations ? root.destinations.message : ""
                    textFormat: Text.PlainText
                    wrapMode: Text.WordWrap
                }
                ListView {
                    id: folderList
                    objectName: "driveFolderList"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: 6
                    model: root.destinations ? root.destinations.folders : []
                    Basic.ScrollBar.vertical: Basic.ScrollBar { }
                    delegate: Basic.ItemDelegate {
                        id: folderRow
                        required property var modelData
                        readonly property bool selected: root.destinations.selectedFolders.indexOf(modelData.id) >= 0
                        readonly property color rowText: selected ? root.selectedText : root.palette.text
                        readonly property color rowBackground: selected ? root.selectedBackground : root.palette.base
                        objectName: "driveFolderRow_" + modelData.id
                        width: ListView.view.width - 14
                        height: 48
                        hoverEnabled: true
                        text: modelData.label
                        Accessible.role: Accessible.CheckBox
                        Accessible.name: text
                        Accessible.checkable: true
                        Accessible.checked: selected
                        onClicked: root.destinations.setFolderSelected(modelData.id, !selected)
                        Keys.onReturnPressed: clicked()
                        Keys.onEnterPressed: clicked()

                        background: Rectangle {
                            radius: 5
                            color: !folderRow.selected && folderRow.hovered ? root.palette.button : folderRow.rowBackground
                            border.color: folderRow.activeFocus ? folderRow.rowText
                                          : folderRow.selected ? root.selectionBorder : root.palette.mid
                            border.width: folderRow.activeFocus || folderRow.selected ? 2 : 1
                        }
                        contentItem: RowLayout {
                            spacing: 12
                            Rectangle {
                                Layout.preferredWidth: 22
                                Layout.preferredHeight: 22
                                radius: 4
                                color: folderRow.selected ? root.actionBackground : root.palette.base
                                border.color: folderRow.selected ? root.actionBackground : root.palette.text
                                Canvas {
                                    anchors.centerIn: parent
                                    width: 14
                                    height: 14
                                    visible: folderRow.selected
                                    property color stroke: root.actionText
                                    onStrokeChanged: requestPaint()
                                    onPaint: {
                                        const pen = getContext("2d")
                                        pen.reset()
                                        pen.strokeStyle = stroke
                                        pen.lineWidth = 2
                                        pen.lineCap = "round"
                                        pen.lineJoin = "round"
                                        pen.beginPath()
                                        pen.moveTo(2, 7)
                                        pen.lineTo(5, 10)
                                        pen.lineTo(12, 3)
                                        pen.stroke()
                                    }
                                }
                            }
                            Label {
                                Layout.fillWidth: true
                                text: folderRow.text
                                textFormat: Text.PlainText
                                color: folderRow.rowText
                                font.bold: folderRow.selected
                                elide: Text.ElideRight
                            }
                        }
                        HelpTip { text: qsTr("Cliquez sur la ligne pour ajouter ou retirer ce dossier de l’envoi.") }
                    }
                }
            }

            ReviewPane {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredWidth: 420
                heading: qsTr("Photos à envoyer en JPEG")
                countText: String(photoList.count)

                ListView {
                    id: photoList
                    objectName: "drivePhotoList"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: 6
                    model: root.destinations ? root.destinations.photoNames : []
                    Basic.ScrollBar.vertical: Basic.ScrollBar { }
                    delegate: Label {
                        required property string modelData
                        width: ListView.view.width - 14
                        height: Math.max(40, implicitHeight)
                        padding: 8
                        text: modelData
                        textFormat: Text.PlainText
                        color: root.palette.text
                        wrapMode: Text.WrapAnywhere
                        maximumLineCount: 2
                        elide: Text.ElideRight
                        verticalAlignment: Text.AlignVCenter
                        background: Rectangle { color: root.palette.base; radius: 5 }
                        HoverHandler { id: photoHover }
                        ToolTip.visible: photoHover.hovered && truncated
                        ToolTip.text: text
                    }
                }
            }
        }
        Label {
            Layout.fillWidth: true
            visible: root.inProgress
            text: visible ? qsTr("Photo %1 sur %2 · %3").arg(root.destinations.photoNumber)
                           .arg(root.destinations.total).arg(root.destinations.photo) : ""
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
        }
        Label {
            Layout.fillWidth: true
            visible: root.inProgress && root.destinations.folderName.length > 0
            text: visible ? qsTr("Dossier en cours : %1").arg(root.destinations.folderName) : ""
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
        }
        ProgressBar {
            Layout.fillWidth: true
            visible: root.inProgress
            indeterminate: visible && root.destinations.progress < 0
            value: visible ? Math.max(0, root.destinations.progress) : 0
            Accessible.name: qsTr("Progression de l’envoi")
        }
        Label {
            Layout.fillWidth: true
            visible: !root.picking && text.length > 0
            text: root.destinations ? root.destinations.message : ""
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
        }
        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: root.finished && root.destinations.failures.length > 0
            clip: true
            Label {
                id: failureList
                width: parent ? parent.width : 0
                text: root.destinations ? root.destinations.failures.join("\n") : ""
                textFormat: Text.PlainText
                wrapMode: Text.WordWrap
            }
        }
        RowLayout {
            Layout.fillWidth: true
            visible: root.finished && linkPicker.count > 0
            PreferenceComboBox {
                id: linkPicker
                Layout.fillWidth: true
                model: root.destinations ? root.destinations.folderLinks : []
                textRole: "label"
                valueRole: "webUrl"
                Accessible.name: qsTr("Galerie à ouvrir sur le site")
                HelpTip { text: qsTr("Choisit la galerie à vérifier dans le navigateur.") }
            }
            PreferenceButton {
                palette.buttonText: root.palette.windowText
                text: qsTr("Ouvrir le dossier sur le site")
                enabled: linkPicker.currentIndex >= 0
                onClicked: Qt.openUrlExternally(linkPicker.currentValue)
                HelpTip { text: qsTr("Ouvre la galerie dans le navigateur pour vérifier les photos reçues.") }
            }
        }
        Item {
            Layout.fillHeight: true
            visible: !root.picking && !(root.finished && root.destinations.failures.length > 0)
        }
        RowLayout {
            Layout.fillWidth: true
            Item { Layout.fillWidth: true }
            PreferenceButton {
                Layout.preferredHeight: 40
                palette.buttonText: root.palette.windowText
                text: root.inProgress ? qsTr("Arrêter l’envoi") : qsTr("Fermer")
                enabled: !root.inProgress || !root.destinations.cancelling
                onClicked: {
                    if (root.inProgress) root.destinations.cancel()
                    else root.close()
                }
                HelpTip { text: qsTr("Arrête les envois restants ou ferme le bilan.") }
            }
            PreferenceButton {
                Layout.minimumWidth: 124
                Layout.preferredHeight: 40
                palette.button: root.actionBackground
                palette.buttonText: root.actionText
                palette.mid: Qt.tint(root.actionBackground, root.lightPalette ? "#20000000" : "#24ffffff")
                text: qsTr("Envoyer")
                visible: root.picking
                enabled: Boolean(root.destinations && !root.destinations.loading
                                 && root.destinations.selectedFolders.length > 0 && root.destinations.total > 0)
                onClicked: root.destinations.sendSelected()
                HelpTip { text: qsTr("Envoie les JPEG dans tous les dossiers cochés.") }
            }
        }
    }
}
