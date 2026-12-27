import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: root
    required property var editor
    required property var preferences
    property var segmentation: null
    spacing: 12
    // The titles of the parts in bold; their selectors and notes one tab (24 px) further.
    Label {
        Layout.fillWidth: true
        text: qsTr("Le débruitage IA travaille sur un RAW compatible avec la balance des blancs du boîtier.")
        wrapMode: Text.WordWrap
        color: root.preferences.theme.secondaryText
    }
    Label {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        text: qsTr("Intelligence artificielle — débruitage RAW")
        font.bold: true
        color: root.preferences.theme.text
    }
    PreferenceCheckBox {
        Layout.fillWidth: true
        Layout.leftMargin: 24
        HelpTip { text: qsTr("Rend le débruitage IA disponible dans les réglages des RAW pris en charge.") }
        objectName: "neuralDenoiseCheckBox"
        text: qsTr("Autoriser le débruitage IA (U-Net)")
        checked: root.preferences.value("neural/enabled") === true
        enabled: root.preferences.writable && !root.editor.busy
        onToggled: root.preferences.setValue("neural/enabled", checked)
    }
    Label {
        Layout.leftMargin: 24
        Layout.fillWidth: true
        visible: root.preferences.value("neural/enabled") === true
        text: root.editor.neuralDenoiseEngine === "DirectML"
            ? qsTr("Le débruitage utilise DirectML. Activez-le dans Réduction du bruit sur la photo à traiter.")
            : (root.editor.neuralDenoiseEngine === "CPU"
               ? qsTr("Le débruitage utilise le processeur. Sur la machine de référence, une image de 24 Mpx prend environ 50 s.")
               : qsTr("Installez le modèle pour débruiter une photo. Le panneau indique le moteur utilisé après le premier traitement."))
        wrapMode: Text.WordWrap
        color: root.preferences.theme.secondaryText
    }
    Label {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        text: qsTr("Intelligence artificielle — détection d’objets")
        font.bold: true
        color: root.preferences.theme.text
    }
    PreferenceCheckBox {
        Layout.fillWidth: true
        Layout.leftMargin: 24
        HelpTip { text: qsTr("Rend disponibles l’affinage de masque et la sélection d’objet à l’aide du modèle.") }
        objectName: "segmentationCheckBox"
        text: qsTr("Autoriser la détection d’objets (IA)")
        checked: root.preferences.value("segmentation/enabled") === true
        enabled: root.preferences.writable
        onToggled: root.preferences.setValue("segmentation/enabled", checked)
    }
    Label {
        Layout.leftMargin: 24
        objectName: "segmentationStatusLabel"
        Layout.fillWidth: true
        visible: root.preferences.value("segmentation/enabled") === true
        text: {
            const service = root.segmentation
            if (!service) return qsTr("La détection d’objets est indisponible dans cette fenêtre.")
            if (!service.available) return service.reason
            const notice = service.development ? service.reason + "\n" : ""
            if (service.engine === "DirectML")
                return notice + qsTr("La détection utilise DirectML. Elle démarre quand vous choisissez Objet (IA) ou Affiner.")
            if (service.engine === "CPU")
                return notice + qsTr("La détection utilise le processeur. Le premier calcul peut prendre plus de temps que les clics suivants.")
            return notice + qsTr("Le moteur sera identifié à la première analyse. Sans GPU, l’analyse est plus lente.")
        }
        wrapMode: Text.WordWrap
        color: root.preferences.theme.secondaryText
    }
    Label {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        text: qsTr("Calibration RAW — image ouverte")
        font.bold: true
        color: root.preferences.theme.text
    }
    Label {
        Layout.leftMargin: 24
        Layout.fillWidth: true
        text: root.editor.hasImage ? root.editor.imageDetails.name : qsTr("Aucune image ouverte")
        color: root.preferences.theme.secondaryText
        wrapMode: Text.WrapAnywhere
    }
    RawCalibrationModule {
        Layout.leftMargin: 24
        editor: root.editor
        textColor: root.preferences.theme.text
        secondaryTextColor: root.preferences.theme.secondaryText
    }
    PreferenceButton {
        Layout.leftMargin: 24
        HelpTip { text: qsTr("Rétablit les choix de profil et de calibration RAW de la photo.") }
        objectName: "resetRawDevelopmentButton"
        text: qsTr("Réinitialiser profil / calibration")
        Layout.fillWidth: true
        enabled: root.editor.rawImage && !root.editor.busy
        onClicked: root.editor.resetRawDevelopment()
    }
    Label {
        Layout.leftMargin: 24
        Layout.fillWidth: true
        text: qsTr("La calibration concerne uniquement l’image ouverte et son fichier .ipr. " +
                   "Le moteur active déjà la calibration par défaut sur les boîtiers compatibles. " +
                   "Ce contrôle ne change pas la valeur par défaut des prochaines images.")
        wrapMode: Text.WordWrap
        color: root.preferences.theme.secondaryText
    }
}
