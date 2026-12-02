import QtQuick
import QtQuick.Controls

Item {
    id: root
    required property var editor
    required property var settings
    property bool blocked: false
    // Qt maps Ctrl to the physical Command key on macOS; Meta would mean Control.
    readonly property string commandModifier: "Ctrl"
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
    signal openImageRequested()
    signal openFolderRequested()
    signal preferencesRequested()
    signal noiseQualificationRequested()
    signal resetRequested()

    Action {
        id: openImage
        readonly property string helpText: qsTr("Parcourt les fichiers pour ouvrir une photo.")
        objectName: "openImageAction"
        text: qsTr("Ouvrir une image…")
        shortcut: StandardKey.Open
        enabled: !root.blocked
        onTriggered: root.openImageRequested()
    }
    Action {
        id: openFolder
        readonly property string helpText: qsTr("Charge les vignettes d’un dossier pour parcourir ses photos.")
        objectName: "openFolderAction"
        text: qsTr("Ouvrir un dossier…")
        shortcut: root.commandModifier + "+Shift+O"
        enabled: !root.blocked
        onTriggered: root.openFolderRequested()
    }
    Action {
        id: save
        readonly property string helpText: qsTr("Enregistre les réglages associés à la photo ouverte.")
        objectName: "saveAdjustmentsAction"
        text: qsTr("Enregistrer les réglages")
        shortcut: StandardKey.Save
        enabled: root.photoReady
        onTriggered: root.editor.saveCurrentAdjustments()
    }
    Action {
        id: exportPhoto
        readonly property string helpText: qsTr("Crée un fichier image avec les retouches de la photo ouverte.")
        objectName: "exportImageAction"
        text: qsTr("Exporter…")
        shortcut: root.commandModifier + "+E"
        enabled: root.photoReady
        onTriggered: root.settings.openExportDialog()
    }
    Action {
        id: exportSelection
        readonly property string helpText: qsTr("Crée un fichier exporté pour chaque photo sélectionnée.")
        objectName: "exportSelectionAction"
        text: qsTr("Exporter la sélection (%1)…").arg(root.editor.selectedImageCount)
        enabled: root.editor.selectedImageCount > 0 && !root.editor.batchExporting
                 && !root.editor.batchApplying && !root.blocked
        onTriggered: root.settings.openBatchExportDialog()
    }
    Action {
        id: duplicate
        readonly property string helpText: qsTr("Crée une copie du fichier source et de ses réglages.")
        objectName: "duplicateImageAction"
        text: qsTr("Dupliquer le fichier et ses réglages")
        shortcut: root.commandModifier + "+D"
        enabled: root.photoReady && root.duplicationAvailable
        onTriggered: root.editor.duplicateCurrentImage()
    }
    Action {
        id: undo
        readonly property string helpText: qsTr("Annule le dernier changement de réglage.")
        objectName: "undoAction"
        text: qsTr("Annuler")
        shortcut: StandardKey.Undo
        enabled: root.editor.canUndo && !root.blocked
        onTriggered: root.editor.undo()
    }
    Action {
        id: redo
        readonly property string helpText: qsTr("Rétablit le changement de réglage annulé.")
        objectName: "redoAction"
        text: qsTr("Rétablir")
        shortcut: root.commandModifier + "+Shift+Z"
        enabled: root.editor.canRedo && !root.blocked
        onTriggered: root.editor.redo()
    }
    Shortcut {
        sequence: root.commandModifier + "+Y"
        enabled: redo.enabled
        onActivated: redo.trigger()
    }
    Action {
        id: copyEdits
        readonly property string helpText: qsTr("Met les réglages de cette photo en mémoire pour les coller sur une autre.")
        objectName: "copyAdjustmentsAction"
        text: qsTr("Copier les paramètres")
        shortcut: root.commandModifier + "+Shift+C"
        enabled: root.photoReady
        onTriggered: root.editor.copyAdjustments()
    }
    Action {
        id: pasteEdits
        readonly property string helpText: qsTr("Applique à cette photo les réglages copiés.")
        objectName: "pasteAdjustmentsAction"
        text: qsTr("Coller les paramètres")
        shortcut: root.commandModifier + "+Shift+V"
        enabled: root.photoReady && root.editor.hasCopiedAdjustments
        onTriggered: root.editor.pasteAdjustments()
    }
    Action {
        id: applySelection
        readonly property string helpText: qsTr("Applique les réglages de la photo ouverte aux photos sélectionnées.")
        objectName: "applySelectionAction"
        text: qsTr("Appliquer les réglages de l'image ouverte à la sélection (%1)").arg(root.editor.selectedImageCount)
        enabled: root.photoReady && root.editor.selectedImageCount > 0
                 && !root.editor.batchApplying && !root.editor.batchExporting
        onTriggered: root.editor.applyAdjustmentsToSelection()
    }
    Action {
        id: reset
        readonly property string helpText: qsTr("Propose de rétablir les réglages d’origine de la photo.")
        objectName: "resetAdjustmentsAction"
        text: qsTr("Réinitialiser les retouches…")
        shortcut: root.commandModifier + "+Shift+R"
        enabled: root.photoReady
        onTriggered: root.resetRequested()
    }
    Action {
        id: preferences
        readonly property string helpText: qsTr("Ouvre les préférences d’interface, d’apparence et de développement RAW.")
        objectName: "preferencesAction"
        text: qsTr("Interface et développement RAW…")
        shortcut: root.commandModifier + "+,"
        enabled: !root.blocked
        onTriggered: root.preferencesRequested()
    }
    Action {
        id: noiseQualification
        objectName: "noiseQualificationAction"
        text: qsTr("Qualifier le bruit d'un boîtier…")
        enabled: !root.blocked
        onTriggered: root.noiseQualificationRequested()
    }
    Action {
        id: quit
        readonly property string helpText: qsTr("Ferme l’application.")
        objectName: "quitAction"
        text: qsTr("Quitter")
        shortcut: root.commandModifier + "+Q"
        enabled: !root.blocked
        onTriggered: Qt.quit()
    }
}
