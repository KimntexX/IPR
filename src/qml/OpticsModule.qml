import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: root
    required property var editor
    property color textColor: "#edf2f8"
    property color secondaryTextColor: "#d7dfeb"
    Layout.fillWidth: true
    Layout.minimumWidth: 0
    implicitWidth: 0
    spacing: 8

    BackendCheckBox {
        objectName: "lensCorrectionToggle"
        text: qsTr("Activer la correction de l’objectif")
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        backendChecked: root.editor.lensCorrectionEnabled
        enabled: root.editor.rawImage && !root.editor.busy
        onChangeRequested: (checked) => root.editor.setLensCorrectionEnabled(checked)
        contentItem: Text {
            text: parent.text
            color: root.textColor
            wrapMode: Text.WordWrap
            leftPadding: parent.indicator.width + parent.spacing
        }
        HelpTip { text: parent.ToolTip.text }
        ToolTip.text: qsTr("Corrige la distorsion et le vignettage lorsque le profil d’objectif contient ces données.")
    }
    BackendCheckBox {
        objectName: "chromaticAberrationToggle"
        text: qsTr("Supprimer l’aberration chromatique")
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        backendChecked: root.editor.chromaticAberrationEnabled
        enabled: root.editor.rawImage && !root.editor.busy
        onChangeRequested: (checked) => root.editor.setChromaticAberrationEnabled(checked)
        contentItem: Text {
            text: parent.text
            color: root.textColor
            wrapMode: Text.WordWrap
            leftPadding: parent.indicator.width + parent.spacing
        }
        HelpTip { text: parent.ToolTip.text }
        ToolTip.text: qsTr("Recalage latéral du rouge et du bleu selon le profil d’objectif. Ne traite pas les franges longitudinales.")
    }
    PreferenceButton {
        objectName: "searchLensProfileButton"
        Layout.fillWidth: true
        text: qsTr("Rechercher le profil de l’objectif")
        enabled: root.editor.rawImage && !root.editor.busy
        onClicked: root.editor.searchLensProfile()
        HelpTip { text: qsTr("Cherche à nouveau le profil de cette photo dans la source choisie sous Préférences > Objectifs.") }
    }
    SectionNote {
        objectName: "opticalDevelopmentStatusLabel"
        text: root.editor.opticalDevelopmentStatus
        wrapMode: Text.WrapAnywhere
    }
}
