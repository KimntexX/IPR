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
    title: qsTr("Envoyer des photos")
    modal: true
    padding: 16
    closePolicy: inProgress ? Popup.NoAutoClose : Popup.CloseOnEscape
    background: Rectangle { color: root.palette.window; border.color: root.palette.mid; radius: 6 }

    contentItem: ColumnLayout {
        spacing: 12

        Label {
            Layout.fillWidth: true
            text: qsTr("Drive de destination")
            visible: root.picking
        }
        PreferenceComboBox {
            objectName: "drivePicker"
            Layout.fillWidth: true
            visible: root.picking
            model: root.destinations ? root.destinations.accounts : []
            textRole: "label"
            valueRole: "key"
            currentIndex: model.length > 0 ? indexOfValue(root.destinations.selectedAccount) : -1
            onActivated: root.destinations.selectAccount(currentValue)
            HelpTip { text: qsTr("Choisit parmi les drives connectés à IPR.") }
        }
        Label {
            Layout.fillWidth: true
            text: qsTr("Dossiers de destination · %1 cochés").arg(root.destinations ? root.destinations.selectedFolders.length : 0)
            visible: root.picking && folderList.count > 0
        }
        ListView {
            id: folderList
            objectName: "driveFolderList"
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(count * 32, 160)
            visible: root.picking && count > 0
            clip: true
            model: root.destinations ? root.destinations.folders : []
            Basic.ScrollBar.vertical: Basic.ScrollBar { }
            delegate: BackendCheckBox {
                id: folderCheck
                required property var modelData
                width: folderList.width - 16
                height: 32
                text: modelData.label
                backendChecked: root.destinations.selectedFolders.indexOf(modelData.id) >= 0
                onChangeRequested: (selected) => root.destinations.setFolderSelected(modelData.id, selected)
                contentItem: Label {
                    leftPadding: folderCheck.indicator.width + folderCheck.spacing
                    text: folderCheck.text
                    textFormat: Text.PlainText
                    color: folderCheck.palette.windowText
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                }
                HelpTip { text: qsTr("Cochez chaque dossier qui doit recevoir les photos.") }
            }
        }
        Label {
            Layout.fillWidth: true
            visible: root.picking && photoList.count > 0
            text: qsTr("Photos à envoyer en JPEG : %1").arg(photoList.count)
        }
        ListView {
            id: photoList
            objectName: "drivePhotoList"
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(count * 26, 130)
            visible: root.picking && count > 0
            clip: true
            model: root.destinations ? root.destinations.photoNames : []
            Basic.ScrollBar.vertical: Basic.ScrollBar { }
            delegate: Label {
                required property string modelData
                width: photoList.width - 16
                height: 26
                text: modelData
                textFormat: Text.PlainText
                elide: Text.ElideMiddle
                verticalAlignment: Text.AlignVCenter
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
            visible: text.length > 0
            text: root.destinations ? root.destinations.message : ""
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
        }
        ScrollView {
            Layout.fillWidth: true
            Layout.preferredHeight: visible ? Math.min(failureList.implicitHeight + 8, 160) : 0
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
                text: qsTr("Ouvrir le dossier sur le site")
                enabled: linkPicker.currentIndex >= 0
                onClicked: Qt.openUrlExternally(linkPicker.currentValue)
                HelpTip { text: qsTr("Ouvre la galerie dans le navigateur pour vérifier les photos reçues.") }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Item { Layout.fillWidth: true }
            PreferenceButton {
                text: root.inProgress ? qsTr("Arrêter l’envoi") : qsTr("Fermer")
                enabled: !root.inProgress || !root.destinations.cancelling
                onClicked: {
                    if (root.inProgress) root.destinations.cancel()
                    else root.close()
                }
                HelpTip { text: qsTr("Arrête les envois restants ou ferme le bilan.") }
            }
            PreferenceButton {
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
