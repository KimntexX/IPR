import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: root
    required property var editor
    property color textColor: "#edf2f8"
    property color secondaryTextColor: "#d7dfeb"
    Layout.fillWidth: true
    Layout.minimumWidth: 0
    implicitWidth: 0
    spacing: 8

    // Without it, every profile is in the list and "Autre…" is not.
    property var preferences: null
    // The photo's own profile stays in the list, hidden or not.
    readonly property var listed: {
        const hidden = preferences ? preferences.hiddenProfiles : []
        const shown = editor.cameraProfiles.filter(profile => hidden.indexOf(profile.name) < 0
                                                   || profile.path === editor.selectedCameraProfile)
        return preferences ? shown.concat([{ name: qsTr("Autre…"), path: "", other: true }]) : shown
    }

    function selectedIndex() {
        for (let i = 0; i < listed.length; ++i)
            if (!listed[i].other && listed[i].path === editor.selectedCameraProfile)
                return i
        return 0
    }

    Label {
        text: qsTr("Profil couleur DCP")
        color: root.textColor
        Layout.fillWidth: true
    }
    PreferenceComboBox {
        HelpTip { text: qsTr("Choisit le profil qui donne au RAW son rendu de couleur et de tonalité.") }
        id: profileSelector
        objectName: "cameraProfileSelector"
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        implicitWidth: 0
        model: root.listed
        textRole: "name"
        currentIndex: root.selectedIndex()
        enabled: root.editor.rawImage && !root.editor.busy && count > 1
        onActivated: function(index) {
            if (model[index].other)
                profilesDialog.item.open()
            else
                root.editor.setCameraProfile(model[index].path)
            // "Autre…" is a command, and a change may be refused: the list shows the photo's profile.
            currentIndex = Qt.binding(() => root.selectedIndex())
        }
        contentItem: Text {
            text: profileSelector.displayText
            color: root.textColor
            elide: Text.ElideRight
            verticalAlignment: Text.AlignVCenter
            rightPadding: profileSelector.indicator.width + 6
        }
        background: Rectangle {
            radius: 4
            color: profileSelector.palette.base
            border.color: profileSelector.activeFocus ? profileSelector.palette.text : profileSelector.palette.mid
        }
    }
    Loader {
        id: profilesDialog
        active: root.preferences !== null
        visible: false
        sourceComponent: CameraProfilesDialog {
            objectName: "cameraProfilesDialog"
            parent: Overlay.overlay
            editor: root.editor
            preferences: root.preferences
        }
    }
    BackendCheckBox {
        HelpTip { text: qsTr("Estime la balance des blancs à partir de la photo au lieu des réglages de prise de vue.") }
        objectName: "rawAutomaticWhiteBalanceToggle"
        text: qsTr("Balance des blancs automatique")
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        backendChecked: root.editor.automaticWhiteBalance
        enabled: root.editor.rawImage && !root.editor.busy
        onChangeRequested: (checked) => root.editor.setAutomaticWhiteBalance(checked)
        textColor: root.textColor
        contentItem: Text {
            text: parent.text
            color: root.textColor
            wrapMode: Text.WordWrap
            leftPadding: parent.indicator.width + parent.spacing
        }
    }
    Label {
        objectName: "rawDevelopmentStatusLabel"
        // Transient progress belongs to the image overlay. Replacing this
        // wrapped profile description would move all controls below the group.
        text: root.editor.rawDevelopmentStatus
        color: root.textColor
        wrapMode: Text.WrapAnywhere
        Layout.fillWidth: true
        Layout.minimumWidth: 0
    }
    SectionNote {
        text: qsTr("Profils DCP/LCP et réglages enregistrés par image dans le fichier .ipr. Camera Neutral et calibration actifs par défaut pour les boîtiers et modes compatibles. Configuration de calibration mise à jour automatiquement. Nouveaux ISO et hautes lumières à vérifier visuellement ; un boîtier ou mode inconnu ne reçoit pas une règle d'un autre appareil.")
    }
    SectionNote {
        objectName: "rawProfileProcessingLabel"
        text: root.editor.rawProfileFastPathAvailable
              ? qsTr("Changement de DCP sans redécodage RAW disponible.")
              : qsTr("Un redécodage peut être nécessaire (balance des blancs, calibration ou tampon indisponible).")
        visible: root.editor.rawImage
    }
}
