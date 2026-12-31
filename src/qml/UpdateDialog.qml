import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts

// The update notices (#36) and the offer of Adobe's profiles chosen in the Windows installer (#89):
// one window, one question at a time, the others waiting their turn.
Basic.Dialog {
    id: root
    required property var preferences
    // UpdateService; null when the host provides none.
    property var service: null
    // LensSourceService, which runs Adobe's installer; null when the host provides none.
    property var lensService: null
    // "ask" (the first start's question), "available", "result" (a check asked from the Help
    // menu) or "adobe".
    property string mode: ""
    property var waiting: []
    signal quitRequested()

    function show(kind) {
        if (visible) {
            if (mode !== kind && waiting.indexOf(kind) < 0)
                waiting = waiting.concat([kind])
            return
        }
        mode = kind
        open()
    }
    // After the window opened: the question once, then the daily check, and Adobe's offer.
    function startUp() {
        if (!service)
            return
        if (!service.asked)
            show("ask")
        else
            service.checkIfDue()
        if (service.adobeRequested && lensService && !lensService.adobeInstalled)
            show("adobe")
    }
    function checkNow() {
        if (!service)
            return
        service.check()
        show("result")
    }

    onClosed: {
        if (waiting.length > 0) {
            mode = waiting[0]
            waiting = waiting.slice(1)
            open()
        } else {
            mode = ""
        }
    }

    Connections {
        target: root.service
        ignoreUnknownSignals: true
        function onCheckFinished(manual) {
            if (root.service.available && root.visible && root.mode === "result")
                root.mode = "available"
            else if (root.service.available)
                root.show("available")
        }
        function onMaintenanceStarted() { root.quitRequested() }
    }

    objectName: "updateDialog"
    anchors.centerIn: Overlay.overlay
    width: Math.min(parent ? parent.width - 40 : 480, 480)
    modal: true
    padding: 16
    standardButtons: Dialog.NoButton
    palette.window: preferences.theme.panel
    palette.windowText: preferences.theme.text
    palette.text: preferences.theme.text
    palette.buttonText: preferences.theme.text
    palette.button: Qt.darker(preferences.theme.panel, 1.10)
    palette.mid: Qt.tint(preferences.theme.panel, Qt.rgba(
        preferences.theme.text.r, preferences.theme.text.g, preferences.theme.text.b, 0.25))
    title: mode === "ask" ? qsTr("Rechercher les mises à jour ?")
         : mode === "available" ? qsTr("Une nouvelle version d’IPR est disponible")
         : mode === "adobe" ? qsTr("Installer les profils d’Adobe ?")
         : qsTr("Mises à jour")
    background: Rectangle { color: root.palette.window; border.color: root.palette.mid; radius: 6 }
    header: Label {
        text: root.title
        padding: 16
        bottomPadding: 0
        font.bold: true
        font.pixelSize: 16
        color: root.palette.text
        wrapMode: Text.WordWrap
    }
    contentItem: Label {
        objectName: "updateDialogText"
        wrapMode: Text.WordWrap
        lineHeight: 1.4
        color: root.palette.text
        text: {
            if (!root.service)
                return ""
            if (root.mode === "ask")
                return qsTr("Au démarrage, une fois par jour, IPR peut lire sur son site le numéro de la dernière version et vous prévenir s’il en existe une plus récente. Seul ce fichier public est lu : rien sur vous, vos photos ou votre ordinateur n’est envoyé. Vous pourrez changer d’avis dans Préférences > Interface.")
            if (root.mode === "available")
                return qsTr("IPR %1 est disponible ; vous utilisez la version %2.").arg(root.service.latestVersion).arg(root.service.currentVersion)
                    + " " + (root.service.managed
                             ? qsTr("La mise à jour s’ouvre dans l’outil des composants et mises à jour ; IPR se ferme pour lui laisser remplacer ses fichiers.")
                             : qsTr("La page de téléchargement s’ouvre dans le navigateur."))
            if (root.mode === "adobe")
                return qsTr("Vous avez choisi les profils d’Adobe à l’installation. Ils viennent avec Adobe DNG Converter, qu’Adobe seul peut distribuer : son installateur s’ouvre dans sa propre fenêtre, où vous lisez et acceptez les conditions d’Adobe.")
            return root.service.checking ? qsTr("IPR recherche la dernière version…") : root.service.message
        }
    }
    footer: RowLayout {
        spacing: 8
        Item { Layout.fillWidth: true }
        PreferenceButton {
            objectName: "updateNotesButton"
            visible: root.mode === "available" && root.service !== null && root.service.notesUrl.toString() !== ""
            text: qsTr("Nouveautés")
            HelpTip { text: qsTr("Ouvre la liste des changements de cette version dans le navigateur.") }
            onClicked: Qt.openUrlExternally(root.service.notesUrl)
        }
        PreferenceButton {
            objectName: "updateLaterButton"
            text: root.mode === "ask" ? qsTr("Non") : root.mode === "result" ? qsTr("Fermer") : qsTr("Plus tard")
            Layout.minimumWidth: 90
            onClicked: {
                if (root.mode === "ask")
                    root.service.enabled = false
                else if (root.mode === "adobe")
                    root.service.dismissAdobe()
                root.close()
            }
        }
        PreferenceButton {
            objectName: "updateAcceptButton"
            visible: root.mode !== "result"
            Layout.minimumWidth: 110
            text: root.mode === "ask" ? qsTr("Oui")
                : root.mode === "adobe" ? qsTr("Installer")
                : root.service && root.service.managed ? qsTr("Mettre à jour") : qsTr("Télécharger")
            onClicked: {
                const mode = root.mode
                root.close()
                if (mode === "ask") {
                    root.service.enabled = true
                    root.service.checkIfDue()
                } else if (mode === "adobe") {
                    root.service.dismissAdobe()
                    if (root.lensService)
                        root.lensService.installAdobe()
                } else {
                    root.service.install(Qt.locale().name)
                }
            }
        }
        Item { Layout.preferredWidth: 8 }
    }
}
