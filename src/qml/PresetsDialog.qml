import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Dialogs
import QtQuick.Layouts

// Édition > Préréglages… : every preset by category; the user's are renamed, taken again from the
// open photo, exported or removed, and files are imported. IPR's are read-only, and so is a preset
// written by a newer IPR.
StandardDialog {
    id: root
    objectName: "presetsDialog"
    required property var editor
    property var library: null
    title: qsTr("Préréglages")
    width: Math.min(parent ? parent.width - 40 : 820, 820)
    height: Math.min(parent ? parent.height - 40 : 600, 600)

    readonly property color pageColor: Qt.lighter(preferences.theme.panel, 1.12)
    readonly property var presets: library ? library.presets : []
    property string currentId: ""
    readonly property var current: presetOf(currentId)
    // The outcome of the last command: an error, or what was done.
    property string message: ""
    property bool messageIsError: false
    signal createRequested()

    function presetOf(id) {
        for (let index = 0; index < presets.length; ++index)
            if (presets[index].id === id) return presets[index]
        return null
    }
    function show(error, done) {
        messageIsError = error.length > 0
        message = messageIsError ? error : done
    }
    function showCurrent() {
        const shown = presetOf(currentId)
        nameField.text = shown ? shown.name : ""
        categoryField.text = shown ? shown.category : ""
    }
    function selectFirstIfNeeded() {
        if (!current) currentId = presets.length > 0 ? presets[0].id : ""
    }

    onOpened: {
        message = ""
        if (library) library.reload()
        selectFirstIfNeeded()
        showCurrent()
    }
    onPresetsChanged: selectFirstIfNeeded()
    onCurrentIdChanged: showCurrent()

    FileDialog {
        id: importDialog
        title: qsTr("Importer un préréglage")
        fileMode: FileDialog.OpenFile
        nameFilters: root.library ? root.library.importFilters : []
        onAccepted: {
            const result = root.library.importFile(selectedFile)
            if (result.error) {
                root.show(result.error, "")
                return
            }
            root.currentId = result.id
            const notes = result.notes || []
            root.show("", notes.length > 0 ? qsTr("Préréglage importé. %1").arg(notes.join(" "))
                                           : qsTr("Préréglage importé."))
        }
    }
    FileDialog {
        id: exportDialog
        title: qsTr("Exporter le préréglage")
        fileMode: FileDialog.SaveFile
        nameFilters: root.library ? root.library.exportFilters : []
        onAccepted: root.show(root.library.exportFile(root.currentId, selectedFile), qsTr("Préréglage exporté."))
    }

    leadingButtons: [
        PreferenceButton {
            objectName: "presetImportButton"
            text: qsTr("Importer…")
            enabled: root.library !== null
            onClicked: importDialog.open()
            HelpTip { text: qsTr("Ajoute à vos préréglages un fichier de préréglage IPR.") }
        },
        PreferenceButton {
            objectName: "presetsCreateButton"
            text: qsTr("Créer depuis la photo…")
            enabled: root.editor.hasImage && !root.editor.embeddedPreview
            onClicked: root.createRequested()
            HelpTip { text: qsTr("Enregistre sous un nom les réglages de la photo ouverte.") }
        }
    ]
    buttons: [
        PreferenceButton {
            objectName: "closePresetsButton"
            Layout.preferredWidth: 90
            text: qsTr("Fermer")
            onClicked: root.close()
        }
    ]

    contentItem: RowLayout {
        spacing: 14

        ListView {
            id: list
            objectName: "presetList"
            Layout.preferredWidth: 250
            Layout.maximumWidth: 250
            Layout.fillHeight: true
            clip: true
            spacing: 1
            model: root.presets
            section.property: "category"
            section.delegate: Label {
                required property string section
                width: ListView.view.width
                topPadding: 8
                bottomPadding: 2
                leftPadding: 4
                text: section
                font.bold: true
                color: root.preferences.theme.text
                opacity: 0.75
                elide: Text.ElideRight
            }
            delegate: Basic.ItemDelegate {
                id: entry
                required property var modelData
                required property int index
                objectName: "presetEntry" + index
                width: ListView.view.width
                height: 28
                leftPadding: 14
                hoverEnabled: true
                readonly property bool chosen: modelData.id === root.currentId
                text: modelData.name
                onClicked: root.currentId = modelData.id
                contentItem: Text {
                    text: entry.text
                    textFormat: Text.PlainText
                    font.pointSize: root.font.pointSize
                    font.bold: entry.chosen
                    color: root.preferences.theme.text
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                }
                background: Rectangle {
                    radius: 4
                    color: entry.chosen ? root.pageColor : entry.hovered ? root.midColor : "transparent"
                    border.color: entry.chosen ? root.midColor : "transparent"
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: 6
            color: root.pageColor
            border.color: root.midColor

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: root.margin
                spacing: 10
                visible: root.current !== null

                Label {
                    Layout.fillWidth: true
                    visible: root.current !== null && root.current.readOnly
                    text: root.current && root.current.builtIn
                          ? qsTr("Préréglage fourni par IPR : il s’applique et s’exporte, mais ne se modifie pas.")
                          : qsTr("Préréglage d’une version plus récente d’IPR : il s’applique, mais ne se modifie pas ici.")
                    color: root.preferences.theme.secondaryText
                    wrapMode: Text.WordWrap
                }
                GridLayout {
                    Layout.fillWidth: true
                    columns: 2
                    columnSpacing: 10
                    rowSpacing: 8
                    Label { text: qsTr("Nom"); color: root.preferences.theme.text }
                    PreferenceTextField {
                        id: nameField
                        objectName: "presetRenameField"
                        Layout.fillWidth: true
                        enabled: root.current !== null && !root.current.readOnly
                    }
                    Label { text: qsTr("Catégorie"); color: root.preferences.theme.text }
                    PreferenceTextField {
                        id: categoryField
                        objectName: "presetRecategoryField"
                        Layout.fillWidth: true
                        enabled: root.current !== null && !root.current.readOnly
                    }
                }
                Label {
                    Layout.fillWidth: true
                    text: root.current ? qsTr("Réglages changés : %1.").arg(root.current.groupLabels.join(", ")) : ""
                    color: root.preferences.theme.text
                    wrapMode: Text.WordWrap
                }
                Flow {
                    Layout.fillWidth: true
                    spacing: 8
                    PreferenceButton {
                        objectName: "presetRenameButton"
                        text: qsTr("Renommer")
                        enabled: root.current !== null && !root.current.readOnly
                                 && (nameField.text !== root.current.name || categoryField.text !== root.current.category)
                        onClicked: root.show(root.library.rename(root.currentId, nameField.text, categoryField.text),
                                             qsTr("Préréglage renommé."))
                    }
                    PreferenceButton {
                        objectName: "presetUpdateButton"
                        text: qsTr("Reprendre les réglages de la photo")
                        enabled: root.current !== null && !root.current.readOnly
                                 && root.editor.hasImage && !root.editor.embeddedPreview
                        onClicked: root.show(root.editor.updatePreset(root.currentId), qsTr("Préréglage mis à jour."))
                        HelpTip { text: qsTr("Remplace les valeurs du préréglage par celles de la photo ouverte, pour les mêmes groupes de réglages.") }
                    }
                    PreferenceButton {
                        objectName: "presetExportButton"
                        text: qsTr("Exporter…")
                        enabled: root.current !== null
                        onClicked: exportDialog.open()
                        HelpTip { text: qsTr("Écrit ce préréglage dans un fichier, pour le partager ou le garder.") }
                    }
                    PreferenceButton {
                        objectName: "presetRemoveButton"
                        text: qsTr("Supprimer")
                        enabled: root.current !== null && !root.current.builtIn
                        onClicked: root.show(root.library.remove(root.currentId), qsTr("Préréglage supprimé."))
                    }
                }
                Label {
                    objectName: "presetsMessage"
                    Layout.fillWidth: true
                    visible: root.message.length > 0
                    text: root.message
                    color: root.messageIsError ? "#e55353" : root.preferences.theme.text
                    wrapMode: Text.WordWrap
                }
                Item { Layout.fillHeight: true }
            }
        }
    }
}
