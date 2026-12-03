import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Dialogs
import QtQuick.Layouts

// The camera qualification assistant (Preferences menu): a session folder is read and planned,
// then measured into a noise law per ISO that the user keeps as a local profile. The computation
// is the engine's (NoiseQualificationService); this window only shows it.
Basic.Dialog {
    id: root
    property var service: null
    required property var preferences
    readonly property string stage: service ? service.stage : ""
    readonly property bool busy: service ? service.busy : false
    title: qsTr("Qualifier le bruit d'un boîtier")
    anchors.centerIn: Overlay.overlay
    width: Math.min(parent ? parent.width - 40 : 840, 840)
    height: Math.min(parent ? parent.height - 40 : 680, 680)
    padding: 14
    modal: true
    closePolicy: busy ? Popup.NoAutoClose : Popup.CloseOnEscape
    standardButtons: Dialog.NoButton

    // One surface with one border all around: the header and the footer draw no background of their own.
    font.pixelSize: 15
    background: Rectangle {
        color: root.preferences.theme.panel
        radius: 6
        border.width: 1
        border.color: root.palette.mid
    }

    // The text of the window: larger than the panels', with a line spacing of 1.5.
    component TextLabel: Label {
        lineHeightMode: Text.ProportionalHeight
        lineHeight: 1.5
        wrapMode: Text.WordWrap
    }

    palette.window: preferences.theme.panel
    palette.windowText: preferences.theme.text
    palette.text: preferences.theme.text
    palette.buttonText: preferences.theme.text
    palette.base: Qt.darker(preferences.theme.panel, 1.10)
    palette.button: Qt.darker(preferences.theme.panel, 1.10)
    palette.mid: Qt.tint(preferences.theme.panel, Qt.rgba(
        preferences.theme.text.r, preferences.theme.text.g, preferences.theme.text.b, 0.25))
    palette.highlight: Qt.tint(preferences.theme.panel, Qt.rgba(
        preferences.theme.text.r, preferences.theme.text.g, preferences.theme.text.b, 0.25))
    palette.highlightedText: preferences.theme.text

    // The report's reason codes, in the user's words.
    function reasonText(code) {
        const texts = {
            "different_camera_or_mode": qsTr("plusieurs boîtiers, formats ou modes RAW dans le dossier"),
            "duplicate_input": qsTr("fichier en double"),
            "metadata_missing": qsTr("métadonnées absentes ou illisibles"),
            "mosaic_unsupported": qsTr("mosaïque non prise en charge"),
            "dark_count": qsTr("pas assez de paires noires (3 + 1 attendues)"),
            "dark_inconsistent": qsTr("noirs incohérents entre les paires"),
            "level_count": qsTr("pas assez de niveaux éclairés (6 + 1 attendus)"),
            "exposure_drift": qsTr("réglages ou exposition différents dans une paire"),
            "texture_or_saturation": qsTr("aplat texturé ou saturé"),
            "insufficient_signal_span": qsTr("niveaux éclairés trop resserrés"),
            "invalid_fit": qsTr("ajustement de la loi invalide"),
            "reserved_error": qsTr("contrôle sur les prises réservées hors tolérance"),
            "cancelled": qsTr("mesure annulée")
        }
        return texts[code] !== undefined ? texts[code] : code
    }
    // Why a pair failed, from its measurement detail when there is one.
    function retakeText(retake) {
        const details = {
            "mean_drift": qsTr("exposition différente entre les deux prises"),
            "insufficient_tiles": qsTr("trop peu de zones unies et non saturées"),
            "nonpositive_signal": qsTr("signal nul")
        }
        let why = details[retake.detail] !== undefined ? details[retake.detail] : reasonText(retake.reason)
        if (retake.unevenLight)
            why = qsTr("%1 (éclairage inégal sur le cadre)").arg(why)
        return qsTr("À refaire : %1 + %2 — %3").arg(retake.first).arg(retake.second).arg(why)
    }
    function reasonsText(codes) {
        let texts = []
        for (let i = 0; i < codes.length; ++i)
            texts.push(reasonText(codes[i]))
        return texts.join(" ; ")
    }
    function numbers(values, digits) {
        let texts = []
        for (let i = 0; i < values.length; ++i)
            texts.push(Number(values[i]).toLocaleString(Qt.locale(), "f", digits))
        return texts.join(" / ")
    }

    header: Label {
        text: root.title
        leftPadding: root.padding
        rightPadding: root.padding
        topPadding: root.padding
        bottomPadding: 4
        font.bold: true
        font.pixelSize: 19
        color: root.preferences.theme.text
        background: Item { }
    }

    footer: ColumnLayout {
        spacing: 6
        TextLabel {
            objectName: "noiseQualificationMessage"
            Layout.fillWidth: true
            Layout.leftMargin: 14
            Layout.rightMargin: 14
            visible: text.length > 0
            text: root.service ? root.service.message : ""
            color: root.preferences.theme.secondaryText
            wrapMode: Text.WordWrap
        }
        Flow {   // the five buttons of the result wrap in a narrow window
            objectName: "qualificationButtons"
            Layout.fillWidth: true
            Layout.leftMargin: 14
            Layout.rightMargin: 14
            Layout.bottomMargin: 14
            spacing: 8
            PreferenceButton {
                objectName: "chooseSessionFolderButton"
                HelpTip { text: qsTr("Choisit le dossier contenant les noirs et les aplats de la séance.") }
                visible: root.stage === "" || root.stage === "planned"
                text: root.stage === "" ? qsTr("Choisir le dossier de la séance…") : qsTr("Autre dossier…")
                enabled: root.service !== null && !root.busy
                onClicked: sessionFolderDialog.open()
            }
            PreferenceButton {
                objectName: "measureSessionButton"
                HelpTip { text: qsTr("Mesure le bruit dans les paires et vérifie la loi de bruit pour chaque ISO.") }
                visible: root.stage === "planned"
                text: qsTr("Mesurer et qualifier")
                enabled: root.service !== null && root.service.plan.ready > 0
                onClicked: root.service.qualify()
            }
            PreferenceButton {
                objectName: "saveNoiseProfileButton"
                HelpTip { text: qsTr("Enregistre localement le profil de bruit qualifié pour ce boîtier et ce mode RAW.") }
                visible: root.stage === "measured"
                text: root.service && root.service.result.saved ? qsTr("Profil enregistré") : qsTr("Enregistrer le profil local")
                enabled: root.service !== null && !root.service.result.saved
                         && root.service.result.status !== "rejected"
                onClicked: root.service.saveProfile()
            }
            PreferenceButton {
                objectName: "exportNoiseReportButton"
                HelpTip { text: qsTr("Exporte les résultats détaillés de la séance dans un rapport JSON.") }
                visible: root.stage === "measured"
                text: qsTr("Exporter le rapport…")
                onClicked: reportDialog.open()
            }
            PreferenceButton {
                objectName: "exportNoiseContributionButton"
                HelpTip { text: qsTr("Crée un fichier JSON de contribution que vous pourrez partager.") }
                visible: root.stage === "measured"
                text: qsTr("Exporter la contribution…")
                enabled: root.service !== null && root.service.result.status !== "rejected"
                onClicked: contributionDialog.open()
            }
            PreferenceButton {
                objectName: "newSessionButton"
                HelpTip { text: qsTr("Ferme les résultats de cette séance pour choisir un autre dossier.") }
                visible: root.stage === "measured"
                text: qsTr("Nouvelle séance")
                onClicked: root.service.reset()
            }
            PreferenceButton {
                objectName: "cancelQualificationButton"
                HelpTip { text: qsTr("Demande l’arrêt de la lecture ou des mesures en cours.") }
                visible: root.busy
                text: qsTr("Annuler")
                onClicked: root.service.cancel()
            }
            PreferenceButton {
                objectName: "closeQualificationButton"
                HelpTip { text: qsTr("Ferme l’assistant de qualification du bruit.") }
                visible: !root.busy
                width: Math.max(90, implicitWidth)
                text: qsTr("Fermer")
                onClicked: root.close()
            }
        }
    }

    contentItem: StackLayout {
        currentIndex: root.busy ? 1 : (root.stage === "planned" ? 2 : (root.stage === "measured" ? 3 : 0))

        // 0: the protocol, the local profiles and the catalogue.
        PreferenceScrollView {
            id: home
            contentWidth: availableWidth
            ColumnLayout {
                width: home.availableWidth
                spacing: 10
                TextLabel {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    color: root.preferences.theme.text
                    text: qsTr("La qualification mesure le bruit du capteur avant le dématriçage, ISO par ISO. "
                               + "Une loi qualifiée remplace l'estimation faite sur chaque photo pour le débruitage, "
                               + "la fusion HDR et l'empilement de ce boîtier.")
                }
                TextLabel {
                    text: qsTr("Prises de vues, pour chaque ISO")
                    font.bold: true
                    color: root.preferences.theme.text
                }
                TextLabel {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    color: root.preferences.theme.secondaryText
                    text: qsTr("• Un dossier par boîtier et par mode RAW (RAW et C-RAW séparés), en mode manuel, sans réduction du bruit ni mode HDR.\n"
                               + "• 8 noirs, bouchon fermé, à 1/200 s.\n"
                               + "• Sur trépied, un mur mat ou une feuille blanche éclairée par une source continue, légèrement flou : "
                               + "8 niveaux d'exposition obtenus en changeant la vitesse, 2 photos d'affilée par niveau, ouverture fixe, "
                               + "de la pénombre à un aplat clair sans saturer.\n"
                               + "• 24 RAW par ISO. Commencez par l'ISO natif le plus bas, ISO 1600 et ISO 6400.")
                }
                TextLabel {
                    text: qsTr("Profils locaux")
                    font.bold: true
                    color: root.preferences.theme.text
                }
                TextLabel {
                    Layout.fillWidth: true
                    visible: root.service !== null && root.service.profiles.length === 0
                    text: qsTr("Aucun profil local.")
                    color: root.preferences.theme.secondaryText
                }
                Repeater {
                    model: root.service ? root.service.profiles : []
                    delegate: RowLayout {
                        id: profileRow
                        required property var modelData
                        required property int index
                        Layout.fillWidth: true
                        spacing: 8
                        PreferenceCheckBox {
                            objectName: "noiseProfileEnabled" + profileRow.index
                            HelpTip { text: qsTr("Autorise IPR à utiliser ce profil pour les RAW compatibles.") }
                            checked: profileRow.modelData.enabled
                            textColor: root.preferences.theme.text
                            text: qsTr("%1 — %2 — ISO %3").arg(profileRow.modelData.camera)
                                  .arg(profileRow.modelData.mode).arg(profileRow.modelData.isos)
                            Layout.fillWidth: true
                            onToggled: root.service.setProfileEnabled(profileRow.index, checked)
                        }
                        PreferenceButton {
                            text: qsTr("Exporter…")
                            HelpTip { text: qsTr("Enregistre une copie JSON de ce profil de bruit local.") }
                            onClicked: {
                                profileExportDialog.profileIndex = profileRow.index
                                profileExportDialog.open()
                            }
                        }
                        PreferenceButton {
                            objectName: "removeNoiseProfile" + profileRow.index
                            HelpTip { text: qsTr("Retire ce profil du catalogue local.") }
                            text: qsTr("Supprimer")
                            onClicked: root.service.removeProfile(profileRow.index)
                        }
                    }
                }
                TextLabel {
                    Layout.fillWidth: true
                    visible: root.service !== null && root.service.profileProblems.length > 0
                    text: root.service ? qsTr("Fichiers ignorés : %1").arg(root.service.profileProblems.join(" ; ")) : ""
                    color: root.preferences.theme.secondaryText
                    wrapMode: Text.WordWrap
                }
                PreferenceButton {
                    objectName: "importNoiseProfileButton"
                    HelpTip { text: qsTr("Ajoute au catalogue local un profil de bruit depuis un fichier JSON.") }
                    text: qsTr("Importer un profil…")
                    enabled: root.service !== null
                    onClicked: profileImportDialog.open()
                }
                TextLabel {
                    text: qsTr("Boîtiers qualifiés par IPR")
                    font.bold: true
                    color: root.preferences.theme.text
                }
                Repeater {
                    model: root.service ? root.service.catalogue : []
                    delegate: TextLabel {
                        required property var modelData
                        Layout.fillWidth: true
                        text: qsTr("%1 — %2 — ISO %3").arg(modelData.camera).arg(modelData.mode).arg(modelData.isos)
                        color: root.preferences.theme.secondaryText
                        wrapMode: Text.WordWrap
                    }
                }
                TextLabel {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    color: root.preferences.theme.secondaryText
                    text: qsTr("Pour un boîtier ou un ISO absent de ces listes, le bruit est estimé sur chaque photo.")
                }
            }
        }

        // 1: a task runs.
        ColumnLayout {
            spacing: 12
            Item { Layout.fillHeight: true }
            TextLabel {
                Layout.alignment: Qt.AlignHCenter
                text: root.stage === "planning" ? qsTr("Lecture et tri des RAW…") : qsTr("Mesure des paires et ajustement des lois…")
                color: root.preferences.theme.text
                font.bold: true
            }
            Basic.ProgressBar {
                objectName: "qualificationProgress"
                Layout.fillWidth: true
                Layout.leftMargin: 40
                Layout.rightMargin: 40
                from: 0
                to: 1
                value: root.service ? root.service.progress : 0
            }
            TextLabel {
                Layout.alignment: Qt.AlignHCenter
                text: root.service ? Math.round(root.service.progress * 100) + " %" : ""
                color: root.preferences.theme.secondaryText
            }
            Item { Layout.fillHeight: true }
        }

        // 2: the plan of the session.
        PreferenceScrollView {
            id: planPage
            contentWidth: availableWidth
            ColumnLayout {
                id: planColumn
                width: planPage.availableWidth
                spacing: 8
                readonly property var plan: root.service ? root.service.plan : ({})
                TextLabel {
                    Layout.fillWidth: true
                    wrapMode: Text.WrapAnywhere
                    color: root.preferences.theme.secondaryText
                    text: root.service ? root.service.folder : ""
                }
                TextLabel {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    color: root.preferences.theme.text
                    font.bold: true
                    text: planColumn.plan.camera
                          ? qsTr("%1 — %2 %3 — %n RAW", "", planColumn.plan.files).arg(planColumn.plan.camera)
                            .arg(planColumn.plan.format).arg(planColumn.plan.mode)
                          : qsTr("%n RAW lisible(s)", "", planColumn.plan.files || 0)
                }
                TextLabel {
                    Layout.fillWidth: true
                    visible: (planColumn.plan.reason || "").length > 0
                    wrapMode: Text.WordWrap
                    color: root.preferences.theme.text
                    text: qsTr("Séance refusée : %1").arg(root.reasonText(planColumn.plan.reason || ""))
                }
                Repeater {
                    model: planColumn.plan.isos || []
                    delegate: ColumnLayout {
                        id: isoRow
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 2
                        TextLabel {
                            Layout.fillWidth: true
                            color: root.preferences.theme.text
                            text: qsTr("ISO %1 : noirs %2 + %3 paires, niveaux éclairés %4 + %5 — %6")
                                  .arg(isoRow.modelData.iso).arg(isoRow.modelData.darkPairs).arg(isoRow.modelData.darkReserved)
                                  .arg(isoRow.modelData.flatLevels).arg(isoRow.modelData.flatReserved)
                                  .arg(isoRow.modelData.ready ? qsTr("prêt") : qsTr("incomplet"))
                        }
                        TextLabel {
                            Layout.fillWidth: true
                            Layout.leftMargin: 16
                            visible: !isoRow.modelData.ready
                            wrapMode: Text.WordWrap
                            color: root.preferences.theme.secondaryText
                            text: root.reasonsText(isoRow.modelData.reasons)
                        }
                    }
                }
                TextLabel {
                    Layout.fillWidth: true
                    visible: (planColumn.plan.excluded || []).length > 0
                    font.bold: true
                    color: root.preferences.theme.text
                    text: qsTr("%n fichier(s) écarté(s)", "", (planColumn.plan.excluded || []).length)
                }
                Repeater {
                    model: planColumn.plan.excluded || []
                    delegate: TextLabel {
                        required property var modelData
                        Layout.fillWidth: true
                        Layout.leftMargin: 16
                        wrapMode: Text.WordWrap
                        color: root.preferences.theme.secondaryText
                        text: modelData.name + " : " + root.reasonText(modelData.reason)
                    }
                }
            }
        }

        // 3: the laws measured.
        PreferenceScrollView {
            id: resultPage
            contentWidth: availableWidth
            ColumnLayout {
                id: resultColumn
                width: resultPage.availableWidth
                spacing: 8
                readonly property var result: root.service ? root.service.result : ({})
                TextLabel {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    color: root.preferences.theme.secondaryText
                    text: qsTr("Loi par site de la mosaïque, dans l'ordre du motif : variance = a × signal + b, en unités du RAW.")
                }
                Repeater {
                    model: resultColumn.result.isos || []
                    delegate: ColumnLayout {
                        id: resultRow
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 2
                        TextLabel {
                            Layout.fillWidth: true
                            font.bold: true
                            color: root.preferences.theme.text
                            text: qsTr("ISO %1 — %2").arg(resultRow.modelData.iso)
                                  .arg(resultRow.modelData.qualified ? qsTr("qualifié") : qsTr("refusé"))
                        }
                        TextLabel {
                            Layout.fillWidth: true
                            Layout.leftMargin: 16
                            wrapMode: Text.WordWrap
                            color: root.preferences.theme.secondaryText
                            text: resultRow.modelData.qualified
                                  ? qsTr("a = %1 ; b = %2").arg(root.numbers(resultRow.modelData.slopes, 3))
                                    .arg(root.numbers(resultRow.modelData.reads, 2))
                                  : root.reasonsText(resultRow.modelData.reasons)
                        }
                        Repeater {
                            model: resultRow.modelData.retakes || []
                            delegate: TextLabel {
                                required property var modelData
                                Layout.fillWidth: true
                                Layout.leftMargin: 16
                                wrapMode: Text.WordWrap
                                color: root.preferences.theme.secondaryText
                                text: root.retakeText(modelData)
                            }
                        }
                        TextLabel {
                            objectName: "unevenLightNote"
                            visible: (resultRow.modelData.unevenKept || 0) > 0
                            Layout.fillWidth: true
                            Layout.leftMargin: 16
                            wrapMode: Text.WordWrap
                            color: root.preferences.theme.secondaryText
                            text: qsTr("Éclairage inégal sur %n paire(s) : mesure conservée, rien à refaire pour cette raison.",
                                       "", resultRow.modelData.unevenKept || 0)
                        }
                    }
                }
            }
        }
    }

    FolderDialog {
        id: sessionFolderDialog
        title: qsTr("Dossier de la séance de qualification")
        onAccepted: root.service.planFolder(selectedFolder)
    }
    FileDialog {
        id: reportDialog
        title: qsTr("Exporter le rapport de qualification")
        fileMode: FileDialog.SaveFile
        nameFilters: [qsTr("Rapport JSON (*.json)")]
        defaultSuffix: "json"
        onAccepted: root.service.exportReport(selectedFile)
    }
    FileDialog {
        id: contributionDialog
        title: qsTr("Exporter la contribution publique")
        fileMode: FileDialog.SaveFile
        nameFilters: [qsTr("Contribution JSON (*.json)")]
        defaultSuffix: "json"
        onAccepted: root.service.exportContribution(selectedFile)
    }
    FileDialog {
        id: profileImportDialog
        title: qsTr("Importer un profil de bruit")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("Rapport JSON (*.json)")]
        onAccepted: root.service.importProfile(selectedFile)
    }
    FileDialog {
        id: profileExportDialog
        property int profileIndex: -1
        title: qsTr("Exporter le profil de bruit")
        fileMode: FileDialog.SaveFile
        nameFilters: [qsTr("Rapport JSON (*.json)")]
        defaultSuffix: "json"
        onAccepted: root.service.exportProfile(profileIndex, selectedFile)
    }
}
