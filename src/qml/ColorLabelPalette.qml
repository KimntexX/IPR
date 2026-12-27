import QtQuick

// The five colour labels as the interface shows them. The engine stores the key, whatever the
// language (ColorLabel.h); the name and the colour are for display only.
QtObject {
    readonly property var labels: [
        { "key": "red", "name": qsTr("Rouge"), "color": "#dc5a63" },
        { "key": "yellow", "name": qsTr("Jaune"), "color": "#e7c95b" },
        { "key": "green", "name": qsTr("Vert"), "color": "#72b879" },
        { "key": "blue", "name": qsTr("Bleu"), "color": "#649edc" },
        { "key": "purple", "name": qsTr("Violet"), "color": "#a77ad3" }
    ]

    // The name of a key; another label, written by another program, as it is.
    function nameOf(key) {
        for (const label of labels) {
            if (label.key === key)
                return label.name
        }
        return key
    }
}
