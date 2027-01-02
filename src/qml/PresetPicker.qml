import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts

// The presets of the settings panel (#50): one button, and the list it opens over the panel, by
// category, with a search. A preset reaches the open photo only when the user clicks it; creating
// one from the photo is asked of the window, which owns the dialog.
PreferenceButton {
    id: root
    objectName: "presetPickerButton"
    required property var editor
    property var library: null
    signal createRequested()

    text: qsTr("Préréglages ▾")
    enabled: library !== null && editor.hasImage && !editor.embeddedPreview
    onClicked: popup.opened ? popup.close() : popup.open()
    HelpTip { text: qsTr("Applique à la photo un préréglage d’IPR ou un des vôtres, ou en crée un de ses réglages.") }

    // The presets whose name or category holds the search, case and accents apart.
    function matching(search) {
        const all = root.library ? root.library.presets : []
        const wanted = search.trim().toLocaleLowerCase()
        if (wanted.length === 0) return all
        return all.filter(preset => (preset.name + " " + preset.category).toLocaleLowerCase().includes(wanted))
    }

    Basic.Popup {
        id: popup
        objectName: "presetPickerPopup"
        y: root.height + 4
        width: Math.max(root.width, 280)
        height: Math.min(440, (root.Window.window ? root.Window.window.height : 600) - 120)
        padding: 8
        modal: false
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
        palette: root.palette
        onOpened: {
            search.text = ""
            search.forceActiveFocus()
        }
        background: Rectangle {
            radius: 6
            color: root.palette.window
            border.color: root.palette.mid
        }

        contentItem: ColumnLayout {
            spacing: 6
            PreferenceTextField {
                id: search
                objectName: "presetSearchField"
                Layout.fillWidth: true
                placeholderText: qsTr("Rechercher un préréglage")
            }
            ListView {
                id: list
                objectName: "presetPickerList"
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 1
                model: root.matching(search.text)
                section.property: "category"
                section.delegate: Label {
                    required property string section
                    width: ListView.view.width
                    topPadding: 8
                    bottomPadding: 2
                    leftPadding: 4
                    text: section
                    font.bold: true
                    color: root.palette.text
                    opacity: 0.75
                    elide: Text.ElideRight
                }
                delegate: Basic.ItemDelegate {
                    id: entry
                    required property var modelData
                    required property int index
                    objectName: "presetPickerEntry" + index
                    width: ListView.view.width
                    height: 28
                    leftPadding: 14
                    hoverEnabled: true
                    text: modelData.name
                    onClicked: {
                        popup.close()
                        root.editor.applyPreset(modelData.id, [])
                    }
                    contentItem: Text {
                        text: entry.text
                        textFormat: Text.PlainText
                        font: root.font
                        color: root.palette.text
                        verticalAlignment: Text.AlignVCenter
                        elide: Text.ElideRight
                    }
                    background: Rectangle {
                        radius: 4
                        color: entry.hovered || entry.activeFocus ? root.palette.mid : "transparent"
                    }
                    HelpTip { text: qsTr("Réglages changés : %1.").arg(entry.modelData.groupLabels.join(", ")) }
                }
                Label {
                    anchors.centerIn: parent
                    visible: list.count === 0
                    text: qsTr("Aucun préréglage trouvé.")
                    color: root.palette.text
                    opacity: 0.7
                }
            }
            PreferenceButton {
                objectName: "presetCreateButton"
                Layout.fillWidth: true
                text: qsTr("Créer un préréglage…")
                onClicked: {
                    popup.close()
                    root.createRequested()
                }
                HelpTip { text: qsTr("Enregistre sous un nom les réglages de la photo que vous choisissez.") }
            }
        }
    }
}
