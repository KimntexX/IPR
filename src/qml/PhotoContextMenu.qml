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
    readonly property bool currentPhoto: editor.hasImage && targetKey === currentImageKey
    readonly property bool hasTarget: targetUrl.toString().length > 0
    signal sendTargetRequested(url target)
    // The photos a signature command acts on: the selection, otherwise the photo of this menu.
    signal signatureRequested(var files)
    // The photos of a new carousel: the selection, otherwise the photo of this menu.
    signal carouselRequested(var files)
    readonly property int selectionCount: editor.selectedImageCount
    readonly property var signatureTargets: selectionCount > 0 ? editor.selectedImageUrls
                                            : (targetKey.length > 0 ? [targetKey] : [])
    readonly property bool signatureAvailable: signatureTargets.length > 0 && !actions.blocked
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
    Basic.MenuSeparator { }
    ActionMenuItem {
        objectName: "contextSaveAdjustments"
        command: root.actions.saveAction
        enabled: root.currentPhoto && root.actions.saveAction.enabled
    }
    ActionMenuItem {
        objectName: "contextExportImage"
        command: root.actions.exportAction
        enabled: root.currentPhoto && root.actions.exportAction.enabled
    }
    ActionMenuItem {
        objectName: "contextExportSelection"
        action: root.actions.exportSelectionAction
        visible: root.editor.selectedImageCount > 0
        implicitHeight: visible ? 32 : 0
        height: implicitHeight
    }
    ActionMenuItem {
        objectName: "contextSendPhoto"
        text: root.actions.sendPhotoAction.text
        helpText: qsTr("Prépare la photo de ce menu pour l’envoyer dans les dossiers choisis.")
        visible: root.actions.exportAvailable && (root.currentPhoto || root.hasTarget)
        implicitHeight: visible ? 32 : 0
        height: implicitHeight
        enabled: visible && !root.actions.blocked && !root.editor.busy
                 && !root.editor.batchExporting && !root.editor.batchApplying
        onTriggered: root.sendTargetRequested(root.currentPhoto ? "" : root.targetUrl)
    }
    ActionMenuItem {
        objectName: "contextSendSelection"
        action: root.actions.sendSelectionAction
        visible: root.actions.exportAvailable && root.editor.selectedImageCount > 0
        implicitHeight: visible ? 32 : 0
        height: implicitHeight
    }
    Basic.MenuSeparator { }
    ActionMenuItem {
        objectName: "contextAddSignature"
        text: root.selectionCount > 0 ? qsTr("Ajouter la signature à la sélection (%1)…").arg(root.selectionCount)
                                      : qsTr("Ajouter la signature à l’image…")
        helpText: qsTr("Enregistre une de vos signatures avec les réglages de ces photos ; elle est écrite à l’export.")
        enabled: root.signatureAvailable
        onTriggered: root.signatureRequested(root.signatureTargets)
    }
    ActionMenuItem {
        objectName: "contextRemoveSignature"
        text: root.selectionCount > 0 ? qsTr("Retirer la signature de la sélection (%1)").arg(root.selectionCount)
                                      : qsTr("Retirer la signature de l’image")
        helpText: qsTr("Exporte ces photos sans signature, même quand chaque export est signé automatiquement.")
        enabled: root.signatureAvailable
        onTriggered: root.editor.removeSignature(root.signatureTargets)
    }
    Basic.MenuSeparator { }
    ActionMenuItem {
        objectName: "contextCreateCarousel"
        text: root.selectionCount > 0 ? qsTr("Créer un carrousel avec la sélection (%1)…").arg(root.selectionCount)
                                      : qsTr("Créer un carrousel…")
        helpText: qsTr("Compose un carrousel Instagram ou TikTok avec ces photos, une par page, dans une fenêtre à part.")
        enabled: root.signatureTargets.length > 0 && !root.actions.blocked
        onTriggered: root.carouselRequested(root.signatureTargets)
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
