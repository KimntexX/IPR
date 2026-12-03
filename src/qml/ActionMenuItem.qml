import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts

Basic.MenuItem {
    id: control
    implicitHeight: 32
    padding: 8
    // An Action shown under a guard of the menu's own: an item bound to `action`
    // takes the action's enabled state each time it changes, over any guard, so a
    // guarded item names its action here and sets `enabled` itself.
    property Action command: null
    readonly property Action source: action || command
    property string helpText: source && typeof source.helpText === "string" ? source.helpText : ""
    HelpTip { text: control.helpText }
    Binding on text {
        when: control.command !== null
        value: control.command ? control.command.text : ""
    }
    onTriggered: if (command) command.trigger()
    // The shortcut as the system writes it ("Ctrl+Maj+O", "⌘⇧O").
    readonly property string shortcutHint: {
        const key = source && source.shortcut ? String(source.shortcut) : ""
        if (key.length === 0) return ""
        return typeof uiPreferences !== "undefined" && uiPreferences ? uiPreferences.shortcutLabel(key) : key
    }
    // The check mark of a checkable item on the right, after the shortcut.
    indicator: Item { }
    contentItem: RowLayout {
        spacing: 16
        opacity: control.enabled ? 1 : 0.45
        Text {
            text: control.text
            textFormat: Text.PlainText
            color: control.palette.text
            font: control.font
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            elide: Text.ElideRight
        }
        Text {
            text: control.shortcutHint
            color: control.palette.windowText
            font.pixelSize: 11
            visible: text.length > 0
        }
        Text {
            objectName: "menuCheckMark"
            text: "✓"
            color: control.palette.text
            font: control.font
            visible: control.checkable
            opacity: control.checked ? 1 : 0
            Layout.preferredWidth: 16
            horizontalAlignment: Text.AlignRight
        }
    }
    background: Rectangle {
        color: control.down || control.highlighted ? control.palette.mid : "transparent"
        border.width: control.activeFocus ? 1 : 0
        border.color: control.palette.text
    }
}
