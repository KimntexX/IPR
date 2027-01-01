import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts

// The keyboard shortcuts of the commands, by menu: one is changed by clicking its field and typing
// the combination, cleared, or set back to IPR's. A combination another command holds is refused.
ColumnLayout {
    id: root
    required property var preferences
    spacing: 12
    // The titles of the parts in bold; their commands one tab (24 px) further.

    // The command being given a shortcut, and the last refusal.
    property string recording: ""
    property string notice: ""

    readonly property var groups: [
        { title: qsTr("Fichier"), commands: [
            { id: "openImage", label: qsTr("Ouvrir une image…") },
            { id: "openFolder", label: qsTr("Ouvrir un dossier…") },
            { id: "newCarousel", label: qsTr("Nouveau carrousel…") },
            { id: "save", label: qsTr("Enregistrer les réglages") },
            { id: "export", label: qsTr("Exporter…") },
            { id: "exportSelection", label: qsTr("Exporter la sélection…") },
            { id: "duplicate", label: qsTr("Dupliquer le fichier et ses réglages") },
            { id: "quit", label: qsTr("Quitter") } ] },
        { title: qsTr("Édition"), commands: [
            { id: "undo", label: qsTr("Annuler") },
            { id: "redo", label: qsTr("Rétablir") },
            { id: "copySettings", label: qsTr("Copier les paramètres") },
            { id: "pasteSettings", label: qsTr("Coller les paramètres") },
            { id: "applyToSelection", label: qsTr("Appliquer les réglages à la sélection") },
            { id: "resetEdits", label: qsTr("Réinitialiser les retouches…") },
            { id: "sendPhoto", label: qsTr("Envoyer vers un drive…") },
            { id: "sendSelection", label: qsTr("Envoyer la sélection vers un drive…") } ] },
        { title: qsTr("Photo"), commands: [
            { id: "previousImage", label: qsTr("Photo précédente") },
            { id: "nextImage", label: qsTr("Photo suivante") },
            { id: "rating0", label: qsTr("Sans note") },
            { id: "rating1", label: qsTr("%n étoile(s)", "", 1) },
            { id: "rating2", label: qsTr("%n étoile(s)", "", 2) },
            { id: "rating3", label: qsTr("%n étoile(s)", "", 3) },
            { id: "rating4", label: qsTr("%n étoile(s)", "", 4) },
            { id: "rating5", label: qsTr("%n étoile(s)", "", 5) } ] },
        { title: qsTr("Affichage"), commands: [
            { id: "showImageInfo", label: qsTr("Informations de l'image") },
            { id: "showHistogram", label: qsTr("Histogramme") },
            { id: "showFilmstrip", label: qsTr("Ruban des vignettes") } ] },
        { title: qsTr("Vue de l'image"), commands: [
            { id: "zoomIn", label: qsTr("Zoom avant") },
            { id: "zoomOut", label: qsTr("Zoom arrière") },
            { id: "fitImage", label: qsTr("Ajuster à la fenêtre") },
            { id: "actualSize", label: qsTr("Taille réelle (100 %)") },
            { id: "compare", label: qsTr("Comparer avant / après") } ] },
        { title: qsTr("Préférences"), commands: [
            { id: "preferences", label: qsTr("Préférences…") },
            { id: "noiseQualification", label: qsTr("Qualifier le bruit d'un boîtier…") } ] },
        { title: qsTr("Aide"), commands: [
            { id: "reportProblem", label: qsTr("Signaler un problème…") },
            { id: "about", label: qsTr("À propos d’IPR…") } ] }
    ]

    function labelOf(command) {
        for (const group of groups)
            for (const entry of group.commands)
                if (entry.id === command) return entry.label
        return command
    }
    // Gives `command` the shortcut, or says why not.
    function assign(command, sequence) {
        const holder = preferences.setShortcut(command, sequence)
        if (holder === "")
            notice = ""
        else if (holder === "invalid")
            notice = qsTr("Ce raccourci n'est pas valable.")
        else
            notice = qsTr("%1 est déjà attribué à « %2 ».").arg(preferences.shortcutLabel(sequence)).arg(labelOf(holder))
        return holder === ""
    }

    Label {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        color: root.preferences.theme.secondaryText
        text: qsTr("Cliquez sur le raccourci d'une commande puis tapez la nouvelle combinaison ; Échap annule.")
    }
    Label {
        objectName: "shortcutNotice"
        Layout.fillWidth: true
        visible: root.notice.length > 0
        wrapMode: Text.WordWrap
        color: root.preferences.theme.text
        text: root.notice
    }
    Repeater {
        model: root.groups
        delegate: ColumnLayout {
            id: group
            required property var modelData
            Layout.fillWidth: true
            spacing: 6
            Label {
                text: group.modelData.title
                font.bold: true
                color: root.preferences.theme.text
            }
            Repeater {
                model: group.modelData.commands
                delegate: RowLayout {
                    id: row
                    required property var modelData
                    readonly property string sequence: root.preferences.shortcuts[modelData.id] || ""
                    readonly property bool recording: root.recording === modelData.id
                    Layout.fillWidth: true
                    Layout.leftMargin: 24
                    spacing: 8
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        color: root.preferences.theme.text
                        text: row.modelData.label
                    }
                    // Shows the shortcut; clicked, it takes the next combination typed.
                    PreferenceButton {
                        id: field
                        HelpTip { text: qsTr("Cliquez puis tapez la combinaison de touches voulue. Échap annule la saisie.") }
                        objectName: "shortcut_" + row.modelData.id
                        Layout.preferredWidth: 170
                        enabled: root.preferences.writable
                        text: row.recording ? qsTr("Tapez la combinaison…")
                                            : (row.sequence.length > 0 ? root.preferences.shortcutLabel(row.sequence) : "—")
                        onClicked: {
                            root.notice = ""
                            root.recording = row.recording ? "" : row.modelData.id
                            if (root.recording.length > 0) forceActiveFocus()
                        }
                        onActiveFocusChanged: if (!activeFocus && row.recording) root.recording = ""
                        // The combination reaches the field before any command that holds it.
                        Keys.onShortcutOverride: (event) => { event.accepted = row.recording }
                        Keys.onPressed: (event) => {
                            if (!row.recording) return
                            event.accepted = true
                            if (event.key === Qt.Key_Escape && event.modifiers === Qt.NoModifier) {
                                root.recording = ""
                                return
                            }
                            const sequence = root.preferences.keySequence(event.key, event.modifiers)
                            if (sequence.length === 0) return   // a modifier alone: wait for the key
                            if (root.assign(row.modelData.id, sequence)) root.recording = ""
                        }
                    }
                    PreferenceButton {
                        objectName: "clearShortcut_" + row.modelData.id
                        Layout.preferredWidth: 32
                        text: "✕"
                        Accessible.name: qsTr("Effacer le raccourci")
                        HelpTip { text: qsTr("Retire le raccourci de cette commande.") }
                        enabled: root.preferences.writable && row.sequence.length > 0
                        onClicked: root.assign(row.modelData.id, "")
                    }
                    PreferenceButton {
                        objectName: "resetShortcut_" + row.modelData.id
                        Layout.preferredWidth: 32
                        text: "↺"
                        Accessible.name: qsTr("Raccourci par défaut")
                        HelpTip { text: qsTr("Rétablit le raccourci clavier d’origine de cette commande.") }
                        enabled: root.preferences.writable
                        onClicked: {
                            root.notice = ""
                            if (!root.preferences.resetShortcut(row.modelData.id))
                                root.notice = qsTr("Le raccourci par défaut est déjà attribué à une autre commande.")
                        }
                    }
                }
            }
        }
    }
}
