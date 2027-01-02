import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts

// Créer un préréglage… : a name, a category (one of the list, or a new one) and the groups of the open
// photo's settings it keeps. The white balance is offered unchecked: it follows the light of each photo.
StandardDialog {
    id: root
    objectName: "presetCreateDialog"
    required property var editor
    property var library: null
    title: qsTr("Créer un préréglage")
    width: Math.min(parent ? parent.width - 40 : 520, 520)

    // Why the last creation failed, shown under the fields.
    property string error: ""
    // The keys of the groups checked.
    property var chosen: []
    readonly property var groups: library ? library.groups : []
    readonly property var ownCategories: {
        const own = []
        const presets = library ? library.presets : []
        for (let index = 0; index < presets.length; ++index)
            if (!presets[index].builtIn && own.indexOf(presets[index].category) < 0)
                own.push(presets[index].category)
        return own
    }

    function toggle(key, checked) {
        const next = chosen.filter(entry => entry !== key)
        if (checked) next.push(key)
        chosen = next
    }
    // The user's categories, or the default one; the last entry asks for a new one.
    readonly property var categoryChoices: (ownCategories.length > 0 ? ownCategories : [qsTr("Mes préréglages")])
                                           .concat([qsTr("Nouvelle catégorie…")])
    readonly property bool newCategory: categoryField.currentIndex === categoryChoices.length - 1
    readonly property string category: newCategory ? newCategoryField.text : categoryField.currentText
    function create() {
        error = editor.createPreset(nameField.text, category, chosen)
        if (error.length === 0) close()
    }

    onOpened: {
        error = ""
        nameField.text = ""
        categoryField.currentIndex = 0
        newCategoryField.text = ""
        chosen = groups.filter(group => group.checked).map(group => group.key)
        nameField.forceActiveFocus()
    }

    buttons: [
        PreferenceButton {
            objectName: "presetCreateCancel"
            text: qsTr("Annuler")
            onClicked: root.close()
        },
        PreferenceButton {
            objectName: "presetCreateConfirm"
            text: qsTr("Créer")
            enabled: nameField.text.trim().length > 0 && root.chosen.length > 0
                     && (!root.newCategory || newCategoryField.text.trim().length > 0)
            onClicked: root.create()
            HelpTip { text: qsTr("Enregistre le préréglage avec les valeurs actuelles des groupes cochés.") }
        }
    ]

    contentItem: ColumnLayout {
        spacing: 10
        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: 10
            rowSpacing: 8
            Label { text: qsTr("Nom"); color: root.preferences.theme.text }
            PreferenceTextField {
                id: nameField
                objectName: "presetNameField"
                Layout.fillWidth: true
                placeholderText: qsTr("Par exemple : Concert en salle")
                onAccepted: if (root.chosen.length > 0) root.create()
            }
            Label { text: qsTr("Catégorie"); color: root.preferences.theme.text }
            PreferenceComboBox {
                id: categoryField
                objectName: "presetCategoryField"
                Layout.fillWidth: true
                model: root.categoryChoices
            }
            Item { visible: root.newCategory; implicitWidth: 1 }
            PreferenceTextField {
                id: newCategoryField
                objectName: "presetNewCategoryField"
                Layout.fillWidth: true
                visible: root.newCategory
                placeholderText: qsTr("Nom de la catégorie")
            }
        }
        Label {
            Layout.fillWidth: true
            text: qsTr("Réglages enregistrés")
            font.bold: true
            color: root.preferences.theme.text
        }
        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: 10
            rowSpacing: 2
            Repeater {
                model: root.groups
                delegate: PreferenceCheckBox {
                    required property var modelData
                    objectName: "presetGroup_" + modelData.key
                    Layout.fillWidth: true
                    text: modelData.label
                    checked: root.chosen.indexOf(modelData.key) >= 0
                    onToggled: root.toggle(modelData.key, checked)
                }
            }
        }
        Label {
            Layout.fillWidth: true
            visible: root.error.length > 0
            text: root.error
            color: "#e55353"
            wrapMode: Text.WordWrap
        }
        Label {
            Layout.fillWidth: true
            text: qsTr("Le recadrage, les masques, les retouches et la signature restent propres à chaque photo.")
            color: root.preferences.theme.secondaryText
            wrapMode: Text.WordWrap
        }
    }
}
