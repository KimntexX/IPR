import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts

// About IPR: the version to quote in a report, the licence and its absence of warranty, and where
// the sources and the licence texts of the delivered components are (AGPL-3.0, section 0).
Basic.Dialog {
    id: root
    required property var preferences
    // The facts of the application (ApplicationInfoObject); null when the host provides none.
    property var info: null
    readonly property string version: info ? info.version : ""
    title: qsTr("À propos d’IPR")
    anchors.centerIn: Overlay.overlay
    width: Math.min(parent ? parent.width - 40 : 520, 520)
    padding: 20
    modal: true
    standardButtons: Dialog.NoButton
    palette.window: preferences.theme.panel
    palette.windowText: preferences.theme.text
    palette.text: preferences.theme.text
    palette.buttonText: preferences.theme.text
    palette.button: Qt.darker(preferences.theme.panel, 1.10)
    palette.mid: Qt.tint(preferences.theme.panel, Qt.rgba(
        preferences.theme.text.r, preferences.theme.text.g, preferences.theme.text.b, 0.25))
    font.pointSize: 12
    background: Rectangle { color: root.palette.window; border.color: root.palette.mid; radius: 6 }
    header: Label {
        text: root.title
        padding: 20
        bottomPadding: 0
        font.bold: true
        font.pointSize: 14
        color: root.palette.text
    }

    contentItem: ColumnLayout {
        spacing: 12
        Label {
            Layout.fillWidth: true
            text: qsTr("IPR — Image Processing Room")
            font.bold: true
            color: root.palette.text
        }
        Label {
            objectName: "aboutVersion"
            Layout.fillWidth: true
            text: qsTr("Version %1, avec Qt %2").arg(root.version || qsTr("inconnue"))
                                               .arg(root.info ? root.info.qtVersion : "—")
            color: root.preferences.theme.secondaryText
        }
        Label {
            objectName: "aboutLicence"
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            lineHeight: 1.3
            color: root.palette.text
            text: qsTr("Copyright © 2026 les contributeurs d’IPR.\n\n"
                       + "IPR est un logiciel libre : vous pouvez le redistribuer et le modifier selon les termes de "
                       + "la licence GNU Affero General Public License, version 3 ou ultérieure, publiée par la "
                       + "Free Software Foundation. Il est fourni SANS AUCUNE GARANTIE, ni de qualité marchande, "
                       + "ni d’adéquation à un usage particulier.\n\n"
                       + "Les composants livrés avec IPR (Qt, LibRaw, ONNX Runtime, les modèles et les profils) "
                       + "gardent leurs propres licences, dont les textes sont installés avec le programme.")
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 4
            spacing: 8
            PreferenceButton {
                objectName: "aboutSourceButton"
                text: qsTr("Code source")
                enabled: root.info !== null
                HelpTip { text: qsTr("Ouvre le dépôt des sources d’IPR dans le navigateur.") }
                onClicked: Qt.openUrlExternally(root.info.sourceUrl)
            }
            PreferenceButton {
                objectName: "aboutLicencesButton"
                text: qsTr("Licences")
                enabled: root.info !== null && root.info.licencesUrl.toString().length > 0
                HelpTip {
                    text: parent.enabled ? qsTr("Ouvre le dossier des textes de licence installés avec IPR.")
                                         : qsTr("Les textes de licence sont installés avec le programme ; cette copie n’en a pas.")
                }
                onClicked: Qt.openUrlExternally(root.info.licencesUrl)
            }
            Item { Layout.fillWidth: true }
            PreferenceButton {
                objectName: "closeAboutButton"
                text: qsTr("Fermer")
                onClicked: root.close()
            }
        }
    }
}
