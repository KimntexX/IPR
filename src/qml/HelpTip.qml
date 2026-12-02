import QtQuick
import QtQuick.Controls.Basic as Basic

// The help of a control (P8 of the stable roadmap): a short text saying what it does, shown once
// the mouse has rested on the control for two seconds, hidden as soon as it moves or leaves. Placed
// inside the control it explains. On by default; the Interface preferences turn every help off.
// Readouts that answer the pointer at once (histogram zones, processing details) keep their own
// tooltips: they are data, not help.
Item {
    id: root
    objectName: "helpTip"

    property string text
    property int delay: 2000
    // The preference, when the application gives it; on otherwise.
    readonly property bool allowed: typeof uiPreferences === "undefined" || !uiPreferences
                                    || uiPreferences.layout.showHelpTips !== false
    readonly property alias shown: tip.visible
    readonly property alias hovered: hover.hovered

    anchors.fill: parent

    function rest() {
        tip.close()
        if (hover.hovered && allowed && text.length > 0)
            resting.restart()
        else
            resting.stop()
    }

    HoverHandler {
        id: hover
        onHoveredChanged: root.rest()
        onPointChanged: root.rest()
    }

    Timer {
        id: resting
        interval: root.delay
        onTriggered: if (hover.hovered && root.allowed && root.text.length > 0) tip.open()
    }

    onAllowedChanged: if (!allowed) { resting.stop(); tip.close() }

    Basic.ToolTip {
        id: tip
        objectName: "helpTipPopup"
        text: root.text
        delay: 0
        timeout: -1
        closePolicy: Basic.Popup.NoAutoClose
    }
}
