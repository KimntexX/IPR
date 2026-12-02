import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: root
    required property var preferences
    spacing: 12
    Label {
        text: qsTr("Affichage des panneaux")
        font.bold: true
        color: root.preferences.theme.text
    }
    Repeater {
        model: [
            { key: "showImageInfo", label: qsTr("Afficher les informations de l’image"),
              help: qsTr("Affiche les métadonnées et les marquages de la photo ouverte.") },
            { key: "showHistogram", label: qsTr("Afficher l’histogramme"),
              help: qsTr("Affiche la répartition des tons et des canaux de l’aperçu.") },
            { key: "showFilmstrip", label: qsTr("Afficher le ruban des images"),
              help: qsTr("Affiche les vignettes du dossier pour naviguer et sélectionner des photos.") },
            { key: "showHelpTips", label: qsTr("Afficher l’aide des commandes après 2 secondes de survol"),
              help: qsTr("Affiche une explication après deux secondes de souris immobile sur une commande.") }
        ]
        PreferenceCheckBox {
            required property var modelData
            Layout.fillWidth: true
            objectName: "preference_" + modelData.key
            HelpTip { text: modelData.help }
            text: modelData.label
            checked: root.preferences.layout[modelData.key]
            enabled: root.preferences.writable
            onClicked: root.preferences.setValue("layout/" + modelData.key, checked)
        }
    }
    Label {
        text: qsTr("Disposition et lisibilité")
        font.bold: true
        color: root.preferences.theme.text
    }
    Label {
        text: qsTr("Largeur du panneau Réglages (px)")
        color: root.preferences.theme.secondaryText
    }
    PreferenceSpinBox {
        HelpTip { text: qsTr("Élargit ou resserre le panneau des réglages à droite.") }
        objectName: "preference_settingsWidth"
        from: 260
        to: 360
        stepSize: 10
        value: root.preferences.layout.settingsWidth
        enabled: root.preferences.writable
        onValueModified: root.preferences.setValue("layout/settingsWidth", value)
    }
    Label {
        text: qsTr("Taille du texte des informations (px)")
        color: root.preferences.theme.secondaryText
    }
    PreferenceSpinBox {
        HelpTip { text: qsTr("Ajuste la taille du texte dans le panneau Informations.") }
        objectName: "preference_imageInfoFontSize"
        from: 10
        to: 20
        value: root.preferences.layout.imageInfoFontSize
        enabled: root.preferences.writable
        onValueModified: root.preferences.setValue("layout/imageInfoFontSize", value)
    }
}
