import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// About IPR: the version to quote in a report, the licence and its absence of warranty, the licences
// of the delivered components, and where the sources and their texts are (AGPL-3.0, section 0).
StandardDialog {
    id: root
    // The facts of the application (ApplicationInfoObject); null when the host provides none.
    property var info: null
    readonly property string version: info ? info.version : ""
    signal licencesRequested()
    // The components delivered with IPR or read by it, and their licences; the texts are in the
    // licences folder the packages install (licenses/README.md keeps the inventory).
    readonly property var components: [
        { name: "Qt 6", licence: "LGPL-3.0" },
        { name: "LibRaw", licence: qsTr("LGPL-2.1 ou ultérieure") },
        { name: "LibTIFF", licence: qsTr("licence LibTIFF (type BSD)") },
        { name: "libjpeg-turbo", licence: "IJG, BSD-3-Clause, zlib" },
        { name: "zlib", licence: qsTr("licence zlib") },
        { name: "XZ Utils (liblzma)", licence: "0BSD" },
        { name: "Little CMS", licence: "MIT" },
        { name: "JasPer", licence: qsTr("licence JasPer 2.0") },
        { name: "libspng", licence: "BSD-2-Clause" },
        { name: "ONNX Runtime", licence: "MIT" },
        { name: "DirectML", licence: qsTr("licence Microsoft DirectML (Windows)") },
        { name: qsTr("Modèle de détection, dérivé de SAM 2.1 (Meta)"), licence: "Apache-2.0" },
        { name: qsTr("Base Lensfun des objectifs"), licence: qsTr("CC BY-SA 3.0, choisie à l’installation ou téléchargée à la demande") },
        { name: qsTr("Qt Installer Framework (outil des composants et mises à jour, Windows)"), licence: qsTr("GPL-3.0 avec l’exception de The Qt Company") }
    ]
    title: qsTr("À propos d’IPR")
    width: Math.min(parent ? parent.width - 40 : 560, 560)
    height: Math.min(parent ? parent.height - 40 : implicitHeight, implicitHeight)
    leadingButtons: [
        PreferenceButton {
            objectName: "aboutSourceButton"
            text: qsTr("Code source")
            enabled: root.info !== null
            HelpTip { text: qsTr("Ouvre le dépôt des sources d’IPR dans le navigateur.") }
            onClicked: Qt.openUrlExternally(root.info.sourceUrl)
        },
        PreferenceButton {
            objectName: "aboutLicencesButton"
            text: qsTr("Lire les licences…")
            enabled: root.info !== null && root.info.licenceFiles.length > 0
            HelpTip {
                text: parent.enabled ? qsTr("Affiche les textes de licence installés avec IPR.")
                                     : qsTr("Les textes de licence sont installés avec le programme ; cette copie n’en a pas.")
            }
            onClicked: root.licencesRequested()
        }
    ]
    buttons: [
        PreferenceButton {
            objectName: "closeAboutButton"
            text: qsTr("Fermer")
            onClicked: root.close()
        }
    ]

    contentItem: PreferenceScrollView {
        id: scroller
        implicitHeight: Math.min(text.implicitHeight, 520)
        ColumnLayout {
            id: text
            width: scroller.availableWidth
            spacing: 10
            Label {
                Layout.fillWidth: true
                text: qsTr("IPR — Image Processing Room")
                font.bold: true
                color: root.preferences.theme.text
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
                color: root.preferences.theme.text
                text: qsTr("Copyright © 2026 KimntexX et les contributeurs d’IPR.\n\n"
                           + "IPR est un logiciel libre : vous pouvez le redistribuer et le modifier selon les termes de "
                           + "la licence GNU Affero General Public License, version 3 ou ultérieure, publiée par la "
                           + "Free Software Foundation. Il est fourni SANS AUCUNE GARANTIE, ni de qualité marchande, "
                           + "ni d’adéquation à un usage particulier.")
            }
            Label {
                Layout.fillWidth: true
                Layout.topMargin: 4
                wrapMode: Text.WordWrap
                color: root.preferences.theme.text
                text: qsTr("Les composants livrés avec IPR gardent leurs propres licences :")
            }
            Repeater {
                objectName: "aboutComponents"
                model: root.components
                Label {
                    required property var modelData
                    Layout.fillWidth: true
                    Layout.leftMargin: 12
                    wrapMode: Text.WordWrap
                    color: root.preferences.theme.text
                    text: "•  " + modelData.name + " — " + modelData.licence
                }
            }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                color: root.preferences.theme.secondaryText
                text: qsTr("Le réseau de débruitage livré avec IPR suit la licence d’IPR.")
            }
        }
    }
}
