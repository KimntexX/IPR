import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// « Ajouter la signature… » from a photo's menu: which signature the chosen photos carry. The
// editor writes it into each photo's recipe; nothing is drawn before an export. Drawn as the
// Preferences: the window's palette, its title and its buttons.
StandardDialog {
    id: root
    objectName: "signatureApplyDialog"
    required property var library
    required property var editor
    // The photos, as URLs or local paths.
    property var files: []
    // Asks for Édition > Signatures… on this signature, or on the first when none is given.
    signal manageRequested(string id)
    title: qsTr("Ajouter la signature")
    width: Math.min(parent ? parent.width - 40 : 460, 460)

    leadingButtons: [
        PreferenceButton {
            objectName: "manageSignaturesButton"
            text: qsTr("Gérer les signatures…")
            onClicked: {
                root.close()
                root.manageRequested("")
            }
            HelpTip { text: qsTr("Ouvre la liste de vos signatures pour en créer, en modifier ou en supprimer.") }
        }
    ]
    buttons: [
        PreferenceButton {
            text: qsTr("Annuler")
            onClicked: root.close()
        },
        PreferenceButton {
            objectName: "applySignatureButton"
            Layout.preferredWidth: 90
            text: qsTr("Ajouter")
            enabled: Boolean(root.chosen) && root.files.length > 0
            onClicked: {
                root.editor.applySignature(root.files, root.chosen)
                root.close()
            }
            HelpTip { text: qsTr("Enregistre la signature choisie avec les réglages des photos.") }
        }
    ]

    readonly property var signatures: library ? library.signatures : []
    readonly property var chosen: choice.currentIndex >= 0 && choice.currentIndex < signatures.length
                                  ? signatures[choice.currentIndex] : null

    function openFor(targets) {
        files = targets
        let index = -1
        for (let position = 0; position < signatures.length; ++position)
            if (library && signatures[position].id === library.defaultId) index = position
        choice.currentIndex = index >= 0 ? index : (signatures.length > 0 ? 0 : -1)
        open()
    }

    contentItem: ColumnLayout {
        spacing: 12
        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: root.preferences.theme.text
            text: root.signatures.length > 0
                  ? qsTr("Signature à ajouter à %n photo(s) :", "", root.files.length)
                  : qsTr("Créez d’abord une signature avec « Gérer les signatures… ».")
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            visible: root.signatures.length > 0
            PreferenceComboBox {
                id: choice
                objectName: "signatureChoice"
                Layout.fillWidth: true
                model: root.signatures
                textRole: "name"
                Accessible.name: qsTr("Signature")
            }
            PreferenceButton {
                objectName: "editChosenSignatureButton"
                text: qsTr("Modifier…")
                enabled: Boolean(root.chosen)
                onClicked: {
                    const id = root.chosen.id
                    root.close()
                    root.manageRequested(id)
                }
                HelpTip { text: qsTr("Ouvre cette signature dans Édition > Signatures… pour changer son texte, sa taille ou sa place.") }
            }
        }
        Rectangle {
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: 300
            Layout.preferredHeight: 200
            visible: Boolean(root.chosen)
            radius: 4
            gradient: Gradient {
                GradientStop { position: 0; color: "#6f8fae" }
                GradientStop { position: 0.6; color: "#c9b48a" }
                GradientStop { position: 1; color: "#4a4a3c" }
            }
            SignatureOverlay {
                anchors.fill: parent
                style: root.chosen || ({})
            }
        }
        SectionNote {
            text: qsTr("La signature est enregistrée avec les réglages de chaque photo et écrite à l’export, en JPEG, PNG ou TIFF.")
        }
    }
}
