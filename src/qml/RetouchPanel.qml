import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The Retouch tab: removes what should not be in the photo. Every value goes through the engine
// (editor.retouchControls), which answers through its items; nothing is computed here. A retouch
// never writes to the photo: it is worked out at each render, and can be changed or removed.
Item {
    id: root
    objectName: "retouchPanel"

    required property var editor
    property var preferences: null
    readonly property color textColor: preferences ? preferences.theme.text : "#edf2f8"
    readonly property color secondaryTextColor: preferences ? preferences.theme.secondaryText : "#d7dee8"

    readonly property var controls: editor.retouchControls
    readonly property var retouches: controls.items
    property int selected: -1
    readonly property var current: selected >= 0 && selected < retouches.length ? retouches[selected] : null
    readonly property bool hasSource: current !== null && current.kind !== "remove"
    // The next stroke's brush: a tool, not part of the recipe.
    property real brushSize: 0.03
    // The photo's long side in pixels: the brush's size is shown in pixels of the photo, while the
    // recipe keeps a share of that side (a radius).
    readonly property real photoLongSide: {
        const geometry = editor.geometryControls ? editor.geometryControls.values : null
        const side = geometry ? Math.max(geometry.canvasWidth || 0, geometry.canvasHeight || 0) : 0
        return side > 0 ? side : 1000
    }
    // The size control shows the brush in pixels of the photo, without a binding (#96): its slider
    // clamps a value outside its range (that of the previous photo, until the range follows) and
    // signals each change of its value; written back, that clamp or rounding changed the brush and
    // looped. Only a value other than the brush's own, within the range, is an edit; none while
    // the panel is created, when the slider clamps its initial value.
    property bool brushSizeShown: false
    function showBrushSize() {
        brushSizeControl.value = brushSize * 2 * photoLongSide
        brushSizeShown = true
    }
    function editBrushSize(pixels) {
        if (!brushSizeShown)
            return
        const shown = Math.min(brushSizeControl.maximumValue,
                               Math.max(brushSizeControl.minimumValue, brushSize * 2 * photoLongSide))
        if (Math.abs(pixels - shown) > 1e-6)
            brushSize = pixels / (2 * photoLongSide)
    }
    onBrushSizeChanged: showBrushSize()
    onPhotoLongSideChanged: showBrushSize()
    Component.onCompleted: showBrushSize()
    property real brushFeather: 0.3
    property alias showZone: zoneCheck.checked
    property bool placingSource: false
    readonly property bool hasPaintedZone: current !== null && (current.strokes > 0 || current.object === true)
    // Choosing an object by clicks (B6): the engine shows the object as the zone of the retouch
    // to come; nothing is filled before Valider.
    readonly property bool objectPicking: editor.objectSelectionTarget === "retouch"
    readonly property string sourceInstruction: !hasPaintedZone
        ? qsTr("1. Peignez sur la photo la zone à remplacer.")
        : placingSource
            ? qsTr("2. Cliquez sur la photo à l'endroit à copier, ou faites glisser le repère Source. La correction est appliquée au relâchement.")
            : qsTr("Résultat appliqué. Peignez pour compléter la cible, choisissez une autre source ou cliquez sur Terminer.")
    readonly property string canvasInstruction: current && current.kind === "clone" && !objectPicking
        ? sourceInstruction : ""
    property var objectClicks: []      // the markers: [x, y, positive] on the current canvas
    // The click whose row is under the pointer in the list: its marker stands out in the photo.
    property int highlightedClick: -1
    readonly property var overlayShape: objectPicking
        ? ({ kind: "objectClick", clicks: objectClicks, numbered: true, highlighted: highlightedClick }) : currentShape
    property bool syncing: false

    readonly property var kinds: [
        { key: "remove", label: qsTr("Effacer"),
          help: qsTr("Peignez une zone à effacer et à reconstruire depuis ses alentours."),
          note: qsTr("Peignez ce qui doit disparaître : la zone est inventée à partir de ce qui l'entoure. Convaincant sur un ciel ou une texture régulière, à vérifier ailleurs.") },
        { key: "heal", label: qsTr("Corriger"),
          help: qsTr("Remplace la texture peinte par celle d’une zone source en préservant les tons de la cible."),
          note: qsTr("Peignez la zone : elle prend la texture d'un autre endroit, à la lumière de ses alentours. Idéal pour une poussière ou un petit défaut.") },
        { key: "clone", label: qsTr("Tampon"),
          help: qsTr("Copie les pixels d’une autre zone dans la zone peinte."),
          note: qsTr("Peignez la zone à remplacer, puis cliquez sur l'endroit à copier. Le résultat s'applique automatiquement.") }
    ]
    function labelOf(kind) {
        for (const entry of kinds) {
            if (entry.key === kind)
                return entry.label
        }
        return ""
    }
    function noteOf(kind) {
        for (const entry of kinds) {
            if (entry.key === kind)
                return entry.note
        }
        return ""
    }

    // What the viewport shows and paints: the brush, or the source's handle. The handle's model
    // depends on the kind alone, so that moving it does not recreate it under the hand.
    readonly property var currentShape: {
        if (current === null)
            return null
        const frame = { frameToCanvas: current.frameToCanvas, canvasToFrame: current.canvasToFrame,
                        frameAspect: current.frameAspect }
        if (hasSource && hasPaintedZone) {
            frame.target = [current.centerX, current.centerY]
            frame.source = [current.centerX + current.sourceX, current.centerY + current.sourceY]
        }
        if (placingSource && hasSource)
            return Object.assign(frame, { kind: "point", pickAnywhere: true,
                center: [current.centerX + current.sourceX, current.centerY + current.sourceY] })
        return Object.assign(frame, { kind: "brush" })
    }

    function addRetouch(kind) {
        const index = root.controls.add(kind)
        if (index >= 0) {
            selected = index
            placingSource = false
        }
    }

    function chooseObject(kind) {
        objectClicks = []
        placingSource = false
        editor.beginObjectRetouch(kind)
    }

    function applyObjectClick(x, y, positive) {
        if (!objectPicking)
            return
        objectClicks = objectClicks.concat([[x, y, positive]])
        editor.addObjectSelectionClick(x, y, positive)
    }

    // Takes back one click; the others keep their order and numbers.
    function removeObjectClick(index) {
        if (index < 0 || index >= objectClicks.length)
            return
        objectClicks = objectClicks.filter((click, i) => i !== index)
        editor.removeObjectSelectionClick(index)
    }

    function validateObject() {
        const index = editor.applyObjectSelection()
        objectClicks = []
        if (index >= 0)
            selected = index
    }

    function cancelObject() {
        objectClicks = []
        editor.cancelObjectSelection()
    }
    onObjectPickingChanged: if (!objectPicking) objectClicks = []
    onVisibleChanged: if (!visible && objectPicking) cancelObject()

    function removeRetouch(index) {
        root.controls.remove(index)
        if (selected >= retouches.length)
            selected = retouches.length - 1
    }

    // What the viewport draws, already on the normalized canvas.
    function applyStroke(points) {
        if (current === null || placingSource || points.length === 0)
            return
        const chooseSource = hasSource && !hasPaintedZone
        root.controls.addStroke(selected, points, brushSize, brushFeather)
        if (chooseSource && hasPaintedZone)
            placingSource = true
    }

    function applyShape(values) {
        if (hasSource && hasPaintedZone && values.center !== undefined) {
            root.controls.setSource(selected, values.center[0] - current.centerX, values.center[1] - current.centerY)
            placingSource = false
        }
    }

    // An undo can take away the retouch in hand.
    onRetouchesChanged: Qt.callLater(function () {
        if (root.selected >= root.retouches.length)
            root.selected = root.retouches.length - 1
        root.syncing = true
        opacityControl.value = root.current ? root.current.opacity * 100 : 100
        root.syncing = false
    })
    onSelectedChanged: {
        placingSource = false
        Qt.callLater(function () {
            root.syncing = true
            opacityControl.value = root.current ? root.current.opacity * 100 : 100
            root.syncing = false
        })
    }
    onCurrentChanged: if (!hasSource || !hasPaintedZone) placingSource = false

    // The zone shows only while this tab is open, and on demand.
    Binding {
        target: root.controls
        property: "overlay"
        value: root.visible && zoneCheck.checked ? root.selected : -1
    }

    Label {
        id: title
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        text: qsTr("Retouche")
        font.bold: true
        font.pixelSize: 18
        color: root.textColor
        padding: 0
        background: Item { }
    }

    ScrollView {
        id: scroll
        objectName: "retouchScrollView"
        anchors.top: title.bottom
        anchors.topMargin: 8
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        clip: true
        rightPadding: 8
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ScrollBar.vertical: PanelScrollBar {
            parent: scroll
            x: scroll.width - width
            y: 0
            height: scroll.height
        }

        ColumnLayout {
            width: scroll.availableWidth
            spacing: 10

            SectionNote {
                text: qsTr("Retire ce qui ne doit pas être dans la photo. Ce qui remplace la zone est reconstruit, pas retrouvé. La photo d'origine ne change pas, et chaque retouche peut être modifiée ou retirée.")
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("Nouvelle retouche")
                font.bold: true
                color: root.secondaryTextColor
                padding: 0
                background: Item { }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                Repeater {
                    model: root.kinds
                    PreferenceButton {
                        required property var modelData
                        objectName: "retouchNew_" + modelData.key
                        HelpTip { text: modelData.help }
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        text: modelData.label
                        enabled: root.editor.hasImage
                        onClicked: root.addRetouch(modelData.key)
                    }
                }
            }

            Label {
                Layout.fillWidth: true
                text: qsTr("À partir d'un objet (IA)")
                font.bold: true
                color: root.secondaryTextColor
                padding: 0
                background: Item { }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                Repeater {
                    model: root.kinds
                    PreferenceButton {
                        HelpTip { text: qsTr("Délimite au clic l’objet qui servira de zone à cette retouche.") }
                        required property var modelData
                        objectName: "retouchObject_" + modelData.key
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        text: modelData.label
                        enabled: root.editor.hasImage && !root.objectPicking
                        onClicked: root.chooseObject(modelData.key)
                    }
                }
            }
            // Choosing an object: what the model is doing, and the end of the choice.
            ColumnLayout {
                objectName: "retouchObjectSelection"
                Layout.fillWidth: true
                spacing: 6
                visible: root.objectPicking || (root.editor.objectSelectionMessage || "").length > 0
                SectionNote {
                    objectName: "retouchObjectHint"
                    text: !root.objectPicking ? (root.editor.objectSelectionMessage || "")
                        : !root.editor.objectSelectionReady ? qsTr("Analyse de l'image par le modèle de détection…")
                        : root.editor.objectSelectionMessage ? root.editor.objectSelectionMessage
                        : root.objectClicks.length === 0
                          ? qsTr("Cliquez sur l'objet à retirer. Clic droit ou Alt+clic : exclure une zone.")
                          : qsTr("Complétez par d'autres clics, puis validez quand la zone affichée convient.")
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    PreferenceButton {
                        HelpTip { text: qsTr("Confirme la zone de l’objet et lance la retouche choisie.") }
                        objectName: "retouchObjectApply"
                        Layout.fillWidth: true
                        visible: root.objectPicking
                        text: qsTr("Valider")
                        enabled: root.editor.objectSelectionHasProposal === true && root.editor.objectSelectionBusy !== true
                        onClicked: root.validateObject()
                    }
                    PreferenceButton {
                        HelpTip { text: qsTr("Retire le dernier clic donné à l’IA et recalcule la zone.") }
                        objectName: "retouchObjectUndo"
                        Layout.fillWidth: true
                        visible: root.objectPicking
                        text: qsTr("Annuler le clic")
                        enabled: root.objectClicks.length > 0
                        onClicked: root.removeObjectClick(root.objectClicks.length - 1)
                    }
                    PreferenceButton {
                        HelpTip { text: qsTr("Abandonne la proposition d’objet en cours.") }
                        objectName: "retouchObjectCancel"
                        Layout.fillWidth: true
                        text: root.objectPicking ? qsTr("Annuler") : qsTr("Fermer")
                        onClicked: root.cancelObject()
                    }
                }
                // The clicks placed, numbered as in the photo: any one can be taken back.
                GuideClickList {
                    objectName: "retouchObjectClickList"
                    Layout.fillWidth: true
                    visible: root.objectPicking && root.objectClicks.length > 0
                    clicks: root.objectPicking ? root.objectClicks : []
                    textColor: root.textColor
                    onHighlightedChanged: root.highlightedClick = highlighted
                    onRemoveRequested: (index) => root.removeObjectClick(index)
                }
            }

            // A row follows the count, not the values: a slider must not rebuild the list, nor a
            // click remove the button it runs in.
            Repeater {
                model: root.retouches.length
                RowLayout {
                    id: retouchRow
                    required property int index
                    readonly property var modelData: root.retouches[index] || ({})
                    objectName: "retouchRow_" + index
                    Layout.fillWidth: true
                    spacing: 4
                    PreferenceCheckBox {
                        HelpTip { text: qsTr("Applique ou suspend cette retouche.") }
                        objectName: "retouchVisible_" + retouchRow.index
                        textColor: root.textColor
                        checked: retouchRow.modelData.visible
                        onToggled: root.controls.setVisible(retouchRow.index, checked)
                        Accessible.name: qsTr("Afficher la retouche %1").arg(retouchRow.index + 1)
                    }
                    PreferenceButton {
                        HelpTip { text: qsTr("Sélectionne la retouche pour déplacer sa source ou ajuster sa zone.") }
                        objectName: "retouchSelect_" + retouchRow.index
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: qsTr("%1 %2").arg(root.labelOf(retouchRow.modelData.kind)).arg(retouchRow.index + 1)
                        font.bold: retouchRow.index === root.selected
                        onClicked: root.selected = retouchRow.index
                    }
                    PreferenceButton {
                        objectName: "retouchRemove_" + retouchRow.index
                        text: "✕"
                        Layout.preferredWidth: 30
                        Accessible.name: qsTr("Supprimer la retouche %1").arg(retouchRow.index + 1)
                        HelpTip { text: parent.ToolTip.text }
                        ToolTip.text: qsTr("Supprimer")
                        hoverEnabled: true
                        onClicked: root.removeRetouch(retouchRow.index)
                    }
                }
            }

            // The retouch in hand.
            ColumnLayout {
                objectName: "retouchDetails"
                Layout.fillWidth: true
                spacing: 8
                visible: root.current !== null

                SectionNote {
                    objectName: "retouchHint"
                    text: !root.current ? ""
                        : root.current.object ? qsTr("La zone est l'objet choisi, élargi de la marge. Peignez pour la compléter.")
                        : root.noteOf(root.current.kind)
                }
                SectionNote {
                    objectName: "retouchObjectMissing"
                    visible: root.current !== null && root.current.missing === true
                    text: qsTr("L'objet de cette retouche est introuvable dans le dossier .ipr-data de la photo : la retouche est ignorée.")
                }
                AdjustmentControl {
                    helpText: qsTr("Étend la retouche autour de l’objet pour inclure ses bords.")
                    objectName: "retouchObjectMargin"
                    visible: root.current !== null && root.current.object === true
                    textColor: root.textColor
                    secondaryTextColor: root.secondaryTextColor
                    label: qsTr("Marge autour de l'objet (%)")
                    valueText: Number(value).toLocaleString(Qt.locale(), "f", 1)
                    maximumValue: 5
                    resetValue: 0.3
                    increment: 0.1
                    value: root.current && root.current.objectMargin !== undefined ? root.current.objectMargin * 100 : 0.3
                    adjustmentEnabled: root.current !== null
                    onValueEdited: (value) => { if (!root.syncing) root.controls.setObjectMargin(root.selected, value / 100) }
                }
                SectionNote {
                    objectName: "retouchStep"
                    visible: root.hasSource && root.canvasInstruction.length === 0
                    text: root.sourceInstruction
                }
                PreferenceCheckBox {
                    HelpTip { text: qsTr("Montre la zone où la retouche s’applique.") }
                    id: zoneCheck
                    objectName: "retouchShowZone"
                    Layout.fillWidth: true
                    text: qsTr("Afficher la zone")
                    textColor: root.textColor
                }
                RowLayout {
                    Layout.fillWidth: true
                    visible: root.hasSource
                    PreferenceButton {
                        HelpTip { text: qsTr("Active le pinceau pour peindre la zone à remplacer.") }
                        objectName: "retouchPaintTarget"
                        Layout.fillWidth: true
                        text: qsTr("Peindre la cible")
                        font.bold: !root.placingSource
                        onClicked: root.placingSource = false
                    }
                    PreferenceButton {
                        HelpTip { text: qsTr("Permet de cliquer dans la photo pour choisir les pixels à copier ou à adapter.") }
                        objectName: "retouchPlaceSource"
                        Layout.fillWidth: true
                        text: qsTr("Choisir la source")
                        enabled: root.hasPaintedZone
                        font.bold: root.placingSource
                        onClicked: root.placingSource = true
                    }
                }
                AdjustmentControl {
                    id: brushSizeControl
                    helpText: qsTr("Ajuste le diamètre du pinceau de retouche, en pixels de la photo : jusqu’à 1 pixel pour les détails fins.")
                    objectName: "retouchBrushSize"
                    textColor: root.textColor
                    secondaryTextColor: root.secondaryTextColor
                    label: qsTr("Taille (px)")
                    valueText: Math.round(value)
                    minimumValue: 1
                    maximumValue: Math.max(2, Math.round(0.4 * root.photoLongSide))
                    resetValue: Math.max(1, Math.round(0.06 * root.photoLongSide))
                    increment: 1
                    adjustmentEnabled: true
                    // Shown again once the slider has taken the range of a new photo.
                    onMaximumValueChanged: Qt.callLater(root.showBrushSize)
                    onValueEdited: (value) => root.editBrushSize(value)
                }
                AdjustmentControl {
                    helpText: qsTr("Adoucit le bord du prochain coup de pinceau pour fondre la retouche.")
                    objectName: "retouchBrushFeather"
                    textColor: root.textColor
                    secondaryTextColor: root.secondaryTextColor
                    label: qsTr("Contour progressif (%)")
                    valueText: Math.round(value)
                    maximumValue: 100
                    resetValue: 30
                    value: root.brushFeather * 100
                    adjustmentEnabled: true
                    onValueEdited: (value) => root.brushFeather = value / 100
                }
                AdjustmentControl {
                    helpText: qsTr("Dose la retouche et la part de la photo d’origine visible dans la zone.")
                    id: opacityControl
                    objectName: "retouchOpacity"
                    textColor: root.textColor
                    secondaryTextColor: root.secondaryTextColor
                    label: qsTr("Opacité (%)")
                    valueText: Math.round(value)
                    maximumValue: 100
                    resetValue: 100
                    adjustmentEnabled: root.current !== null
                    onValueEdited: (value) => { if (!root.syncing) root.controls.setOpacity(root.selected, value / 100) }
                }
                PreferenceButton {
                    HelpTip { text: qsTr("Quitte l’outil actif et conserve la retouche.") }
                    objectName: "retouchFinish"
                    Layout.fillWidth: true
                    text: qsTr("Terminer")
                    onClicked: { root.placingSource = false; root.selected = -1 }
                }
            }
        }
    }
}
