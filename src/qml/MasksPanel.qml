import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts

// The Masks tab: every value goes through the engine (editor.maskControls), which bounds it and
// answers through its items. A mask is a zone with its own values of the settings,
// added to the global ones: list order organizes masks, without compositing blend modes.
Item {
    id: root
    objectName: "masksPanel"

    required property var editor
    property var preferences: null
    readonly property color textColor: preferences ? preferences.theme.text : "#edf2f8"
    readonly property color secondaryTextColor: preferences ? preferences.theme.secondaryText : "#d7dee8"

    readonly property var controls: editor.maskControls
    readonly property var masks: controls.items
    property int selectedMask: -1
    property int selectedShape: 0
    readonly property var currentMask: selectedMask >= 0 && selectedMask < masks.length ? masks[selectedMask] : null
    readonly property var currentShape: currentMask && selectedShape >= 0 && selectedShape < currentMask.shapes.length
                                        ? Object.assign({}, currentMask.shapes[selectedShape], {
                                            frameToCanvas: currentMask.frameToCanvas,
                                            canvasToFrame: currentMask.canvasToFrame,
                                            frameAspect: currentMask.frameAspect }) : null
    readonly property string tool: currentShape ? currentShape.kind : ""
    // Choosing an object by clicks (B6): the engine analyses the canvas, answers each click and
    // shows the object as the mask's zone; nothing changes before Valider.
    readonly property bool objectPicking: editor.objectSelectionTarget === "mask"
    property var objectClicks: []      // the markers: [x, y, positive] on the selection's canvas
    property int objectMask: -1        // -1: a new mask
    property string objectCombine: "add"
    readonly property var objectShape: {
        const target = objectMask >= 0 && objectMask < masks.length ? masks[objectMask] : null
        return { kind: "objectClick", clicks: objectClicks, numbered: true, highlighted: highlightedClick,
                 frameToCanvas: target ? target.frameToCanvas : undefined,
                 canvasToFrame: target ? target.canvasToFrame : undefined,
                 frameAspect: target ? target.frameAspect : undefined }
    }
    readonly property bool refinementBusy: editor.maskRefinementBusy === true
    readonly property bool refinementPreview: currentMask !== null && editor.maskRefinementPreview === selectedMask
    // Guiding the model's refinement by clicks, on the mask's canvas.
    readonly property bool refinementClicking: refinementPreview && editor.maskRefinementByModel === true
    readonly property var refinementClicks: editor.maskRefinementClicks || []
    // The click whose row is under the pointer in the list: its marker stands out in the photo.
    property int highlightedClick: -1
    readonly property var refinementShape: refinementClicking
        ? ({ kind: "objectClick", clicks: refinementClicks, numbered: true, highlighted: highlightedClick,
             frameToCanvas: currentMask.frameToCanvas,
             canvasToFrame: currentMask.canvasToFrame, frameAspect: currentMask.frameAspect }) : null
    // What the viewport shows: the clicks while an object is chosen or a refinement guided,
    // otherwise the shape in hand.
    readonly property var overlayShape: objectPicking ? objectShape : refinementShape ? refinementShape : currentShape
    // The next stroke's brush: a tool, not part of the recipe.
    property real brushSize: 0.05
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
    property real brushFeather: 0.5
    property real brushFlow: 1
    property alias showZone: zoneCheck.checked
    property bool syncing: false
    property int draggedMask: -1
    property int dropMask: -1
    // The menu of the mask in hand, folded under its name: a state of the panel, not of the
    // recipe. Taking another mask in hand opens its menu; the others stay folded.
    property bool detailsFolded: false
    // The menus listed before the settings: up to the mask in hand's own.
    readonly property int menusBefore: selectedMask >= 0 ? Math.min(selectedMask + 1, masks.length) : 0

    function moveMask(from, to) {
        const selected = selectedMask
        const shape = selectedShape
        if (!root.controls.move(from, to))
            return
        if (selected === from)
            selectedMask = to
        else if (from < selected && selected <= to)
            selectedMask = selected - 1
        else if (to <= selected && selected < from)
            selectedMask = selected + 1
        selectedShape = shape
    }

    function updateDrop(y) {
        let distance = Infinity
        dropMask = -1
        for (let i = 0; i < maskRows.count; ++i) {
            const row = maskRows.itemAt(i)
            const delta = row ? Math.abs(y - row.mapToItem(root, 0, row.height / 2).y) : Infinity
            if (delta < distance) {
                distance = delta
                dropMask = i
            }
        }
    }

    AppMenu {
        id: orderMenu
        parent: scroll
        objectName: "maskOrderMenu"
        property int maskIndex: -1
        ActionMenuItem {
            helpText: qsTr("Remonte le masque d’un cran dans la liste.")
            objectName: "maskMoveForward"
            text: qsTr("Passer devant")
            enabled: orderMenu.maskIndex > 0 && orderMenu.maskIndex < root.masks.length
            onTriggered: root.moveMask(orderMenu.maskIndex, orderMenu.maskIndex - 1)
        }
        ActionMenuItem {
            helpText: qsTr("Descend le masque d’un cran dans la liste.")
            objectName: "maskMoveBackward"
            text: qsTr("Passer derrière")
            enabled: orderMenu.maskIndex >= 0 && orderMenu.maskIndex < root.masks.length - 1
            onTriggered: root.moveMask(orderMenu.maskIndex, orderMenu.maskIndex + 1)
        }
    }

    readonly property var kinds: [
        { key: "brush", label: qsTr("Pinceau"), help: qsTr("Peignez directement la zone à retoucher.") },
        { key: "linear", label: qsTr("Dégradé linéaire"), help: qsTr("Tracez une ligne pour faire varier progressivement l’effet dans une direction.") },
        { key: "radial", label: qsTr("Dégradé radial"), help: qsTr("Tracez une ellipse avec une transition adoucie autour de sa zone centrale.") },
        { key: "luminanceRange", label: qsTr("Plage"), help: qsTr("Sélectionnez une plage de luminosité à l’aide de ses limites sombre et claire.") },
        { key: "triangle", label: qsTr("Cône triangulaire"), help: qsTr("Tracez un spot qui s’élargit de la pointe vers la base.") },
        { key: "trapezoid", label: qsTr("Cône trapézoïdal"), help: qsTr("Tracez un faisceau dont les deux extrémités ont une largeur réglable.") },
        { key: "polygon", label: qsTr("Contour fermé"), help: qsTr("Suivez le contour de la zone. Il se ferme quand vous relâchez le pointeur.") },
        { key: "object", label: qsTr("Objet (IA)"), help: qsTr("Cliquez dans l’objet pour guider l’IA, puis validez le masque proposé.") }
    ]
    readonly property var combinations: [
        { key: "add", label: qsTr("Ajouter") }, { key: "subtract", label: qsTr("Soustraire") },
        { key: "intersect", label: qsTr("Intersecter") }
    ]
    readonly property var groups: [
        { title: qsTr("Lumière"), settings: [
            { key: "exposure", label: qsTr("Exposition"),
              help: qsTr("Éclaircit ou assombrit les tons dans la zone du masque."), low: -5, high: 5, step: 0.01, digits: 2 },
            { key: "contrast", label: qsTr("Contraste"),
              help: qsTr("Renforce ou atténue les écarts entre tons clairs et sombres dans le masque."), low: -100, high: 100, step: 1, digits: 0 },
            { key: "highlights", label: qsTr("Hautes lumières"),
              help: qsTr("Ajuste les tons clairs dans la zone du masque."), low: -100, high: 100, step: 1, digits: 0 },
            { key: "shadows", label: qsTr("Ombres"),
              help: qsTr("Ajuste les tons sombres dans la zone du masque."), low: -100, high: 100, step: 1, digits: 0 },
            { key: "whites", label: qsTr("Blancs"),
              help: qsTr("Déplace le point blanc dans la zone du masque."), low: -100, high: 100, step: 1, digits: 0 },
            { key: "blacks", label: qsTr("Noirs"),
              help: qsTr("Déplace le point noir dans la zone du masque."), low: -100, high: 100, step: 1, digits: 0 } ] },
        { title: qsTr("Couleur"), settings: [
            { key: "temperature", label: qsTr("Température"),
              help: qsTr("Réchauffe ou refroidit le rendu dans la zone du masque."), low: -3000, high: 3000, step: 10, digits: 0,
              track: ["#477dda", "#c4c6c4", "#e8ae4e"] },
            { key: "tint", label: qsTr("Nuance"),
              help: qsTr("Ajuste la dominante verte ou magenta dans la zone du masque."), low: -150, high: 150, step: 1, digits: 0,
              track: ["#63b777", "#c4c6c4", "#c46eb5"] },
            { key: "vibrance", label: qsTr("Vibrance"),
              help: qsTr("Ajuste surtout les couleurs peu saturées dans la zone du masque."), low: -100, high: 100, step: 1, digits: 0,
              track: ["#78828b", "#719e9e", "#b4b93c", "#dc6845"] },
            { key: "saturation", label: qsTr("Saturation"),
              help: qsTr("Renforce ou atténue l’intensité des couleurs dans le masque."), low: -100, high: 100, step: 1, digits: 0,
              track: ["#78828b", "#78a5a4", "#5cae6c", "#d2c247", "#db6559"] } ] },
        { title: qsTr("Effets"), settings: [
            { key: "texture", label: qsTr("Texture"),
              help: qsTr("Renforce ou adoucit les petits détails dans la zone du masque."), low: -100, high: 100, step: 1, digits: 0 },
            { key: "clarity", label: qsTr("Clarté"),
              help: qsTr("Ajuste le contraste local des détails moyens dans le masque."), low: -100, high: 100, step: 1, digits: 0 },
            { key: "dehaze", label: qsTr("Correction du voile"),
              help: qsTr("Atténue ou renforce l’effet de voile dans la zone du masque."), low: -100, high: 100, step: 1, digits: 0 } ] },
        { title: qsTr("Détail"), settings: [
            { key: "denoiseLuminance", label: qsTr("Bruit de luminance"),
              help: qsTr("Ajuste l’atténuation du grain de luminance dans la zone du masque."), low: -100, high: 100, step: 1, digits: 0 },
            { key: "denoiseChrominance", label: qsTr("Bruit de couleur"),
              help: qsTr("Ajuste l’atténuation du bruit coloré dans la zone du masque."), low: -100, high: 100, step: 1, digits: 0 },
            { key: "sharpening", label: qsTr("Netteté"),
              help: qsTr("Renforce ou adoucit les contours dans la zone du masque."), low: -200, high: 200, step: 1, digits: 0 } ] }
    ]

    function chooseObject(mask, combine) {
        objectClicks = []
        objectMask = mask
        objectCombine = combine
        editor.beginObjectSelection(mask)
    }

    function applyObjectClick(x, y, positive) {
        if (!objectPicking) {
            if (refinementClicking)
                editor.addMaskRefinementClick(x, y, positive)
            return
        }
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
        const index = editor.applyObjectSelection(objectCombine)
        objectClicks = []
        if (index < 0)
            return
        selectedMask = index
        Qt.callLater(function () {
            if (root.currentMask)
                root.selectedShape = root.currentMask.shapes.length - 1
        })
    }

    function cancelObject() {
        objectClicks = []
        editor.cancelObjectSelection()
    }
    onObjectPickingChanged: if (!objectPicking) objectClicks = []

    function addMask(kind) {
        if (kind === "object") {
            chooseObject(-1, "add")
            return
        }
        const index = root.controls.add(kind)
        if (index >= 0) {
            selectedMask = index
            selectedShape = 0
        }
    }

    function duplicateMask(index) {
        const copy = root.controls.duplicate(index)
        if (copy >= 0)
            selectedMask = copy
    }

    function addShape(kind, combine) {
        if (kind === "object") {
            chooseObject(selectedMask, combine)
            return
        }
        const index = root.controls.addShape(selectedMask, kind, combine)
        if (index >= 0)
            selectedShape = index
    }

    // What the viewport draws, already on the normalized canvas.
    function applyStroke(points) {
        if (tool === "brush")
            root.controls.addStroke(selectedMask, selectedShape, points, brushSize, brushFeather, brushFlow)
        else if (tool === "polygon")
            root.controls.setContour(selectedMask, selectedShape, points)
    }

    function applyShape(values) {
        if (currentShape)
            root.controls.setShape(selectedMask, selectedShape, values)
    }

    function sendShapeField(name, value) {
        if (!syncing)
            applyShape({ [name]: value })
    }

    // Showing the engine's values must not send them back.
    function reload() {
        syncing = true
        opacityControl.value = currentMask ? currentMask.opacity * 100 : 100
        const shape = currentShape
        if (shape) {
            featherControl.value = shape.feather * 100
            angleControl.value = shape.angle
            startWidthControl.value = shape.startWidth * 100
            endWidthControl.value = shape.endWidth * 100
            diffusionControl.value = shape.diffusion * 100
            rangeLowControl.value = shape.rangeLow * 100
            rangeHighControl.value = shape.rangeHigh * 100
            rangeFeatherControl.value = shape.rangeFeather * 100
            invertedCheck.checked = shape.inverted
        }
        syncing = false
        syncValues()
    }

    function syncValues() {
        syncing = true
        for (let g = 0; g < groupRepeater.count; ++g) {
            const group = groupRepeater.itemAt(g)
            if (group)
                group.reload()
        }
        syncing = false
    }

    // Undo can remove the mask or the shape in hand. Later, because the properties read from
    // masks follow it only after this handler.
    function followEngine() {
        if (selectedMask >= masks.length)
            selectedMask = masks.length - 1
        if (currentMask && selectedShape >= currentMask.shapes.length)
            selectedShape = Math.max(0, currentMask.shapes.length - 1)
        reload()
    }
    onMasksChanged: Qt.callLater(followEngine)
    onSelectedMaskChanged: {
        detailsFolded = false
        if ((refinementBusy || editor.maskRefinementPreview >= 0) && editor.cancelLocalMaskRefinement)
            editor.cancelLocalMaskRefinement()
        if (objectPicking && objectMask >= 0 && selectedMask !== objectMask)
            cancelObject()
        Qt.callLater(reload)
    }
    onVisibleChanged: {
        if (!visible && (refinementBusy || editor.maskRefinementPreview >= 0) && editor.cancelLocalMaskRefinement)
            editor.cancelLocalMaskRefinement()
        if (!visible && objectPicking)
            cancelObject()
    }
    onSelectedShapeChanged: Qt.callLater(reload)
    Component.onCompleted: {
        showBrushSize()
        reload()
    }

    // The zone shows only while this tab is open, on demand or while a range slider is held:
    // what those sliders select is hard to judge from the edit alone.
    readonly property bool rangeSliderHeld: rangeLowControl.pressed || rangeHighControl.pressed || rangeFeatherControl.pressed
    Binding {
        target: root.controls
        property: "overlay"
        value: root.visible && (zoneCheck.checked || root.rangeSliderHeld) ? root.selectedMask : -1
    }

    // A mask's menu under the list, by its name: opening one takes that mask in hand, and the
    // menu of the mask in hand folds and unfolds.
    component MaskMenuHeader: Basic.Button {
        id: header
        property int maskIndex: -1
        readonly property bool open: maskIndex === root.selectedMask && !root.detailsFolded
        readonly property string maskName: root.masks[maskIndex] ? root.masks[maskIndex].name : ""
        objectName: "maskMenu_" + maskIndex
        Layout.fillWidth: true
        flat: true
        padding: 4
        hoverEnabled: true
        font.bold: maskIndex === root.selectedMask
        HelpTip { text: qsTr("Déplie les réglages de ce masque ; un nouveau clic les replie.") }
        Accessible.name: (open ? qsTr("Replier les réglages de %1") : qsTr("Déplier les réglages de %1")).arg(maskName)
        contentItem: Label {
            text: (header.open ? "▾  " : "▸  ") + header.maskName
            font: header.font
            color: root.textColor
            elide: Text.ElideRight
            horizontalAlignment: Text.AlignLeft
            verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            radius: 3
            color: header.hovered ? Qt.rgba(1, 1, 1, 0.06) : "transparent"
            border.width: 1
            border.color: Qt.rgba(1, 1, 1, 0.12)
        }
        onClicked: {
            if (maskIndex === root.selectedMask) {
                root.detailsFolded = !root.detailsFolded
            } else {
                root.selectedMask = maskIndex
                root.selectedShape = 0
            }
        }
    }

    Label {
        id: title
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        text: qsTr("Masques")
        font.bold: true
        font.pixelSize: 18
        color: root.textColor
        padding: 0
        background: Item { }
    }

    ScrollView {
        id: scroll
        objectName: "masksScrollView"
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
                text: qsTr("Chaque masque porte ses propres réglages, ajoutés aux réglages globaux dans sa zone.")
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("Nouveau masque")
                font.bold: true
                color: root.secondaryTextColor
                padding: 0
                background: Item { }
            }
            GridLayout {
                Layout.fillWidth: true
                columns: 2
                columnSpacing: 6
                rowSpacing: 6
                Repeater {
                    model: root.kinds
                    PreferenceButton {
                        required property var modelData
                        objectName: "maskNew_" + modelData.key
                        HelpTip { text: modelData.help }
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        text: modelData.label
                        enabled: root.editor.hasImage
                        onClicked: root.addMask(modelData.key)
                    }
                }
            }

            // Choosing an object: what the model is doing, and the end of the choice.
            ColumnLayout {
                objectName: "maskObjectSelection"
                Layout.fillWidth: true
                spacing: 6
                visible: root.objectPicking || (root.editor.objectSelectionMessage || "").length > 0
                SectionNote {
                    objectName: "maskObjectHint"
                    text: !root.objectPicking ? (root.editor.objectSelectionMessage || "")
                        : !root.editor.objectSelectionReady ? qsTr("Analyse de l'image par le modèle de détection…")
                        : root.editor.objectSelectionMessage ? root.editor.objectSelectionMessage
                        : root.objectClicks.length === 0
                          ? qsTr("Cliquez sur l'objet. Clic droit ou Alt+clic : exclure une zone.")
                          : qsTr("Complétez par d'autres clics, puis validez quand la zone affichée convient.")
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    PreferenceButton {
                        HelpTip { text: qsTr("Transforme la proposition affichée en masque utilisable pour les retouches locales.") }
                        objectName: "maskObjectApply"
                        Layout.fillWidth: true
                        visible: root.objectPicking
                        text: qsTr("Valider")
                        enabled: root.editor.objectSelectionHasProposal === true && root.editor.objectSelectionBusy !== true
                        onClicked: root.validateObject()
                    }
                    PreferenceButton {
                        HelpTip { text: qsTr("Retire le dernier clic de guidage et recalcule la proposition.") }
                        objectName: "maskObjectUndo"
                        Layout.fillWidth: true
                        visible: root.objectPicking
                        text: qsTr("Annuler le clic")
                        enabled: root.objectClicks.length > 0
                        onClicked: root.removeObjectClick(root.objectClicks.length - 1)
                    }
                    PreferenceButton {
                        HelpTip { text: qsTr("Quitte la sélection d’objet et abandonne la proposition en cours.") }
                        objectName: "maskObjectCancel"
                        Layout.fillWidth: true
                        text: root.objectPicking ? qsTr("Annuler") : qsTr("Fermer")
                        onClicked: root.cancelObject()
                    }
                }
                // The clicks placed, numbered as in the photo: any one can be taken back.
                GuideClickList {
                    objectName: "maskObjectClickList"
                    Layout.fillWidth: true
                    visible: root.objectPicking && root.objectClicks.length > 0
                    clicks: root.objectPicking ? root.objectClicks : []
                    textColor: root.textColor
                    onHighlightedChanged: root.highlightedClick = highlighted
                    onRemoveRequested: (index) => root.removeObjectClick(index)
                }
            }

            // The masks of the photo. A row follows the count, not the values: a slider must not
            // rebuild the list, nor a click remove the button it runs in.
            Repeater {
                id: maskRows
                model: root.masks.length
                RowLayout {
                    id: maskRow
                    required property int index
                    readonly property var modelData: root.masks[index] || ({})
                    objectName: "maskRow_" + index
                    Layout.fillWidth: true
                    spacing: 4
                    TapHandler {
                        acceptedButtons: Qt.RightButton
                        onTapped: (eventPoint) => {
                            orderMenu.maskIndex = maskRow.index
                            orderMenu.popup(maskRow, eventPoint.position.x, eventPoint.position.y)
                        }
                    }
                    Rectangle {
                        Layout.preferredWidth: 22
                        Layout.fillHeight: true
                        color: root.dropMask === maskRow.index ? dragGlyph.palette.highlight : "transparent"
                        radius: 3
                        Label {
                            id: dragGlyph
                            anchors.centerIn: parent
                            text: "⠿"
                            color: root.textColor
                        }
                        MouseArea {
                            objectName: "maskDrag_" + maskRow.index
                            anchors.fill: parent
                            preventStealing: true
                            cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                            property real pressY: 0
                            onPressed: (mouse) => { pressY = mouse.y }
                            onPositionChanged: (mouse) => {
                                if (pressed && (root.draggedMask >= 0 || Math.abs(mouse.y - pressY) > 6)) {
                                    root.draggedMask = maskRow.index
                                    root.updateDrop(mapToItem(root, mouse.x, mouse.y).y)
                                }
                            }
                            onReleased: {
                                const from = root.draggedMask
                                const to = root.dropMask
                                root.draggedMask = -1
                                root.dropMask = -1
                                if (from >= 0 && to >= 0)
                                    root.moveMask(from, to)
                            }
                            onCanceled: { root.draggedMask = -1; root.dropMask = -1 }
                            Accessible.name: qsTr("Déplacer %1").arg(maskRow.modelData.name)
                            HelpTip { text: qsTr("Glissez cette poignée pour changer l’ordre du masque.") }
                        }
                    }
                    PreferenceCheckBox {
                        HelpTip { text: qsTr("Applique ou suspend les réglages de ce masque.") }
                        objectName: "maskVisible_" + maskRow.index
                        textColor: root.textColor
                        checked: maskRow.modelData.visible
                        onToggled: root.controls.setVisible(maskRow.index, checked)
                        Accessible.name: qsTr("Afficher %1").arg(maskRow.modelData.name)
                    }
                    PreferenceButton {
                        HelpTip { text: qsTr("Sélectionne le masque pour modifier sa zone et ses réglages.") }
                        objectName: "maskSelect_" + maskRow.index
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: maskRow.modelData.name
                        font.bold: maskRow.index === root.selectedMask
                        onClicked: {
                            root.selectedMask = maskRow.index
                            root.selectedShape = 0
                        }
                    }
                    PreferenceButton {
                        objectName: "maskDuplicate_" + maskRow.index
                        text: "⧉"
                        Layout.preferredWidth: 30
                        Accessible.name: qsTr("Dupliquer %1").arg(maskRow.modelData.name)
                        HelpTip { text: parent.ToolTip.text }
                        ToolTip.text: qsTr("Dupliquer")
                        hoverEnabled: true
                        onClicked: root.duplicateMask(maskRow.index)
                    }
                    PreferenceButton {
                        objectName: "maskRemove_" + maskRow.index
                        text: "✕"
                        Layout.preferredWidth: 30
                        Accessible.name: qsTr("Supprimer %1").arg(maskRow.modelData.name)
                        HelpTip { text: parent.ToolTip.text }
                        ToolTip.text: qsTr("Supprimer")
                        hoverEnabled: true
                        onClicked: root.controls.remove(maskRow.index)
                    }
                }
            }

            // Every mask's menu, one after the other under the list: the one of the mask in hand
            // unfolds in its place, the others stay folded under their name.
            Repeater {
                model: root.menusBefore
                MaskMenuHeader {
                    required property int index
                    maskIndex: index
                }
            }

            // The mask in hand.
            ColumnLayout {
                objectName: "maskDetails"
                Layout.fillWidth: true
                spacing: 8
                visible: root.currentMask !== null && !root.detailsFolded

                Basic.TextField {
                    HelpTip { text: qsTr("Renomme le masque pour le retrouver dans la liste.") }
                    id: nameField
                    objectName: "maskName"
                    Layout.fillWidth: true
                    text: root.currentMask ? root.currentMask.name : ""
                    color: root.textColor
                    selectByMouse: true
                    Accessible.name: qsTr("Nom du masque")
                    onEditingFinished: root.controls.setName(root.selectedMask, text)
                    background: Rectangle {
                        radius: 3
                        color: nameField.activeFocus ? nameField.palette.base : "transparent"
                        border.width: 1
                        border.color: nameField.activeFocus ? nameField.palette.text : nameField.palette.mid
                    }
                }
                PreferenceCheckBox {
                    HelpTip { text: qsTr("Montre dans la photo la zone affectée par le masque actif.") }
                    id: zoneCheck
                    objectName: "maskShowZone"
                    Layout.fillWidth: true
                    text: qsTr("Afficher la zone")
                    textColor: root.textColor
                }
                RowLayout {
                    Layout.fillWidth: true
                    PreferenceButton {
                        HelpTip { text: qsTr("Utilise l’IA pour ajuster les bords du masque à partir de la zone tracée.") }
                        objectName: "maskRefine"
                        Layout.fillWidth: true
                        visible: !root.refinementPreview && !root.refinementBusy &&
                                 root.currentMask && typeof root.editor.canRefineLocalMask === "function"
                        enabled: visible && !root.editor.busy && root.editor.canRefineLocalMask(root.selectedMask)
                        text: qsTr("Affiner")
                        onClicked: root.editor.refineLocalMask(root.selectedMask)
                    }
                    PreferenceButton {
                        HelpTip { text: qsTr("Applique le contour proposé au masque actif.") }
                        objectName: "maskRefineApply"
                        Layout.fillWidth: true
                        visible: root.refinementPreview
                        text: qsTr("Appliquer")
                        enabled: !root.editor.busy && !root.refinementBusy
                        onClicked: root.editor.applyLocalMaskRefinement()
                    }
                    PreferenceButton {
                        HelpTip { text: qsTr("Retire le dernier clic de guidage et recalcule la proposition.") }
                        objectName: "maskRefineUndoClick"
                        visible: root.refinementClicking && root.refinementClicks.length > 0
                        text: qsTr("Annuler le clic")
                        onClicked: root.editor.removeMaskRefinementClick(root.refinementClicks.length - 1)
                    }
                    PreferenceButton {
                        HelpTip { text: qsTr("Ferme l’aperçu d’affinage et conserve le tracé précédent.") }
                        objectName: "maskRefineCancel"
                        visible: root.refinementBusy || root.refinementPreview
                        text: qsTr("Annuler")
                        onClicked: root.editor.cancelLocalMaskRefinement()
                    }
                }
                SectionNote {
                    objectName: "maskRefineClickHint"
                    Layout.fillWidth: true
                    visible: root.refinementClicking
                    text: root.editor.maskRefinementMessage
                          || qsTr("Cliquez sur une partie oubliée pour l’ajouter. Clic droit ou Alt+clic sur un débordement : le retirer.")
                    color: root.secondaryTextColor
                }
                // The clicks placed, numbered as in the photo: any one can be taken back.
                GuideClickList {
                    objectName: "maskRefineClickList"
                    Layout.fillWidth: true
                    visible: root.refinementClicking && root.refinementClicks.length > 0
                    clicks: root.refinementClicking ? root.refinementClicks : []
                    textColor: root.textColor
                    onHighlightedChanged: root.highlightedClick = highlighted
                    onRemoveRequested: (index) => root.editor.removeMaskRefinementClick(index)
                }
                SectionNote {
                    Layout.fillWidth: true
                    visible: text.length > 0
                    text: root.refinementBusy ? qsTr("Affinage du masque en cours…")
                          : root.refinementPreview ? (root.editor.maskRefinementByModel
                                                      ? qsTr("Aperçu de l’affinage par le modèle de détection")
                                                      : qsTr("Aperçu de l’affinage"))
                          : (root.editor.maskRefinementMessage || "")
                    color: root.secondaryTextColor
                }
                AdjustmentControl {
                    helpText: qsTr("Dose l’effet de tous les réglages du masque dans sa zone.")
                    id: opacityControl
                    objectName: "maskOpacity"
                    textColor: root.textColor
                    secondaryTextColor: root.secondaryTextColor
                    label: qsTr("Opacité (%)")
                    adjustmentKeys: root.currentMask ? ["mask/" + root.selectedMask] : []
                    holdHint: qsTr("Appui long pour voir la photo sans ce masque.")
                    valueText: Math.round(value)
                    maximumValue: 100
                    resetValue: 100
                    adjustmentEnabled: root.currentMask !== null
                    onValueEdited: (value) => { if (!root.syncing) root.controls.setOpacity(root.selectedMask, value / 100) }
                }

                Label {
                    Layout.fillWidth: true
                    text: qsTr("Zone")
                    font.bold: true
                    color: root.secondaryTextColor
                    padding: 0
                    background: Item { }
                }
                Repeater {
                    model: root.currentMask ? root.currentMask.shapes.length : 0
                    RowLayout {
                        id: shapeRow
                        required property int index
                        readonly property var modelData: (root.currentMask && root.currentMask.shapes[index]) || ({})
                        Layout.fillWidth: true
                        spacing: 4
                        PreferenceButton {
                            HelpTip { text: qsTr("Choisit la forme à modifier à l’intérieur du masque actif.") }
                            objectName: "maskShape_" + shapeRow.index
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            font.bold: shapeRow.index === root.selectedShape
                            text: {
                                const kind = root.kinds.find(k => k.key === shapeRow.modelData.kind)
                                const combine = root.combinations.find(c => c.key === shapeRow.modelData.combine)
                                if (shapeRow.modelData.kind === "rasterCorrection")
                                    return qsTr("Affinage du contour")
                                if (shapeRow.modelData.kind === "object" && shapeRow.modelData.missing)
                                    return (shapeRow.index > 0 && combine ? combine.label + " : " : "") + qsTr("Objet introuvable")
                                return (shapeRow.index > 0 && combine ? combine.label + " : " : "") + (kind ? kind.label : "")
                            }
                            onClicked: root.selectedShape = shapeRow.index
                        }
                        PreferenceButton {
                            HelpTip { text: qsTr("Retire cette forme de la zone du masque.") }
                            objectName: "maskShapeRemove_" + shapeRow.index
                            text: "✕"
                            Layout.preferredWidth: 30
                            enabled: root.currentMask && root.currentMask.shapes.length > 1
                            Accessible.name: qsTr("Retirer cette forme")
                            onClicked: root.controls.removeShape(root.selectedMask, shapeRow.index)
                        }
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    PreferenceComboBox {
                        HelpTip { text: qsTr("Choisit si la prochaine forme ajoute, retire ou recoupe la zone du masque.") }
                        id: combineSelector
                        objectName: "maskCombine"
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        model: root.combinations
                        textRole: "label"
                    }
                    PreferenceComboBox {
                        HelpTip { text: qsTr("Choisit l’outil qui dessinera la prochaine forme du masque.") }
                        id: kindSelector
                        objectName: "maskKind"
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        model: root.kinds
                        textRole: "label"
                    }
                }
                PreferenceButton {
                    HelpTip { text: qsTr("Ajoute la forme choisie au masque avec la combinaison sélectionnée.") }
                    objectName: "maskAddShape"
                    Layout.fillWidth: true
                    text: qsTr("Ajouter à la zone")
                    onClicked: root.addShape(root.kinds[kindSelector.currentIndex].key,
                                             root.combinations[combineSelector.currentIndex].key)
                }

                // The shape in hand: a brush paints on the image, the gradients have handles there.
                SectionNote {
                    objectName: "maskToolHint"
                    text: root.tool === "brush" ? qsTr("Peignez sur l'image.")
                        : root.tool === "polygon" ? qsTr("Tracez un contour. Il se ferme quand vous relâchez.")
                        : root.tool === "linear" ? qsTr("Déplacez les deux poignées sur l'image : effet entier avant la première, aucun après la seconde.")
                        : root.tool === "radial" ? qsTr("Déplacez le centre et les bords. Faites glisser l’anneau pour incliner l’ellipse.")
                        : root.tool === "triangle" || root.tool === "trapezoid" ? qsTr("Déplacez les extrémités pour orienter le cône et les poignées latérales pour l’élargir. Les largeurs sont relatives au grand côté de l’image.")
                        : root.tool === "luminanceRange" ? qsTr("Choisit les tons de l'image avant toute retouche.")
                        : root.tool === "object" ? qsTr("Zone choisie par le modèle de détection. Ajoutez, soustrayez ou intersectez une autre forme pour la corriger.") : ""
                }
                AdjustmentControl {
                    id: brushSizeControl
                    helpText: qsTr("Ajuste le diamètre du pinceau de masque, en pixels de la photo : jusqu’à 1 pixel pour les détails fins.")
                    objectName: "maskBrushSize"
                    visible: root.tool === "brush"
                    textColor: root.textColor
                    secondaryTextColor: root.secondaryTextColor
                    label: qsTr("Taille (px)")
                    valueText: Math.round(value)
                    minimumValue: 1
                    maximumValue: Math.max(2, Math.round(0.6 * root.photoLongSide))
                    resetValue: Math.max(1, Math.round(0.1 * root.photoLongSide))
                    increment: 1
                    adjustmentEnabled: true
                    // Shown again once the slider has taken the range of a new photo.
                    onMaximumValueChanged: Qt.callLater(root.showBrushSize)
                    onValueEdited: (value) => root.editBrushSize(value)
                }
                AdjustmentControl {
                    helpText: qsTr("Adoucit les bords des prochains coups de pinceau.")
                    objectName: "maskBrushFeather"
                    visible: root.tool === "brush"
                    textColor: root.textColor
                    secondaryTextColor: root.secondaryTextColor
                    label: qsTr("Contour progressif (%)")
                    valueText: Math.round(value)
                    maximumValue: 100
                    resetValue: 50
                    value: root.brushFeather * 100
                    adjustmentEnabled: true
                    onValueEdited: (value) => root.brushFeather = value / 100
                }
                AdjustmentControl {
                    helpText: qsTr("Dose la quantité de masque déposée par le pinceau.")
                    objectName: "maskBrushFlow"
                    visible: root.tool === "brush"
                    textColor: root.textColor
                    secondaryTextColor: root.secondaryTextColor
                    label: qsTr("Débit (%)")
                    valueText: Math.round(value)
                    minimumValue: 1
                    maximumValue: 100
                    resetValue: 100
                    value: root.brushFlow * 100
                    adjustmentEnabled: true
                    onValueEdited: (value) => root.brushFlow = value / 100
                }
                AdjustmentControl {
                    helpText: qsTr("Ajuste la largeur du cône près de son origine.")
                    id: startWidthControl
                    objectName: "maskStartWidth"
                    visible: root.tool === "trapezoid"
                    textColor: root.textColor
                    secondaryTextColor: root.secondaryTextColor
                    label: qsTr("Largeur au départ (%)")
                    minimumValue: 0; maximumValue: 800; resetValue: 12
                    valueText: Number(value).toLocaleString(Qt.locale(), "f", 1)
                    adjustmentEnabled: root.currentShape !== null
                    onValueEdited: (value) => root.sendShapeField("startWidth", value / 100)
                }
                AdjustmentControl {
                    helpText: qsTr("Ajuste la largeur du cône près de son extrémité.")
                    id: endWidthControl
                    objectName: "maskEndWidth"
                    visible: root.tool === "triangle" || root.tool === "trapezoid"
                    textColor: root.textColor
                    secondaryTextColor: root.secondaryTextColor
                    label: qsTr("Largeur à l’arrivée (%)")
                    minimumValue: 0; maximumValue: 800; resetValue: 40
                    valueText: Number(value).toLocaleString(Qt.locale(), "f", 1)
                    adjustmentEnabled: root.currentShape !== null
                    onValueEdited: (value) => root.sendShapeField("endWidth", value / 100)
                }
                AdjustmentControl {
                    helpText: qsTr("Étale la lumière du spot de la pointe vers la base.")
                    id: diffusionControl
                    objectName: "maskDiffusion"
                    visible: root.tool === "triangle" || root.tool === "trapezoid"
                    textColor: root.textColor
                    secondaryTextColor: root.secondaryTextColor
                    label: qsTr("Diffusion du spot (%)")
                    minimumValue: 0; maximumValue: 100; resetValue: 70
                    valueText: Math.round(value)
                    adjustmentEnabled: root.currentShape !== null
                    onValueEdited: (value) => root.sendShapeField("diffusion", value / 100)
                }
                AdjustmentControl {
                    helpText: qsTr("Adoucit la transition entre la zone de la forme et son extérieur.")
                    id: featherControl
                    objectName: "maskFeather"
                    visible: root.tool === "radial" || root.tool === "triangle" || root.tool === "trapezoid"
                    textColor: root.textColor
                    secondaryTextColor: root.secondaryTextColor
                    label: qsTr("Contour progressif (%)")
                    valueText: Math.round(value)
                    maximumValue: 100
                    resetValue: 50
                    adjustmentEnabled: true
                    onValueEdited: (value) => root.sendShapeField("feather", value / 100)
                }
                AdjustmentControl {
                    helpText: qsTr("Fait tourner la forme sélectionnée.")
                    id: angleControl
                    objectName: "maskAngle"
                    visible: root.tool === "radial"
                    textColor: root.textColor
                    secondaryTextColor: root.secondaryTextColor
                    label: qsTr("Angle")
                    valueText: Math.round(value) + "°"
                    minimumValue: -180
                    maximumValue: 180
                    adjustmentEnabled: true
                    onValueEdited: (value) => root.sendShapeField("angle", value)
                }
                AdjustmentControl {
                    helpText: qsTr("Fixe la limite sombre de la plage de luminance sélectionnée.")
                    id: rangeLowControl
                    objectName: "maskRangeLow"
                    visible: root.tool === "luminanceRange"
                    textColor: root.textColor
                    secondaryTextColor: root.secondaryTextColor
                    label: qsTr("Tons sombres (%)")
                    valueText: Math.round(value)
                    maximumValue: 100
                    adjustmentEnabled: true
                    onValueEdited: (value) => root.sendShapeField("rangeLow", value / 100)
                }
                AdjustmentControl {
                    helpText: qsTr("Fixe la limite claire de la plage de luminance sélectionnée.")
                    id: rangeHighControl
                    objectName: "maskRangeHigh"
                    visible: root.tool === "luminanceRange"
                    textColor: root.textColor
                    secondaryTextColor: root.secondaryTextColor
                    label: qsTr("Tons clairs (%)")
                    valueText: Math.round(value)
                    maximumValue: 100
                    resetValue: 100
                    adjustmentEnabled: true
                    onValueEdited: (value) => root.sendShapeField("rangeHigh", value / 100)
                }
                AdjustmentControl {
                    helpText: qsTr("Adoucit la transition aux limites de la plage de luminance.")
                    id: rangeFeatherControl
                    objectName: "maskRangeFeather"
                    visible: root.tool === "luminanceRange"
                    textColor: root.textColor
                    secondaryTextColor: root.secondaryTextColor
                    label: qsTr("Lissage (%)")
                    valueText: Math.round(value)
                    maximumValue: 100
                    resetValue: 10
                    adjustmentEnabled: true
                    onValueEdited: (value) => root.sendShapeField("rangeFeather", value / 100)
                }
                PreferenceCheckBox {
                    HelpTip { text: qsTr("Échange l’intérieur et l’extérieur de la forme.") }
                    id: invertedCheck
                    objectName: "maskInverted"
                    Layout.fillWidth: true
                    visible: root.tool !== "rasterCorrection"
                    text: qsTr("Inverser")
                    textColor: root.textColor
                    onToggled: root.sendShapeField("inverted", checked)
                }

                // Its values, added to the global settings in the zone.
                Repeater {
                    id: groupRepeater
                    model: root.groups
                    ColumnLayout {
                        id: group
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 6
                        function reload() {
                            for (let i = 0; i < settingRepeater.count; ++i) {
                                const control = settingRepeater.itemAt(i)
                                if (control)
                                    control.value = root.currentMask ? root.currentMask.values[control.modelData.key] : 0
                            }
                        }
                        Label {
                            Layout.fillWidth: true
                            text: group.modelData.title
                            font.bold: true
                            color: root.secondaryTextColor
                            padding: 0
                            background: Item { }
                        }
                        Repeater {
                            id: settingRepeater
                            model: group.modelData.settings
                            onItemAdded: root.syncValues()
                            AdjustmentControl {
                                required property var modelData
                                objectName: "maskValue_" + modelData.key
                                textColor: root.textColor
                                secondaryTextColor: root.secondaryTextColor
                                label: modelData.label
                                adjustmentKeys: root.currentMask ? ["mask/" + root.selectedMask + "/" + modelData.key] : []
                                helpText: modelData.help
                                valueText: Number(value).toLocaleString(Qt.locale(), "f", modelData.digits)
                                minimumValue: modelData.low
                                maximumValue: modelData.high
                                increment: modelData.step
                                // The same colours as the Settings tab's sliders.
                                trackColors: modelData.track || []
                                adjustmentEnabled: root.currentMask !== null
                                onValueEdited: (value) => { if (!root.syncing) root.controls.setValue(root.selectedMask, modelData.key, value) }
                            }
                        }
                    }
                }
            }

            Repeater {
                model: Math.max(0, root.masks.length - root.menusBefore)
                MaskMenuHeader {
                    required property int index
                    maskIndex: root.menusBefore + index
                }
            }
        }
    }
}
