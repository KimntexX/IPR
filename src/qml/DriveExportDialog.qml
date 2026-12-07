import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts

Basic.Dialog {
    id: root
    required property var destinations
    readonly property bool inProgress: Boolean(destinations && destinations.busy)
    readonly property bool finished: Boolean(destinations && destinations.finished)
    title: qsTr("Envoyer des photos")
    modal: true
    padding: 16
    closePolicy: inProgress ? Popup.NoAutoClose : Popup.CloseOnEscape
    background: Rectangle { color: root.palette.window; border.color: root.palette.mid; radius: 6 }

    contentItem: ColumnLayout {
        spacing: 12

        Label {
            Layout.fillWidth: true
            text: qsTr("Compte de destination")
            visible: !root.inProgress && !root.finished
        }
        PreferenceComboBox {
            Layout.fillWidth: true
            visible: !root.inProgress && !root.finished
            model: root.destinations ? root.destinations.accounts : []
            textRole: "label"
            valueRole: "key"
            currentIndex: model.length > 0 ? indexOfValue(root.destinations.selectedAccount) : -1
            onActivated: root.destinations.selectAccount(currentValue)
            HelpTip { text: qsTr("Choisit le compte dont les droits d’envoi seront vérifiés.") }
        }
        Label {
            Layout.fillWidth: true
            text: qsTr("Dossier de destination")
            visible: !root.inProgress && !root.finished
        }
        PreferenceComboBox {
            id: folderPicker
            Layout.fillWidth: true
            visible: !root.inProgress && !root.finished
            model: root.destinations ? root.destinations.folders : []
            textRole: "label"
            valueRole: "id"
            currentIndex: {
                if (model.length === 0)
                    return -1
                const last = indexOfValue(root.destinations.lastFolder)
                return last < 0 ? 0 : last
            }
            HelpTip { text: qsTr("Choisit parmi les dossiers où ce compte peut envoyer des JPEG.") }
        }
        Label {
            Layout.fillWidth: true
            visible: Boolean(!root.finished && root.destinations && root.destinations.total > 0)
            text: !visible ? "" : root.inProgress
                  ? qsTr("Photo %1 sur %2 · %3").arg(root.destinations.completed + 1)
                       .arg(root.destinations.total).arg(root.destinations.photo)
                  : qsTr("Photos à envoyer en JPEG : %1").arg(root.destinations.total)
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
            Item { Layout.fillWidth: true }
            PreferenceButton {
                text: qsTr("Ouvrir le dossier sur le site")
                visible: root.finished && root.destinations.folderUrl.toString().length > 0
                onClicked: Qt.openUrlExternally(root.destinations.folderUrl)
                HelpTip { text: qsTr("Ouvre la galerie dans le navigateur pour vérifier les photos reçues.") }
            }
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
                visible: !root.inProgress && !root.finished
                enabled: Boolean(root.destinations && !root.destinations.loading && folderPicker.currentIndex >= 0
                                 && root.destinations.total > 0)
                onClicked: root.destinations.sendTo(folderPicker.currentValue)
                HelpTip { text: qsTr("Exporte les photos en JPEG puis les envoie dans le dossier choisi.") }
            }
        }
    }
}
