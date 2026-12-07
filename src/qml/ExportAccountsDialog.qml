import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts

Basic.Dialog {
    id: root
    required property var destinations
    title: qsTr("Destinations d’export")
    modal: true
    padding: 14
    standardButtons: Dialog.Close
    background: Rectangle { color: root.palette.window; border.color: root.palette.mid; radius: 6 }

    onClosed: token.clear()

    contentItem: ColumnLayout {
        spacing: 10

        ListView {
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(contentHeight, 180)
            clip: true
            model: root.destinations ? root.destinations.accounts : []
            delegate: RowLayout {
                required property var modelData
                width: ListView.view.width
                ColumnLayout {
                    Layout.fillWidth: true
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("%1 · %2").arg(modelData.name).arg(modelData.server)
                        textFormat: Text.PlainText
                        font.bold: true
                        elide: Text.ElideRight
                    }
                    Label {
                        Layout.fillWidth: true
                        text: modelData.scopes.indexOf("upload") >= 0 ? qsTr("Envoi autorisé")
                              : qsTr("Droits vérifiés au prochain envoi")
                        wrapMode: Text.WordWrap
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: modelData.temporary
                        text: qsTr("Le coffre système est indisponible. Le jeton est gardé pour cette session seulement.")
                        wrapMode: Text.WordWrap
                    }
                }
                PreferenceButton {
                    text: qsTr("Remplacer le jeton")
                    enabled: !root.destinations.configuring
                    onClicked: {
                        address.text = modelData.address
                        token.forceActiveFocus()
                    }
                    HelpTip { text: qsTr("Renseigne l’adresse de ce compte pour saisir un nouveau jeton d’envoi.") }
                }
                PreferenceButton {
                    text: qsTr("Retirer")
                    enabled: !root.destinations.configuring
                    onClicked: root.destinations.removeAccount(modelData.key)
                    HelpTip { text: qsTr("Retire le compte d’IPR. Révoquez aussi le jeton sur le site pour l’invalider.") }
                }
            }
        }

        Label {
            text: qsTr("Ajouter un compte")
            font.bold: true
        }
        PreferenceComboBox {
            Layout.fillWidth: true
            visible: count > 1
            model: root.destinations ? root.destinations.services : []
            textRole: "name"
            valueRole: "address"
            Accessible.name: qsTr("Serveur configuré")
            onActivated: address.text = currentValue
            HelpTip { text: qsTr("Renseigne l’adresse d’un service installé sur cet ordinateur.") }
        }
        Basic.TextField {
            id: address
            Layout.fillWidth: true
            text: root.destinations && root.destinations.services.length > 0
                  ? root.destinations.services[0].address : ""
            placeholderText: qsTr("Adresse HTTPS du serveur")
            Accessible.name: placeholderText
            inputMethodHints: Qt.ImhUrlCharactersOnly
        }
        Basic.TextField {
            id: token
            Layout.fillWidth: true
            placeholderText: qsTr("Jeton avec le droit d’envoi")
            Accessible.name: placeholderText
            echoMode: TextInput.Password
            inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText
            onAccepted: if (connectButton.enabled) connectButton.clicked()
        }
        PreferenceButton {
            id: connectButton
            text: qsTr("Connecter")
            enabled: Boolean(root.destinations && !root.destinations.configuring
                             && address.text.length > 0 && token.text.length > 0)
            onClicked: {
                root.destinations.connectAccount(address.text, token.text)
                token.clear()
            }
            HelpTip { text: qsTr("Vérifie le jeton d’envoi et ajoute ce compte aux destinations.") }
        }
        Label {
            Layout.fillWidth: true
            text: root.destinations && root.destinations.configuring ? qsTr("Vérification du compte…")
                  : root.destinations ? root.destinations.accountMessage : ""
            textFormat: Text.PlainText
            visible: text.length > 0
            wrapMode: Text.WordWrap
        }
        Label {
            Layout.fillWidth: true
            text: qsTr("Sur drive-photo, créez le jeton dans Mon profil → Applications et cochez Envoi.")
            wrapMode: Text.WordWrap
        }
    }
}
