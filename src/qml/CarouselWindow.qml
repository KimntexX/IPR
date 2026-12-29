import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Dialogs
import QtQuick.Layouts

// Fichier > Nouveau carrousel… and the photo menu's « Créer un carrousel… » (issue #95): a window
// of its own where the pages of an Instagram or TikTok carousel lie side by side on one strip.
// Photos are frames that may span pages; the export cuts the strip at the page boundaries. The
// session holds the carousel; this window only shows it and sends the user's gestures.
Window {
    id: root
    objectName: "carouselWindow"
    required property var session
    required property var preferences
    property var editor: null
    // The pages are exported for drive-photo: the main window opens the sending.
    signal sendRequested(var paths)

    readonly property var theme: preferences.theme
    readonly property int pageWidth: session ? session.pageWidth : 1080
    readonly property int pageHeight: session ? session.pageHeight : 1350
    readonly property int pageCount: session ? session.pages : 1
    readonly property var frames: session ? session.frames : []
    // Screen pixels per page pixel: the page height fits the canvas, times the zoom.
    property real zoom: 1
    readonly property real viewScale: Math.max(0.05, (canvas.height - stripTop - canvasMargin) / pageHeight) * zoom
    // The pages are shown apart, as the platforms show them, inside a margin of the canvas.
    // Only the view has these gaps: the strip itself is continuous and the export cuts it
    // exactly at the page boundaries.
    readonly property int pageGap: 6
    readonly property int canvasMargin: 28
    readonly property int stripTop: canvasMargin + 44
    readonly property real shownPageWidth: pageWidth * viewScale
    readonly property color canvasColour: Qt.darker(theme.panel, 1.35)
    property int selected: -1
    property bool showGuides: true
    readonly property bool instagramFormat: session && session.format !== "fullscreen"
    // What to do once the user answered the question about unsaved changes.
    property var pendingAction: null

    title: session ? qsTr("Carrousel — %1").arg(session.title) : qsTr("Carrousel")
    width: 1320
    height: 860
    minimumWidth: 960
    minimumHeight: 620
    color: theme.panel

    palette.window: theme.panel
    palette.windowText: theme.text
    palette.text: theme.text
    palette.buttonText: theme.text
    palette.base: Qt.darker(theme.panel, 1.10)
    palette.button: Qt.darker(theme.panel, 1.10)
    palette.mid: Qt.tint(theme.panel, Qt.rgba(theme.text.r, theme.text.g, theme.text.b, 0.25))
    palette.highlight: Qt.tint(theme.panel, Qt.rgba(theme.text.r, theme.text.g, theme.text.b, 0.25))
    palette.highlightedText: theme.text

    // Opens the window on a carousel made of these photos, or a blank one.
    function create(urls) {
        whenSaved(function() {
            session.newCarousel(urls || [])
            root.selected = -1
            root.present()
            root.watchLoading()
        })
    }
    function openCarousel() {
        whenSaved(function() { openDialog.open(); root.present() })
    }
    function present() {
        root.show()
        root.raise()
        root.requestActivate()
    }
    // Runs the action now, or after the user saved or dropped the unsaved changes.
    function whenSaved(action) {
        if (session && session.modified && session.frames.length > 0) {
            root.pendingAction = action
            root.present()
            unsavedDialog.open()
        } else {
            action()
        }
    }
    function save(then) {
        if (session.file.toString().length > 0) {
            if (session.save() && then)
                then()
        } else {
            saveDialog.then = then || null
            saveDialog.open()
        }
    }
    function addFromRibbon() {
        if (editor && editor.selectedImageCount > 0) {
            session.addPhotos(editor.selectedImageUrls)
            watchLoading()
        }
    }
    // Screen x of a page's left edge, and of a left or right edge in page units, gaps included.
    function pageX(page) { return page * (shownPageWidth + pageGap) }
    function leftX(units) { return units * shownPageWidth + Math.floor(units + 1e-9) * pageGap }
    function rightX(units) { return units * shownPageWidth + (Math.ceil(units - 1e-9) - 1) * pageGap }
    // Page units under a screen x of the strip: a gap counts as the end of the page before it.
    function unitsAt(x) {
        const page = Math.floor(x / (shownPageWidth + pageGap))
        const inside = (x - page * (shownPageWidth + pageGap)) / shownPageWidth
        return page + Math.max(0, Math.min(1, inside))
    }
    // Counts how many frames use each photo, for the ribbon's marks.
    readonly property var usedPhotos: {
        const used = {}
        for (let i = 0; i < frames.length; ++i)
            used[frames[i].photo] = (used[frames[i].photo] || 0) + 1
        return used
    }
    // Shows the loading popup while the photos just added are rendered.
    function watchLoading() {
        if (session && session.loading)
            loadingPopup.open()
    }
    function frameAt(index) { return index >= 0 && index < frames.length ? frames[index] : null }

    // Closing ends the carousel: saved, or dropped after the question; the next one starts blank.
    function reset() {
        loadingPopup.close()
        root.selected = -1
        if (session)
            session.newCarousel([])
    }
    onClosing: (close) => {
        if (session && session.modified && session.frames.length > 0) {
            close.accepted = false
            root.pendingAction = function() { root.reset(); root.hide() }
            unsavedDialog.open()
        } else {
            root.reset()
        }
    }
    onActiveChanged: if (active && session) session.refreshPhotos()

    Shortcut { sequences: [StandardKey.Undo]; enabled: session && session.canUndo; onActivated: session.undo() }
    Shortcut { sequences: [StandardKey.Redo]; enabled: session && session.canRedo; onActivated: session.redo() }
    Shortcut { sequences: [StandardKey.Save]; onActivated: root.save() }
    Shortcut {
        sequences: [StandardKey.Delete, "Backspace"]
        enabled: root.selected >= 0 && !nameField.activeFocus
        onActivated: { session.removeFrame(root.selected); root.selected = -1 }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Format, content, background, view, then file and export commands.
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: toolbar.implicitHeight + 16
            color: Qt.darker(root.theme.panel, 1.06)
            RowLayout {
                id: toolbar
                anchors.fill: parent
                anchors.margins: 8
                spacing: 8
                PreferenceComboBox {
                    id: formatBox
                    objectName: "carouselFormat"
                    Layout.preferredWidth: 280
                    model: session ? session.formats : []
                    textRole: "label"
                    valueRole: "key"
                    currentIndex: {
                        const all = session ? session.formats : []
                        for (let i = 0; i < all.length; ++i)
                            if (all[i].key === session.format) return i
                        return -1
                    }
                    onActivated: session.setFormat(currentValue)
                    HelpTip { text: qsTr("Choisit le format des pages ; Instagram recadre toutes les pages au format de la première.") }
                }
                PreferenceButton {
                    objectName: "carouselAddSelection"
                    text: qsTr("Ajouter la sélection")
                    enabled: root.editor && root.editor.selectedImageCount > 0
                    onClicked: root.addFromRibbon()
                    HelpTip { text: qsTr("Ajoute les photos sélectionnées dans le ruban, une par page, après les pages existantes.") }
                }
                PreferenceButton {
                    text: qsTr("Ajouter des photos…")
                    onClicked: photosDialog.open()
                    HelpTip { text: qsTr("Choisit des photos sur le disque et les ajoute, une par page.") }
                }
                PreferenceButton {
                    objectName: "carouselAddPage"
                    text: qsTr("Ajouter une page")
                    enabled: root.pageCount < (session ? session.maxPages : 35)
                    onClicked: session.insertPage(root.pageCount)
                    HelpTip { text: qsTr("Ajoute une page vide à la fin du carrousel.") }
                }
                PreferenceButton {
                    id: backgroundButton
                    objectName: "carouselBackground"
                    text: qsTr("Fond…")
                    onClicked: backgroundPopup.open()
                    HelpTip { text: qsTr("Règle la couleur ou l’image de fond, son flou et son assombrissement.") }
                }
                PreferenceCheckBox {
                    objectName: "carouselGuides"
                    text: qsTr("Repères")
                    checked: root.showGuides
                    onToggled: root.showGuides = checked
                    HelpTip { text: qsTr("Montre le recadrage de la grille du profil Instagram sur la première page et, en plein écran, la zone couverte par les boutons de TikTok.") }
                }
                Label { text: qsTr("Zoom") }
                Basic.Slider {
                    Layout.preferredWidth: 110
                    from: 0.4
                    to: 3
                    value: root.zoom
                    onMoved: root.zoom = value
                }
                Item { Layout.fillWidth: true }
                PreferenceButton {
                    text: qsTr("Annuler")
                    enabled: session && session.canUndo
                    onClicked: session.undo()
                }
                PreferenceButton {
                    text: qsTr("Rétablir")
                    enabled: session && session.canRedo
                    onClicked: session.redo()
                }
                PreferenceButton {
                    objectName: "carouselNew"
                    text: qsTr("Nouveau")
                    onClicked: root.create([])
                    HelpTip { text: qsTr("Commence un carrousel vide ; le carrousel en cours est d’abord enregistré si vous le souhaitez.") }
                }
                PreferenceButton {
                    text: qsTr("Ouvrir…")
                    onClicked: root.openCarousel()
                    HelpTip { text: qsTr("Ouvre un carrousel enregistré (.iprcarousel).") }
                }
                PreferenceButton {
                    objectName: "carouselSave"
                    text: qsTr("Enregistrer")
                    onClicked: root.save()
                    HelpTip { text: qsTr("Enregistre le carrousel : pages, cadres et liens vers les photos, sans les copier.") }
                }
                PreferenceButton {
                    objectName: "carouselExport"
                    text: qsTr("Exporter…")
                    enabled: session && !session.exporting && session.frames.length > 0
                    onClicked: exportDialog.open()
                    HelpTip { text: qsTr("Écrit une image JPEG par page, numérotée dans l’ordre, au format de la plateforme.") }
                }
                PreferenceButton {
                    objectName: "carouselSend"
                    text: qsTr("Envoyer vers drive-photo…")
                    visible: typeof exportDestinations !== "undefined" && exportDestinations !== null
                    enabled: session && !session.exporting && session.frames.length > 0
                    onClicked: session.preparePagesForSending(Number(root.preferences.value("export/quality")) || 92)
                    HelpTip { text: qsTr("Exporte les pages puis les envoie dans un dossier de drive-photo.") }
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: visible ? 30 : 0
            visible: root.instagramFormat && root.pageCount > (session ? session.instagramMaxPages : 20)
            color: "#7a4b12"
            Label {
                anchors.centerIn: parent
                color: "white"
                text: qsTr("Instagram n’accepte que %1 pages : les suivantes ne seront pas publiées.").arg(session ? session.instagramMaxPages : 20)
            }
        }

        // The strip: page headers, then the pages side by side with their frames.
        Flickable {
            id: canvas
            objectName: "carouselCanvas"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentWidth: strip.width + 2 * root.canvasMargin
            contentHeight: strip.y + strip.height + root.canvasMargin
            boundsBehavior: Flickable.StopAtBounds
            interactive: !editing
            property bool editing: false
            ScrollBar.horizontal: Basic.ScrollBar { policy: ScrollBar.AsNeeded }
            ScrollBar.vertical: Basic.ScrollBar { policy: ScrollBar.AsNeeded }

            Rectangle {
                width: Math.max(canvas.width, canvas.contentWidth)
                height: Math.max(canvas.height, canvas.contentHeight)
                color: root.canvasColour
            }
            MouseArea {
                width: Math.max(canvas.width, canvas.contentWidth)
                height: Math.max(canvas.height, canvas.contentHeight)
                onClicked: root.selected = -1
                onWheel: (wheel) => {
                    if (wheel.modifiers & Qt.ControlModifier) {
                        root.zoom = Math.max(0.4, Math.min(3, root.zoom * (wheel.angleDelta.y > 0 ? 1.1 : 1 / 1.1)))
                        wheel.accepted = true
                    } else {
                        wheel.accepted = false
                    }
                }
            }

            Row {
                x: strip.x
                y: root.canvasMargin
                spacing: root.pageGap
                Repeater {
                    model: root.pageCount
                    delegate: Item {
                        id: header
                        required property int index
                        width: root.shownPageWidth
                        height: 40
                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 4
                            anchors.rightMargin: 4
                            spacing: 4
                            Label {
                                text: qsTr("Page %1").arg(header.index + 1)
                                font.bold: true
                                color: root.instagramFormat && header.index >= (session ? session.instagramMaxPages : 20)
                                       ? "#e08a2c" : root.theme.text
                                Layout.fillWidth: true
                                elide: Text.ElideRight
                            }
                            PreferenceButton {
                                text: "◀"
                                implicitWidth: 30
                                enabled: header.index > 0
                                onClicked: session.movePage(header.index, header.index - 1)
                                HelpTip { text: qsTr("Avance la page d’un rang, avec ses photos.") }
                            }
                            PreferenceButton {
                                text: "▶"
                                implicitWidth: 30
                                enabled: header.index < root.pageCount - 1
                                onClicked: session.movePage(header.index, header.index + 1)
                                HelpTip { text: qsTr("Recule la page d’un rang, avec ses photos.") }
                            }
                            PreferenceButton {
                                text: "+"
                                implicitWidth: 30
                                enabled: root.pageCount < (session ? session.maxPages : 35)
                                onClicked: session.insertPage(header.index + 1)
                                HelpTip { text: qsTr("Insère une page vide après celle-ci.") }
                            }
                            PreferenceButton {
                                objectName: "carouselRemovePage" + header.index
                                text: "✕"
                                implicitWidth: 30
                                onClicked: { session.removePage(header.index); root.selected = -1 }
                                HelpTip { text: qsTr("Supprime la page et les photos qui y commencent. Annuler la rétablit.") }
                            }
                        }
                    }
                }
            }

            Item {
                id: strip
                objectName: "carouselStrip"
                x: Math.max(root.canvasMargin, (canvas.width - width) / 2)
                y: root.stripTop
                width: root.pageCount * root.shownPageWidth + (root.pageCount - 1) * root.pageGap
                height: root.pageHeight * root.viewScale
                clip: true

                // Each page shows its part of the background, which covers the whole strip.
                Repeater {
                    model: root.pageCount
                    delegate: Item {
                        required property int index
                        x: root.pageX(index)
                        width: root.shownPageWidth
                        height: strip.height
                        clip: true
                        Rectangle {
                            anchors.fill: parent
                            color: session ? session.backgroundColour : "white"
                        }
                        // The background photo repeats along the strip, one copy over its span of
                        // pages; each page shows its part. Blurred the way the export does it: drawn
                        // small, then enlarged.
                        Image {
                            readonly property int span: session ? session.backgroundSpan : 1
                            readonly property real reduction: session && session.backgroundBlur > 0
                                ? Math.max(1, session.backgroundBlur * 0.08 * root.pageHeight * root.viewScale / 2) : 1
                            x: -(parent.index % span) * root.shownPageWidth
                            width: span * root.shownPageWidth
                            height: strip.height
                            visible: session && session.backgroundPreview.toString().length > 0
                            source: session ? session.backgroundPreview : ""
                            fillMode: Image.PreserveAspectCrop
                            asynchronous: true
                            smooth: true
                            sourceSize.width: Math.max(8, Math.round(width / reduction))
                            sourceSize.height: Math.max(8, Math.round(height / reduction))
                        }
                        Rectangle {
                            anchors.fill: parent
                            color: "black"
                            opacity: session ? session.backgroundDim : 0
                        }
                    }
                }

                Repeater {
                    model: root.frames
                    delegate: Item {
                        id: frameItem
                        required property var modelData
                        required property int index
                        readonly property bool isSelected: root.selected === index
                        // The rectangle while it is dragged, in page units; null otherwise.
                        property var live: null
                        property real panX: 0
                        property real panY: 0
                        readonly property var shown: live ? live : modelData
                        x: root.leftX(shown.x)
                        y: shown.y * root.pageHeight * root.viewScale
                        width: Math.max(1, root.rightX(shown.x + shown.width) - x)
                        height: shown.height * root.pageHeight * root.viewScale
                        z: isSelected ? 2 : 1
                        clip: true

                        Image {
                            id: photo
                            source: frameItem.modelData.preview
                            asynchronous: true
                            cache: false
                            smooth: true
                            readonly property bool placed: frameItem.modelData.ready
                            fillMode: placed ? Image.Stretch : Image.PreserveAspectCrop
                            width: placed ? frameItem.width / frameItem.modelData.sourceWidth : frameItem.width
                            height: placed ? frameItem.height / frameItem.modelData.sourceHeight : frameItem.height
                            x: (placed ? -frameItem.modelData.sourceX * width : 0) + frameItem.panX
                            y: (placed ? -frameItem.modelData.sourceY * height : 0) + frameItem.panY
                            sourceSize.width: 1600
                            sourceSize.height: 1600
                        }
                        Rectangle {
                            anchors.fill: parent
                            visible: frameItem.modelData.missing
                            color: "#b03030"
                            opacity: 0.75
                            Label {
                                anchors.centerIn: parent
                                width: parent.width - 12
                                wrapMode: Text.Wrap
                                horizontalAlignment: Text.AlignHCenter
                                color: "white"
                                text: qsTr("Photo introuvable : %1").arg(frameItem.modelData.name)
                            }
                        }
                        Label {
                            anchors.left: parent.left
                            anchors.bottom: parent.bottom
                            anchors.margins: 4
                            visible: !frameItem.modelData.ready && !frameItem.modelData.missing
                            text: qsTr("Rendu avec la recette…")
                            color: "white"
                            font.pointSize: 9
                            background: Rectangle { color: "#80000000"; radius: 3 }
                            padding: 3
                        }

                        // Drag: moves the frame, snapped to the pages and the other frames (Alt
                        // frees it). Ctrl+drag moves the photo inside its frame; the wheel zooms.
                        MouseArea {
                            id: moveArea
                            anchors.fill: parent
                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                            hoverEnabled: true
                            cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                            property point start
                            property var startRect
                            property bool panning: false
                            onPressed: (mouse) => {
                                root.selected = frameItem.index
                                if (mouse.button === Qt.RightButton) {
                                    frameMenu.frame = frameItem.index
                                    frameMenu.popup()
                                    return
                                }
                                const point = mapToItem(strip, mouse.x, mouse.y)
                                start = Qt.point(point.x, point.y)
                                startRect = Qt.rect(frameItem.modelData.x, frameItem.modelData.y,
                                                    frameItem.modelData.width, frameItem.modelData.height)
                                panning = (mouse.modifiers & Qt.ControlModifier) && frameItem.modelData.ready
                                canvas.editing = true
                            }
                            onPositionChanged: (mouse) => {
                                if (!pressed || !startRect)
                                    return
                                const point = mapToItem(strip, mouse.x, mouse.y)
                                const dx = point.x - start.x
                                const dy = point.y - start.y
                                if (panning) {
                                    frameItem.panX = dx
                                    frameItem.panY = dy
                                    return
                                }
                                const moved = Qt.rect(startRect.x + root.unitsAt(point.x) - root.unitsAt(start.x),
                                                      startRect.y + dy / (root.pageHeight * root.viewScale),
                                                      startRect.width, startRect.height)
                                frameItem.live = (mouse.modifiers & Qt.AltModifier) ? moved
                                                 : session.snapped(frameItem.index, moved)
                            }
                            onReleased: {
                                canvas.editing = false
                                if (panning) {
                                    const dx = frameItem.panX / frameItem.width
                                    const dy = frameItem.panY / frameItem.height
                                    frameItem.panX = 0
                                    frameItem.panY = 0
                                    session.panFrame(frameItem.index, dx, dy)
                                } else if (frameItem.live) {
                                    const rect = frameItem.live
                                    frameItem.live = null
                                    session.setFrameRect(frameItem.index, rect)
                                }
                                startRect = null
                                panning = false
                            }
                            onWheel: (wheel) => {
                                if (wheel.modifiers & Qt.ControlModifier) {
                                    wheel.accepted = false
                                    return
                                }
                                root.selected = frameItem.index
                                zoomCommit.frame = frameItem.index
                                zoomCommit.zoom = (zoomCommit.running && zoomCommit.frame === frameItem.index
                                                   ? zoomCommit.zoom : frameItem.modelData.zoom)
                                                  * (wheel.angleDelta.y > 0 ? 1.08 : 1 / 1.08)
                                zoomCommit.restart()
                            }
                            onDoubleClicked: session.fitFrame(frameItem.index, frameItem.modelData.width < 0.999 || frameItem.modelData.height < 0.999)
                        }

                        Rectangle {
                            anchors.fill: parent
                            color: "transparent"
                            border.width: frameItem.isSelected ? 2 : (moveArea.containsMouse ? 1 : 0)
                            border.color: frameItem.isSelected ? "#3d8bfd" : "#c0ffffff"
                        }

                        // Corner handles resize the frame, keeping the opposite corner.
                        Repeater {
                            model: frameItem.isSelected ? 4 : 0
                            delegate: Rectangle {
                                id: handle
                                required property int index
                                readonly property bool onRight: index === 1 || index === 2
                                readonly property bool onBottom: index >= 2
                                width: 14
                                height: 14
                                radius: 3
                                color: "#3d8bfd"
                                border.color: "white"
                                x: onRight ? frameItem.width - width : 0
                                y: onBottom ? frameItem.height - height : 0
                                z: 3
                                MouseArea {
                                    anchors.fill: parent
                                    anchors.margins: -6
                                    cursorShape: (handle.onRight !== handle.onBottom) ? Qt.SizeBDiagCursor : Qt.SizeFDiagCursor
                                    property point start
                                    property var startRect
                                    onPressed: (mouse) => {
                                        const point = mapToItem(strip, mouse.x, mouse.y)
                                        start = Qt.point(point.x, point.y)
                                        startRect = Qt.rect(frameItem.modelData.x, frameItem.modelData.y,
                                                            frameItem.modelData.width, frameItem.modelData.height)
                                        canvas.editing = true
                                    }
                                    onPositionChanged: (mouse) => {
                                        if (!pressed || !startRect)
                                            return
                                        const point = mapToItem(strip, mouse.x, mouse.y)
                                        const dx = root.unitsAt(point.x) - root.unitsAt(start.x)
                                        let dy = (point.y - start.y) / (root.pageHeight * root.viewScale)
                                        let left = startRect.x, top = startRect.y
                                        let w = startRect.width + (handle.onRight ? dx : -dx)
                                        let h = startRect.height + (handle.onBottom ? dy : -dy)
                                        if (mouse.modifiers & Qt.ShiftModifier) {
                                            // Shift keeps the frame's shape.
                                            const ratio = startRect.width * root.pageWidth / (startRect.height * root.pageHeight)
                                            h = w * root.pageWidth / ratio / root.pageHeight
                                        }
                                        w = Math.max(0.05, w)
                                        h = Math.max(0.05, h)
                                        if (!handle.onRight) left = startRect.x + startRect.width - w
                                        if (!handle.onBottom) top = startRect.y + startRect.height - h
                                        frameItem.live = Qt.rect(left, top, w, h)
                                    }
                                    onReleased: {
                                        canvas.editing = false
                                        if (frameItem.live) {
                                            const rect = frameItem.live
                                            frameItem.live = null
                                            session.setFrameRect(frameItem.index, rect)
                                        }
                                        startRect = null
                                    }
                                }
                            }
                        }
                    }
                }

                // The gaps between pages, above the photos: the export cuts exactly there.
                Repeater {
                    model: Math.max(0, root.pageCount - 1)
                    delegate: Rectangle {
                        required property int index
                        x: root.pageX(index + 1) - root.pageGap
                        width: root.pageGap
                        height: strip.height
                        color: root.canvasColour
                        z: 5
                    }
                }

                // Instagram's profile grid shows the first page cropped to 3:4.
                Item {
                    visible: root.showGuides && root.instagramFormat && session
                    z: 6
                    readonly property rect crop: session ? session.gridCrop : Qt.rect(0, 0, 0, 0)
                    x: crop.x * root.viewScale
                    y: crop.y * root.viewScale
                    width: crop.width * root.viewScale
                    height: crop.height * root.viewScale
                    Rectangle {
                        anchors.fill: parent
                        color: "transparent"
                        border.color: "#ffd54f"
                        border.width: 1
                    }
                    Label {
                        anchors.top: parent.top
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.topMargin: 4
                        text: qsTr("Grille du profil (3:4)")
                        color: "#ffd54f"
                        font.pointSize: 9
                        background: Rectangle { color: "#a0000000"; radius: 3 }
                        padding: 3
                    }
                }
                // TikTok's buttons and caption cover the edges of a full-screen page.
                Repeater {
                    model: root.showGuides && session && session.format === "fullscreen" ? root.pageCount : 0
                    delegate: Rectangle {
                        required property int index
                        readonly property rect area: session.safeArea
                        x: root.pageX(index) + area.x * root.viewScale
                        y: area.y * root.viewScale
                        width: area.width * root.viewScale
                        height: area.height * root.viewScale
                        z: 6
                        color: "transparent"
                        border.color: "#80ffffff"
                        border.width: 1
                    }
                }
            }
        }

        // The photos of the main window's folder: a double-click adds one at the end, a drag
        // places it on the page where it is dropped.
        Rectangle {
            id: photoRibbon
            objectName: "carouselRibbon"
            Layout.fillWidth: true
            Layout.preferredHeight: 128
            color: Qt.darker(root.theme.panel, 1.06)
            ListView {
                id: ribbonList
                anchors.fill: parent
                anchors.margins: 8
                anchors.rightMargin: showAllButton.visible ? showAllButton.width + 16 : 8
                orientation: ListView.Horizontal
                clip: true
                model: root.editor ? root.editor.imageModel : null
                ScrollBar.horizontal: Basic.ScrollBar { policy: ScrollBar.AsNeeded }
                // A photo taken out of the choices keeps its row, without width.
                delegate: Item {
                    id: ribbonSlot
                    required property string fileName
                    required property url fileUrl
                    required property int index
                    readonly property bool hidden: session && session.hiddenPhotos.indexOf(fileUrl.toString()) >= 0
                    width: hidden ? 0 : 110
                    height: ribbonList.height
                    visible: !hidden
                    Rectangle {
                        id: ribbonPhoto
                        readonly property string fileName: ribbonSlot.fileName
                        readonly property url fileUrl: ribbonSlot.fileUrl
                        readonly property int uses: root.usedPhotos[fileUrl.toString()] || 0
                        objectName: "carouselRibbonPhoto" + ribbonSlot.index
                        width: 104
                        height: ribbonList.height - 10
                        radius: 3
                        color: "#20262f"
                        border.width: ribbonArea.containsMouse ? 2 : 1
                        border.color: ribbonArea.containsMouse ? "#3d8bfd" : "#465364"
                        clip: true
                        Image {
                            anchors.fill: parent
                            anchors.margins: 2
                            anchors.bottomMargin: 18
                            source: root.editor ? root.editor.thumbnailSource(ribbonPhoto.fileUrl, root.editor.displayRevision) : ""
                            sourceSize.width: 200
                            sourceSize.height: 160
                            fillMode: Image.PreserveAspectFit
                            asynchronous: true
                            opacity: ribbonPhoto.uses > 0 ? 0.55 : 1
                        }
                        Label {
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            anchors.margins: 3
                            text: ribbonPhoto.fileName
                            elide: Text.ElideMiddle
                            font.pointSize: 8
                            horizontalAlignment: Text.AlignHCenter
                        }
                        Label {
                            anchors.top: parent.top
                            anchors.right: parent.right
                            anchors.margins: 4
                            visible: ribbonPhoto.uses > 0
                            text: ribbonPhoto.uses > 1 ? "✓ " + ribbonPhoto.uses : "✓"
                            color: "white"
                            font.bold: true
                            padding: 2
                            background: Rectangle { color: "#3d8bfd"; radius: 3 }
                        }
                        MouseArea {
                            id: ribbonArea
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: dragging ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                            property point pressedAt
                            property bool dragging: false
                            ToolTip.visible: containsMouse && !dragging
                            ToolTip.delay: 600
                            ToolTip.text: qsTr("%1 — double-clic pour l’ajouter à la fin, ou glissez-la sur une page.").arg(ribbonPhoto.fileName)
                            onPressed: (mouse) => { pressedAt = Qt.point(mouse.x, mouse.y); dragging = false }
                            onPositionChanged: (mouse) => {
                                if (!pressed)
                                    return
                                if (!dragging && Math.hypot(mouse.x - pressedAt.x, mouse.y - pressedAt.y) > 6) {
                                    dragging = true
                                    dragProxy.source = root.editor.thumbnailSource(ribbonPhoto.fileUrl)
                                }
                                if (dragging) {
                                    const point = mapToItem(root.contentItem, mouse.x, mouse.y)
                                    dragProxy.x = point.x - dragProxy.width / 2
                                    dragProxy.y = point.y - dragProxy.height / 2
                                    dragProxy.visible = true
                                }
                            }
                            onReleased: (mouse) => {
                                if (!dragging)
                                    return
                                dragging = false
                                dragProxy.visible = false
                                const point = mapToItem(strip, mouse.x, mouse.y)
                                const overCanvas = mapToItem(canvas, mouse.x, mouse.y)
                                if (overCanvas.x < 0 || overCanvas.y < 0 || overCanvas.x > canvas.width || overCanvas.y > canvas.height)
                                    return
                                const page = point.x > strip.width ? root.pageCount : Math.floor(root.unitsAt(Math.max(0, point.x)))
                                session.addPhotoAt(ribbonPhoto.fileUrl.toString(), Math.min(page, root.pageCount))
                            }
                            onCanceled: { dragging = false; dragProxy.visible = false }
                            onDoubleClicked: session.addPhotos([ribbonPhoto.fileUrl.toString()])
                        }
                        // Takes the photo out of the ribbon's choices; the file is not touched.
                        Basic.ToolButton {
                            objectName: "carouselRibbonHide" + ribbonSlot.index
                            anchors.top: parent.top
                            anchors.left: parent.left
                            anchors.margins: 2
                            width: 22
                            height: 22
                            visible: ribbonArea.containsMouse || hovered
                            text: "✕"
                            font.pointSize: 8
                            background: Rectangle { color: parent.hovered ? "#b03030" : "#a0000000"; radius: 3 }
                            palette.buttonText: "white"
                            onClicked: session.hidePhoto(ribbonPhoto.fileUrl.toString())
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("Retirer cette photo du ruban du carrousel. Le fichier n’est pas supprimé.")
                        }
                    }
                }
            }
            PreferenceButton {
                id: showAllButton
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.rightMargin: 8
                visible: session && session.hiddenPhotos.length > 0
                text: qsTr("Réafficher (%1)").arg(session ? session.hiddenPhotos.length : 0)
                onClicked: session.showAllPhotos()
                HelpTip { text: qsTr("Remet dans le ruban les photos que vous en avez retirées.") }
            }
            Label {
                anchors.centerIn: parent
                visible: ribbonList.count === 0
                opacity: 0.7
                text: qsTr("Ouvrez un dossier dans la fenêtre principale : ses photos s’affichent ici.")
            }
        }

        // Messages, export progress and the page size.
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 34
            color: Qt.darker(root.theme.panel, 1.06)
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 10
                spacing: 10
                Label {
                    objectName: "carouselMessage"
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                    text: session ? session.message : ""
                    color: session && session.messageIsError ? "#e55353" : root.theme.text
                }
                Basic.ProgressBar {
                    visible: session && session.exporting
                    Layout.preferredWidth: 200
                    value: session ? session.exportProgress : 0
                }
                PreferenceButton {
                    visible: session && session.exporting
                    text: qsTr("Annuler l’export")
                    onClicked: session.cancelExport()
                }
                Label {
                    text: qsTr("%1 × %2 px par page · %n page(s)", "", root.pageCount).arg(root.pageWidth).arg(root.pageHeight)
                    opacity: 0.8
                }
            }
        }
    }

    // The thumbnail under the pointer while a photo is dragged from the ribbon.
    Image {
        id: dragProxy
        parent: root.contentItem
        visible: false
        width: 96
        height: 72
        z: 100
        opacity: 0.8
        fillMode: Image.PreserveAspectFit
        sourceSize.width: 200
        sourceSize.height: 160
        asynchronous: true
    }

    // While the photos just added are rendered with their recipes.
    Basic.Popup {
        id: loadingPopup
        objectName: "carouselLoading"
        anchors.centerIn: Overlay.overlay
        modal: true
        closePolicy: Popup.NoAutoClose
        padding: 20
        background: Rectangle { color: root.theme.panel; border.color: root.palette.mid; radius: 8 }
        contentItem: ColumnLayout {
            spacing: 12
            Basic.BusyIndicator {
                Layout.alignment: Qt.AlignHCenter
                running: loadingPopup.visible
            }
            Label {
                Layout.alignment: Qt.AlignHCenter
                text: qsTr("Chargement des photos…")
                font.bold: true
            }
            Label {
                objectName: "carouselLoadingCount"
                Layout.alignment: Qt.AlignHCenter
                text: qsTr("%1 / %2 photos rendues avec leurs réglages")
                      .arg(session ? session.loadedPhotos : 0).arg(session ? session.photosToLoad : 0)
            }
            PreferenceButton {
                Layout.alignment: Qt.AlignHCenter
                text: qsTr("Continuer sans attendre")
                onClicked: loadingPopup.close()
            }
        }
    }

    Timer {
        id: zoomCommit
        property int frame: -1
        property real zoom: 1
        interval: 300
        onTriggered: session.setFrameZoom(frame, zoom)
    }

    AppMenu {
        id: frameMenu
        property int frame: -1
        palette: root.palette
        width: 300
        ActionMenuItem {
            text: qsTr("Faire pivoter d’un quart de tour")
            onTriggered: session.turnFrame(frameMenu.frame)
        }
        ActionMenuItem {
            text: qsTr("Remplir la page")
            onTriggered: session.fitFrame(frameMenu.frame, true)
        }
        ActionMenuItem {
            text: qsTr("Ajuster à la page")
            onTriggered: session.fitFrame(frameMenu.frame, false)
        }
        Basic.MenuSeparator { }
        ActionMenuItem {
            text: qsTr("Mettre au premier plan")
            onTriggered: { session.arrangeFrame(frameMenu.frame, true); root.selected = -1 }
        }
        ActionMenuItem {
            text: qsTr("Mettre à l’arrière-plan")
            onTriggered: { session.arrangeFrame(frameMenu.frame, false); root.selected = -1 }
        }
        Basic.MenuSeparator { }
        ActionMenuItem {
            text: qsTr("Utiliser comme fond")
            onTriggered: {
                const frame = root.frameAt(frameMenu.frame)
                if (frame) session.setBackgroundImage(frame.photo)
            }
        }
        ActionMenuItem {
            text: qsTr("Retirer du carrousel")
            onTriggered: { session.removeFrame(frameMenu.frame); root.selected = -1 }
        }
    }

    Basic.Popup {
        id: backgroundPopup
        parent: backgroundButton
        y: backgroundButton.height + 4
        width: 340
        padding: 12
        background: Rectangle { color: root.theme.panel; border.color: root.palette.mid; radius: 6 }
        contentItem: ColumnLayout {
            spacing: 8
            RowLayout {
                Label { text: qsTr("Couleur"); Layout.fillWidth: true }
                Rectangle {
                    Layout.preferredWidth: 46
                    Layout.preferredHeight: 24
                    radius: 4
                    color: session ? session.backgroundColour : "white"
                    border.color: root.palette.mid
                    MouseArea {
                        anchors.fill: parent
                        onClicked: {
                            colourDialog.selectedColor = session.backgroundColour
                            colourDialog.open()
                        }
                    }
                }
            }
            RowLayout {
                Label {
                    Layout.fillWidth: true
                    elide: Text.ElideMiddle
                    text: session && session.backgroundName.length > 0 ? qsTr("Image : %1").arg(session.backgroundName)
                                                                       : qsTr("Pas d’image de fond")
                }
                PreferenceButton {
                    text: qsTr("Choisir…")
                    onClicked: backgroundDialog.open()
                }
                PreferenceButton {
                    text: qsTr("Retirer")
                    visible: session && session.backgroundName.length > 0
                    onClicked: session.setBackgroundImage("")
                }
            }
            Label { text: qsTr("Flou") }
            Basic.Slider {
                Layout.fillWidth: true
                from: 0
                to: 1
                value: session ? session.backgroundBlur : 0
                onPressedChanged: if (!pressed) session.setBackgroundBlur(value)
            }
            Label { text: qsTr("Assombrir") }
            Basic.Slider {
                Layout.fillWidth: true
                from: 0
                to: 0.9
                value: session ? session.backgroundDim : 0
                onPressedChanged: if (!pressed) session.setBackgroundDim(value)
            }
        }
    }

    ColorPickerDialog {
        id: colourDialog
        title: qsTr("Couleur du fond")
        preferences: root.preferences
        onAccepted: session.setBackgroundColour(colourDialog.selectedColor)
    }

    FileDialog {
        id: photosDialog
        title: qsTr("Ajouter des photos au carrousel")
        fileMode: FileDialog.OpenFiles
        nameFilters: [qsTr("Photos (*.cr2 *.cr3 *.dng *.nef *.arw *.raf *.orf *.rw2 *.jpg *.jpeg *.tif *.tiff *.png)"),
                      qsTr("Tous les fichiers (*)")]
        onAccepted: {
            session.addPhotos(selectedFiles.map(function(url) { return url.toString() }))
            root.watchLoading()
        }
    }
    FileDialog {
        id: backgroundDialog
        title: qsTr("Image de fond du carrousel")
        fileMode: FileDialog.OpenFile
        nameFilters: photosDialog.nameFilters
        onAccepted: session.setBackgroundImage(selectedFile)
    }
    FileDialog {
        id: openDialog
        title: qsTr("Ouvrir un carrousel")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("Carrousels IPR (*.iprcarousel)")]
        onAccepted: {
            if (session.open(selectedFile))
                root.selected = -1
        }
    }
    FileDialog {
        id: saveDialog
        property var then: null
        title: qsTr("Enregistrer le carrousel")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "iprcarousel"
        nameFilters: [qsTr("Carrousels IPR (*.iprcarousel)")]
        onAccepted: {
            if (session.saveAs(selectedFile) && then)
                then()
            then = null
        }
        onRejected: then = null
    }
    FolderDialog {
        id: exportFolderDialog
        title: qsTr("Dossier des pages")
        onAccepted: folderField.text = selectedFolder.toString()
    }

    Basic.Dialog {
        id: exportDialog
        objectName: "carouselExportDialog"
        title: qsTr("Exporter les pages")
        anchors.centerIn: Overlay.overlay
        width: 560
        modal: true
        padding: 16
        background: Rectangle { color: root.theme.panel; border.color: root.palette.mid; radius: 6 }
        header: Label {
            text: exportDialog.title
            font.bold: true
            font.pointSize: 13
            padding: 14
            color: root.theme.text
        }
        onOpened: {
            nameField.text = session.suggestedName()
            qualityBox.value = Number(root.preferences.value("export/quality")) || 92
        }
        contentItem: GridLayout {
            columns: 3
            columnSpacing: 10
            rowSpacing: 10
            Label { text: qsTr("Nom") }
            PreferenceTextField {
                id: nameField
                objectName: "carouselExportName"
                Layout.fillWidth: true
                Layout.columnSpan: 2
            }
            Label { text: qsTr("Dossier") }
            PreferenceTextField {
                id: folderField
                objectName: "carouselExportFolder"
                Layout.fillWidth: true
                readOnly: true
                placeholderText: qsTr("Choisissez un dossier")
            }
            PreferenceButton {
                text: qsTr("Choisir…")
                onClicked: exportFolderDialog.open()
            }
            Label { text: qsTr("Qualité JPEG") }
            PreferenceSpinBox {
                id: qualityBox
                from: 60
                to: 100
                value: 92
            }
            Item { }
            Label {
                Layout.columnSpan: 3
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                opacity: 0.8
                text: qsTr("Fichiers %1_01.jpg à %1_%2.jpg, en sRGB, %3 × %4 px. Un fichier existant n’est jamais remplacé.")
                      .arg(nameField.text.length > 0 ? nameField.text : "carrousel")
                      .arg(String(root.pageCount).padStart(2, "0")).arg(root.pageWidth).arg(root.pageHeight)
            }
        }
        footer: RowLayout {
            spacing: 10
            Item { Layout.fillWidth: true }
            PreferenceButton {
                text: qsTr("Annuler")
                Layout.bottomMargin: 12
                onClicked: exportDialog.close()
            }
            PreferenceButton {
                objectName: "carouselExportStart"
                text: qsTr("Exporter")
                Layout.rightMargin: 14
                Layout.bottomMargin: 12
                enabled: folderField.text.length > 0
                onClicked: {
                    session.exportPages(folderField.text, nameField.text, qualityBox.value)
                    exportDialog.close()
                }
            }
        }
    }

    Basic.Dialog {
        id: unsavedDialog
        objectName: "carouselUnsavedDialog"
        title: qsTr("Enregistrer le carrousel ?")
        anchors.centerIn: Overlay.overlay
        width: 480
        modal: true
        padding: 16
        background: Rectangle { color: root.theme.panel; border.color: root.palette.mid; radius: 6 }
        header: Label {
            text: unsavedDialog.title
            font.bold: true
            font.pointSize: 13
            padding: 14
            color: root.theme.text
        }
        contentItem: Label {
            wrapMode: Text.Wrap
            text: qsTr("Le carrousel « %1 » a des changements qui ne sont pas enregistrés.").arg(session ? session.title : "")
        }
        footer: RowLayout {
            spacing: 10
            Item { Layout.fillWidth: true }
            PreferenceButton {
                text: qsTr("Annuler")
                Layout.bottomMargin: 12
                onClicked: { root.pendingAction = null; unsavedDialog.close() }
            }
            PreferenceButton {
                text: qsTr("Ne pas enregistrer")
                Layout.bottomMargin: 12
                onClicked: {
                    const action = root.pendingAction
                    root.pendingAction = null
                    unsavedDialog.close()
                    if (action) action()
                }
            }
            PreferenceButton {
                text: qsTr("Enregistrer")
                Layout.rightMargin: 14
                Layout.bottomMargin: 12
                onClicked: {
                    const action = root.pendingAction
                    root.pendingAction = null
                    unsavedDialog.close()
                    root.save(action)
                }
            }
        }
    }

    Connections {
        target: root.session
        function onReadyToSend(paths) { root.sendRequested(paths) }
        function onLoadingChanged() {
            if (!root.session.loading)
                loadingPopup.close()
        }
    }
}
