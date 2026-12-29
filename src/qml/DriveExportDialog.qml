import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts

// Sending finished photos to a connected drive: folders on the left, chosen with one click
// anywhere on their card; the photos on the right, shown for checking only.
Basic.Dialog {
    id: root
    required property var destinations
    // The editor, for the thumbnails; without it the photos show their file type.
    property var editor: null
    readonly property bool inProgress: Boolean(destinations && destinations.busy)
    readonly property bool finished: Boolean(destinations && destinations.finished)
    readonly property bool picking: !inProgress && !finished
    readonly property var photos: destinations && destinations.photos ? destinations.photos : []
    readonly property int selectedCount: destinations ? destinations.selectedFolders.length : 0

    // Colours follow the interface palette the user chose. The selection is inverted (light on a
    // dark palette, dark on a light one) so that it stands out from any panel colour; unselected
    // cards keep a border of at least 3:1 against the panel (checked by the QML test).
    readonly property color ink: palette.windowText
    readonly property bool lightPalette: palette.window.hslLightness > 0.55
    readonly property color cardBackground: Qt.tint(palette.window, Qt.rgba(ink.r, ink.g, ink.b, 0.06))
    readonly property color cardBorder: Qt.tint(palette.window, Qt.rgba(ink.r, ink.g, ink.b, 0.55))
    readonly property color selectedBackground: lightPalette ? "#24508f" : "#b7d1ff"
    readonly property color selectedText: lightPalette ? "#ffffff" : "#0d2142"
    readonly property color quietText: Qt.tint(palette.window, Qt.rgba(ink.r, ink.g, ink.b, 0.78))

    function thumbnailFor(photo) {
        if (!editor) return ""
        if (photo.url && photo.url.toString().length > 0) return editor.thumbnailSource(photo.url, editor.displayRevision)
        return photos.length === 1 && editor.hasImage ? editor.imageSource : ""
    }
    function selectAllFolders(selected) {
        for (const folder of destinations.folders)
            if ((destinations.selectedFolders.indexOf(folder.id) >= 0) !== selected)
                destinations.setFolderSelected(folder.id, selected)
    }

    title: qsTr("Envoyer des photos")
    modal: true
    padding: 24
    topPadding: 12
    closePolicy: inProgress ? Popup.NoAutoClose : Popup.CloseOnEscape
    background: Rectangle { color: root.palette.window; border.color: root.cardBorder; radius: 10 }

    header: RowLayout {
        spacing: 16
        Label {
            Layout.fillWidth: true
            Layout.leftMargin: 24
            Layout.topMargin: 20
            text: root.title
            font.pixelSize: 24
            font.bold: true
            color: root.ink
        }
        Label {
            Layout.topMargin: 20
            visible: root.picking
            text: qsTr("Drive")
            font.bold: true
            color: root.ink
        }
        PreferenceComboBox {
            id: drivePicker
            objectName: "drivePicker"
            visible: root.picking
            Layout.topMargin: 20
            Layout.rightMargin: 24
            Layout.preferredWidth: 360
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
    }

    component Pane: Rectangle {
        id: pane
        required property string heading
        property alias tools: paneTools.data
        default property alias entries: paneContent.data
        color: "transparent"
        border.color: root.cardBorder
        radius: 8
        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 16
            spacing: 12
            RowLayout {
                Layout.fillWidth: true
                Layout.preferredHeight: 32
                spacing: 4
                Label {
                    Layout.fillWidth: true
                    text: pane.heading
                    font.pixelSize: 16
                    font.bold: true
                    color: root.ink
                    elide: Text.ElideRight
                }
                RowLayout {
                    id: paneTools
                    spacing: 4
                }
            }
            ColumnLayout {
                id: paneContent
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 8
            }
        }
    }

    component LinkButton: Basic.Button {
        id: link
        flat: true
        padding: 6
        font.underline: hovered || visualFocus
        contentItem: Label { text: link.text; color: root.ink; font: link.font }
        background: Rectangle {
            radius: 4
            color: link.down ? root.cardBackground : "transparent"
            border.color: link.visualFocus ? root.ink : "transparent"
        }
    }

    contentItem: ColumnLayout {
        spacing: 16

        RowLayout {
            visible: root.picking
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 20

            Pane {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredWidth: 520
                heading: qsTr("1. Dossiers de destination")
                tools: [
                    LinkButton {
                        objectName: "driveSelectAll"
                        visible: folderList.count > 1
                        text: qsTr("Tout sélectionner")
                        enabled: root.selectedCount < folderList.count
                        onClicked: root.selectAllFolders(true)
                        HelpTip { text: qsTr("Coche tous les dossiers de ce drive.") }
                    },
                    LinkButton {
                        objectName: "driveSelectNone"
                        visible: folderList.count > 1
                        text: qsTr("Aucun")
                        enabled: root.selectedCount > 0
                        onClicked: root.selectAllFolders(false)
                        HelpTip { text: qsTr("Décoche tous les dossiers.") }
                    }
                ]

                Label {
                    Layout.fillWidth: true
                    visible: text.length > 0
                    text: root.picking && root.destinations ? root.destinations.message : ""
                    textFormat: Text.PlainText
                    wrapMode: Text.WordWrap
                    color: root.ink
                }
                ListView {
                    id: folderList
                    objectName: "driveFolderList"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: 8
                    keyNavigationEnabled: true
                    model: root.destinations ? root.destinations.folders : []
                    Basic.ScrollBar.vertical: Basic.ScrollBar { }
                    delegate: Basic.ItemDelegate {
                        id: folderRow
                        required property var modelData
                        readonly property bool selected: root.destinations.selectedFolders.indexOf(modelData.id) >= 0
                        readonly property color rowText: selected ? root.selectedText : root.ink
                        readonly property color rowBackground: selected ? root.selectedBackground : root.cardBackground
                        objectName: "driveFolderRow_" + modelData.id
                        width: ListView.view.width - (ListView.view.contentHeight > ListView.view.height ? 14 : 0)
                        height: 60
                        leftPadding: 16
                        rightPadding: 16
                        hoverEnabled: true
                        focusPolicy: Qt.StrongFocus
                        text: modelData.label
                        Accessible.role: Accessible.CheckBox
                        Accessible.name: text
                        Accessible.checkable: true
                        Accessible.checked: selected
                        onClicked: root.destinations.setFolderSelected(modelData.id, !selected)
                        Keys.onReturnPressed: clicked()
                        Keys.onEnterPressed: clicked()

                        background: Rectangle {
                            radius: 8
                            color: folderRow.down ? Qt.darker(folderRow.rowBackground, root.lightPalette ? 1.06 : 1.15)
                                                  : folderRow.rowBackground
                            border.width: 2
                            border.color: folderRow.selected ? root.selectedBackground
                                          : folderRow.hovered ? root.selectedBackground : root.cardBorder
                            // Keyboard focus: a ring outside the card, in the text colour.
                            Rectangle {
                                anchors.fill: parent
                                anchors.margins: -4
                                radius: 11
                                color: "transparent"
                                border.width: 2
                                border.color: root.ink
                                visible: folderRow.visualFocus
                            }
                        }
                        contentItem: RowLayout {
                            spacing: 14
                            Rectangle {
                                Layout.preferredWidth: 24
                                Layout.preferredHeight: 24
                                radius: 5
                                color: folderRow.selected ? root.selectedText : "transparent"
                                border.width: 2
                                border.color: folderRow.selected ? root.selectedText : root.cardBorder
                                Canvas {
                                    anchors.centerIn: parent
                                    width: 16
                                    height: 16
                                    visible: folderRow.selected
                                    property color stroke: root.selectedBackground
                                    onStrokeChanged: requestPaint()
                                    onPaint: {
                                        const pen = getContext("2d")
                                        pen.reset()
                                        pen.strokeStyle = stroke
                                        pen.lineWidth = 2.5
                                        pen.lineCap = "round"
                                        pen.lineJoin = "round"
                                        pen.beginPath()
                                        pen.moveTo(3, 8)
                                        pen.lineTo(6.5, 11.5)
                                        pen.lineTo(13, 4.5)
                                        pen.stroke()
                                    }
                                }
                            }
                            Label {
                                Layout.fillWidth: true
                                text: folderRow.text
                                textFormat: Text.PlainText
                                color: folderRow.rowText
                                font.pixelSize: 15
                                font.bold: folderRow.selected
                                elide: Text.ElideRight
                            }
                        }
                        HelpTip { text: qsTr("Cliquez n’importe où sur le dossier pour l’ajouter à l’envoi ou l’en retirer.") }
                    }
                }
            }

            Pane {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredWidth: 560
                heading: qsTr("2. Photos à envoyer en JPEG")
                tools: [
                    Label {
                        text: qsTr("%n photo(s)", "", photoList.count)
                        color: root.quietText
                    }
                ]

                GridView {
                    id: photoList
                    objectName: "drivePhotoList"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    interactive: contentHeight > height
                    cellWidth: Math.floor(width / Math.max(1, Math.floor(width / 168)))
                    cellHeight: 156
                    model: root.photos
                    Basic.ScrollBar.vertical: Basic.ScrollBar { }
                    delegate: Item {
                        id: photoCell
                        required property var modelData
                        width: GridView.view.cellWidth
                        height: GridView.view.cellHeight
                        Column {
                            anchors.fill: parent
                            anchors.margins: 6
                            spacing: 6
                            Rectangle {
                                width: parent.width
                                height: 112
                                radius: 4
                                color: Qt.darker(root.palette.window, root.lightPalette ? 1.08 : 1.35)
                                Image {
                                    id: thumbnail
                                    anchors.fill: parent
                                    anchors.margins: 2
                                    source: root.thumbnailFor(photoCell.modelData)
                                    sourceSize.width: 320
                                    sourceSize.height: 224
                                    fillMode: Image.PreserveAspectFit
                                    asynchronous: true
                                    cache: false
                                }
                                Label {
                                    anchors.centerIn: parent
                                    visible: thumbnail.status !== Image.Ready
                                    text: photoCell.modelData.name.split(".").pop().toUpperCase()
                                    textFormat: Text.PlainText
                                    color: root.quietText
                                    font.pixelSize: 18
                                    font.bold: true
                                }
                            }
                            Label {
                                id: photoName
                                width: parent.width
                                horizontalAlignment: Text.AlignHCenter
                                text: photoCell.modelData.name
                                textFormat: Text.PlainText
                                color: root.ink
                                elide: Text.ElideMiddle
                                HoverHandler { id: nameHover }
                                ToolTip.visible: nameHover.hovered && truncated
                                ToolTip.text: text
                            }
                        }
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
            color: root.ink
        }
        Label {
            Layout.fillWidth: true
            visible: root.inProgress && root.destinations.folderName.length > 0
            text: visible ? qsTr("Dossier en cours : %1").arg(root.destinations.folderName) : ""
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
            color: root.ink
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
            color: root.ink
        }
        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: root.finished && root.destinations.failures.length > 0
            clip: true
            Label {
                width: parent ? parent.width : 0
                text: root.destinations ? root.destinations.failures.join("\n") : ""
                textFormat: Text.PlainText
                wrapMode: Text.WordWrap
                color: root.ink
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
                palette.buttonText: root.ink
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
            spacing: 12
            Label {
                objectName: "driveSendSummary"
                Layout.fillWidth: true
                visible: root.picking
                text: root.selectedCount > 0
                      ? qsTr("%n photo(s)", "", root.photos.length) + "  →  " + qsTr("%n dossier(s)", "", root.selectedCount)
                      : qsTr("Choisissez au moins un dossier.")
                textFormat: Text.PlainText
                color: root.ink
                font.pixelSize: 15
                elide: Text.ElideRight
            }
            Item { Layout.fillWidth: true; visible: !root.picking }
            PreferenceButton {
                Layout.minimumWidth: 110
                Layout.preferredHeight: 42
                palette.buttonText: root.ink
                text: root.inProgress ? qsTr("Arrêter l’envoi") : qsTr("Fermer")
                enabled: !root.inProgress || !root.destinations.cancelling
                onClicked: {
                    if (root.inProgress) root.destinations.cancel()
                    else root.close()
                }
                HelpTip { text: qsTr("Arrête les envois restants ou ferme le bilan.") }
            }
            PreferenceButton {
                objectName: "driveSendButton"
                Layout.minimumWidth: 140
                Layout.preferredHeight: 42
                palette.button: root.selectedBackground
                palette.buttonText: root.selectedText
                palette.mid: root.selectedBackground
                font.bold: true
                text: qsTr("Envoyer")
                visible: root.picking
                enabled: Boolean(root.destinations && !root.destinations.loading
                                 && root.selectedCount > 0 && root.destinations.total > 0)
                onClicked: root.destinations.sendSelected()
                HelpTip { text: qsTr("Envoie les JPEG dans tous les dossiers cochés.") }
            }
        }
    }
}
