pragma ComponentBehavior: Bound

import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Dialogs
import QtQuick.Layouts
import IPR

ApplicationWindow {
    id: root

    width: 1440
    height: 900
    minimumWidth: 1000
    minimumHeight: 650
    visible: false
    title: qsTr("IPR — Image Processing Room")
    color: uiPreferences.theme.background
    palette.window: uiPreferences.theme.panel
    palette.windowText: uiPreferences.theme.text
    palette.text: uiPreferences.theme.text
    palette.buttonText: uiPreferences.theme.text
    palette.base: Qt.darker(uiPreferences.theme.panel, 1.10)
    palette.button: Qt.darker(uiPreferences.theme.panel, 1.10)
    palette.mid: Qt.tint(uiPreferences.theme.panel, Qt.rgba(
        uiPreferences.theme.text.r, uiPreferences.theme.text.g, uiPreferences.theme.text.b, 0.25))
    palette.highlight: Qt.tint(uiPreferences.theme.panel, Qt.rgba(
        uiPreferences.theme.text.r, uiPreferences.theme.text.g, uiPreferences.theme.text.b, 0.18))
    palette.highlightedText: uiPreferences.theme.text
    readonly property var destinations: typeof exportDestinations !== "undefined" ? exportDestinations : null
    // The development presets (#50), absent when the window is shown without the application.
    readonly property var presets: typeof presetLibrary !== "undefined" ? presetLibrary : null

    function openDriveExport(selection, target) {
        if (!destinations || destinations.busy || destinations.configuring)
            return
        if (destinations.accounts.length === 0) {
            exportAccountsDialog.open()
            return
        }
        destinations.prepare(selection, Number(uiPreferences.value("export/quality")), target || "")
        driveExportDialog.open()
    }
    // The pages of a carousel, already exported, to send to drive-photo.
    function openDriveExportFiles(paths) {
        if (!destinations || destinations.busy || destinations.configuring)
            return
        root.raise()
        root.requestActivate()
        if (destinations.accounts.length === 0) {
            exportAccountsDialog.open()
            return
        }
        destinations.prepareFiles(paths)
        driveExportDialog.open()
    }

    readonly property bool folderOpen: imageEditor.folder.toString().length > 0
    property bool automaticGettingStarted: Boolean(uiPreferences.value("layout/showGettingStarted"))
    property bool gettingStartedRequested: false

    Component.onCompleted: {
        uiPreferences.restoreWindow(root)
        updateStart.start()
    }
    // The update question and check (#36) once the window shows.
    Timer {
        id: updateStart
        interval: 1500
        onTriggered: updateDialog.startUp()
    }
    onClosing: (close) => {
        // The carousel goes with the main window, after its question about unsaved changes;
        // left open, it would keep IPR running without its main window.
        if (carouselWindow.visible) {
            close.accepted = false
            carouselWindow.whenSaved(function() {
                carouselWindow.reset()
                carouselWindow.hide()
                Qt.callLater(root.close)
            })
            return
        }
        uiPreferences.saveWindow(root)
    }

    ApplicationActions {
        id: fileActions
        objectName: "applicationActions"
        editor: imageEditor
        settings: settingsView
        blocked: folderDialog.visible || imageFileDialog.visible || preferencesDialog.visible || aiActivity.visible
                 || driveExportDialog.visible || exportAccountsDialog.visible
                 || signatureDialog.visible || signatureApplyDialog.visible
                 || presetsDialog.visible || presetCreateDialog.visible
                 || noiseQualificationDialog.visible
                 || resetDialog.visible || settingsView.exportDialogVisible || aboutDialog.visible || licencesDialog.visible
                 || updateDialog.visible
        exportAvailable: Boolean(root.destinations)
        onSendPhotoRequested: root.openDriveExport(false)
        onSendSelectionRequested: root.openDriveExport(true)
        onManageDrivesRequested: exportAccountsDialog.open()
        onManageSignaturesRequested: signatureDialog.open()
        onManagePresetsRequested: presetsDialog.open()
        onNewCarouselRequested: carouselWindow.create([])
        onOpenCarouselRequested: carouselWindow.openCarousel()
        hasPreviousImage: filmstripNavigation.previousName.length > 0
        hasNextImage: filmstripNavigation.nextName.length > 0
        onPreviousImageRequested: filmstripNavigation.navigate(-1)
        onNextImageRequested: filmstripNavigation.navigate(1)
        onAboutRequested: aboutDialog.open()
        onOpenImageRequested: imageFileDialog.open()
        onOpenFolderRequested: folderDialog.open()
        onPreferencesRequested: preferencesDialog.open()
        onNoiseQualificationRequested: noiseQualificationDialog.open()
        onResetRequested: {
            resetDialog.imageKey = canvas.imageKey
            resetDialog.open()
        }
    }

    PhotoContextMenu {
        id: photoMenu
        objectName: "photoContextMenu"
        actions: fileActions
        editor: imageEditor
        currentImageKey: canvas.imageKey
        onSendTargetRequested: (target) => root.openDriveExport(false, target)
        onSignatureRequested: (files) => signatureApplyDialog.openFor(files)
        onCarouselRequested: (files) => carouselWindow.create(files)
        presets: root.presets
        onPresetCreateRequested: presetCreateDialog.open()
        palette: root.palette
    }

    menuBar: Basic.MenuBar {
        id: applicationMenuBar
        background: Rectangle { color: uiPreferences.theme.panel }
        delegate: Basic.MenuBarItem {
            id: menuEntry
            contentItem: Text {
                text: menuEntry.text
                font: menuEntry.font
                color: uiPreferences.theme.text
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }
        }

        AppMenu {
            palette: root.palette
            title: qsTr("Fichier")
            width: 440

            ActionMenuItem { action: fileActions.openImageAction }
            ActionMenuItem { action: fileActions.openFolderAction }
            Basic.MenuSeparator { }
            ActionMenuItem { action: fileActions.newCarouselAction }
            ActionMenuItem { action: fileActions.openCarouselAction }
            Basic.MenuSeparator { }
            ActionMenuItem { action: fileActions.saveAction }
            ActionMenuItem { action: fileActions.exportAction }
            ActionMenuItem { action: fileActions.exportSelectionAction }
            ActionMenuItem { action: fileActions.duplicateAction }
            Basic.MenuSeparator { }
            ActionMenuItem { action: fileActions.quitAction }
        }
        AppMenu {
            objectName: "editMenu"
            palette: root.palette
            title: qsTr("Édition")
            width: 440
            ActionMenuItem { action: fileActions.undoAction }
            ActionMenuItem { action: fileActions.redoAction }
            Basic.MenuSeparator {}
            ActionMenuItem { action: fileActions.copyAction }
            ActionMenuItem { action: fileActions.pasteAction }
            ActionMenuItem { action: fileActions.applySelectionAction }
            Basic.MenuSeparator { }
            ActionMenuItem { action: fileActions.resetAction }
            Basic.MenuSeparator { }
            ActionMenuItem { action: fileActions.manageSignaturesAction }
            ActionMenuItem { action: fileActions.managePresetsAction }
            Basic.MenuSeparator { }
            // Every drive connected or to connect: import, export, then the accounts.
            AppMenu {
                objectName: "drivesMenu"
                title: qsTr("Drives")
                width: 340
                ActionMenuItem { action: fileActions.openFromDriveAction }
                Basic.MenuSeparator { }
                ActionMenuItem { visible: Boolean(root.destinations); action: fileActions.sendPhotoAction }
                ActionMenuItem { visible: Boolean(root.destinations); action: fileActions.sendSelectionAction }
                Basic.MenuSeparator { }
                ActionMenuItem { visible: Boolean(root.destinations); action: fileActions.manageDrivesAction }
            }
        }
        AppMenu {
            palette: root.palette
            title: qsTr("Photo")
            width: 320
            ActionMenuItem { action: fileActions.previousImageAction }
            ActionMenuItem { action: fileActions.nextImageAction }
            Basic.MenuSeparator { }
            ActionMenuItem { action: fileActions.ratingActions[0] }
            ActionMenuItem { action: fileActions.ratingActions[1] }
            ActionMenuItem { action: fileActions.ratingActions[2] }
            ActionMenuItem { action: fileActions.ratingActions[3] }
            ActionMenuItem { action: fileActions.ratingActions[4] }
            ActionMenuItem { action: fileActions.ratingActions[5] }
        }

        AppMenu {
            palette: root.palette
            title: qsTr("Affichage")
            width: 300
            ActionMenuItem {
                action: fileActions.showImageInfoAction
                helpText: qsTr("Affiche ou masque le panneau des informations de la photo.")
            }
            ActionMenuItem {
                action: fileActions.showHistogramAction
                helpText: qsTr("Affiche ou masque l’histogramme.")
            }
            ActionMenuItem {
                action: fileActions.showFilmstripAction
                helpText: qsTr("Affiche ou masque le ruban qui permet de parcourir les photos.")
            }
        }
        AppMenu {
            palette: root.palette
            title: qsTr("Préférences")
            width: 400
            ActionMenuItem {
                action: fileActions.preferencesAction
            }
            ActionMenuItem {
                action: fileActions.noiseQualificationAction
            }
        }
        AppMenu {
            palette: root.palette
            title: qsTr("Aide")
            width: 300
            ActionMenuItem {
                objectName: "gettingStartedMenuItem"
                text: qsTr("Prise en main")
                onTriggered: root.gettingStartedRequested = true
            }
            Basic.MenuSeparator { }
            ActionMenuItem { action: fileActions.reportProblemAction }
            ActionMenuItem { action: fileActions.openLogFolderAction }
            Basic.MenuSeparator { }
            ActionMenuItem {
                objectName: "checkUpdatesMenuItem"
                text: qsTr("Rechercher les mises à jour…")
                enabled: updateDialog.service !== null && !updateDialog.visible
                onTriggered: updateDialog.checkNow()
            }
            ActionMenuItem {
                objectName: "manageComponentsMenuItem"
                // The maintenance tool of the Windows installer (#89): absent from the ZIP and Linux.
                visible: updateDialog.service !== null && updateDialog.service.managed
                height: visible ? implicitHeight : 0
                text: qsTr("Composants et mises à jour…")
                onTriggered: updateDialog.service.manageComponents()
            }
            Basic.MenuSeparator { }
            ActionMenuItem { action: fileActions.aboutAction }
        }
    }

    RowLayout {
        anchors.fill: parent
        anchors.margins: 12
        anchors.bottomMargin: uiPreferences.layout.showFilmstrip
                              ? uiPreferences.layout.filmstripHeight + 34 : 30
        spacing: 12

        ImageInfoPanel {
            preferences: uiPreferences
            objectName: "imageInfoPanel"
            Layout.preferredWidth: uiPreferences.layout.imageInfoWidth
            Layout.minimumWidth: 210
            Layout.maximumWidth: 300
            Layout.fillHeight: true
            visible: uiPreferences.layout.showImageInfo
            color: uiPreferences.theme.panel
            editor: imageEditor
        }

        PanelResizeHandle {
            objectName: "infoResizeHandle"
            Layout.fillHeight: true
            Layout.preferredWidth: 8
            visible: uiPreferences.layout.showImageInfo
            currentSize: uiPreferences.layout.imageInfoWidth
            minimumSize: 210
            maximumSize: 300
            defaultSize: 250
            writable: uiPreferences.writable
            handleColor: uiPreferences.theme.secondaryText
            description: qsTr("Largeur du panneau Informations")
            onSizeEdited: (size) => uiPreferences.setValue("layout/imageInfoWidth", size)
        }

        ImageCanvasBackground {
            objectName: "imageCanvasBackground"
            Layout.fillWidth: true
            Layout.fillHeight: true
            baseColor: uiPreferences.theme.canvas
            radius: 8
            border.color: "#3d4654"
            clip: true

            ImageViewport {
                id: canvas

                anchors.fill: parent
                anchors.margins: 12
                anchors.topMargin: gettingStarted.visible ? gettingStarted.height + 24 : 12
                exportAction: fileActions.exportAction
                source: imageEditor.hasImage ? imageEditor.imageSource : ""
                originalSource: imageEditor.hasImage ? imageEditor.originalImageSource : ""
                detailSource: imageEditor.hasImage ? imageEditor.detailImageSource : ""
                detailRatio: imageEditor.hasImage ? imageEditor.detailRatio : 1
                detailRendering: imageEditor.detailRendering
                detailTiles: imageEditor.hasImage ? imageEditor.detailTiles : []
                originalDetailTiles: imageEditor.hasImage ? imageEditor.originalDetailTiles : []
                detailSize: imageEditor.detailSize
                onWantsDetailChanged: imageEditor.detailWanted = wantsDetail
                onWantsOriginalDetailChanged: imageEditor.detailOriginalWanted = wantsOriginalDetail
                onDetailViewReported: (x, y, width, height, focusX, focusY) =>
                    imageEditor.setDetailView(x, y, width, height, focusX, focusY)
                imageKey: (imageEditor.imageDetails.storage || "") + "/"
                          + (imageEditor.imageDetails.name || "")
                hasImage: imageEditor.hasImage
                cameraSource: imageEditor.hasImage && imageEditor.embeddedPreview ? imageEditor.imageSource : ""
                textColor: uiPreferences.theme.text
                panelColor: uiPreferences.theme.panel
                visible: imageEditor.hasImage
                picking: settingsView.pointColorPicking
                cropEditing: panelTabs.currentKey === "panelTabGeometry"
                maskShape: masksView.visible ? masksView.overlayShape : retouchView.visible ? retouchView.overlayShape : null
                maskBrushSize: retouchView.visible ? retouchView.brushSize : masksView.brushSize
                onMaskShapeEdited: (values) => (retouchView.visible ? retouchView : masksView).applyShape(values)
                onMaskStrokeDrawn: (points) => (retouchView.visible ? retouchView : masksView).applyStroke(points)
                onMaskObjectClicked: (x, y, positive) =>
                    (retouchView.visible ? retouchView : masksView).applyObjectClick(x, y, positive)
                geometry: imageEditor.geometryControls.values
                signature: imageEditor.signature
                showGeometryGrid: geometryView.showGrid
                onCropEdited: (x, y, width, height) => imageEditor.geometryControls.setCrop(x, y, width, height)
                onPointPicked: (x, y) => {
                    imageEditor.addPointColorAt(x, y)
                    settingsView.pointColorPicking = false
                }
                onPickingCancelled: settingsView.pointColorPicking = false
                onContextMenuRequested: (x, y) => {
                    photoMenu.targetName = imageEditor.imageDetails.name || ""
                    photoMenu.targetUrl = ""
                    photoMenu.targetKey = canvas.imageKey
                    photoMenu.onThumbnail = false
                    photoMenu.openFor(canvas, x, y)
                }
            }

            FilmstripNavigation {
                id: filmstripNavigation
                objectName: "collapsedFilmstripNavigation"
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.margins: 12
                z: 2
                visible: !uiPreferences.layout.showFilmstrip
                editor: imageEditor
            }

            // Interim camera rendering (embedded JPEG), not the IPR development.
            ProcessingStatus {
                objectName: "processingStatus"
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.margins: 20
                anchors.topMargin: canvas.y + canvas.toolbarHeight + 8
                width: Math.max(0, Math.min(implicitWidth, parent.width - 40))
                height: implicitHeight
                busy: imageEditor.busy
                geometryPreview: imageEditor.geometryPreviewActive
                tonePreview: imageEditor.tonePreviewActive
                embeddedPreview: imageEditor.hasImage && imageEditor.embeddedPreview
                detail: imageEditor.statusMessage
            }

            GridLayout {
                anchors.centerIn: parent
                width: Math.min(parent.width - 24, 420)
                columns: width >= 300 ? 2 : 1
                visible: !imageEditor.hasImage && !root.folderOpen
                columnSpacing: 8
                rowSpacing: 8

                PreferenceButton {
                    objectName: "openImageButton"
                    Layout.fillWidth: true
                    action: fileActions.openImageAction
                    text: qsTr("Ouvrir une photo…")
                    font.bold: true
                    HelpTip { text: fileActions.openImageAction.helpText }
                }
                PreferenceButton {
                    objectName: "openFolderButton"
                    Layout.fillWidth: true
                    action: fileActions.openFolderAction
                    HelpTip { text: fileActions.openFolderAction.helpText }
                }
            }

            Label {
                anchors.centerIn: parent
                visible: !imageEditor.hasImage && root.folderOpen
                color: "#aeb8c8"
                font.pixelSize: 18
                text: qsTr("Sélectionnez une image dans le ruban")
            }

            Rectangle {
                id: imageStatusOverlay
                objectName: "imageStatusOverlay"
                anchors.left: parent.left
                anchors.bottom: parent.bottom
                anchors.margins: 12
                radius: 4
                color: "#b820242b"
                visible: imageEditor.hasImage
                width: Math.min(infoLabel.implicitWidth + 20,
                                Math.max(0, parent.width - 24 -
                                         (uiPreferences.layout.showFilmstrip ? 0 : 80)))
                height: infoLabel.implicitHeight + 10

                Label {
                    id: infoLabel

                    anchors.centerIn: parent
                    width: Math.max(0, parent.width - 20)
                    text: imageEditor.imageInfo
                    elide: Text.ElideRight
                    color: "#edf2f8"
                    font.pixelSize: 12
                }
            }

            Rectangle {
                id: gettingStarted
                objectName: "gettingStartedGuide"
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.margins: 12
                height: guideContent.implicitHeight + 20
                visible: root.gettingStartedRequested || (root.automaticGettingStarted && imageEditor.hasImage)
                color: root.palette.window
                border.color: root.palette.mid
                radius: 6

                ColumnLayout {
                    id: guideContent
                    anchors.top: parent.top
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.margins: 10
                    spacing: 4
                    RowLayout {
                        Layout.fillWidth: true
                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Prise en main")
                            color: root.palette.windowText
                            font.bold: true
                        }
                        PreferenceButton {
                            objectName: "dismissGettingStartedButton"
                            text: qsTr("Fermer")
                            onClicked: {
                                root.automaticGettingStarted = false
                                root.gettingStartedRequested = false
                                uiPreferences.setValue("layout/showGettingStarted", false)
                            }
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        color: root.palette.windowText
                        text: imageEditor.hasImage
                            ? qsTr("Ajustez l’exposition dans Lumière, comparez avec Avant/après, puis cliquez sur Exporter…")
                            : qsTr("Ouvrez une photo pour ajuster son exposition, comparer le résultat et l’exporter.")
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        color: uiPreferences.theme.secondaryText
                        text: qsTr("IPR conserve vos réglages dans un fichier .ipr à côté de l’original. L’export crée une copie avec vos retouches.")
                    }
                }
            }

            Rectangle {
                objectName: "retouchCanvasTip"
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: imageStatusOverlay.top
                anchors.bottomMargin: 8
                width: Math.min(parent.width - 24, retouchTip.implicitWidth + 16)
                height: retouchTip.height + 12
                visible: imageEditor.hasImage && retouchView.visible && retouchTip.text.length > 0
                radius: 4
                color: root.palette.window
                border.color: root.palette.mid

                Text {
                    id: retouchTip
                    anchors.centerIn: parent
                    width: parent.width - 16
                    text: retouchView.canvasInstruction
                    wrapMode: Text.WordWrap
                    horizontalAlignment: Text.AlignHCenter
                    color: root.palette.windowText
                }
            }
        }
        PanelResizeHandle {
            objectName: "settingsResizeHandle"
            Layout.fillHeight: true
            Layout.preferredWidth: 8
            currentSize: uiPreferences.layout.settingsWidth
            minimumSize: 260
            maximumSize: 360
            defaultSize: 320
            direction: -1
            writable: uiPreferences.writable
            handleColor: uiPreferences.theme.secondaryText
            description: qsTr("Largeur du panneau Réglages")
            onSizeEdited: (size) => uiPreferences.setValue("layout/settingsWidth", size)
        }
        Rectangle {
            id: settingsPanel
            objectName: "settingsPanel"

            Layout.preferredWidth: uiPreferences.layout.settingsWidth
            Layout.minimumWidth: 260
            Layout.maximumWidth: 360
            Layout.fillHeight: true
            color: uiPreferences.theme.panel
            radius: 8
            border.color: "#3d4654"
            focus: true

            PanelTabBar {
                id: panelTabs
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
                textColor: uiPreferences.theme.text
                secondaryTextColor: uiPreferences.theme.secondaryText
                panelColor: settingsPanel.color
                lineColor: settingsPanel.border.color
                outerRadius: settingsPanel.radius
                // The eyedropper belongs to the Settings tab's panel.
                onCurrentIndexChanged: settingsView.pointColorPicking = false
            }
            // The Geometry tab shows the whole canvas, its crop as a frame.
            Binding {
                target: imageEditor
                property: "cropEditing"
                value: panelTabs.currentKey === "panelTabGeometry"
            }
            Setting {
                id: settingsView
                anchors.top: panelTabs.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.margins: 14
                visible: panelTabs.currentKey === "panelTabSettings"
                editor: imageEditor
                preferences: uiPreferences
                resetAction: fileActions.resetAction
                presets: root.presets
                onPresetCreateRequested: presetCreateDialog.open()
            }
            GeometryPanel {
                id: geometryView
                anchors.fill: settingsView
                visible: panelTabs.currentKey === "panelTabGeometry"
                editor: imageEditor
                preferences: uiPreferences
            }
            MasksPanel {
                id: masksView
                anchors.fill: settingsView
                visible: panelTabs.currentKey === "panelTabMasks"
                editor: imageEditor
                preferences: uiPreferences
            }
            RetouchPanel {
                id: retouchView
                anchors.fill: settingsView
                visible: panelTabs.currentKey === "panelTabRetouch"
                editor: imageEditor
                preferences: uiPreferences
            }
            AssemblePanel {
                anchors.fill: settingsView
                visible: panelTabs.currentKey === "panelTabAssemble"
                editor: imageEditor
                preferences: uiPreferences
            }

        }
    }

    ThumbnailRibbon {
        id: filmstrip
        activeImageIndex: filmstripNavigation.currentIndex
        objectName: "thumbnailRibbon"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 12
        anchors.bottomMargin: 4
        height: uiPreferences.layout.filmstripHeight
        visible: uiPreferences.layout.showFilmstrip
        color: uiPreferences.theme.panel
        editor: imageEditor
        onContextMenuRequested: (item, fileUrl, fileName, index, x, y) => {
            photoMenu.targetName = fileName
            photoMenu.targetUrl = fileUrl
            photoMenu.targetKey = index === filmstripNavigation.currentIndex
                                  ? canvas.imageKey : fileUrl.toString()
            photoMenu.onThumbnail = true
            photoMenu.openFor(item, x, y)
        }
    }

    PanelResizeHandle {
        objectName: "filmstripResizeHandle"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: filmstrip.top
        anchors.leftMargin: 12
        anchors.rightMargin: 12
        height: 8
        orientation: Qt.Vertical
        visible: filmstrip.visible
        currentSize: uiPreferences.layout.filmstripHeight
        minimumSize: 100
        maximumSize: 260
        defaultSize: 120
        direction: -1
        writable: uiPreferences.writable
        handleColor: uiPreferences.theme.secondaryText
        description: qsTr("Hauteur du ruban")
        onSizeEdited: (size) => uiPreferences.setValue("layout/filmstripHeight", size)
    }

        PreferenceButton {
            objectName: "filmstripToggleButton"
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: uiPreferences.layout.showFilmstrip ? filmstrip.height + 12 : 0
            text: uiPreferences.layout.showFilmstrip ? "▾" : "▴"
            implicitWidth: 40
            implicitHeight: 18
            padding: 0
            hoverEnabled: true
            enabled: uiPreferences.writable
            Accessible.name: uiPreferences.layout.showFilmstrip
                ? qsTr("Replier le ruban des images") : qsTr("Afficher le ruban des images")
            HelpTip { text: parent.ToolTip.text }
            ToolTip.text: Accessible.name
            onClicked: uiPreferences.setValue("layout/showFilmstrip", !uiPreferences.layout.showFilmstrip)
            contentItem: ChevronIcon {
                objectName: "filmstripToggleChevron"
                direction: uiPreferences.layout.showFilmstrip ? "down" : "up"
                strokeColor: uiPreferences.theme.secondaryText
            }
            background: Rectangle { radius: 3; color: uiPreferences.theme.panel }
        }

    footer: Label {
        id: applicationFooter

        leftPadding: 12
        rightPadding: 12
        height: Math.max(22, implicitHeight)
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
        color: uiPreferences.theme.secondaryText
        font.pointSize: 12
        // The message of the moment; the state of the image cache only when the pointer asks for it,
        // and, unasked, only the memory running short, which slows the opening of photos.
        readonly property bool cacheKnown: imageEditor.memoryCacheStatus && imageEditor.memoryCacheStatus.available
        readonly property bool memoryShort: cacheKnown && imageEditor.memoryCacheStatus.pressure === true
        text: imageEditor.statusMessage
              + (memoryShort ? qsTr(" | Mémoire presque pleine : IPR garde moins de photos prêtes") : "")
        HoverHandler { id: footerHover }
        ToolTip.visible: footerHover.hovered && cacheKnown
        ToolTip.delay: 600
        ToolTip.text: cacheKnown ? qsTr("Photos prêtes en mémoire : %1, soit %2 Mio")
                                     .arg(imageEditor.decodedImageCacheEntryCount)
                                     .arg(Math.round(imageEditor.decodedImageCacheSizeBytes / 1048576)) : ""
        background: Rectangle { color: uiPreferences.theme.panel }
    }

    function commandButtonReleased(button) {
        commandError.noteRelease(button)
    }

    AiActivityPopup {
        id: aiActivity
        parent: Overlay.overlay
        editor: imageEditor
    }

    CommandErrorPopup {
        id: commandError
        parent: Overlay.overlay
        editor: imageEditor
        restingGap: applicationFooter.height + 8
    }

    SignatureDialog {
        id: signatureDialog
        library: signatureLibrary
        preferences: uiPreferences
    }

    PresetsDialog {
        id: presetsDialog
        editor: imageEditor
        library: root.presets
        preferences: uiPreferences
        onCreateRequested: presetCreateDialog.open()
    }

    PresetCreateDialog {
        id: presetCreateDialog
        editor: imageEditor
        library: root.presets
        preferences: uiPreferences
    }

    SignatureApplyDialog {
        id: signatureApplyDialog
        library: signatureLibrary
        editor: imageEditor
        preferences: uiPreferences
        onManageRequested: (id) => signatureDialog.openOn(id)
    }

    ExportAccountsDialog {
        id: exportAccountsDialog
        objectName: "exportAccountsDialog"
        destinations: root.destinations
        preferences: uiPreferences
        width: Math.min(root.width - 40, 650)
    }

    CarouselWindow {
        id: carouselWindow
        objectName: "carouselWindow"
        session: imageEditor.carousel
        preferences: uiPreferences
        editor: imageEditor
        onSendRequested: (paths) => root.openDriveExportFiles(paths)
    }

    DriveExportDialog {
        id: driveExportDialog
        objectName: "driveExportDialog"
        destinations: root.destinations
        editor: imageEditor
        preferences: uiPreferences
        width: Math.min(root.width - 64, 1240)
        height: Math.min(root.height - 48, 780)
    }

    PreferencesDialog {
        id: preferencesDialog
        objectName: "preferencesDialog"
        editor: imageEditor
        preferences: uiPreferences
        segmentation: typeof segmentationService !== "undefined" ? segmentationService : null
        lensService: typeof lensSources !== "undefined" ? lensSources : null
        displayManager: typeof displayColor !== "undefined" ? displayColor : null
    }

    AboutDialog {
        id: aboutDialog
        objectName: "aboutDialog"
        preferences: uiPreferences
        info: typeof appInfo !== "undefined" ? appInfo : null
        onLicencesRequested: licencesDialog.open()
    }

    UpdateDialog {
        id: updateDialog
        preferences: uiPreferences
        service: typeof updateService !== "undefined" ? updateService : null
        lensService: typeof lensSources !== "undefined" ? lensSources : null
        onQuitRequested: root.close()
    }

    LicencesDialog {
        id: licencesDialog
        objectName: "licencesDialog"
        preferences: uiPreferences
        info: typeof appInfo !== "undefined" ? appInfo : null
    }

    NoiseQualificationDialog {
        id: noiseQualificationDialog
        objectName: "noiseQualificationDialog"
        service: typeof noiseQualification !== "undefined" ? noiseQualification : null
        preferences: uiPreferences
    }

    FolderDialog {
        id: folderDialog
        objectName: "openFolderDialog"

        title: qsTr("Choisir le dossier d'images")
        currentFolder: StandardPaths.standardLocations(
                           StandardPaths.PicturesLocation)[0]
        onAccepted: imageEditor.openFolder(selectedFolder)
    }

    FileDialog {
        id: imageFileDialog
        objectName: "openImageDialog"

        title: qsTr("Ouvrir une image")
        fileMode: FileDialog.OpenFile
        nameFilters: imageEditor.imageFileFilters()
        onAccepted: imageEditor.openImage(selectedFile)
    }

    StandardDialog {
        id: resetDialog
        objectName: "resetAdjustmentsDialog"
        property string imageKey: ""
        readonly property bool resettable: imageEditor.hasImage && !imageEditor.busy && imageKey === canvas.imageKey
        preferences: uiPreferences
        title: qsTr("Réinitialiser les retouches ?")
        text: qsTr("Les retouches de l’image ouverte seront remises à leur référence. Le fichier source, la notation et les choix de profil/calibration sont conservés. Annuler, ou l’historique, les rétablit.")
        function confirm() {
            if (!resettable) return
            imageEditor.resetAdjustments()
            close()
        }
        buttons: [
            PreferenceButton {
                HelpTip { text: qsTr("Ferme la confirmation et garde les retouches.") }
                objectName: "cancelResetAdjustmentsButton"
                Layout.minimumWidth: 100
                Layout.preferredHeight: 36
                text: qsTr("Annuler")
                onClicked: resetDialog.close()
            },
            PreferenceButton {
                HelpTip { text: qsTr("Remet les retouches de l’image ouverte à leur référence.") }
                objectName: "confirmResetAdjustmentsButton"
                Layout.minimumWidth: 100
                Layout.preferredHeight: 36
                text: qsTr("Réinitialiser")
                enabled: resetDialog.resettable
                onClicked: resetDialog.confirm()
            }
        ]
    }
}
