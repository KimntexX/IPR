import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts

ColumnLayout {
    id: control

    property string label: ""
    property string helpText: ""
    property string valueText: ""
    property real minimumValue: 0
    property real maximumValue: 100
    property real increment: 1
    property real resetValue: 0
    property color textColor: controlSlider.palette.text
    property color secondaryTextColor: controlSlider.palette.windowText
    property alias value: controlSlider.value
    readonly property alias pressed: controlSlider.pressed
    property bool adjustmentEnabled: false
    // The recipe adjustments this control drives (keys of the editor's suspendAdjustments): a long
    // press on its label shows the photo without them until the release, without changing the
    // recipe. None: no long press.
    property var adjustmentKeys: []
    // A drag or a typed value is one history step of the photo's editor. Off for a slider that
    // sets something else (a signature's style), which must never open a step in the recipe.
    property bool historyGestures: true
    property string holdHint: qsTr("Appui long pour voir la photo sans ce réglage.")
    readonly property bool suspended: suspension.active
    readonly property bool modified: Math.abs(value - resetValue) > Math.max(0.000001, increment / 10)

    function resetToDefault() {
        if (adjustmentEnabled) value = resetValue
    }

    // The first ancestor that holds the editor, without each of the panels' many controls wiring it.
    function findEditor() {
        for (let item = control.parent; item; item = item.parent) {
            if (item.editor)
                return item.editor
        }
        return null
    }

    function frameGesture(active) {
        if (!historyGestures) return
        const editor = findEditor()
        if (!editor) return
        if (active) editor.beginAdjustmentGesture()
        else editor.endAdjustmentGesture()
    }

    // Asks the editor to show the photo without this control's adjustments, or with them again.
    // The release gives back the keys held, even if the control's keys changed meanwhile.
    function suspend(active) {
        if (active === suspension.active || (active && (!adjustmentEnabled || adjustmentKeys.length === 0)))
            return
        const editor = findEditor()
        if (!editor) return
        if (active) suspension.keys = adjustmentKeys.slice()
        suspension.active = active
        editor.suspendAdjustments(suspension.keys, active)
    }

    QtObject {
        id: suspension
        property bool active: false
        property var keys: []
    }
    onAdjustmentEnabledChanged: if (!adjustmentEnabled) suspend(false)
    Component.onDestruction: suspend(false)

    AppMenu {
        id: parameterMenu
        width: Math.min(360, control.Window.window ? control.Window.window.width - 24 : 360)
        objectName: "adjustmentContextMenu"
        parent: controlSlider
        ActionMenuItem {
            helpText: qsTr("Remet ce réglage à sa valeur de référence.")
            objectName: "contextResetParameter"
            text: qsTr("Réinitialiser %1").arg(control.label)
            enabled: control.adjustmentEnabled
            onTriggered: control.resetToDefault()
        }
        ActionMenuItem {
            helpText: qsTr("Place le curseur dans le champ numérique pour saisir une valeur.")
            text: qsTr("Saisir une valeur…")
            enabled: control.adjustmentEnabled
            onTriggered: { valueEditor.forceActiveFocus(); valueEditor.selectAll() }
        }
    }
    // UI hints only: these colours do not describe an output colour transform.
    property var trackColors: []
    // Track thickness in pixels, the same for every slider of the settings.
    property real trackThickness: 5
    readonly property bool hasColorTrack: trackColors.length >= 2
    // Only bipolar controls have a neutral centre. Positive-only quantities
    // (quality, noise, radius...) keep their minimum as the visual origin.
    readonly property bool bipolar: minimumValue < 0 && maximumValue > 0
    readonly property real originPosition: bipolar
        ? (0 - minimumValue) / (maximumValue - minimumValue) : 0
    signal valueEdited(real value)

    Layout.fillWidth: true
    spacing: 2

    RowLayout {
        Layout.fillWidth: true

        Label {
            id: parameterLabel
            objectName: "adjustmentLabel"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            text: control.label
            elide: Text.ElideRight
            color: control.secondaryTextColor
            font.bold: control.modified
            font.strikeout: control.suspended
            TapHandler {
                objectName: "adjustmentLabelPress"
                longPressThreshold: 0.5
                onTapped: if (tapCount === 2) control.resetToDefault()
                onLongPressed: control.suspend(true)
                onPressedChanged: if (!pressed) control.suspend(false)
                onCanceled: control.suspend(false)
            }
            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: (point) => parameterMenu.popup(parameterLabel, point.position.x, point.position.y)
            }
            HoverHandler { id: labelHover }
            HelpTip { text: parent.ToolTip.text }
            ToolTip.text: qsTr("Double-clic pour réinitialiser à %1").arg(control.resetValue) +
                (control.adjustmentKeys.length > 0 ? ". " + control.holdHint : "")
        }

        Basic.TextField {
            id: valueEditor
            objectName: "adjustmentValueEditor"
            HelpTip { text: qsTr("Saisissez la valeur souhaitée, puis validez avec Entrée.") }

            Layout.preferredWidth: 50
            Layout.minimumWidth: 50
            Layout.maximumWidth: 50
            implicitHeight: Math.max(22, contentHeight + topPadding + bottomPadding)
            topPadding: 2
            bottomPadding: 2
            leftPadding: 3
            rightPadding: 3
            horizontalAlignment: Text.AlignRight
            verticalAlignment: Text.AlignVCenter
            selectByMouse: true
            enabled: control.adjustmentEnabled
            color: control.textColor
            font.pixelSize: 12
            inputMethodHints: Qt.ImhFormattedNumbersOnly
            validator: DoubleValidator {
                bottom: control.minimumValue
                top: control.maximumValue
                decimals: 2
                notation: DoubleValidator.StandardNotation
            }
            text: control.valueText

            property bool typing: false

            function parsedValue() {
                // The displayed locale can use a comma while users often type
                // a decimal point. These compact fields never accept grouping,
                // so accepting both forms keeps the text field and slider in
                // the same numeric domain.
                const normalized = text.trim().replace(/\s/g, "").replace(",", ".")
                return normalized.length > 0 ? Number(normalized) : NaN
            }

            function applyValue(revertInvalid) {
                const parsed = parsedValue()
                if (Number.isFinite(parsed)) {
                    controlSlider.value = Math.max(control.minimumValue,
                                                   Math.min(control.maximumValue,
                                                            parsed))
                    if (!activeFocus)
                        text = control.valueText
                } else if (revertInvalid) {
                    text = control.valueText
                }
            }

            // Update the Slider as soon as the entered number is valid. This
            // also emits valueEdited, so the C++ setting follows the field
            // without requiring the user to press Enter or change focus.
            onTextEdited: {
                if (!typing) {
                    typing = true
                    control.frameGesture(true)
                }
                if (acceptableInput)
                    applyValue(false)
            }
            onAccepted: applyValue(true)
            onEditingFinished: {
                applyValue(true)
                if (typing) {
                    typing = false
                    control.frameGesture(false)
                }
            }
            onActiveFocusChanged: {
                if (!activeFocus)
                    applyValue(true)
            }

            Connections {
                target: control
                function onValueTextChanged() {
                    if (!valueEditor.activeFocus)
                        valueEditor.text = control.valueText
                }
            }

            background: Rectangle {
                radius: 3
                color: valueEditor.activeFocus ? valueEditor.palette.base : "transparent"
                border.width: 1
                border.color: valueEditor.activeFocus ? valueEditor.palette.text : valueEditor.palette.mid
            }
        }

        PreferenceButton {
            id: resetButton

            Layout.preferredWidth: 21
            Layout.minimumWidth: 21
            Layout.maximumWidth: 21
            Layout.preferredHeight: 21
            Layout.minimumHeight: 21
            Layout.maximumHeight: 21
            text: "↺"
            font.pixelSize: 14
            padding: 0
            hoverEnabled: true
            enabled: control.adjustmentEnabled
            HelpTip { text: parent.ToolTip.text }
            ToolTip.text: qsTr("Réinitialiser")
            onClicked: control.resetToDefault()

            background: Rectangle {
                radius: 3
                color: resetButton.hovered ? resetButton.palette.mid : "transparent"
            }
        }
    }

    Basic.Slider {
        id: controlSlider
        objectName: "adjustmentSlider"
        HelpTip { text: control.helpText }
        focusPolicy: Qt.StrongFocus
        Accessible.name: control.label
        Accessible.description: qsTr("Flèches : ajuster. Double-clic : réinitialiser.")
        onPressedChanged: control.frameGesture(pressed)
        // Slider also applies its release position: reset after that handler,
        // otherwise it immediately overwrites the neutral value with the old position.
        TapHandler { onTapped: if (tapCount === 2) Qt.callLater(control.resetToDefault) }
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.RightButton
            onClicked: (mouse) => parameterMenu.popup(controlSlider, mouse.x, mouse.y)
        }
        Keys.onPressed: (event) => {
            if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && event.modifiers === Qt.ShiftModifier)) {
                parameterMenu.popup(controlSlider, width / 2, height / 2)
                event.accepted = true
            }
        }

        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredHeight: 16
        implicitHeight: 16
        leftPadding: 5
        rightPadding: 5
        from: control.minimumValue
        to: control.maximumValue
        stepSize: control.increment
        enabled: control.adjustmentEnabled
        opacity: control.suspended ? 0.4 : 1
        onValueChanged: control.valueEdited(value)
        onMirroredChanged: colorTrack.requestPaint()

        background: Rectangle {
            objectName: "adjustmentTrack"
            x: controlSlider.leftPadding + controlSlider.handle.width / 2
            y: controlSlider.topPadding + controlSlider.availableHeight / 2 - height / 2
            width: Math.max(0, controlSlider.availableWidth - controlSlider.handle.width)
            height: control.trackThickness
            radius: height / 2
            color: controlSlider.palette.mid

            Canvas {
                id: colorTrack
                objectName: "adjustmentColorTrack"
                anchors.fill: parent
                visible: control.hasColorTrack
                opacity: controlSlider.enabled ? 0.85 : 0.3
                onWidthChanged: requestPaint()
                onHeightChanged: requestPaint()
                Connections {
                    target: control
                    function onTrackColorsChanged() { colorTrack.requestPaint() }
                }
                onPaint: {
                    const context = getContext("2d")
                    context.clearRect(0, 0, width, height)
                    if (!control.hasColorTrack || width <= 0 || height <= 0)
                        return
                    const gradient = context.createLinearGradient(
                        controlSlider.mirrored ? width : 0, 0,
                        controlSlider.mirrored ? 0 : width, 0)
                    for (let index = 0; index < control.trackColors.length; ++index)
                        gradient.addColorStop(index / (control.trackColors.length - 1),
                                              String(control.trackColors[index]))
                    context.fillStyle = gradient
                    context.fillRect(0, 0, width, height)
                }
            }

            Rectangle {
                objectName: "adjustmentFill"
                readonly property real origin: controlSlider.mirrored
                    ? 1 - control.originPosition : control.originPosition
                x: Math.min(origin, controlSlider.visualPosition) * parent.width
                width: Math.abs(controlSlider.visualPosition - origin) * parent.width
                height: parent.height
                radius: height / 2
                color: control.textColor
                opacity: control.hasColorTrack ? 0.25 : (controlSlider.enabled ? 0.65 : 0.3)
            }
            Rectangle {
                visible: control.bipolar
                x: (controlSlider.mirrored ? 1 - control.originPosition
                                          : control.originPosition) * parent.width - 0.5
                y: -1
                width: 1
                height: parent.height + 2
                color: control.textColor
                opacity: 0.55
            }
        }

        handle: Rectangle {
            x: controlSlider.leftPadding + controlSlider.visualPosition *
               (controlSlider.availableWidth - width)
            y: controlSlider.topPadding + controlSlider.availableHeight / 2 - height / 2
            width: 12
            height: 12
            radius: width / 2
            color: control.textColor
            opacity: controlSlider.enabled ? 1 : 0.4
            border.width: 1
            border.color: controlSlider.activeFocus ? control.textColor : "#566474"
        }
    }
}
