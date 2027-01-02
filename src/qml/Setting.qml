import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Dialogs
import QtQuick.Layouts

Item {
    id: root

    required property var editor
    property var preferences: null
    property var resetAction: null
    // The development presets (PresetLibrary); the window opens the dialog that creates one.
    property var presets: null
    signal presetCreateRequested()
    // The preview picks a point colour while true (Main connects the viewport).
    property bool pointColorPicking: false
    readonly property bool exportDialogVisible: exportDialog.visible || exportReview.visible || batchExportDialog.visible
    property bool preferencesReady: false
    property bool restoringPreferences: false
    property int activeCurve: 0
    property var curvePoints: []
    property var toneCurveModuleInstance: null
    property var histogramModuleInstance: null
    property real referenceTemperatureKelvin: 6500
    // Why the last Auto white balance changed nothing; cleared by the next reload of the sliders.
    property string autoWhiteBalanceMessage: ""
    // Session-local destination, independent of the source photo directory.
    // Do not use a newly prepared currentFile to forget the accepted folder.
    property url lastExportTarget: ""
    property string reviewedImageKey: ""
    readonly property string currentImageKey: (editor.imageDetails.storage || "")
                                             + "/" + (editor.imageDetails.name || "")
    readonly property color textColor: preferences ? preferences.theme.text : "#edf2f8"
    readonly property color secondaryTextColor: preferences ? preferences.theme.secondaryText : "#d7dfeb"

    implicitWidth: 320
    implicitHeight: 720

    function curveName(channel) {
        return [qsTr("RVB"), qsTr("Rouge"), qsTr("Vert"), qsTr("Bleu")][channel]
    }

    function curveColor(channel) {
        return ["#edf2f8", "#f07178", "#98c379", "#61afef"][channel]
    }

    // Drawn as the engine evaluates it (natural spline, as Lightroom).
    function evaluateCurve(points, sample) {
        return editor.toneCurveValue(points, sample)
    }

    function reloadCurve() {
        curvePoints = editor.toneCurve(activeCurve)
        if (toneCurveModuleInstance)
            toneCurveModuleInstance.requestPaint()
    }

    // A custom pair keeps the slider on its luminance, labelled as custom.
    // Showing it must not send the amount back: that would replace the pair.
    function reloadDenoiseAmount() {
        const amount = editor.adjustmentValue("denoiseAmount")
        denoiseAmountSlider.custom = amount < 0
        denoiseAmountSlider.syncing = true
        denoiseAmountSlider.value = amount < 0 ? editor.adjustmentValue("denoiseLuminance") : amount
        denoiseAmountSlider.syncing = false
    }

    function commitCurve() {
        editor.setToneCurve(activeCurve, curvePoints)
    }

    function prepareExportDialog() {
        // Reset a filter remembered by the native dialog to the panel's format.
        exportDialog.selectedNameFilter.index = formatBox.currentIndex
        const defaultFile = editor.defaultExportFile(formatBox.currentText, lastExportTarget)
        if (defaultFile.toString().length > 0)
            exportDialog.currentFile = defaultFile
    }

    function openExportDialog() {
        prepareExportDialog()
        exportDialog.open()
    }

    // Format and quality are those of the Export section. files: the photos to export (file URLs),
    // the selection when none are given.
    function openBatchExportDialog(files) {
        batchExportDialog.files = files && files.length > 0 ? files : editor.selectedImageUrls
        batchExportDialog.open()
    }

    function restorePreferences() {
        if (!preferences)
            return
        restoringPreferences = true
        activeCurve = preferences.value("selection/toneCurveChannel")
        colorMixerModule.selectBand(preferences.value("selection/mixerBand"))
        colorGradingModule.selectZone(preferences.value("selection/gradingZone"))
        formatBox.currentIndex = ["JPEG", "PNG", "TIFF", "DNG"].indexOf(
            preferences.value("export/format"))
        qualitySlider.value = preferences.value("export/quality")
        restoringPreferences = false
    }

    function rememberPreference(key, value) {
        if (preferencesReady && !restoringPreferences && preferences)
            preferences.setValue(key, value)
    }

    Component.onCompleted: {
        restorePreferences()
        preferencesReady = true
        reloadCurve()
    }
    onPreferencesChanged: if (preferencesReady) restorePreferences()
    onActiveCurveChanged: rememberPreference("selection/toneCurveChannel", activeCurve)

    Connections {
        target: colorMixerModule
        function onBandChanged() {
            root.rememberPreference("selection/mixerBand", colorMixerModule.band)
        }
    }
    Connections {
        target: colorGradingModule
        function onZoneChanged() {
            root.rememberPreference("selection/gradingZone", colorGradingModule.zone)
        }
    }

    Connections {
        target: editor

        function onToneCurveChanged(channel) {
            if (channel === root.activeCurve)
                root.reloadCurve()
        }

        function onToneCurvesReset() {
            root.reloadCurve()
        }

        function onHistogramChanged() {
            if (root.histogramModuleInstance)
                root.histogramModuleInstance.requestPaint()
        }

        function onAdjustmentsReset(temperatureKelvin, tint) {
            root.autoWhiteBalanceMessage = ""
            grayscaleCheck.checked = editor.adjustmentValue("grayscale") > 0
            brightnessSlider.value = editor.adjustmentValue("brightness")
            contrastSlider.value = editor.adjustmentValue("contrast")
            shadowSlider.value = editor.adjustmentValue("shadows")
            blacksSlider.value = editor.adjustmentValue("blacks")
            highlightsSlider.value = editor.adjustmentValue("highlights")
            whitesSlider.value = editor.adjustmentValue("whites")
            root.referenceTemperatureKelvin = temperatureKelvin
            temperatureSlider.value = editor.adjustmentValue("temperature")
            tintSlider.value = editor.adjustmentValue("tint")
            vibranceSlider.value = editor.adjustmentValue("vibrance")
            saturationSlider.value = editor.adjustmentValue("saturation")
            textureSlider.value = editor.adjustmentValue("texture")
            claritySlider.value = editor.adjustmentValue("clarity")
            dehazeSlider.value = editor.adjustmentValue("dehaze")
            grainSlider.value = editor.adjustmentValue("grain")
            denoiseLuminanceSlider.value = editor.adjustmentValue("denoiseLuminance")
            denoiseChrominanceSlider.value = editor.adjustmentValue("denoiseChrominance")
            root.reloadDenoiseAmount()
            sharpeningAmountSlider.value = editor.adjustmentValue("sharpeningAmount")
            sharpeningRadiusSlider.value = editor.adjustmentValue("sharpeningRadius")
            sharpeningMaskingSlider.value = editor.adjustmentValue("sharpeningMasking")
            blurSlider.value = editor.adjustmentValue("blur")
            colorMixerModule.reload()
            colorGradingModule.reload()
            root.reloadCurve()
        }
    }

    ColumnLayout {
        id: fixedSettingsHeader
        objectName: "fixedSettingsHeader"
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.rightMargin: 8
        spacing: 8

        Label {
            Layout.fillWidth: true
            text: qsTr("Réglages")
            font.bold: true
            font.pixelSize: 18
            color: root.textColor
            padding: 0
            background: Item { }
        }
        HistogramModule {
            id: histogramModule
            objectName: "histogramModule"
            visible: !root.preferences || root.preferences.layout.showHistogram
            Layout.fillWidth: true
            histogram: root.editor.histogram
            exposureEV: brightnessSlider.value
            imageDetails: root.editor.imageDetails
            textColor: root.secondaryTextColor
            Component.onCompleted: {
                root.histogramModuleInstance = histogramModule
                histogramModule.requestPaint()
            }
            Component.onDestruction: {
                if (root.histogramModuleInstance === histogramModule)
                    root.histogramModuleInstance = null
            }
        }
        // One line: the presets, and the reset of every setting.
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            PresetPicker {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                editor: root.editor
                library: root.presets
                visible: root.presets !== null
                onCreateRequested: root.presetCreateRequested()
            }
            PreferenceButton {
                HelpTip { text: qsTr("Rétablit les valeurs d’origine des réglages de la photo.") }
                objectName: "resetAllAdjustmentsButton"
                text: root.presets !== null ? qsTr("Réinitialiser") : qsTr("Réinitialiser les réglages")
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                enabled: root.resetAction ? root.resetAction.enabled : editor.hasImage
                onClicked: root.resetAction ? root.resetAction.trigger() : editor.resetAdjustments()
            }
        }
    }

    ScrollView {
        id: settingsScrollView
        objectName: "settingsScrollView"

        anchors.top: fixedSettingsHeader.bottom
        anchors.topMargin: 8
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        clip: true
        rightPadding: 8
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ScrollBar.vertical: Basic.ScrollBar {
            id: settingsScrollBar

            policy: ScrollBar.AsNeeded
            orientation: Qt.Vertical
            width: 6
            padding: 0
            hoverEnabled: true
            anchors.top: settingsScrollView.top
            anchors.right: settingsScrollView.right
            anchors.bottom: settingsScrollView.bottom
            z: 2

            contentItem: Rectangle {
                implicitWidth: 6
                radius: width / 2
                color: "#8c9caf"
                opacity: settingsScrollBar.pressed || settingsScrollBar.hovered
                         ? 0.58 : 0.24

                Behavior on opacity {
                    NumberAnimation { duration: 140 }
                }
            }

            background: Item { }
        }

        ColumnLayout {
            width: settingsScrollView.availableWidth
            implicitWidth: 0
            spacing: 8

            SettingsSection {
                objectName: "rawDevelopmentSection"
                stateKey: "rawDevelopment"
                preferences: root.preferences
                textColor: root.textColor
                title: qsTr("Développement RAW / Profil")

                RawDevelopmentModule {
                    editor: root.editor
                    preferences: root.preferences
                    textColor: root.textColor
                    secondaryTextColor: root.secondaryTextColor
                }
            }

            SettingsSection {
                objectName: "lightSection"
                stateKey: "light"
                preferences: root.preferences
                textColor: root.textColor
                title: qsTr("Lumière")
                expanded: true

                PreferenceCheckBox {
                    HelpTip { text: qsTr("Transforme la photo en noir et blanc en conservant les différences de luminosité.") }
                    id: grayscaleCheck
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: qsTr("Niveaux de gris")
                    enabled: editor.hasImage
                    onToggled: editor.setAdjustment("grayscale", checked)
                }

                AdjustmentControl {
                    helpText: qsTr("Éclaircit ou assombrit globalement la photo. +1 EV double l’exposition appliquée.")
                    textColor: root.textColor
                    secondaryTextColor: root.secondaryTextColor
                    id: brightnessSlider
                    label: qsTr("Exposition (EV)")
                    adjustmentKeys: ["brightness"]
                    valueText: Number(value).toLocaleString(Qt.locale(), "f", 2)
                    minimumValue: -5
                    maximumValue: 5
                    increment: 0.01
                    adjustmentEnabled: editor.hasImage
                    onValueEdited: function(value) {
                        if (editor)
                            editor.setAdjustment("brightness", value)
                    }
                }

                AdjustmentControl {
                    helpText: qsTr("Renforce ou atténue l’écart entre les tons clairs et sombres.")
                    textColor: root.textColor
                    secondaryTextColor: root.secondaryTextColor
                    id: contrastSlider
                    label: qsTr("Contraste")
                    adjustmentKeys: ["contrast"]
                    valueText: Math.round(value)
                    minimumValue: -100
                    maximumValue: 100
                    adjustmentEnabled: editor.hasImage
                    onValueEdited: function(value) {
                        if (editor)
                            editor.setAdjustment("contrast", Math.round(value))
                    }
                }

                AdjustmentControl {
                    helpText: qsTr("Ajuste les parties lumineuses de la photo, comme un ciel clair.")
                    textColor: root.textColor
                    secondaryTextColor: root.secondaryTextColor
                    id: highlightsSlider
                    label: qsTr("Hautes lumières")
                    adjustmentKeys: ["highlights"]
                    valueText: Math.round(value)
                    minimumValue: -100
                    maximumValue: 100
                    adjustmentEnabled: editor.hasImage
                    onValueEdited: function(value) {
                        if (editor)
                            editor.setAdjustment("highlights", Math.round(value))
                    }
                }

                AdjustmentControl {
                    helpText: qsTr("Déplace le niveau des tons les plus clairs et agit sur le point blanc.")
                    textColor: root.textColor
                    secondaryTextColor: root.secondaryTextColor
                    id: whitesSlider
                    label: qsTr("Blancs")
                    adjustmentKeys: ["whites"]
                    valueText: Math.round(value)
                    minimumValue: -100
                    maximumValue: 100
                    adjustmentEnabled: editor.hasImage
                    onValueEdited: function(value) {
                        if (editor)
                            editor.setAdjustment("whites", Math.round(value))
                    }
                }

                AdjustmentControl {
                    helpText: qsTr("Éclaircit ou assombrit les zones d’ombre pour ajuster les détails qui s’y trouvent.")
                    textColor: root.textColor
                    secondaryTextColor: root.secondaryTextColor
                    id: shadowSlider
                    label: qsTr("Ombres")
                    adjustmentKeys: ["shadows"]
                    valueText: Math.round(value)
                    minimumValue: -100
                    maximumValue: 100
                    adjustmentEnabled: editor.hasImage
                    onValueEdited: function(value) {
                        if (editor)
                            editor.setAdjustment("shadows", Math.round(value))
                    }
                }

                AdjustmentControl {
                    helpText: qsTr("Déplace le niveau des tons les plus sombres et agit sur le point noir.")
                    textColor: root.textColor
                    secondaryTextColor: root.secondaryTextColor
                    id: blacksSlider
                    label: qsTr("Noirs")
                    adjustmentKeys: ["blacks"]
                    valueText: Math.round(value)
                    minimumValue: -100
                    maximumValue: 100
                    adjustmentEnabled: editor.hasImage
                    onValueEdited: function(value) {
                        if (editor)
                            editor.setAdjustment("blacks", Math.round(value))
                    }
                }
            }

            SettingsSection {
                objectName: "curveSection"
                stateKey: "curves"
                preferences: root.preferences
                textColor: root.textColor
                title: qsTr("Courbe de tonalité")

                ToneCurveModule {
                    id: toneCurveModule
                    objectName: "toneCurveModule"
                    histogram: root.editor.histogram
                    showTitle: false
                    Layout.fillWidth: true

                    editor: root.editor
                    activeCurve: root.activeCurve
                    curvePoints: root.curvePoints
                    curveName: root.curveName
                    curveColor: root.curveColor
                    evaluateCurve: root.evaluateCurve
                    textColor: root.textColor
                    secondaryTextColor: root.secondaryTextColor

                    onCurvePointsEdited: function(points) {
                        root.curvePoints = points
                    }
                    onCommitRequested: root.commitCurve()
                    onActiveCurveRequested: function(channel) {
                        root.activeCurve = channel
                        root.reloadCurve()
                    }

                    Component.onCompleted: {
                        root.toneCurveModuleInstance = toneCurveModule
                        root.reloadCurve()
                    }
                    Component.onDestruction: {
                        if (root.toneCurveModuleInstance === toneCurveModule)
                            root.toneCurveModuleInstance = null
                    }
                }
            }

            SettingsSection {
                objectName: "colorSection"
                stateKey: "color"
                preferences: root.preferences
                textColor: root.textColor
                title: qsTr("Couleur")

                RowLayout {
                    Layout.fillWidth: true
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Balance des blancs")
                        color: root.secondaryTextColor
                        elide: Text.ElideRight
                    }
                    PreferenceButton {
                        HelpTip { text: qsTr("Estime la température et la nuance à partir des zones neutres de la photo. Les curseurs restent réglables ensuite.") }
                        objectName: "autoWhiteBalanceButton"
                        text: qsTr("Auto")
                        enabled: editor.rawImage && !editor.busy && !editor.embeddedPreview
                        onClicked: root.autoWhiteBalanceMessage = editor.applyAutoWhiteBalance()
                    }
                }

                Label {
                    objectName: "autoWhiteBalanceMessage"
                    Layout.fillWidth: true
                    visible: text.length > 0
                    text: root.autoWhiteBalanceMessage
                    color: root.secondaryTextColor
                    wrapMode: Text.WordWrap
                    font.pixelSize: 11
                }

                AdjustmentControl {
                    helpText: qsTr("Vers la gauche, le rendu devient plus froid. Vers la droite, plus chaud.")
                    textColor: root.textColor
                    secondaryTextColor: root.secondaryTextColor
                    id: temperatureSlider
                    trackColors: ["#477dda", "#c4c6c4", "#e8ae4e"]
                    label: qsTr("Température (K)")
                    adjustmentKeys: ["temperature"]
                    valueText: Math.round(value)
                    minimumValue: 2000
                    maximumValue: 50000
                    value: 6500
                    resetValue: root.referenceTemperatureKelvin
                    adjustmentEnabled: editor.hasImage
                    onValueEdited: function(value) {
                        if (editor)
                            editor.setAdjustment("temperature", Math.round(value))
                    }
                }

                AdjustmentControl {
                    helpText: qsTr("Corrige une dominante verte ou magenta dans la balance des blancs.")
                    textColor: root.textColor
                    secondaryTextColor: root.secondaryTextColor
                    id: tintSlider
                    trackColors: ["#63b777", "#c4c6c4", "#c46eb5"]
                    label: qsTr("Nuance vert ↔ magenta")
                    adjustmentKeys: ["tint"]
                    valueText: Math.round(value)
                    minimumValue: -150
                    maximumValue: 150
                    adjustmentEnabled: editor.hasImage
                    onValueEdited: function(value) {
                        if (editor)
                            editor.setAdjustment("tint", Math.round(value))
                    }
                }

                AdjustmentControl {
                    helpText: qsTr("Accentue surtout les couleurs peu saturées. Réduit leur intensité avec une valeur négative.")
                    textColor: root.textColor
                    secondaryTextColor: root.secondaryTextColor
                    id: vibranceSlider
                    trackColors: ["#78828b", "#719e9e", "#4f86c9", "#b4b93c", "#dc6845"]
                    label: qsTr("Vibrance")
                    adjustmentKeys: ["vibrance"]
                    valueText: Math.round(value)
                    minimumValue: -100
                    maximumValue: 100
                    adjustmentEnabled: editor.hasImage
                    onValueEdited: function(value) {
                        if (editor)
                            editor.setAdjustment("vibrance", Math.round(value))
                    }
                }

                AdjustmentControl {
                    helpText: qsTr("Renforce ou atténue l’intensité de toutes les couleurs.")
                    textColor: root.textColor
                    secondaryTextColor: root.secondaryTextColor
                    id: saturationSlider
                    trackColors: ["#78828b", "#78a5a4", "#4a7fd0", "#5cae6c", "#d2c247", "#db6559"]
                    label: qsTr("Saturation")
                    adjustmentKeys: ["saturation"]
                    valueText: Math.round(value)
                    minimumValue: -100
                    maximumValue: 100
                    adjustmentEnabled: editor.hasImage
                    onValueEdited: function(value) {
                        if (editor)
                            editor.setAdjustment("saturation", Math.round(value))
                    }
                }
            }

            SettingsSection {
                objectName: "mixerSection"
                stateKey: "mixer"
                preferences: root.preferences
                textColor: root.textColor
                title: qsTr("Mélangeur de couleurs")

                ColorMixerModule {
                    id: colorMixerModule
                    showTitle: false
                    Layout.fillWidth: true
                    editor: root.editor
                }
            }

            SettingsSection {
                objectName: "pointColorSection"
                stateKey: "pointColor"
                preferences: root.preferences
                textColor: root.textColor
                title: qsTr("Couleur du point")

                PointColorModule {
                    id: pointColorModule
                    objectName: "pointColorModule"
                    Layout.fillWidth: true
                    editor: root.editor
                    picking: root.pointColorPicking
                    onPickingToggled: root.pointColorPicking = !root.pointColorPicking
                    textColor: root.textColor
                    secondaryTextColor: root.secondaryTextColor
                }
            }

            SettingsSection {
                objectName: "gradingSection"
                stateKey: "grading"
                preferences: root.preferences
                textColor: root.textColor
                title: qsTr("Color grading")

                ColorGradingModule {
                    id: colorGradingModule
                    showTitle: false
                    Layout.fillWidth: true
                    editor: root.editor
                }
            }

            SettingsSection {
                objectName: "effectsSection"
                stateKey: "effects"
                preferences: root.preferences
                textColor: root.textColor
                title: qsTr("Effets")

                AdjustmentControl {
                    helpText: qsTr("Renforce ou adoucit les petits détails de surface, comme le tissu et la pierre.")
                    textColor: root.textColor
                    secondaryTextColor: root.secondaryTextColor
                    id: textureSlider
                    label: qsTr("Texture")
                    adjustmentKeys: ["texture"]
                    valueText: Math.round(value)
                    minimumValue: -100
                    maximumValue: 100
                    adjustmentEnabled: editor.hasImage
                    onValueEdited: function(value) {
                        if (editor)
                            editor.setAdjustment("texture", Math.round(value))
                    }
                }

                AdjustmentControl {
                    helpText: qsTr("Ajuste le contraste local des détails de taille moyenne.")
                    textColor: root.textColor
                    secondaryTextColor: root.secondaryTextColor
                    id: claritySlider
                    label: qsTr("Clarté")
                    adjustmentKeys: ["clarity"]
                    valueText: Math.round(value)
                    minimumValue: -100
                    maximumValue: 100
                    adjustmentEnabled: editor.hasImage
                    onValueEdited: function(value) {
                        if (editor)
                            editor.setAdjustment("clarity", Math.round(value))
                    }
                }

                AdjustmentControl {
                    helpText: qsTr("Renforce la séparation des tons dans les zones voilées ou ajoute un effet de brume.")
                    textColor: root.textColor
                    secondaryTextColor: root.secondaryTextColor
                    id: dehazeSlider
                    label: qsTr("Correction du voile")
                    adjustmentKeys: ["dehaze"]
                    valueText: Math.round(value)
                    minimumValue: -100
                    maximumValue: 100
                    adjustmentEnabled: editor.hasImage
                    onValueEdited: function(value) {
                        if (editor)
                            editor.setAdjustment("dehaze", Math.round(value))
                    }
                }

                AdjustmentControl {
                    helpText: qsTr("Ajoute un grain visible à la photo.")
                    textColor: root.textColor
                    secondaryTextColor: root.secondaryTextColor
                    id: grainSlider
                    label: qsTr("Grain")
                    adjustmentKeys: ["grain"]
                    valueText: Math.round(value)
                    minimumValue: 0
                    maximumValue: 100
                    adjustmentEnabled: editor.hasImage
                    onValueEdited: function(value) {
                        if (editor)
                            editor.setAdjustment("grain", Math.round(value))
                    }
                }

                AdjustmentControl {
                    helpText: qsTr("Adoucit les détails et les contours par un flou uniforme.")
                    textColor: root.textColor
                    secondaryTextColor: root.secondaryTextColor
                    id: blurSlider
                    label: qsTr("Flou gaussien")
                    adjustmentKeys: ["blur"]
                    valueText: Math.round(value)
                    maximumValue: 20
                    adjustmentEnabled: editor.hasImage
                    onValueEdited: function(value) {
                        if (editor)
                            editor.setAdjustment("blur", Math.round(value))
                    }
                }
            }

            SettingsSection {
                objectName: "denoiseSection"
                stateKey: "denoise"
                preferences: root.preferences
                textColor: root.textColor
                title: qsTr("Réduction du bruit")

                PreferenceCheckBox {
                    HelpTip { text: qsTr("Développe ce RAW avec le modèle de débruitage IA. Le calcul peut prendre du temps.") }
                    objectName: "photoNeuralDenoiseCheckBox"
                    Layout.fillWidth: true
                    text: qsTr("Débruitage IA")
                    visible: editor.rawImage && (editor.neuralDenoiseAllowed || editor.neuralDenoiseActive)
                    checked: editor.neuralDenoiseActive
                    enabled: !editor.busy && (editor.neuralDenoiseActive || editor.neuralDenoiseUnavailableReason.length === 0)
                    onToggled: editor.setNeuralDenoiseEnabled(checked)
                }
                Label {
                    objectName: "photoNeuralNoiseLawEstimated"
                    Layout.fillWidth: true
                    visible: editor.rawImage && editor.neuralDenoiseAllowed && editor.neuralNoiseLawEstimated
                        && editor.neuralDenoiseUnavailableReason.length === 0
                    text: qsTr("IPR estime le bruit à partir de cette photo. Vérifiez le rendu dans les ombres et les détails fins. Pour un résultat plus fiable, qualifiez le bruit du boîtier (Préférences → Qualifier le bruit d'un boîtier…).")
                    color: root.secondaryTextColor
                    wrapMode: Text.WordWrap
                }
                Label {
                    objectName: "photoNeuralDenoiseReason"
                    Layout.fillWidth: true
                    visible: editor.rawImage && editor.neuralDenoiseAllowed && editor.neuralDenoiseUnavailableReason.length > 0
                    text: editor.neuralDenoiseUnavailableReason
                    color: root.secondaryTextColor
                    wrapMode: Text.WordWrap
                }
                AdjustmentControl {
                    helpText: qsTr("Dose le résultat du débruitage IA. À 0, le modèle est contourné.")
                    id: neuralIntensitySlider
                    objectName: "photoNeuralDenoiseIntensity"
                    label: qsTr("Intensité")
                    textColor: root.textColor
                    secondaryTextColor: root.secondaryTextColor
                    minimumValue: 0
                    maximumValue: 100
                    value: editor.neuralDenoiseStrength
                    valueText: Math.round(value)
                    visible: editor.neuralDenoiseActive
                    adjustmentEnabled: !editor.busy && editor.neuralDenoiseAllowed && editor.neuralDenoiseActive
                    onValueEdited: { if (!pressed) neuralIntensityCommit.restart() }
                    onPressedChanged: { if (!pressed) neuralIntensityCommit.restart() }
                    Timer {
                        id: neuralIntensityCommit
                        interval: 500
                        onTriggered: editor.setNeuralDenoiseStrength(Math.round(neuralIntensitySlider.value))
                    }
                }

                // One amount drives both strengths through the engine's law;
                // the advanced controls set them apart, shown as a custom pair.
                AdjustmentControl {
                    helpText: qsTr("Ajuste ensemble la réduction du bruit de luminance et celle du bruit de couleur.")
                    textColor: root.textColor
                    secondaryTextColor: root.secondaryTextColor
                    id: denoiseAmountSlider
                    property bool custom: false
                    property bool syncing: false
                    label: qsTr("Réduction du bruit")
                    adjustmentKeys: ["denoiseLuminance", "denoiseChrominance"]
                    valueText: custom ? qsTr("Perso.") : Math.round(value)
                    minimumValue: 0
                    maximumValue: 100
                    adjustmentEnabled: editor.hasImage && !editor.neuralDenoiseActive
                    onValueEdited: function(value) {
                        if (editor && !syncing) {
                            editor.setDenoiseAmount(Math.round(value))
                            denoiseLuminanceSlider.value = editor.adjustmentValue("denoiseLuminance")
                            denoiseChrominanceSlider.value = editor.adjustmentValue("denoiseChrominance")
                            root.reloadDenoiseAmount()
                        }
                    }
                }

                SettingsSection {
                    objectName: "denoiseAdvancedSection"
                    stateKey: "denoiseAdvanced"
                    preferences: root.preferences
                    textColor: root.textColor
                    title: qsTr("Avancé")

                    AdjustmentControl {
                        helpText: qsTr("Atténue le grain de luminosité. Une valeur élevée peut adoucir les détails fins.")
                        textColor: root.textColor
                        secondaryTextColor: root.secondaryTextColor
                        id: denoiseLuminanceSlider
                        label: qsTr("Bruit de luminance")
                        adjustmentKeys: ["denoiseLuminance"]
                        valueText: Math.round(value)
                        minimumValue: 0
                        maximumValue: 100
                        adjustmentEnabled: editor.hasImage && !editor.neuralDenoiseActive
                        onValueEdited: function(value) {
                            if (editor) {
                                editor.setAdjustment("denoiseLuminance", Math.round(value))
                                root.reloadDenoiseAmount()
                            }
                        }
                    }

                    AdjustmentControl {
                        helpText: qsTr("Atténue les points et les taches de couleur parasites.")
                        textColor: root.textColor
                        secondaryTextColor: root.secondaryTextColor
                        id: denoiseChrominanceSlider
                        label: qsTr("Bruit de couleur")
                        adjustmentKeys: ["denoiseChrominance"]
                        valueText: Math.round(value)
                        minimumValue: 0
                        maximumValue: 100
                        adjustmentEnabled: editor.hasImage
                        onValueEdited: function(value) {
                            if (editor) {
                                editor.setAdjustment("denoiseChrominance", Math.round(value))
                                root.reloadDenoiseAmount()
                            }
                        }
                    }
                }
            }

            SettingsSection {
                objectName: "sharpeningSection"
                stateKey: "sharpening"
                preferences: root.preferences
                textColor: root.textColor
                title: qsTr("Netteté")

                AdjustmentControl {
                    helpText: qsTr("Renforce le contraste des contours pour accentuer la netteté.")
                    textColor: root.textColor
                    secondaryTextColor: root.secondaryTextColor
                    id: sharpeningAmountSlider
                    label: qsTr("Gain de netteté")
                    adjustmentKeys: ["sharpeningAmount"]
                    valueText: Math.round(value)
                    minimumValue: 0
                    maximumValue: 200
                    adjustmentEnabled: editor.hasImage
                    onValueEdited: function(value) {
                        if (editor)
                            editor.setAdjustment("sharpeningAmount", Math.round(value))
                    }
                }

                AdjustmentControl {
                    helpText: qsTr("Définit la largeur des contours accentués par la netteté.")
                    textColor: root.textColor
                    secondaryTextColor: root.secondaryTextColor
                    id: sharpeningRadiusSlider
                    value: 1.0
                    label: qsTr("Rayon de netteté")
                    adjustmentKeys: ["sharpeningRadius"]
                    valueText: Number(value).toLocaleString(Qt.locale(), "f", 1)
                    minimumValue: 0.3
                    maximumValue: 3.0
                    increment: 0.1
                    resetValue: 1.0
                    adjustmentEnabled: editor.hasImage
                    onValueEdited: function(value) {
                        if (editor)
                            editor.setAdjustment("sharpeningRadius", value)
                    }
                }

                AdjustmentControl {
                    helpText: qsTr("Réserve la netteté aux contours les plus marqués pour préserver les aplats.")
                    textColor: root.textColor
                    secondaryTextColor: root.secondaryTextColor
                    id: sharpeningMaskingSlider
                    label: qsTr("Masquage de netteté")
                    adjustmentKeys: ["sharpeningMasking"]
                    valueText: Math.round(value)
                    minimumValue: 0
                    maximumValue: 100
                    resetValue: 0
                    adjustmentEnabled: editor.hasImage
                    onValueEdited: function(value) {
                        if (editor)
                            editor.setAdjustment("sharpeningMasking", Math.round(value))
                    }
                }
            }

            SettingsSection {
                objectName: "opticsSection"
                stateKey: "optics"
                preferences: root.preferences
                textColor: root.textColor
                title: qsTr("Corrections optiques")

                OpticsModule {
                    editor: root.editor
                    textColor: root.textColor
                    secondaryTextColor: root.secondaryTextColor
                }
            }

            SettingsSection {
                objectName: "exportSection"
                stateKey: "export"
                preferences: root.preferences
                textColor: root.textColor
                title: qsTr("Export")

                RowLayout {
                    Layout.fillWidth: true

                    Label {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: qsTr("Format")
                        color: root.secondaryTextColor
                    }

                    PreferenceComboBox {
                        HelpTip { text: qsTr("Choisit le type de fichier produit par l’export.") }
                        id: formatBox
                        objectName: "exportFormat"

                        Layout.preferredWidth: 92
                        Layout.minimumWidth: 92
                        Layout.maximumWidth: 92
                        implicitHeight: 26
                        model: ["JPEG", "PNG", "TIFF", "DNG"]
                        onCurrentTextChanged: root.rememberPreference("export/format", currentText)
                        enabled: editor.hasImage

                contentItem: Text {
                            leftPadding: 7
                            rightPadding: formatBox.indicator.width + 6
                            text: formatBox.displayText
                            color: root.textColor
                            opacity: formatBox.enabled ? 1 : 0.45
                            font.pixelSize: 12
                            verticalAlignment: Text.AlignVCenter
                            elide: Text.ElideRight
                        }

                        indicator: Text {
                            text: "▾"
                            color: formatBox.palette.text
                            x: formatBox.width - width - 7
                            y: formatBox.topPadding +
                               (formatBox.availableHeight - height) / 2

                        }

                        background: Rectangle {
                            radius: 3
                            color: formatBox.pressed ? formatBox.palette.mid : formatBox.palette.base
                            border.width: 1
                            border.color: formatBox.activeFocus ? formatBox.palette.text : formatBox.palette.mid
                        }
                    }
                }

                AdjustmentControl {
                    helpText: qsTr("Une qualité élevée préserve davantage de détails et augmente la taille du JPEG.")
                    textColor: root.textColor
                    secondaryTextColor: root.secondaryTextColor
                    id: qualitySlider
                    label: qsTr("Qualité JPEG")
                    valueText: Math.round(value)
                    minimumValue: 1
                    maximumValue: 100
                    value: 92
                    increment: 1
                    resetValue: 92
                    visible: formatBox.currentText === "JPEG"
                    adjustmentEnabled: editor.hasImage
                    onValueEdited: function(value) {
                        root.rememberPreference("export/quality", Math.round(value))
                    }
                }

                PreferenceButton {
                    HelpTip { text: qsTr("Ouvre le choix du fichier dans lequel exporter la photo et ses retouches.") }
                    id: exportButton
                    objectName: "exportDestinationButton"

                    text: qsTr("Choisir la destination…")
                    Layout.fillWidth: true
                    Layout.preferredHeight: 28
                    enabled: editor.hasImage && !editor.busy && !editor.embeddedPreview
                    onClicked: root.openExportDialog()

                    contentItem: Text {
                        text: exportButton.text
                        color: root.textColor
                        opacity: exportButton.enabled ? 1 : 0.45
                        font.pixelSize: 12
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }

                    background: Rectangle {
                        radius: 3
                        color: exportButton.down || exportButton.hovered ? exportButton.palette.mid : exportButton.palette.button
                        border.width: 1
                        border.color: exportButton.palette.mid
                    }
                }

                // Each selected image with its own recipe, into one folder.
                PreferenceButton {
                    HelpTip { text: qsTr("Exporte les vignettes sélectionnées avec les réglages de chaque photo.") }
                    id: batchExportButton
                    objectName: "batchExportButton"

                    visible: editor.selectedImageCount > 0 && !editor.batchExporting
                    text: qsTr("Exporter la sélection (%1)…").arg(editor.selectedImageCount)
                    Layout.fillWidth: true
                    Layout.preferredHeight: 28
                    enabled: !editor.batchApplying
                    onClicked: root.openBatchExportDialog()

                    contentItem: Text {
                        text: batchExportButton.text
                        color: root.textColor
                        opacity: batchExportButton.enabled ? 1 : 0.45
                        font.pixelSize: 12
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }

                    background: Rectangle {
                        radius: 3
                        color: batchExportButton.down || batchExportButton.hovered ? batchExportButton.palette.mid : batchExportButton.palette.button
                        border.width: 1
                        border.color: batchExportButton.palette.mid
                    }
                }

                RowLayout {
                    objectName: "batchExportProgress"
                    Layout.fillWidth: true
                    visible: editor.batchExporting

                    ProgressBar {
                        Layout.fillWidth: true
                        from: 0
                        to: Math.max(1, editor.batchExportTotal)
                        value: editor.batchExportDone
                    }
                    Label {
                        text: qsTr("%1 / %2").arg(editor.batchExportDone).arg(editor.batchExportTotal)
                        color: root.secondaryTextColor
                        font.pixelSize: 11
                    }
                    PreferenceButton {
                        HelpTip { text: qsTr("Arrête l’export des photos restantes.") }
                        objectName: "batchExportCancel"
                        text: qsTr("Annuler")
                        onClicked: editor.cancelBatchExport()
                    }
                }
            }

        }
    }

    FileDialog {
        id: exportDialog
        objectName: "exportDialog"
        title: qsTr("Exporter l'image")
        fileMode: FileDialog.SaveFile
        // Existing names are numbered by the exporter, never intentionally
        // replaced; a native overwrite confirmation would be misleading.
        options: FileDialog.DontConfirmOverwrite
        nameFilters: [qsTr("Images JPEG (*.jpg *.jpeg)"),
                      qsTr("Images PNG (*.png)"),
                      qsTr("Images TIFF (*.tif *.tiff)"),
                      qsTr("DNG linéaire rendu IPR (*.dng)")]
        defaultSuffix: ["jpg", "png", "tiff", "dng"][Math.max(0, selectedNameFilter.index)]
        onAccepted: {
            // If the user changes Type in the dialog, write that format too.
            formatBox.currentIndex = selectedNameFilter.index
            const target = selectedFile.toString().length > 0
                           ? selectedFile : currentFile
            root.lastExportTarget = target
            root.reviewedImageKey = root.currentImageKey
            exportReview.target = target
            exportReview.format = formatBox.currentText
            exportReview.quality = Math.round(qualitySlider.value)
            exportReview.dimensions = editor.imageDetails.dimensions || ""
            exportReview.open()
        }
    }

    FolderDialog {
        id: batchExportDialog
        objectName: "batchExportDialog"
        property var files: []
        title: files.length > 1 ? qsTr("Exporter la sélection dans…") : qsTr("Exporter l’image dans…")
        onAccepted: editor.exportImages(files, selectedFolder, formatBox.currentText, Math.round(qualitySlider.value))
    }

    ExportReviewDialog {
        id: exportReview
        objectName: "exportReviewDialog"
        // Without preferences (the panel alone, in its test), the default theme's colours.
        preferences: root.preferences ? root.preferences
                                      : ({ theme: { panel: Qt.color("#2a3039"), text: root.textColor } })
        palette.windowText: root.secondaryTextColor
        exportEnabled: editor.hasImage && !editor.busy && !editor.embeddedPreview
                       && root.currentImageKey === root.reviewedImageKey
        unavailableReason: root.currentImageKey !== root.reviewedImageKey
                           ? qsTr("L’image a changé. Fermez ce récapitulatif et recommencez l’export.")
                           : qsTr("Attendez la fin du traitement avant d’exporter.")
        onExportConfirmed: editor.exportImage(target, format, quality)
    }
}
