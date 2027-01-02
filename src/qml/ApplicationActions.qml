import QtQuick
import QtQuick.Controls

Item {
    id: root
    required property var editor
    required property var settings
    property bool blocked: false
    property bool exportAvailable: false
    // The shortcut of each command, from the preferences (Preferences > Shortcuts); Qt maps Ctrl
    // to the Command key on macOS.
    readonly property var keys: typeof uiPreferences !== "undefined" && uiPreferences ? uiPreferences.shortcuts : ({})
    readonly property var preferences: typeof uiPreferences !== "undefined" ? uiPreferences : null
    readonly property bool photoReady: editor.hasImage && !editor.busy && !editor.embeddedPreview && !blocked
    // File operations are supplied by the engine, never emulated in QML.
    readonly property bool duplicationAvailable: typeof editor.duplicateCurrentImage === "function"
    property alias openImageAction: openImage
    property alias openFolderAction: openFolder
    property alias saveAction: save
    property alias exportAction: exportPhoto
    property alias exportSelectionAction: exportSelection
    property alias sendPhotoAction: sendPhoto
    property alias sendSelectionAction: sendSelection
    property alias openFromDriveAction: openFromDrive
    property alias manageDrivesAction: manageDrives
    property alias manageSignaturesAction: manageSignatures
    property alias managePresetsAction: managePresets
    property alias newCarouselAction: newCarousel
    property alias openCarouselAction: openCarousel
    property alias duplicateAction: duplicate
    property alias resetAction: reset
    property alias undoAction: undo
    property alias redoAction: redo
    property alias copyAction: copyEdits
    property alias pasteAction: pasteEdits
    property alias applySelectionAction: applySelection
    property alias preferencesAction: preferences
    property alias noiseQualificationAction: noiseQualification
    property alias quitAction: quit
    property alias showImageInfoAction: showImageInfo
    property alias showHistogramAction: showHistogram
    property alias showFilmstripAction: showFilmstrip
    property alias previousImageAction: previousImage
    property alias nextImageAction: nextImage
    property alias aboutAction: about
    property alias reportProblemAction: reportProblem
    property alias openLogFolderAction: openLogFolder
    // The rating actions, from no star to five.
    readonly property var ratingActions: [rating0, rating1, rating2, rating3, rating4, rating5]
    // Whether the folder has a photo before and after the open one (from the navigation).
    property bool hasPreviousImage: false
    property bool hasNextImage: false
    // A focused slider, spin box or text field keeps the arrows and digits it edits.
    readonly property bool editingFocus: {
        const item = Window.activeFocusItem
        return !!item && (item.cursorPosition !== undefined || item.stepSize !== undefined)
    }
    // Culling (#91): moving and rating stay possible while a photo develops.
    readonly property bool photoKeysReady: editor.hasImage && !blocked && !editingFocus
    signal sendPhotoRequested()
    signal sendSelectionRequested()
    signal manageDrivesRequested()
    signal manageSignaturesRequested()
    signal managePresetsRequested()
    signal newCarouselRequested()
    signal openCarouselRequested()
    signal openImageRequested()
    signal openFolderRequested()
    signal preferencesRequested()
    signal noiseQualificationRequested()
    signal resetRequested()
    signal previousImageRequested()
    signal nextImageRequested()
    signal aboutRequested()

    Action {
        id: openImage
        readonly property string helpText: qsTr("Parcourt les fichiers pour ouvrir une photo.")
        objectName: "openImageAction"
        shortcut: root.keys.openImage || ""
        text: qsTr("Ouvrir une image…")
        enabled: !root.blocked
        onTriggered: root.openImageRequested()
    }
    Action {
        id: openFolder
        readonly property string helpText: qsTr("Charge les vignettes d’un dossier pour parcourir ses photos.")
        objectName: "openFolderAction"
        shortcut: root.keys.openFolder || ""
        text: qsTr("Ouvrir un dossier…")
        enabled: !root.blocked
        onTriggered: root.openFolderRequested()
    }
    Action {
        id: save
        readonly property string helpText: qsTr("Enregistre les réglages associés à la photo ouverte.")
        objectName: "saveAdjustmentsAction"
        shortcut: root.keys.save || ""
        text: qsTr("Enregistrer les réglages")
        enabled: root.photoReady
        onTriggered: root.editor.saveCurrentAdjustments()
    }
    Action {
        id: exportPhoto
        readonly property string helpText: qsTr("Crée un fichier image avec les retouches de la photo ouverte.")
        objectName: "exportImageAction"
        shortcut: root.keys.export || ""
        text: qsTr("Exporter…")
        enabled: root.photoReady
        onTriggered: root.settings.openExportDialog()
    }
    Action {
        id: exportSelection
        readonly property string helpText: qsTr("Crée un fichier exporté pour chaque photo sélectionnée.")
        objectName: "exportSelectionAction"
        shortcut: root.keys.exportSelection || ""
        text: qsTr("Exporter la sélection (%1)…").arg(root.editor.selectedImageCount)
        enabled: root.editor.selectedImageCount > 0 && !root.editor.batchExporting
                 && !root.editor.batchApplying && !root.blocked
        onTriggered: root.settings.openBatchExportDialog()
    }
    Action {
        id: sendPhoto
        objectName: "sendPhotoAction"
        readonly property string helpText: qsTr("Prépare un JPEG de la photo ouverte, puis demande où l’envoyer.")
        shortcut: root.keys.sendPhoto || ""
        text: qsTr("Envoyer vers un drive…")
        enabled: root.exportAvailable && root.photoReady && !root.editor.batchExporting
        onTriggered: root.sendPhotoRequested()
    }
    Action {
        id: sendSelection
        objectName: "sendSelectionAction"
        readonly property string helpText: qsTr("Envoie un JPEG par photo sélectionnée, dans le dossier confirmé.")
        shortcut: root.keys.sendSelection || ""
        text: qsTr("Envoyer la sélection vers un drive…")
        enabled: root.exportAvailable && root.editor.selectedImageCount > 0 && !root.editor.busy
                 && !root.editor.batchExporting && !root.editor.batchApplying && !root.blocked
        onTriggered: root.sendSelectionRequested()
    }
    // Opening a photo stored on a drive is not offered yet: the command shows where it will be.
    Action {
        id: openFromDrive
        objectName: "openFromDriveAction"
        readonly property string helpText: qsTr("Ouvrira une photo stockée sur un drive connecté. Pas encore disponible.")
        text: qsTr("Ouvrir depuis un drive…")
        enabled: false
    }
    Action {
        id: manageDrives
        objectName: "manageDrivesAction"
        readonly property string helpText: qsTr("Connecte, remplace ou retire les comptes des drives utilisés par IPR.")
        text: qsTr("Gérer les drives…")
        enabled: root.exportAvailable && !root.blocked
        onTriggered: root.manageDrivesRequested()
    }
    Action {
        id: newCarousel
        objectName: "newCarouselAction"
        readonly property string helpText: qsTr("Ouvre un carrousel Instagram ou TikTok vide, dans une fenêtre à part ; ajoutez-y les photos depuis son ruban.")
        shortcut: root.keys.newCarousel || ""
        text: qsTr("Nouveau carrousel…")
        enabled: !root.blocked
        onTriggered: root.newCarouselRequested()
    }
    Action {
        id: openCarousel
        objectName: "openCarouselAction"
        readonly property string helpText: qsTr("Ouvre un carrousel enregistré pour le reprendre ou l’exporter de nouveau.")
        shortcut: root.keys.openCarousel || ""
        text: qsTr("Ouvrir un carrousel…")
        enabled: !root.blocked
        onTriggered: root.openCarouselRequested()
    }
    Action {
        id: manageSignatures
        objectName: "manageSignaturesAction"
        readonly property string helpText: qsTr("Crée et règle vos signatures, et choisit celle écrite sur chaque export.")
        shortcut: root.keys.manageSignatures || ""
        text: qsTr("Signatures…")
        enabled: !root.blocked
        onTriggered: root.manageSignaturesRequested()
    }
    Action {
        id: managePresets
        objectName: "managePresetsAction"
        readonly property string helpText: qsTr("Renomme, met à jour, importe, exporte ou supprime vos préréglages de développement.")
        text: qsTr("Préréglages…")
        enabled: !root.blocked
        onTriggered: root.managePresetsRequested()
    }
    Action {
        id: duplicate
        readonly property string helpText: qsTr("Crée une copie du fichier source et de ses réglages.")
        objectName: "duplicateImageAction"
        shortcut: root.keys.duplicate || ""
        text: qsTr("Dupliquer le fichier et ses réglages")
        enabled: root.photoReady && root.duplicationAvailable
        onTriggered: root.editor.duplicateCurrentImage()
    }
    Action {
        id: undo
        readonly property string helpText: qsTr("Annule le dernier changement de réglage.")
        objectName: "undoAction"
        shortcut: root.keys.undo || ""
        text: qsTr("Annuler")
        enabled: root.editor.canUndo && !root.blocked
        onTriggered: root.editor.undo()
    }
    Action {
        id: redo
        readonly property string helpText: qsTr("Rétablit le changement de réglage annulé.")
        objectName: "redoAction"
        shortcut: root.keys.redo || ""
        text: qsTr("Rétablir")
        enabled: root.editor.canRedo && !root.blocked
        onTriggered: root.editor.redo()
    }
    // Ctrl+Y redoes too, as on Windows, while no command holds it.
    Shortcut {
        sequence: "Ctrl+Y"
        enabled: redo.enabled && Object.values(root.keys).indexOf("Ctrl+Y") < 0
        onActivated: redo.trigger()
    }
    Action {
        id: copyEdits
        readonly property string helpText: qsTr("Met les réglages de cette photo en mémoire pour les coller sur une autre.")
        objectName: "copyAdjustmentsAction"
        shortcut: root.keys.copySettings || ""
        text: qsTr("Copier les paramètres")
        enabled: root.photoReady
        onTriggered: root.editor.copyAdjustments()
    }
    Action {
        id: pasteEdits
        readonly property string helpText: qsTr("Applique à cette photo les réglages copiés.")
        objectName: "pasteAdjustmentsAction"
        shortcut: root.keys.pasteSettings || ""
        text: qsTr("Coller les paramètres")
        enabled: root.photoReady && root.editor.hasCopiedAdjustments
        onTriggered: root.editor.pasteAdjustments()
    }
    Action {
        id: applySelection
        readonly property string helpText: qsTr("Applique les réglages de la photo ouverte aux photos sélectionnées.")
        objectName: "applySelectionAction"
        shortcut: root.keys.applyToSelection || ""
        text: qsTr("Appliquer les réglages de l'image ouverte à la sélection (%1)").arg(root.editor.selectedImageCount)
        enabled: root.photoReady && root.editor.selectedImageCount > 0
                 && !root.editor.batchApplying && !root.editor.batchExporting
        onTriggered: root.editor.applyAdjustmentsToSelection()
    }
    Action {
        id: reset
        readonly property string helpText: qsTr("Propose de rétablir les réglages d’origine de la photo.")
        objectName: "resetAdjustmentsAction"
        shortcut: root.keys.resetEdits || ""
        text: qsTr("Réinitialiser les retouches…")
        enabled: root.photoReady
        onTriggered: root.resetRequested()
    }
    Action {
        id: preferences
        readonly property string helpText: qsTr("Ouvre les préférences d’interface, d’apparence et de développement RAW.")
        objectName: "preferencesAction"
        shortcut: root.keys.preferences || ""
        text: qsTr("Préférences…")
        enabled: !root.blocked
        onTriggered: root.preferencesRequested()
    }
    Action {
        id: noiseQualification
        readonly property string helpText: qsTr("Ouvre l’assistant pour mesurer le bruit d’un boîtier à partir de RAW.")
        objectName: "noiseQualificationAction"
        shortcut: root.keys.noiseQualification || ""
        text: qsTr("Qualifier le bruit d'un boîtier…")
        enabled: !root.blocked
        onTriggered: root.noiseQualificationRequested()
    }
    Action {
        id: quit
        readonly property string helpText: qsTr("Ferme l’application.")
        objectName: "quitAction"
        shortcut: root.keys.quit || ""
        text: qsTr("Quitter")
        enabled: !root.blocked
        onTriggered: Qt.quit()
    }
    Action {
        id: previousImage
        readonly property string helpText: qsTr("Ouvre la photo qui précède dans le dossier.")
        objectName: "previousImageAction"
        shortcut: root.keys.previousImage || ""
        text: qsTr("Photo précédente")
        enabled: root.photoKeysReady && root.hasPreviousImage
        onTriggered: root.previousImageRequested()
    }
    Action {
        id: nextImage
        readonly property string helpText: qsTr("Ouvre la photo qui suit dans le dossier.")
        objectName: "nextImageAction"
        shortcut: root.keys.nextImage || ""
        text: qsTr("Photo suivante")
        enabled: root.photoKeysReady && root.hasNextImage
        onTriggered: root.nextImageRequested()
    }
    // The note of the open photo, from no star to five.
    component RatingAction: Action {
        required property int stars
        readonly property string helpText: stars === 0 ? qsTr("Retire la note de la photo.")
                                                       : qsTr("Donne %n étoile(s) à la photo.", "", stars)
        objectName: "rating" + stars + "Action"
        shortcut: root.keys["rating" + stars] || ""
        text: stars === 0 ? qsTr("Sans note") : qsTr("%n étoile(s)", "", stars)
        checkable: true
        checked: root.editor.imageRating === stars
        enabled: root.photoKeysReady
        onTriggered: {
            root.editor.setImageRating(stars)
            checked = Qt.binding(() => root.editor.imageRating === stars)
        }
    }
    RatingAction { id: rating0; stars: 0 }
    RatingAction { id: rating1; stars: 1 }
    RatingAction { id: rating2; stars: 2 }
    RatingAction { id: rating3; stars: 3 }
    RatingAction { id: rating4; stars: 4 }
    RatingAction { id: rating5; stars: 5 }
    Action {
        id: about
        readonly property string helpText: qsTr("Affiche la version d’IPR, sa licence et celles des composants livrés.")
        objectName: "aboutAction"
        shortcut: root.keys.about || ""
        text: qsTr("À propos d’IPR…")
        enabled: !root.blocked
        onTriggered: root.aboutRequested()
    }
    Action {
        id: reportProblem
        readonly property string helpText: qsTr("Ouvre le formulaire de signalement du site d’IPR dans le navigateur.")
        objectName: "reportProblemAction"
        shortcut: root.keys.reportProblem || ""
        text: qsTr("Signaler un problème…")
        enabled: !root.blocked
        // The site's form, in the language of the interface; the site turns a report into an issue.
        onTriggered: if (typeof appInfo !== "undefined" && appInfo) Qt.openUrlExternally(appInfo.reportPage(Qt.locale().name))
    }
    Action {
        id: openLogFolder
        // The folder of the log (#97); empty when the log is off or the host provides none.
        readonly property string folder: typeof appInfo !== "undefined" && appInfo ? appInfo.logFolder.toString() : ""
        readonly property string helpText: qsTr("Ouvre le dossier où IPR note le détail des erreurs. Rien n’est envoyé : joignez ce fichier à un signalement si vous le souhaitez.")
        objectName: "openLogFolderAction"
        text: qsTr("Ouvrir le dossier du journal")
        enabled: folder !== "" && !root.blocked
        onTriggered: Qt.openUrlExternally(folder)
    }
    // The panels of the Display menu.
    component PanelAction: Action {
        required property string key
        checkable: true
        shortcut: root.keys[key] || ""
        checked: root.preferences ? root.preferences.layout[key] === true : false
        enabled: root.preferences !== null && root.preferences.writable && !root.blocked
        onTriggered: root.preferences.setValue("layout/" + key, checked)
    }
    PanelAction {
        id: showImageInfo
        objectName: "showImageInfoAction"
        key: "showImageInfo"
        text: qsTr("Informations de l'image")
    }
    PanelAction {
        id: showHistogram
        objectName: "showHistogramAction"
        key: "showHistogram"
        text: qsTr("Histogramme")
    }
    PanelAction {
        id: showFilmstrip
        objectName: "showFilmstripAction"
        key: "showFilmstrip"
        text: qsTr("Ruban des vignettes")
    }
}
