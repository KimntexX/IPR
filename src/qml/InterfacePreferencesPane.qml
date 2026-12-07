import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: root
    required property var preferences
    spacing: 12
    // The titles of the parts in bold; their selectors and notes one tab (24 px) further.
    Label {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        text: qsTr("Langue")
        font.bold: true
        color: root.preferences.theme.text
    }
    PreferenceComboBox {
        HelpTip { text: qsTr("Change la langue de l’interface ou suit celle de l’ordinateur.") }
        Layout.leftMargin: 24
        objectName: "preference_language"
        Layout.fillWidth: true
        // The languages are named in their own language.
        model: [{ value: "system", label: qsTr("Langue de l’ordinateur") },
                { value: "fr", label: "Français" }, // i18n: autonym
                { value: "en", label: "English" }] // i18n: autonym
        textRole: "label"
        currentIndex: {
            const chosen = String(root.preferences.value("interface/language"))
            for (let index = 0; index < model.length; ++index)
                if (model[index].value === chosen) return index
            return 0
        }
        enabled: root.preferences.writable
        onActivated: function(index) { root.preferences.setValue("interface/language", model[index].value) }
    }
    Label {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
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
            Layout.leftMargin: 24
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
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        text: qsTr("Disposition et lisibilité")
        font.bold: true
        color: root.preferences.theme.text
    }
    Label {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        Layout.leftMargin: 24
        text: qsTr("Largeur du panneau Réglages (px)")
        color: root.preferences.theme.secondaryText
    }
    PreferenceSpinBox {
        Layout.leftMargin: 24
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
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        Layout.leftMargin: 24
        text: qsTr("Taille du texte des informations (px)")
        color: root.preferences.theme.secondaryText
    }
    PreferenceSpinBox {
        Layout.leftMargin: 24
        HelpTip { text: qsTr("Ajuste la taille du texte dans le panneau Informations.") }
        objectName: "preference_imageInfoFontSize"
        from: 10
        to: 20
        value: root.preferences.layout.imageInfoFontSize
        enabled: root.preferences.writable
        onValueModified: root.preferences.setValue("layout/imageInfoFontSize", value)
    }
    Label {
        Layout.fillWidth: true
        Layout.leftMargin: 24
        wrapMode: Text.WordWrap
        text: qsTr("Taille maximale du cache distant (Mio)")
        color: root.preferences.theme.secondaryText
    }
    PreferenceSpinBox {
        Layout.leftMargin: 24
        from: 256
        to: 32768
        stepSize: 256
        value: Number(root.preferences.value("remote/cacheMiB")) || 2048
        enabled: root.preferences.writable
        onValueModified: root.preferences.setValue("remote/cacheMiB", value)
        HelpTip { text: qsTr("Limite l’espace réservé aux photos téléchargées et à leurs vignettes. Les retouches locales sont conservées.") }
    }
}
