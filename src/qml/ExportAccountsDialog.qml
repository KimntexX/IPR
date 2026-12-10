import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts

Basic.Dialog {
    id: root
    required property var destinations
    title: qsTr("Drives")
    modal: true
    padding: 14
    standardButtons: Dialog.Close
    background: Rectangle { color: root.palette.window; border.color: root.palette.mid; radius: 6 }

    readonly property int driveCount: destinations ? destinations.accounts.length : 0
    // The form to connect a drive: asked for, or the only thing to do while none is connected.
    property bool adding: false
    readonly property bool formShown: adding || driveCount === 0
    property bool connecting: false

    function showForm(serverAddress) {
        address.text = serverAddress
        adding = true
        token.forceActiveFocus()
    }
    function hideForm() {
        adding = false
        token.clear()
    }

    onClosed: hideForm()

    // A drive checked without error closes the form; an error keeps it open with its message.
    Connections {
        target: root.destinations
        function onAccountsChanged() {
            if (!root.connecting || root.destinations.configuring)
                return
            root.connecting = false
            if (root.destinations.accountMessage.length === 0)
                root.hideForm()
        }
    }

    contentItem: ColumnLayout {
        spacing: 10

        Label {
            text: root.driveCount > 0 ? qsTr("Drives connectés") : qsTr("Aucun drive connecté.")
            font.bold: root.driveCount > 0
        }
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
                    onClicked: root.showForm(modelData.address)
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

        PreferenceButton {
            objectName: "addDriveButton"
            visible: !root.formShown
            text: qsTr("Ajouter un drive…")
            enabled: Boolean(root.destinations && !root.destinations.configuring)
            onClicked: root.showForm(root.destinations.services.length > 0 ? root.destinations.services[0].address : "")
            HelpTip { text: qsTr("Connecte un autre drive avec son adresse et un jeton d’envoi.") }
        }

        ColumnLayout {
            objectName: "addDriveForm"
            Layout.fillWidth: true
            visible: root.formShown
            spacing: 10

            Label {
                text: qsTr("Ajouter un drive")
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
            RowLayout {
                PreferenceButton {
                    id: connectButton
                    text: qsTr("Connecter")
                    enabled: Boolean(root.destinations && !root.destinations.configuring
                                     && address.text.length > 0 && token.text.length > 0)
                    onClicked: {
                        root.connecting = true
                        root.destinations.connectAccount(address.text, token.text)
                        token.clear()
                    }
                    HelpTip { text: qsTr("Vérifie le jeton d’envoi et ajoute ce drive à IPR.") }
                }
                PreferenceButton {
                    objectName: "cancelAddDrive"
                    visible: root.driveCount > 0
                    text: qsTr("Annuler")
                    enabled: Boolean(root.destinations && !root.destinations.configuring)
                    onClicked: root.hideForm()
                }
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("Sur drive-photo, créez le jeton dans Mon profil → Applications et cochez Envoi.")
                wrapMode: Text.WordWrap
            }
        }
        Label {
            Layout.fillWidth: true
            text: root.destinations && root.destinations.configuring ? qsTr("Vérification du compte…")
                  : root.destinations ? root.destinations.accountMessage : ""
            textFormat: Text.PlainText
            visible: text.length > 0
            wrapMode: Text.WordWrap
        }
    }
}
