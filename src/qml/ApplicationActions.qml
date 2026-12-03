import QtQuick
import QtQuick.Controls

Item {
    id: root
    required property var editor
    required property var settings
    property bool blocked: false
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
    signal openImageRequested()
    signal openFolderRequested()
    signal preferencesRequested()
    signal noiseQualificationRequested()
    signal resetRequested()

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
        text: qsTr("Interface et développement RAW…")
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
