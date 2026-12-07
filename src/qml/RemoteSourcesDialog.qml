import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts

Basic.Dialog {
    id: root
    required property var sources
    title: qsTr("Sources distantes")
    modal: true
    padding: 14
    standardButtons: Dialog.Close
    background: Rectangle { color: root.palette.window; border.color: root.palette.mid; radius: 6 }

    onClosed: token.clear()

    contentItem: ColumnLayout {
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            PreferenceComboBox {
                id: accounts
                Layout.fillWidth: true
                model: root.sources ? root.sources.accounts : []
                textRole: "name"
                valueRole: "key"
                Accessible.name: qsTr("Compte distant")
                currentIndex: root.sources && model.length > 0 ? indexOfValue(root.sources.account) : -1
                onActivated: root.sources.selectAccount(currentValue)
                HelpTip { text: qsTr("Affiche les dossiers de ce compte. Sélectionnez-le à nouveau pour actualiser la liste.") }
            }
            PreferenceButton {
                text: qsTr("Retirer le compte")
                enabled: accounts.currentIndex >= 0
                onClicked: root.sources.removeAccount(accounts.currentValue)
                HelpTip { text: qsTr("Retire le compte d’IPR. Révoquez son jeton sur le site pour bloquer tout accès ultérieur.") }
            }
        }

        Label {
            Layout.fillWidth: true
            visible: accounts.currentIndex >= 0 && accounts.model[accounts.currentIndex].temporary
            text: qsTr("Le coffre système est indisponible. Le jeton est conservé pour cette session seulement.")
            wrapMode: Text.WordWrap
        }

        ListView {
            Layout.fillWidth: true
            Layout.preferredHeight: 180
            clip: true
            model: root.sources ? root.sources.folders : []
            delegate: PreferenceButton {
                required property var modelData
                width: ListView.view.width
                text: modelData.owner ? qsTr("%1 · %2").arg(modelData.name).arg(modelData.owner) : modelData.name
                onClicked: {
                    root.sources.selectFolder(modelData.id)
                    root.close()
                }
                HelpTip { text: qsTr("Affiche les vignettes de ce dossier dans le ruban.") }
            }
        }

        Label {
            text: qsTr("Ajouter un compte ou remplacer son jeton")
            font.bold: true
        }
        PreferenceComboBox {
            Layout.fillWidth: true
            visible: count > 1
            model: root.sources ? root.sources.services : []
            textRole: "name"
            valueRole: "address"
            Accessible.name: qsTr("Serveur configuré")
            onActivated: address.text = currentValue
            HelpTip { text: qsTr("Renseigne l’adresse d’un service configuré sur cet ordinateur.") }
        }
        Basic.TextField {
            id: address
            Layout.fillWidth: true
            text: root.sources ? root.sources.serviceAddress : ""
            placeholderText: qsTr("Adresse HTTPS du serveur")
            Accessible.name: placeholderText
            inputMethodHints: Qt.ImhUrlCharactersOnly
        }
        Basic.TextField {
            id: token
            Layout.fillWidth: true
            placeholderText: qsTr("Jeton créé sur le site")
            Accessible.name: placeholderText
            echoMode: TextInput.Password
            inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText
            selectByMouse: true
            onAccepted: connectButton.clicked()
        }
        PreferenceButton {
            id: connectButton
            text: qsTr("Connecter")
            enabled: root.sources && address.text.length > 0 && token.text.length > 0
            onClicked: {
                if (enabled) {
                    root.sources.connectAccount(address.text, token.text)
                    token.clear()
                }
            }
            HelpTip { text: qsTr("Vérifie le jeton et charge les dossiers auxquels le compte a accès.") }
        }
        Label {
            Layout.fillWidth: true
            visible: text.length > 0
            wrapMode: Text.WordWrap
            text: root.sources ? root.sources.message : ""
        }
    }
}
