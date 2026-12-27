import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts

// The filter of the film strip: at least some stars, some colour labels, the flag. All the criteria
// hold together; the engine (ImageFilterModel) keeps the open photo shown whatever they are.
RowLayout {
    id: bar
    // ImageFilterModel; the bar is inert without one.
    property var filter: null
    readonly property bool active: filter !== null && filter.active
    spacing: 2

    ColorLabelPalette { id: labelPalette }

    Repeater {
        model: 5
        delegate: Basic.ToolButton {
            id: star
            required property int index
            readonly property bool lit: bar.filter !== null && index < bar.filter.minimumRating
            objectName: "filterStar" + index
            Layout.preferredWidth: 18
            Layout.preferredHeight: 20
            padding: 0
            enabled: bar.filter !== null
            text: lit ? "★" : "☆"
            font.pixelSize: 15
            HelpTip {
                text: star.index + 1 === bar.filter?.minimumRating
                      ? qsTr("Montre de nouveau les photos de toutes les notes.")
                      : qsTr("Montre seulement les photos d’au moins %n étoile(s).", "", star.index + 1)
            }
            onClicked: bar.filter.minimumRating = bar.filter.minimumRating === index + 1 ? 0 : index + 1
            contentItem: Text {
                text: star.text
                font: star.font
                color: star.palette.window.hslLightness > 0.5
                       ? "#8a6000" : (star.hovered ? "#f3c969" : "#d7b35e")
                opacity: star.lit || star.hovered ? 1 : 0.55
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }
            background: Item { }
        }
    }

    Item { Layout.preferredWidth: 6 }

    Repeater {
        model: labelPalette.labels
        delegate: Basic.ToolButton {
            id: dot
            required property var modelData
            readonly property bool chosen: bar.filter !== null && bar.filter.colorLabels.indexOf(modelData.key) >= 0
            objectName: "filterColor_" + modelData.key
            Layout.preferredWidth: 16
            Layout.preferredHeight: 16
            padding: 0
            enabled: bar.filter !== null
            HelpTip {
                text: dot.chosen ? qsTr("Retire le libellé %1 du filtre.").arg(dot.modelData.name)
                                 : qsTr("Montre aussi les photos au libellé %1.").arg(dot.modelData.name)
            }
            onClicked: bar.filter.toggleColorLabel(modelData.key)
            background: Rectangle {
                radius: width / 2
                color: dot.modelData.color
                opacity: dot.chosen || dot.hovered ? 1 : 0.45
                border.width: dot.chosen ? 2 : 0
                border.color: dot.palette.text
            }
        }
    }

    Item { Layout.preferredWidth: 6 }

    Basic.ToolButton {
        id: flag
        readonly property bool chosen: bar.filter !== null && bar.filter.flaggedOnly
        objectName: "filterFlag"
        Layout.preferredWidth: 22
        Layout.preferredHeight: 20
        padding: 0
        enabled: bar.filter !== null
        text: chosen ? "⚑" : "⚐"
        font.pixelSize: 14
        HelpTip {
            text: flag.chosen ? qsTr("Montre de nouveau les photos sans drapeau.")
                              : qsTr("Montre seulement les photos marquées d’un drapeau.")
        }
        onClicked: bar.filter.flaggedOnly = !bar.filter.flaggedOnly
        contentItem: Text {
            text: flag.text
            font: flag.font
            color: flag.palette.text
            opacity: flag.chosen || flag.hovered ? 1 : 0.55
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            radius: 3
            color: flag.hovered ? flag.palette.mid : "transparent"
        }
    }

    PreferenceButton {
        objectName: "clearFilterButton"
        implicitWidth: 26
        visible: bar.active
        text: "×"
        HelpTip { text: qsTr("Retire le filtre : toutes les photos du dossier sont de nouveau montrées.") }
        onClicked: bar.filter.clear()
    }
}
