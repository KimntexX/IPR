import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

// The monitor's colour management (#94): the profile each monitor has, the one the preview follows,
// an ICC file instead of the system's, and plain sRGB to compare.
ColumnLayout {
    id: root
    required property var preferences
    property var display: null
    property string message: ""
    readonly property string chosenProfile: display ? display.chosenProfile : ""
    spacing: 12
    onVisibleChanged: if (visible && display) display.refresh()
    component Title: Label {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        font.bold: true
        color: root.preferences.theme.text
    }
    component Note: Label {
        Layout.fillWidth: true
        Layout.leftMargin: 24
        wrapMode: Text.WordWrap
        color: root.preferences.theme.secondaryText
    }

    Title { text: qsTr("Gestion des couleurs de l’écran") }
    PreferenceCheckBox {
        Layout.fillWidth: true
        Layout.leftMargin: 24
        HelpTip { text: qsTr("Décochez pour comparer avec un aperçu en sRGB simple, sans le profil de l’écran.") }
        objectName: "displayColorManagementCheckBox"
        text: qsTr("Convertir l’aperçu pour le profil de l’écran")
        checked: root.preferences.value("display/colorManagement") === true
        enabled: root.preferences.writable
        onToggled: root.preferences.setValue("display/colorManagement", checked)
    }
    Note {
        objectName: "activeDisplayProfile"
        text: root.display ? qsTr("Profil utilisé : %1").arg(root.display.activeProfile)
                           : qsTr("La gestion des couleurs de l’écran est indisponible dans cette fenêtre.")
        color: root.preferences.theme.text
    }
    Note {
        objectName: "displayProfileStatus"
        visible: root.display !== null
        text: root.display ? root.display.status : ""
    }

    Title { text: qsTr("Écrans") }
    Repeater {
        model: root.display ? root.display.screens : []
        delegate: Note {
            required property var modelData
            text: (modelData.current ? qsTr("%1 (fenêtre d’IPR) : %2") : qsTr("%1 : %2"))
                      .arg(modelData.name).arg(modelData.profile)
        }
    }

    Title { text: qsTr("Profil ICC") }
    Note {
        objectName: "chosenDisplayProfile"
        text: root.chosenProfile === "" ? qsTr("Celui que le système associe à chaque écran.")
                                        : qsTr("Fichier choisi, pour tous les écrans : %1").arg(root.chosenProfile)
    }
    RowLayout {
        Layout.leftMargin: 24
        Layout.fillWidth: true
        spacing: 8
        PreferenceButton {
            HelpTip { text: qsTr("Utilise un fichier ICC à la place du profil du système, par exemple celui de votre sonde de calibration.") }
            objectName: "chooseDisplayProfileButton"
            text: qsTr("Choisir un fichier ICC…")
            enabled: root.preferences.writable
            onClicked: profileDialog.open()
        }
        PreferenceButton {
            HelpTip { text: qsTr("Revient au profil que le système associe à chaque écran.") }
            objectName: "systemDisplayProfileButton"
            text: qsTr("Profil du système")
            visible: root.chosenProfile !== ""
            enabled: root.preferences.writable
            onClicked: {
                root.preferences.setValue("display/profile", "")
                root.message = ""
            }
        }
    }
    Label {
        objectName: "displayProfileMessage"
        Layout.fillWidth: true
        Layout.leftMargin: 24
        visible: root.message !== ""
        text: root.message
        wrapMode: Text.WordWrap
        color: root.preferences.theme.text
    }
    Note {
        text: qsTr("Seul l’affichage suit l’écran : les exports, l’histogramme et les valeurs RVB restent en sRGB. " +
                   "Un profil décrit l’écran mais ne le calibre pas ; une sonde de calibration le mesure.")
    }

    FileDialog {
        id: profileDialog
        title: qsTr("Choisir le profil ICC de l’écran")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("Profils ICC (*.icc *.icm)")]
        onAccepted: if (root.display) root.message = root.display.chooseFile(selectedFile)
    }
}
