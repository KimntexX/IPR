import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts

// « Ajouter la signature… » from a photo's menu: which signature the chosen photos carry. The
// editor writes it into each photo's recipe; nothing is drawn before an export.
Basic.Dialog {
    id: root
    objectName: "signatureApplyDialog"
    required property var library
    required property var editor
    // The photos, as URLs or local paths.
    property var files: []
    signal manageRequested()
    title: qsTr("Ajouter la signature")
    modal: true
    padding: 14
    standardButtons: Dialog.Cancel
    background: Rectangle { color: root.palette.window; border.color: root.palette.mid; radius: 6 }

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
        spacing: 10
        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: root.signatures.length > 0
                  ? qsTr("Signature à ajouter à %n photo(s) :", "", root.files.length)
                  : qsTr("Créez d’abord une signature dans Édition > Signatures…")
        }
        ComboBox {
            id: choice
            objectName: "signatureChoice"
            Layout.fillWidth: true
            Layout.preferredWidth: 300
            visible: root.signatures.length > 0
            model: root.signatures
            textRole: "name"
        }
        Rectangle {
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: 240
            Layout.preferredHeight: 160
            visible: Boolean(root.chosen)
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
        Label {
            Layout.fillWidth: true
            Layout.preferredWidth: 300
            wrapMode: Text.WordWrap
            font.pixelSize: 11
            text: qsTr("La signature est enregistrée avec les réglages de chaque photo et écrite à l’export, en JPEG, PNG ou TIFF.")
        }
        RowLayout {
            Layout.fillWidth: true
            Button {
                text: qsTr("Gérer les signatures…")
                onClicked: {
                    root.close()
                    root.manageRequested()
                }
            }
            Item { Layout.fillWidth: true }
            Button {
                objectName: "applySignatureButton"
                text: qsTr("Ajouter")
                highlighted: true
                enabled: Boolean(root.chosen) && root.files.length > 0
                onClicked: {
                    root.editor.applySignature(root.files, root.chosen)
                    root.close()
                }
            }
        }
    }
}
