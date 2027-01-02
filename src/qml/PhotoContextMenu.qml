import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic

AppMenu {
    id: root
    width: Math.min(440, parent && parent.Window.window ? parent.Window.window.width - 24 : 440)
    required property var actions
    required property var editor
    property string targetName: ""
    property url targetUrl
    property string targetKey: ""
    property string currentImageKey: ""
    // Where the menu opened: a thumbnail of the strip, or the open image.
    property bool onThumbnail: false
    // The presets offered (PresetLibrary), none when the window has no library.
    property var presets: null
    signal presetCreateRequested()
    readonly property bool currentPhoto: editor.hasImage && targetKey === currentImageKey
    readonly property bool hasTarget: targetUrl.toString().length > 0
    signal sendTargetRequested(url target)
    // The photos a signature command acts on: the selection, otherwise the photo of this menu.
    signal signatureRequested(var files)
    // The photos of a new carousel: the selection, otherwise the photo of this menu.
    signal carouselRequested(var files)
    readonly property int selectionCount: editor.selectedImageCount
    // A right click on a thumbnail of the selection acts on the whole selection; on another
    // thumbnail or on the open image, on that photo alone.
    readonly property bool onSelection: onThumbnail && hasTarget && selectionCount > 1
                                        && editor.isImageSelected(targetUrl)
    // The photos the signature and carousel commands act on.
    readonly property var targetFiles: onSelection ? editor.selectedImageUrls
                                       : (targetKey.length > 0 ? [targetKey] : [])
    readonly property bool signatureAvailable: targetFiles.length > 0 && !actions.blocked
                                               && !editor.batchExporting && !editor.batchApplying
    function openFor(item, x, y) { popup(item, x, y) }
    ActionMenuItem {
        text: root.targetName
        enabled: false
        visible: text.length > 0
    }
    ActionMenuItem {
        helpText: qsTr("Ouvre la photo associée à cette vignette.")
        objectName: "contextOpenTarget"
        text: qsTr("Ouvrir cette image")
        visible: root.hasTarget
        implicitHeight: root.hasTarget ? 32 : 0
        height: implicitHeight
        enabled: !root.editor.busy && !root.actions.blocked
        onTriggered: root.editor.loadImage(root.targetUrl)
    }
    ActionMenuItem { action: root.actions.openImageAction }
    Basic.MenuSeparator { }
    ActionMenuItem {
        command: root.actions.copyAction
        enabled: root.currentPhoto && root.actions.copyAction.enabled
    }
    ActionMenuItem {
        command: root.actions.pasteAction
        enabled: root.currentPhoto && root.actions.pasteAction.enabled
    }
    ActionMenuItem {
        objectName: "contextApplySelection"
        action: root.actions.applySelectionAction
        visible: root.editor.selectedImageCount > 0
        implicitHeight: visible ? 32 : 0
        height: implicitHeight
    }
    // The presets by category, applied to the photos of this menu only when one is chosen.
    AppMenu {
        id: presetMenu
        objectName: "contextPresetMenu"
        title: root.onSelection ? qsTr("Préréglages pour la sélection (%1)").arg(root.selectionCount)
                                : qsTr("Préréglages")
        enabled: root.presets !== null && root.targetFiles.length > 0 && !root.actions.blocked
                 && !root.editor.batchApplying && !root.editor.batchExporting
        Instantiator {
            model: root.presets ? root.presets.categories : []
            delegate: AppMenu {
                id: categoryMenu
                required property string modelData
                title: modelData
                Instantiator {
                    model: root.presets ? root.presets.presets.filter(preset => preset.category === categoryMenu.modelData) : []
                    delegate: ActionMenuItem {
                        required property var modelData
                        objectName: "contextPreset_" + modelData.id
                        text: modelData.name
                        helpText: qsTr("Réglages changés : %1.").arg(modelData.groupLabels.join(", "))
                        onTriggered: root.editor.applyPreset(modelData.id, root.targetFiles)
                    }
                    onObjectAdded: (index, object) => categoryMenu.insertItem(index, object)
                    onObjectRemoved: (index, object) => categoryMenu.removeItem(object)
                }
            }
            onObjectAdded: (index, object) => presetMenu.insertMenu(index, object)
            onObjectRemoved: (index, object) => presetMenu.removeMenu(object)
        }
        Basic.MenuSeparator { }
        ActionMenuItem {
            objectName: "contextCreatePreset"
            text: qsTr("Créer un préréglage de cette photo…")
            helpText: qsTr("Enregistre sous un nom les réglages de la photo ouverte que vous choisissez.")
            enabled: root.currentPhoto && !root.editor.embeddedPreview
            onTriggered: root.presetCreateRequested()
        }
    }
    Basic.MenuSeparator { }
    ActionMenuItem {
        objectName: "contextSaveAdjustments"
        command: root.actions.saveAction
        enabled: root.currentPhoto && root.actions.saveAction.enabled
    }
    // One export entry, for the photos of this menu: the open photo with its current settings,
    // another photo or the selection with their saved ones.
    ActionMenuItem {
        objectName: "contextExportImage"
        command: root.actions.exportAction
        visible: !root.onSelection && (root.currentPhoto || !root.hasTarget)
        implicitHeight: visible ? 32 : 0
        height: implicitHeight
        enabled: visible && root.currentPhoto && root.actions.exportAction.enabled
    }
    ActionMenuItem {
        objectName: "contextExportTarget"
        text: qsTr("Exporter cette image…")
        helpText: qsTr("Crée un fichier exporté de cette photo, avec ses réglages enregistrés.")
        visible: !root.onSelection && !root.currentPhoto && root.hasTarget
        implicitHeight: visible ? 32 : 0
        height: implicitHeight
        enabled: visible && !root.actions.blocked && !root.editor.batchExporting && !root.editor.batchApplying
        onTriggered: root.actions.settings.openBatchExportDialog([root.targetUrl.toString()])
    }
    ActionMenuItem {
        objectName: "contextExportSelection"
        action: root.actions.exportSelectionAction
        visible: root.onSelection
        implicitHeight: visible ? 32 : 0
        height: implicitHeight
    }
    ActionMenuItem {
        objectName: "contextSendPhoto"
        text: root.actions.sendPhotoAction.text
        helpText: qsTr("Prépare la photo de ce menu pour l’envoyer dans les dossiers choisis.")
        visible: root.actions.exportAvailable && !root.onSelection && (root.currentPhoto || root.hasTarget)
        implicitHeight: visible ? 32 : 0
        height: implicitHeight
        enabled: visible && !root.actions.blocked && !root.editor.busy
                 && !root.editor.batchExporting && !root.editor.batchApplying
        onTriggered: root.sendTargetRequested(root.currentPhoto ? "" : root.targetUrl)
    }
    ActionMenuItem {
        objectName: "contextSendSelection"
        action: root.actions.sendSelectionAction
        visible: root.actions.exportAvailable && root.onSelection
        implicitHeight: visible ? 32 : 0
        height: implicitHeight
    }
    Basic.MenuSeparator { }
    ActionMenuItem {
        objectName: "contextAddSignature"
        text: root.onSelection ? qsTr("Ajouter la signature à la sélection (%1)…").arg(root.selectionCount)
                                      : qsTr("Ajouter la signature à l’image…")
        helpText: qsTr("Enregistre une de vos signatures avec les réglages de ces photos ; elle est écrite à l’export.")
        enabled: root.signatureAvailable
        onTriggered: root.signatureRequested(root.targetFiles)
    }
    ActionMenuItem {
        objectName: "contextRemoveSignature"
        text: root.onSelection ? qsTr("Retirer la signature de la sélection (%1)").arg(root.selectionCount)
                                      : qsTr("Retirer la signature de l’image")
        helpText: qsTr("Exporte ces photos sans signature, même quand chaque export est signé automatiquement.")
        enabled: root.signatureAvailable
        onTriggered: root.editor.removeSignature(root.targetFiles)
    }
    Basic.MenuSeparator { }
    ActionMenuItem {
        objectName: "contextCreateCarousel"
        text: root.onSelection ? qsTr("Créer un carrousel avec la sélection (%1)…").arg(root.selectionCount)
                                      : qsTr("Créer un carrousel…")
        helpText: qsTr("Compose un carrousel Instagram ou TikTok avec ces photos, une par page, dans une fenêtre à part.")
        enabled: root.targetFiles.length > 0 && !root.actions.blocked
        onTriggered: root.carouselRequested(root.targetFiles)
    }
    Basic.MenuSeparator { }
    ActionMenuItem {
        objectName: "contextDuplicateImage"
        command: root.actions.duplicateAction
        enabled: root.currentPhoto && root.actions.duplicateAction.enabled
    }
    ActionMenuItem {
        objectName: "contextResetAdjustments"
        command: root.actions.resetAction
        enabled: root.currentPhoto && root.actions.resetAction.enabled
    }
    ActionMenuItem {
        text: root.currentPhoto
              ? qsTr("Dupliquer : raccordement moteur requis")
              : qsTr("Ouvrir cette image pour agir sur ses retouches")
        enabled: false
        visible: !root.currentPhoto || !root.actions.duplicationAvailable
        font.pixelSize: 10
    }
}
