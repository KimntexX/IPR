import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root
    objectName: "imageViewport"
    clip: true

    property url source
    property url originalSource
    // The whole image at full resolution, once rendered: shown when the zoom enlarges the
    // preview. detailRatio: full-resolution pixels per preview pixel (1: none to show).
    property url detailSource
    property real detailRatio: 1
    property bool detailRendering: false
    // Tiles of the full resolution, {x, y, width, height, source} in pixels of detailSize (the
    // displayed image at full resolution); the visible part goes back by detailViewReported.
    property var detailTiles: []
    // The original's tiles, same form, shown on its side of the comparison or while held.
    property var originalDetailTiles: []
    property size detailSize: Qt.size(0, 0)
    // Where the tiles spread from: the pointer after a zoom, the view's centre after a move (-1).
    property real detailFocusX: -1
    property real detailFocusY: -1
    signal detailViewReported(real x, real y, real width, real height, real focusX, real focusY)
    property bool comparisonEnabled: false
    property bool originalHeld: false
    property real comparisonPosition: 0.5
    // Stable photo identity: preview URLs change on every adjustment.
    property string imageKey: ""
    property bool hasImage: false
    // The camera's preview while the photo develops, empty otherwise: once IPR's rendering
    // replaces it, it fades out over the rendering instead of jumping to it (#91).
    property string cameraSource: ""
    property Action exportAction: null
    property color textColor: "#edf2f8"
    property color panelColor: "#2a3039"
    signal contextMenuRequested(real x, real y)
    // Point colour eyedropper: a click reports its place in [0, 1] of the image.
    property bool picking: false
    signal pointPicked(real x, real y)
    signal pickingCancelled()
    // The signature the photo's exports carry (ImageEditor::signature), shown over the preview.
    property var signature: ({})
    // The crop frame, over the whole canvas, while the Geometry tab is open.
    property bool cropEditing: false
    property var geometry: ({})
    property bool showGeometryGrid: false
    signal cropEdited(real x, real y, real width, real height)
    // The shape in hand on the Masks tab, null otherwise.
    property var maskShape: null
    property real maskBrushSize: 0.05
    signal maskShapeEdited(var values)
    signal maskStrokeDrawn(var points)
    signal maskObjectClicked(real x, real y, bool positive)
    property real previewWidth: 0
    property real previewHeight: 0
    property bool fitMode: true
    property real manualScale: 1
    property real offsetX: 0
    property real offsetY: 0
    // Percentages and 100 % count the file's pixels; scales stay in preview pixels.
    readonly property real actualScale: Math.max(1, detailRatio)
    readonly property real maximumScale: 4 * Math.max(2, detailRatio)
    readonly property real fitScale: previewWidth > 0 && previewHeight > 0
        ? Math.min(1, width / previewWidth, height / previewHeight) : 1
    readonly property real minimumScale: Math.min(fitScale, 0.05)
    readonly property real zoomScale: fitMode ? fitScale : manualScale
    readonly property real imageLeft: (width - previewWidth * zoomScale) / 2 + offsetX
    readonly property real imageTop: (height - previewHeight * zoomScale) / 2 + offsetY
    // Ready too while a newer preview of the same photo loads: the former stays on screen.
    readonly property bool imageReady: hasImage
        && (canvas.status === Image.Ready || (canvas.status === Image.Loading && canvas.readyKey === imageKey))
        && previewWidth > 0 && previewHeight > 0 && width > 0 && height > 0
    readonly property bool canPan: imageReady && (canvas.width > width || canvas.height > height)
    readonly property bool comparisonReady: imageReady && originalCanvas.status === Image.Ready
        && originalCanvas.sourceSize.width === previewWidth
        && originalCanvas.sourceSize.height === previewHeight
    readonly property bool showingOriginal: originalHeld && comparisonReady
    readonly property bool showingComparison: comparisonEnabled && comparisonReady && !showingOriginal
    // At fit the provider reduces the preview to the exact displayed size (area
    // average): sharper than the mipmapped GPU minification, which blends two
    // pre-reduced levels, and without the aliasing of a plain bilinear one.
    readonly property bool exactFit: fitMode && fitScale < 1 && imageReady
    // in device pixels: the reduction targets the screen's real pixels (Windows scaling)
    readonly property real devicePixelRatio: Screen.devicePixelRatio > 0 ? Screen.devicePixelRatio : 1
    readonly property size fitPixels: Qt.size(Math.round(previewWidth * fitScale * devicePixelRatio),
                                              Math.round(previewHeight * fitScale * devicePixelRatio))
    readonly property real maxOffsetX: Math.max(0, (canvas.width - width) / 2)
    readonly property real maxOffsetY: Math.max(0, (canvas.height - height) / 2)
    readonly property real toolbarHeight: zoomToolbar.visible ? zoomToolbar.height + 12 : 0
    // The preview is enlarged on screen: its full-resolution render is asked for.
    readonly property bool wantsDetail: imageReady && !fitMode && detailRatio > 1
        && zoomScale * devicePixelRatio > 1.001
        && !cropEditing && maskShape === null
    // The comparison and the held original show the full resolution too, both sides.
    readonly property bool wantsOriginalDetail: wantsDetail && (showingComparison || showingOriginal)
    readonly property bool showingDetail: wantsDetail && detailCanvas.shown
    // Beyond 100 %, each pixel of the file shows as a sharp square: nothing finer exists, and
    // smoothing would hide the grain and the edges being judged. The preview standing in for
    // a finer image keeps its smoothing; it is not the file's pixels. Only smooth changes:
    // changing mipmap reloads the image, and the view would blink.
    readonly property bool crispPixels: !fitMode && zoomScale > actualScale * 1.0001
    readonly property bool previewIsFile: detailRatio <= 1

    function clampPan() {
        offsetX = Math.max(-maxOffsetX, Math.min(maxOffsetX, offsetX))
        offsetY = Math.max(-maxOffsetY, Math.min(maxOffsetY, offsetY))
    }

    function fitImage() {
        fitMode = true
        offsetX = 0
        offsetY = 0
    }

    function setZoom(scale, anchorX, anchorY) {
        if (!imageReady || !isFinite(scale) || scale <= 0)
            return
        const x = anchorX === undefined ? width / 2 : anchorX
        const y = anchorY === undefined ? height / 2 : anchorY
        const imageX = (x - imageLeft) / zoomScale
        const imageY = (y - imageTop) / zoomScale
        const next = Math.max(minimumScale, Math.min(maximumScale, scale))
        detailFocusX = x
        detailFocusY = y
        manualScale = next
        fitMode = false
        // Keep the image pixel below the mouse in place, subject to pan bounds.
        offsetX = x - width / 2 + (previewWidth / 2 - imageX) * next
        offsetY = y - height / 2 + (previewHeight / 2 - imageY) * next
        clampPan()
    }

    function zoomIn() { setZoom(zoomScale * 1.25) }
    function zoomOut() { setZoom(zoomScale / 1.25) }
    function actualSize() { setZoom(actualScale) }

    function toggleZoom(x, y) {
        if (!imageReady || x < imageLeft || x > imageLeft + canvas.width
                || y < imageTop || y > imageTop + canvas.height)
            return
        if (fitMode)
            setZoom(Math.max(actualScale, fitScale * 2), x, y)
        else
            fitImage()
    }

    // Wheel processing is shared by input events and deterministic QML tests.
    function handleWheel(angleX, angleY, pixelX, pixelY, modifiers, x, y) {
        if (!imageReady)
            return false
        if (modifiers & Qt.ControlModifier) {
            const delta = angleY !== 0 ? angleY : pixelY
            if (delta === 0)
                return false
            setZoom(zoomScale * Math.pow(1.25, delta / 120), x, y)
            return true
        }
        if (!canPan)
            return false
        let dx = pixelX !== 0 ? pixelX : angleX / 2
        let dy = pixelY !== 0 ? pixelY : angleY / 2
        if ((modifiers & Qt.ShiftModifier) && dx === 0) {
            dx = dy
            dy = 0
        }
        detailFocusX = -1
        detailFocusY = -1
        offsetX += dx
        offsetY += dy
        clampPan()
        return dx !== 0 || dy !== 0
    }

    // The visible part of the image in pixels of detailSize, and the focus, for the tiles.
    function reportDetailView() {
        if (!wantsDetail || detailSize.width <= 0 || detailSize.height <= 0 || canvas.width <= 0 || canvas.height <= 0)
            return
        const kx = detailSize.width / canvas.width, ky = detailSize.height / canvas.height
        const x0 = Math.max(0, imageLeft), x1 = Math.min(width, imageLeft + canvas.width)
        const y0 = Math.max(0, imageTop), y1 = Math.min(height, imageTop + canvas.height)
        if (x1 <= x0 || y1 <= y0)
            return
        const fx = detailFocusX >= 0 ? detailFocusX : width / 2
        const fy = detailFocusY >= 0 ? detailFocusY : height / 2
        detailViewReported((x0 - imageLeft) * kx, (y0 - imageTop) * ky, (x1 - x0) * kx, (y1 - y0) * ky,
                           (fx - imageLeft) * kx, (fy - imageTop) * ky)
    }

    // The tiles shown follow detailTiles by source: a tile already loaded stays as it is.
    function syncTiles() {
        const wanted = wantsDetail && detailSize.width > 0 && detailTiles ? detailTiles : []
        const bySource = {}
        for (let i = 0; i < wanted.length; ++i)
            bySource[wanted[i].source] = wanted[i]
        for (let i = tileModel.count - 1; i >= 0; --i)
            if (!bySource[tileModel.get(i).tileSource])
                tileModel.remove(i)
        const present = {}
        for (let i = 0; i < tileModel.count; ++i)
            present[tileModel.get(i).tileSource] = true
        for (let i = 0; i < wanted.length; ++i)
            if (!present[wanted[i].source])
                tileModel.append({tileX: wanted[i].x, tileY: wanted[i].y, tileWidth: wanted[i].width,
                                  tileHeight: wanted[i].height, tileSource: wanted[i].source})
    }
    onDetailTilesChanged: syncTiles()
    // The original's tiles, kept by source as the current ones.
    function syncOriginalTiles() {
        const wanted = wantsOriginalDetail && detailSize.width > 0 && originalDetailTiles ? originalDetailTiles : []
        const bySource = {}
        for (let i = 0; i < wanted.length; ++i)
            bySource[wanted[i].source] = wanted[i]
        for (let i = originalTileModel.count - 1; i >= 0; --i)
            if (!bySource[originalTileModel.get(i).tileSource])
                originalTileModel.remove(i)
        const present = {}
        for (let i = 0; i < originalTileModel.count; ++i)
            present[originalTileModel.get(i).tileSource] = true
        for (let i = 0; i < wanted.length; ++i)
            if (!present[wanted[i].source])
                originalTileModel.append({tileX: wanted[i].x, tileY: wanted[i].y, tileWidth: wanted[i].width,
                                          tileHeight: wanted[i].height, tileSource: wanted[i].source})
    }
    onOriginalDetailTilesChanged: syncOriginalTiles()
    onWantsOriginalDetailChanged: syncOriginalTiles()
    ListModel { id: originalTileModel }
    onWantsDetailChanged: { syncTiles(); Qt.callLater(reportDetailView) }
    onDetailSizeChanged: { syncTiles(); syncOriginalTiles(); Qt.callLater(reportDetailView) }
    onImageLeftChanged: Qt.callLater(reportDetailView)
    onImageTopChanged: Qt.callLater(reportDetailView)
    onZoomScaleChanged: Qt.callLater(reportDetailView)
    ListModel { id: tileModel }

    function resetView() {
        originalHeld = false
        fitImage()
        comparisonEnabled = false
        comparisonPosition = 0.5
    }

    function toggleComparison() {
        if (comparisonReady)
            comparisonEnabled = !comparisonEnabled
    }

    function moveComparison(x) {
        if (width > 0 && isFinite(x))
            comparisonPosition = Math.max(0, Math.min(1, x / width))
    }

    onImageKeyChanged: {
        resetView()
        if (picking) pickingCancelled()
        cameraFade.stop()
        cameraFrame.opacity = 0
    }
    onCameraSourceChanged: {
        if (cameraSource !== "") {
            cameraFade.stop()
            cameraFrame.opacity = 0
            cameraFrame.source = cameraSource
        } else if (cameraFrame.status === Image.Ready && String(cameraFrame.source) !== "") {
            cameraFrame.opacity = 1
            cameraFade.restart()
        }
    }
    onHasImageChanged: if (!hasImage) resetView()
    onWidthChanged: clampPan()
    onHeightChanged: clampPan()
    onActiveFocusChanged: if (!activeFocus) originalHeld = false
    onVisibleChanged: if (!visible) originalHeld = false
    Keys.onPressed: (event) => {
        if (picking && event.key === Qt.Key_Escape) {
            pickingCancelled()
            event.accepted = true
            return
        }
        if (hasImage && (event.key === Qt.Key_Menu ||
                (event.key === Qt.Key_F10 && event.modifiers === Qt.ShiftModifier))) {
            contextMenuRequested(width / 2, height / 2)
            event.accepted = true
            return
        }
        if (event.key === Qt.Key_Space && event.modifiers === Qt.NoModifier && comparisonReady) {
            if (!event.isAutoRepeat) originalHeld = true
            event.accepted = true
        }
    }
    Keys.onReleased: (event) => {
        if (event.key === Qt.Key_Space) {
            if (!event.isAutoRepeat) originalHeld = false
            event.accepted = true
        }
    }
    Connections {
        target: root.Window.window
        function onActiveChanged() {
            if (!root.Window.window.active) root.originalHeld = false
        }
    }

    // Clip both halves: translucent images must not be painted twice on the left.
    Item {
        id: currentClip
        objectName: "currentClip"
        x: root.showingComparison ? root.width * root.comparisonPosition : 0
        width: root.showingOriginal ? 0 : root.width - x
        height: root.height
        clip: true
        Image {
            id: canvas
            objectName: "viewportImage"
            x: root.imageLeft - currentClip.x
            y: root.imageTop
            width: root.previewWidth * root.zoomScale
            height: root.previewHeight * root.zoomScale
            source: root.hasImage ? root.source : ""
            asynchronous: true
            retainWhileLoading: true
            cache: false
            smooth: !(root.crispPixels && root.previewIsFile)
            // Mipmapped minification out of fit: a plain bilinear reduction beyond 2x
            // aliases the grain and showed more noise than the image holds.
            mipmap: true
            visible: root.hasImage && !fitCanvas.shown
            fillMode: Image.PreserveAspectFit
            property var readyKey: null   // the photo it last showed
            onStatusChanged: if (status === Image.Ready) {
                readyKey = root.imageKey
                root.previewWidth = sourceSize.width
                root.previewHeight = sourceSize.height
                root.clampPan()
            }
        }
        // Same place and size as the preview: only the pixels are finer.
        Image {
            id: detailCanvas
            objectName: "detailViewportImage"
            readonly property bool shown: status === Image.Ready
                && Math.abs(sourceSize.width - root.previewWidth * root.detailRatio) <= root.detailRatio + 1
                && Math.abs(sourceSize.height - root.previewHeight * root.detailRatio) <= root.detailRatio + 1
            x: canvas.x
            y: canvas.y
            width: canvas.width
            height: canvas.height
            source: root.wantsDetail ? root.detailSource : ""
            asynchronous: true
            cache: false
            smooth: !root.crispPixels
            mipmap: true
            visible: root.showingDetail
        }
        // Tiles of the full resolution over the enlarged preview, where they are ready.
        Repeater {
            objectName: "detailTiles"
            model: tileModel
            delegate: Image {
                required property real tileX
                required property real tileY
                required property real tileWidth
                required property real tileHeight
                required property string tileSource
                readonly property real scaleX: root.detailSize.width > 0 ? canvas.width / root.detailSize.width : 0
                readonly property real scaleY: root.detailSize.height > 0 ? canvas.height / root.detailSize.height : 0
                x: canvas.x + tileX * scaleX
                y: canvas.y + tileY * scaleY
                width: tileWidth * scaleX
                height: tileHeight * scaleY
                source: tileSource
                asynchronous: true
                cache: false
                smooth: !root.crispPixels
                mipmap: true
                visible: root.wantsDetail && status === Image.Ready && !fitCanvas.shown
            }
        }
        Image {
            id: fitCanvas
            objectName: "fitViewportImage"
            // It keeps its place while the next preview loads: giving way to the quicker reduction
            // each time made the picture shimmer during a drag.
            property size readyPixels: Qt.size(0, 0)
            property var readyKey: null
            readonly property bool shown: root.exactFit && readyPixels === root.fitPixels
                && (status === Image.Ready || (status === Image.Loading && readyKey === root.imageKey))
            onStatusChanged: if (status === Image.Ready) {
                readyPixels = sourceSize
                readyKey = root.imageKey
            }
            x: Math.round(canvas.x * root.devicePixelRatio) / root.devicePixelRatio
            y: Math.round(canvas.y * root.devicePixelRatio) / root.devicePixelRatio
            width: root.fitPixels.width / root.devicePixelRatio
            height: root.fitPixels.height / root.devicePixelRatio
            source: root.exactFit ? root.source : ""
            sourceSize: root.fitPixels
            asynchronous: true
            retainWhileLoading: true
            cache: false
            smooth: false
            visible: shown
        }
        // The camera's last preview, kept loaded while it shows, over the rendering that replaces it.
        Image {
            id: cameraFrame
            objectName: "cameraPreviewFade"
            x: canvas.x
            y: canvas.y
            width: canvas.width
            height: canvas.height
            asynchronous: true
            cache: false
            smooth: true
            mipmap: true
            fillMode: Image.PreserveAspectFit
            opacity: 0
            visible: opacity > 0 && root.hasImage
        }
        NumberAnimation {
            id: cameraFade
            target: cameraFrame
            property: "opacity"
            from: 1
            to: 0
            duration: 300
            easing.type: Easing.InOutQuad
            onFinished: if (root.cameraSource === "") cameraFrame.source = ""
        }
    }

    // Both images use precisely the same transform in viewport coordinates.
    Item {
        objectName: "originalClip"
        width: root.showingOriginal ? root.width : root.width * root.comparisonPosition
        height: root.height
        clip: true
        visible: root.showingComparison || root.showingOriginal
        Image {
            id: originalCanvas
            objectName: "originalViewportImage"
            x: root.imageLeft
            y: root.imageTop
            width: canvas.width
            height: canvas.height
            source: root.hasImage ? root.originalSource : ""
            asynchronous: true
            retainWhileLoading: true
            cache: false
            smooth: !(root.crispPixels && root.previewIsFile)
            mipmap: true
            visible: !fitOriginal.shown
            fillMode: Image.PreserveAspectFit
        }
        // The original's tiles of the full resolution over its enlarged preview.
        Repeater {
            objectName: "originalDetailTiles"
            model: originalTileModel
            delegate: Image {
                required property real tileX
                required property real tileY
                required property real tileWidth
                required property real tileHeight
                required property string tileSource
                readonly property real scaleX: root.detailSize.width > 0 ? originalCanvas.width / root.detailSize.width : 0
                readonly property real scaleY: root.detailSize.height > 0 ? originalCanvas.height / root.detailSize.height : 0
                x: originalCanvas.x + tileX * scaleX
                y: originalCanvas.y + tileY * scaleY
                width: tileWidth * scaleX
                height: tileHeight * scaleY
                source: tileSource
                asynchronous: true
                cache: false
                smooth: !root.crispPixels
                mipmap: true
                visible: root.wantsOriginalDetail && status === Image.Ready && !fitOriginal.shown
            }
        }
        Image {
            id: fitOriginal
            objectName: "fitOriginalViewportImage"
            readonly property bool shown: root.exactFit && status === Image.Ready
                && sourceSize.width === root.fitPixels.width && sourceSize.height === root.fitPixels.height
            x: Math.round(originalCanvas.x * root.devicePixelRatio) / root.devicePixelRatio
            y: Math.round(originalCanvas.y * root.devicePixelRatio) / root.devicePixelRatio
            width: root.fitPixels.width / root.devicePixelRatio
            height: root.fitPixels.height / root.devicePixelRatio
            source: root.exactFit && (root.showingComparison || root.showingOriginal) ? root.originalSource : ""
            sourceSize: root.fitPixels
            asynchronous: true
            retainWhileLoading: true
            cache: false
            smooth: false
            visible: shown
        }
    }

    MouseArea {
        id: interaction
        objectName: "viewportMouseArea"
        anchors.fill: parent
        enabled: root.imageReady
        acceptedButtons: Qt.LeftButton
        hoverEnabled: true
        preventStealing: true
        cursorShape: root.picking ? Qt.CrossCursor : root.canPan
            ? (pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor) : Qt.PointingHandCursor
        property real pressX: 0
        property real pressY: 0
        property real startOffsetX: 0
        property real startOffsetY: 0
        property bool dragged: false
        onPressed: (mouse) => {
            root.forceActiveFocus()
            pressX = mouse.x
            pressY = mouse.y
            startOffsetX = root.offsetX
            startOffsetY = root.offsetY
            dragged = false
        }
        onPositionChanged: (mouse) => {
            if (!pressed || !root.canPan)
                return
            const dx = mouse.x - pressX
            const dy = mouse.y - pressY
            if (Math.hypot(dx, dy) > Qt.styleHints.startDragDistance)
                dragged = true
            if (dragged) {
                root.detailFocusX = -1
                root.detailFocusY = -1
                root.offsetX = startOffsetX + dx
                root.offsetY = startOffsetY + dy
                root.clampPan()
            }
        }
        onClicked: (mouse) => {
            if (dragged)
                return
            if (root.picking) {
                const x = (mouse.x - root.imageLeft) / (root.previewWidth * root.zoomScale)
                const y = (mouse.y - root.imageTop) / (root.previewHeight * root.zoomScale)
                if (x >= 0 && x <= 1 && y >= 0 && y <= 1)
                    root.pointPicked(x, y)
                return
            }
            root.toggleZoom(mouse.x, mouse.y)
        }
        onWheel: (wheel) => {
            wheel.accepted = root.handleWheel(wheel.angleDelta.x, wheel.angleDelta.y,
                wheel.pixelDelta.x, wheel.pixelDelta.y, wheel.modifiers, wheel.x, wheel.y)
        }
    }

    // The middle button moves the enlarged photo whatever the tool in hand: masks, clicks of
    // Refine, crop. The other buttons stay with the tool.
    DragHandler {
        id: middlePan
        objectName: "viewportMiddlePan"
        target: null
        acceptedButtons: Qt.MiddleButton
        dragThreshold: 0
        enabled: root.canPan
        cursorShape: Qt.ClosedHandCursor
        property real startOffsetX: 0
        property real startOffsetY: 0
        onActiveChanged: {
            if (!active)
                return
            startOffsetX = root.offsetX
            startOffsetY = root.offsetY
            root.detailFocusX = -1
            root.detailFocusY = -1
        }
        onTranslationChanged: {
            if (!active)
                return
            root.offsetX = startOffsetX + translation.x
            root.offsetY = startOffsetY + translation.y
            root.clampPan()
        }
    }

    MouseArea {
        objectName: "viewportContextArea"
        anchors.fill: parent
        acceptedButtons: Qt.RightButton
        enabled: root.hasImage
        onClicked: (mouse) => root.contextMenuRequested(mouse.x, mouse.y)
    }

    // Over the framed photo only: while the crop is edited, the canvas is not what is exported.
    SignatureOverlay {
        anchors.fill: parent
        visible: drawable && Boolean(root.signature.visible) && root.imageReady && !root.cropEditing
                 && !root.showingComparison && !root.showingOriginal
        imageX: root.imageLeft
        imageY: root.imageTop
        imageWidth: root.previewWidth * root.zoomScale
        imageHeight: root.previewHeight * root.zoomScale
        style: root.signature
    }

    // Eyedropper beside the pointer while picking, whatever the system cursor shows.
    CropOverlay {
        anchors.fill: parent
        visible: root.cropEditing && root.imageReady && !root.showingComparison && !root.showingOriginal
        imageX: root.imageLeft
        imageY: root.imageTop
        imageWidth: root.previewWidth * root.zoomScale
        imageHeight: root.previewHeight * root.zoomScale
        cropX: root.geometry.cropX || 0
        cropY: root.geometry.cropY || 0
        cropWidth: root.geometry.cropWidth || 1
        cropHeight: root.geometry.cropHeight || 1
        normalizedRatio: (root.geometry.cropRatio || 0) * (root.geometry.canvasHeight || 1)
                         / Math.max(1, root.geometry.canvasWidth || 1)
        showGrid: root.showGeometryGrid
        onCropEdited: (x, y, width, height) => root.cropEdited(x, y, width, height)
    }

    MaskOverlay {
        anchors.fill: parent
        visible: root.maskShape !== null && root.imageReady && !root.showingComparison && !root.showingOriginal
        enabled: visible
        imageX: root.imageLeft
        imageY: root.imageTop
        imageWidth: root.previewWidth * root.zoomScale
        imageHeight: root.previewHeight * root.zoomScale
        cropX: root.geometry.cropX || 0
        cropY: root.geometry.cropY || 0
        cropWidth: root.geometry.cropWidth || 1
        cropHeight: root.geometry.cropHeight || 1
        shape: root.maskShape
        brushSize: root.maskBrushSize
        onShapeEdited: (values) => root.maskShapeEdited(values)
        onStrokeDrawn: (points) => root.maskStrokeDrawn(points)
        onObjectClicked: (x, y, positive) => root.maskObjectClicked(x, y, positive)
    }

    Canvas {
        objectName: "pickingIndicator"
        x: interaction.mouseX + 4
        y: interaction.mouseY - height - 4
        width: 20
        height: 20
        visible: root.picking && interaction.containsMouse
        onPaint: {
            const c = getContext("2d")
            c.reset()
            c.lineCap = "round"
            for (const pass of [{ colour: "#000000", width: 4 }, { colour: "#ffffff", width: 2 }]) {
                c.strokeStyle = pass.colour
                c.lineWidth = pass.width
                c.beginPath(); c.moveTo(2, 18); c.lineTo(12, 8); c.stroke()
                c.beginPath(); c.moveTo(11, 5); c.lineTo(15, 9); c.stroke()
                c.beginPath(); c.arc(15.5, 4.5, 2.5, 0, 2 * Math.PI); c.stroke()
            }
        }
    }

    Item {
        id: divider
        objectName: "comparisonDivider"
        x: root.width * root.comparisonPosition - width / 2
        width: 24
        height: root.height
        visible: root.showingComparison
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 2
            height: parent.height
            color: root.textColor
            opacity: 0.85
        }
        Rectangle {
            anchors.centerIn: parent
            width: 24
            height: 38
            radius: 5
            color: root.panelColor
            border.color: root.textColor
            Text {
                anchors.centerIn: parent
                text: "↔"
                color: root.textColor
            }
        }
        MouseArea {
            objectName: "comparisonDragArea"
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton
            preventStealing: true
            cursorShape: Qt.SplitHCursor
            property real grabOffset: 0
            onPressed: (mouse) => {
                root.forceActiveFocus()
                grabOffset = root.mapFromItem(divider, mouse.x, mouse.y).x
                    - root.width * root.comparisonPosition
            }
            onPositionChanged: (mouse) => {
                if (pressed)
                    root.moveComparison(root.mapFromItem(divider, mouse.x, mouse.y).x - grabOffset)
            }
            // Ctrl-wheel above the separator has the same anchored zoom.
            onWheel: (wheel) => {
                const point = root.mapFromItem(divider, wheel.x, wheel.y)
                wheel.accepted = root.handleWheel(wheel.angleDelta.x, wheel.angleDelta.y,
                    wheel.pixelDelta.x, wheel.pixelDelta.y, wheel.modifiers, point.x, point.y)
            }
        }
    }

    Row {
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.margins: 6
        anchors.topMargin: root.toolbarHeight + 4
        spacing: 1
        visible: root.showingComparison || root.showingOriginal
        Repeater {
            model: root.showingOriginal ? [qsTr("Origine — relâcher pour revenir")]
                                        : [qsTr("Origine ←"), qsTr("→ Actuel")]
            Rectangle {
                required property string modelData
                width: caption.implicitWidth + 14
                height: caption.implicitHeight + 8
                radius: 3
                color: Qt.rgba(root.panelColor.r, root.panelColor.g, root.panelColor.b, 0.92)
                Text {
                    id: caption
                    anchors.centerIn: parent
                    text: modelData
                    color: root.textColor
                    font.pixelSize: 12
                }
            }
        }
    }

    // The enlarged preview stays on screen until the full-resolution render replaces it.
    Rectangle {
        objectName: "detailPendingIndicator"
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        anchors.margins: 6
        width: detailCaption.implicitWidth + 14
        height: detailCaption.implicitHeight + 8
        radius: 3
        color: Qt.rgba(root.panelColor.r, root.panelColor.g, root.panelColor.b, 0.92)
        visible: root.wantsDetail && !root.showingDetail && root.detailRendering
        Text {
            id: detailCaption
            anchors.centerIn: parent
            text: qsTr("Rendu pleine résolution…")
            color: root.textColor
            font.pixelSize: 12
        }
    }

    Rectangle {
        id: zoomToolbar
        objectName: "viewportToolbar"
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.margins: 6
        width: Math.max(0, Math.min(root.width - 12, controls.implicitWidth + 12))
        height: controls.implicitHeight + 8
        color: Qt.rgba(root.panelColor.r, root.panelColor.g, root.panelColor.b, 0.92)
        radius: 5
        visible: root.hasImage

        GridLayout {
            id: controls
            anchors.centerIn: parent
            width: Math.max(0, parent.width - 12)
            columns: root.width < 300 ? 3 : (root.width < 520 ? 4 : 8)
            columnSpacing: 3
            rowSpacing: 3

            Label {
                objectName: "zoomPercentage"
                Layout.minimumWidth: 46
                horizontalAlignment: Text.AlignHCenter
                color: root.textColor
                text: Math.round(root.zoomScale / root.actualScale * 100) + " %"
                font.pixelSize: 12
            }
            PreferenceButton {
                objectName: "holdOriginalButton"
                text: qsTr("Origine")
                implicitHeight: 26
                enabled: root.comparisonReady
                HelpTip { text: parent.ToolTip.text }
                ToolTip.text: qsTr("Maintenir pour voir l’original — Espace dans la vue image")
                Accessible.name: ToolTip.text
                onPressed: root.originalHeld = true
                onReleased: root.originalHeld = false
                onCanceled: root.originalHeld = false
                onEnabledChanged: if (!enabled) root.originalHeld = false
            }
            Repeater {
                model: [
                    {name: "zoomOutButton", label: "−", tip: qsTr("Réduire — Ctrl −")},
                    {name: "zoomInButton", label: "+", tip: qsTr("Agrandir — Ctrl +")},
                    {name: "actualSizeButton", label: "100 %", tip: qsTr("100 % des pixels de l'image — Ctrl 1")},
                    {name: "fitImageButton", label: qsTr("Ajuster"), tip: qsTr("Adapter à la fenêtre — Ctrl 0")},
                    {name: "compareImageButton", label: qsTr("Avant/après"), tip: qsTr("Origine à gauche / actuel à droite — Ctrl Maj Y")}
                ]
                PreferenceButton {
                    id: zoomButton
                    required property var modelData
                    required property int index
                    objectName: modelData.name
                    text: modelData.label
                    enabled: root.imageReady && (index !== 4 || root.comparisonReady)
                        && (index !== 0 || root.zoomScale > root.minimumScale)
                        && (index !== 1 || root.zoomScale < root.maximumScale)
                    implicitHeight: 26
                    implicitWidth: Math.max(28, contentItem.implicitWidth + 14)
                    hoverEnabled: true
                    checkable: index === 4
                    checked: index === 4 && root.comparisonEnabled
                    HelpTip { text: parent.ToolTip.text }
                    ToolTip.text: modelData.tip
                    Accessible.name: modelData.tip
                    onClicked: {
                        if (index === 0) root.zoomOut()
                        else if (index === 1) root.zoomIn()
                        else if (index === 2) root.actualSize()
                        else if (index === 3) root.fitImage()
                        else root.toggleComparison()
                    }
                    contentItem: Text {
                        text: zoomButton.text
                        color: root.textColor
                        opacity: zoomButton.enabled ? 1 : 0.45
                        font.pixelSize: 12
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                    background: Rectangle {
                        radius: 3
                        border.width: zoomButton.activeFocus ? 2 : 0
                        border.color: root.textColor
                        color: zoomButton.down || zoomButton.checked || zoomButton.hovered
                            ? zoomButton.palette.mid : zoomButton.palette.button
                    }
                }
            }
            PreferenceButton {
                objectName: "viewportExportButton"
                visible: root.exportAction !== null
                action: root.exportAction
                implicitHeight: 26
                HelpTip {
                    text: root.exportAction && typeof root.exportAction.helpText === "string"
                          ? root.exportAction.helpText : ""
                }
            }
        }
    }

    // The view's shortcuts, from the preferences (Preferences > Shortcuts).
    readonly property var keys: typeof uiPreferences !== "undefined" && uiPreferences ? uiPreferences.shortcuts : ({})
    Shortcut {
        // Ctrl++ also answers to the keys that carry + on the keyboards' main rows.
        sequences: root.keys.zoomIn === "Ctrl++" ? ["Ctrl++", "Ctrl+=", "Ctrl+Shift++"] : [root.keys.zoomIn || ""]
        enabled: root.imageReady && root.visible && (root.keys.zoomIn || "").length > 0
        onActivated: root.zoomIn()
    }
    Shortcut {
        sequence: root.keys.zoomOut || ""
        enabled: root.imageReady && root.visible && sequence.length > 0
        onActivated: root.zoomOut()
    }
    Shortcut {
        sequence: root.keys.fitImage || ""
        enabled: root.imageReady && root.visible && sequence.length > 0
        onActivated: root.fitImage()
    }
    Shortcut {
        sequence: root.keys.actualSize || ""
        enabled: root.imageReady && root.visible && sequence.length > 0
        onActivated: root.actualSize()
    }
    Shortcut {
        sequence: root.keys.compare || ""
        enabled: root.comparisonReady && root.visible && sequence.length > 0
        onActivated: root.toggleComparison()
    }
}
