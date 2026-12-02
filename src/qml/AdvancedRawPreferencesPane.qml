import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: root
    required property var editor
    required property var preferences
    property var segmentation: null
    spacing: 12
    Label {
        Layout.fillWidth: true
        text: qsTr("Prototype RAW : Canon EOS R6 Mark III, balance des blancs du boîtier. Les autres réglages de bruit restent disponibles.")
        wrapMode: Text.WordWrap
        color: root.preferences.theme.secondaryText
    }
    Label {
        text: qsTr("Intelligence artificielle — débruitage RAW")
        font.bold: true
        color: root.preferences.theme.text
    }
    PreferenceCheckBox {
        HelpTip { text: qsTr("Rend le débruitage IA disponible dans les réglages des RAW pris en charge.") }
        objectName: "neuralDenoiseCheckBox"
        text: qsTr("Autoriser le débruitage IA (U-Net)")
        checked: root.preferences.value("neural/enabled") === true
        enabled: root.preferences.writable && !root.editor.busy
        onToggled: root.preferences.setValue("neural/enabled", checked)
    }
    Label {
        Layout.fillWidth: true
        visible: root.preferences.value("neural/enabled") === true
        text: root.editor.neuralDenoiseEngine === "DirectML"
            ? qsTr("Moteur : DirectML. L’autorisation ne traite aucune photo automatiquement.")
            : (root.editor.neuralDenoiseEngine === "CPU"
               ? qsTr("Moteur CPU : traitement lent, environ 50 s pour 24 Mpx sur la machine de référence.")
               : qsTr("Le moteur sera identifié après le premier traitement. Sans GPU, le traitement peut être long. Le modèle doit être installé."))
        wrapMode: Text.WordWrap
        color: root.preferences.theme.secondaryText
    }
    Label {
        text: qsTr("Intelligence artificielle — détection d’objets")
        font.bold: true
        color: root.preferences.theme.text
    }
    PreferenceCheckBox {
        HelpTip { text: qsTr("Rend disponibles l’affinage de masque et la sélection d’objet à l’aide du modèle.") }
        objectName: "segmentationCheckBox"
        text: qsTr("Autoriser la détection d’objets (IA)")
        checked: root.preferences.value("segmentation/enabled") === true
        enabled: root.preferences.writable
        onToggled: root.preferences.setValue("segmentation/enabled", checked)
    }
    Label {
        objectName: "segmentationStatusLabel"
        Layout.fillWidth: true
        visible: root.preferences.value("segmentation/enabled") === true
        text: {
            const service = root.segmentation
            if (!service) return qsTr("Service de détection indisponible dans cette fenêtre.")
            if (!service.available) return service.reason
            const notice = service.development ? service.reason + "\n" : ""
            if (service.engine === "DirectML")
                return notice + qsTr("Moteur : DirectML. L’autorisation n’analyse aucune photo automatiquement.")
            if (service.engine === "CPU")
                return notice + qsTr("Moteur CPU : environ 1 s par analyse de photo, puis quelques centièmes de seconde par geste.")
            return notice + qsTr("Le moteur sera identifié à la première analyse. Sans GPU, l’analyse est plus lente.")
        }
        wrapMode: Text.WordWrap
        color: root.preferences.theme.secondaryText
    }
    Label {
        text: qsTr("Calibration RAW — image ouverte")
        font.bold: true
        color: root.preferences.theme.text
    }
    Label {
        Layout.fillWidth: true
        text: root.editor.hasImage ? root.editor.imageDetails.name : qsTr("Aucune image ouverte")
        color: root.preferences.theme.secondaryText
        wrapMode: Text.WrapAnywhere
    }
    RawCalibrationModule {
        editor: root.editor
        textColor: root.preferences.theme.text
        secondaryTextColor: root.preferences.theme.secondaryText
    }
    PreferenceButton {
        HelpTip { text: qsTr("Rétablit les choix de profil et de calibration RAW de la photo.") }
        objectName: "resetRawDevelopmentButton"
        text: qsTr("Réinitialiser profil / calibration")
        Layout.fillWidth: true
        enabled: root.editor.rawImage && !root.editor.busy
        onClicked: root.editor.resetRawDevelopment()
    }
    Label {
        Layout.fillWidth: true
        text: qsTr("La calibration concerne uniquement l’image ouverte et son fichier .ipr. " +
                   "Le moteur active déjà la calibration par défaut sur les boîtiers compatibles. " +
                   "Ce contrôle ne change pas la valeur par défaut des prochaines images.")
        wrapMode: Text.WordWrap
        color: root.preferences.theme.secondaryText
        font.pixelSize: 11
    }
}
