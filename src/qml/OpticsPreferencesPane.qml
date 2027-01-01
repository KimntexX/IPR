import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Where the lens corrections come from, and the installation of the sources that are missing.
ColumnLayout {
    id: root
    required property var preferences
    property var service: null
    readonly property bool working: service !== null && service.task !== ""
    spacing: 12
    onVisibleChanged: if (visible && service) service.refresh()
    // The titles of the parts in bold; their selectors and notes one tab (24 px) further.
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

    Title { text: qsTr("Source des corrections d’objectif") }
    PreferenceComboBox {
        HelpTip { text: qsTr("Choisit la base où IPR cherche le profil d’un objectif.") }
        objectName: "lensSourceSelector"
        Layout.leftMargin: 24
        Layout.fillWidth: true
        model: [{ value: "auto", label: qsTr("Automatique : Adobe, puis Lensfun") },
                { value: "adobe", label: qsTr("Profils d’Adobe") },
                { value: "lensfun", label: qsTr("Lensfun (base libre)") }]
        textRole: "label"
        currentIndex: {
            const chosen = String(root.preferences.value("lens/source"))
            for (let index = 0; index < model.length; ++index)
                if (model[index].value === chosen) return index
            return 0
        }
        enabled: root.preferences.writable
        onActivated: function(index) { root.preferences.setValue("lens/source", model[index].value) }
    }
    Note {
        text: qsTr("Ce choix vaut pour les photos que vous ouvrez pour la première fois. Une photo déjà ouverte garde son profil ; " +
                   "pour le changer, utilisez Rechercher le profil de l’objectif dans le panneau Corrections optiques.")
    }
    Note { text: qsTr("IPR ne lit pas encore les corrections que certains boîtiers inscrivent dans leurs RAW.") }

    Title { text: qsTr("Profils d’Adobe") }
    Note {
        objectName: "adobeLensStatus"
        text: !root.service ? qsTr("L’installation des profils est indisponible dans cette fenêtre.")
            : root.service.adobeInstalled
              ? qsTr("Installés. IPR utilise les profils de Lightroom, de Camera Raw ou de DNG Converter présents sur cet ordinateur.")
              : qsTr("Non installés. Adobe DNG Converter est gratuit et contient ces profils.")
    }
    PreferenceButton {
        HelpTip { text: qsTr("Installe Adobe DNG Converter ou ouvre la page où le télécharger.") }
        objectName: "installAdobeButton"
        Layout.leftMargin: 24
        Layout.fillWidth: true
        visible: root.service !== null && !root.service.adobeInstalled
        enabled: !root.working
        text: root.service && root.service.adobeInstallable ? qsTr("Télécharger et installer DNG Converter")
                                                            : qsTr("Ouvrir la page de téléchargement de DNG Converter")
        onClicked: root.service.installAdobe()
    }
    PreferenceButton {
        HelpTip { text: qsTr("Ouvre la page d’Adobe dans le navigateur.") }
        objectName: "adobePageButton"
        Layout.leftMargin: 24
        Layout.fillWidth: true
        visible: root.service !== null && !root.service.adobeInstalled && root.service.adobeInstallable
        text: qsTr("Voir la page d’Adobe")
        onClicked: root.service.openAdobePage()
    }
    Note {
        visible: root.working && root.service.task === "adobe"
        text: qsTr("L’installation se poursuit dans sa propre fenêtre. Lisez les conditions d’Adobe et répondez-y dans cette fenêtre.")
    }

    Title { text: qsTr("Lensfun") }
    Note {
        objectName: "lensfunStatus"
        text: !root.service ? qsTr("L’installation des profils est indisponible dans cette fenêtre.")
            : root.service.lensfunOutdated ? qsTr("Installée. Une version plus récente est disponible (%1).").arg(root.service.lensfunDate)
            : root.service.lensfunWithIpr ? qsTr("Installée avec IPR, pour les marques choisies à l’installation (version du %1).").arg(root.service.lensfunDate)
            : root.service.lensfunInstalled ? qsTr("Installée (version du %1).").arg(root.service.lensfunDate)
            : qsTr("Non installée. Base libre mesurée par des photographes : %1 Mo à télécharger depuis GitHub.")
                  .arg(root.service.lensfunMegabytes.toLocaleString(Qt.locale(), "f", 1))
    }
    PreferenceButton {
        HelpTip { text: qsTr("Télécharge la base Lensfun, la vérifie et l’installe pour votre compte.") }
        objectName: "installLensfunButton"
        Layout.leftMargin: 24
        Layout.fillWidth: true
        visible: root.service !== null && (!root.service.lensfunInstalled || root.service.lensfunOutdated
                                           || root.service.lensfunWithIpr)
                 && root.service.task !== "lensfun"
        enabled: !root.working
        text: !root.service ? "" : root.service.lensfunOutdated ? qsTr("Mettre à jour Lensfun")
            : root.service.lensfunWithIpr ? qsTr("Télécharger toute la base Lensfun")
            : qsTr("Télécharger et installer Lensfun")
        onClicked: root.service.installLensfun()
    }
    RowLayout {
        Layout.leftMargin: 24
        Layout.fillWidth: true
        visible: root.working && root.service.task === "lensfun"
        ProgressBar {
            objectName: "lensfunProgress"
            Layout.fillWidth: true
            value: root.service ? root.service.progress : 0
        }
        PreferenceButton {
            HelpTip { text: qsTr("Arrête le téléchargement ; rien n’est installé.") }
            objectName: "cancelLensfunButton"
            text: qsTr("Annuler")
            onClicked: root.service.cancel()
        }
    }
    Note {
        visible: root.service !== null
        text: root.service ? root.service.lensfunNotice : ""
        font.pixelSize: 11
        wrapMode: Text.Wrap
    }
    Label {
        objectName: "lensSourceMessage"
        Layout.fillWidth: true
        visible: root.service !== null && root.service.message !== ""
        text: root.service ? root.service.message : ""
        wrapMode: Text.WordWrap
        color: root.preferences.theme.text
    }
}
