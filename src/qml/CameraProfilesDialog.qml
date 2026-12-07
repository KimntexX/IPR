import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Dialogs
import QtQuick.Layouts

// Every camera profile the open photo can use ("Autre…" of the profile list): one is applied, taken
// off the list or put back, imported, or made from a style of IPR. Without a shade and moved by its
// title, so that the photo stays visible while profiles are tried.
Basic.Dialog {
    id: root
    required property var editor
    required property var preferences
    property string message: ""
    readonly property var groups: [
        { origin: "own", title: qsTr("Vos profils") },
        { origin: "ipr", title: qsTr("Styles d’IPR") },
        { origin: "adobe", title: qsTr("Profils d’Adobe") },
        { origin: "other", title: qsTr("Autres profils") }
    ]
    title: qsTr("Profils couleur")
    width: Math.min(parent ? parent.width - 40 : 560, 560)
    height: Math.min(parent ? parent.height - 40 : 680, 680)
    padding: 14
    modal: true
    dim: false
    standardButtons: Dialog.NoButton
    // On the left until the user moves it, then where it was left; always whole within the window.
    property point wanted: Qt.point(20, -1)
    x: parent ? Math.max(0, Math.min(wanted.x, parent.width - width)) : 0
    y: parent ? Math.max(0, Math.min(wanted.y < 0 ? (parent.height - height) / 2 : wanted.y, parent.height - height)) : 0
    onOpened: message = ""
    onClosed: variantForm.visible = false

    palette.window: preferences.theme.panel
    palette.windowText: preferences.theme.text
    palette.text: preferences.theme.text
    palette.buttonText: preferences.theme.text
    palette.base: Qt.darker(preferences.theme.panel, 1.10)
    palette.button: Qt.darker(preferences.theme.panel, 1.10)
    palette.mid: Qt.tint(preferences.theme.panel, Qt.rgba(
        preferences.theme.text.r, preferences.theme.text.g, preferences.theme.text.b, 0.25))
    palette.highlight: palette.mid
    palette.highlightedText: preferences.theme.text
    font.pointSize: 12
    background: Rectangle {
        color: root.preferences.theme.panel
        border.color: root.palette.mid
        radius: 6
    }

    function profilesOf(origin) {
        return editor.cameraProfiles.filter(profile => profile.origin === origin)
    }
    function styles() {
        return editor.cameraProfiles.filter(profile => profile.style === true)
    }

    header: Label {
        text: root.title
        MouseArea {
            objectName: "cameraProfilesTitle"
            anchors.fill: parent
            cursorShape: Qt.SizeAllCursor
            property point grabbed   // of the window, from its corner
            onPressed: mouse => {
                const at = mapToItem(root.parent, mouse.x, mouse.y)
                grabbed = Qt.point(at.x - root.x, at.y - root.y)
            }
            onPositionChanged: mouse => {
                const at = mapToItem(root.parent, mouse.x, mouse.y)
                root.wanted = Qt.point(at.x - grabbed.x, Math.max(0, at.y - grabbed.y))
            }
        }
        leftPadding: 14
        topPadding: 14
        bottomPadding: 8
        font.bold: true
        font.pointSize: 14
        color: root.preferences.theme.text
        background: Item { }
    }

    contentItem: ColumnLayout {
        spacing: 10
        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: root.preferences.theme.secondaryText
            text: root.editor.rawImage
                  ? qsTr("Profils utilisables avec le boîtier de cette photo. La case place un profil dans la liste, pour tous les boîtiers.")
                  : qsTr("Ouvrez un RAW pour voir les profils de son boîtier.")
        }
        PreferenceScrollView {
            id: scroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            ColumnLayout {
                width: scroll.availableWidth
                spacing: 6
                Repeater {
                    model: root.groups
                    ColumnLayout {
                        id: group
                        required property var modelData
                        readonly property var profiles: root.profilesOf(modelData.origin)
                        Layout.fillWidth: true
                        spacing: 4
                        visible: profiles.length > 0
                        Label {
                            Layout.topMargin: 6
                            text: group.modelData.title
                            font.bold: true
                            color: root.preferences.theme.text
                        }
                        Repeater {
                            model: group.profiles
                            RowLayout {
                                id: row
                                required property var modelData
                                readonly property bool used: modelData.path === root.editor.selectedCameraProfile
                                Layout.fillWidth: true
                                Layout.leftMargin: 12
                                spacing: 8
                                PreferenceCheckBox {
                                    HelpTip { text: qsTr("Affiche ou masque ce profil dans la liste. Une photo qui l’utilise le garde.") }
                                    objectName: "profileShown_" + row.modelData.name
                                    Layout.fillWidth: true
                                    text: row.used ? qsTr("%1 (utilisé par cette photo)").arg(row.modelData.name) : row.modelData.name
                                    checked: root.preferences.hiddenProfiles.indexOf(row.modelData.name) < 0
                                    enabled: root.preferences.writable
                                    onToggled: {
                                        root.preferences.setProfileHidden(row.modelData.name, !checked)
                                        checked = Qt.binding(() => root.preferences.hiddenProfiles.indexOf(row.modelData.name) < 0)
                                    }
                                }
                                PreferenceButton {
                                    HelpTip { text: qsTr("Met ce profil à la corbeille. Les photos qui l’utilisent demanderont un autre profil.") }
                                    objectName: "removeProfile_" + row.modelData.name
                                    visible: row.modelData.origin === "own" && !row.used
                                    text: qsTr("Supprimer")
                                    enabled: !root.editor.busy
                                    onClicked: root.message = root.editor.removeCameraProfile(row.modelData.path)
                                               ? "" : qsTr("IPR n’a pas pu mettre ce profil à la corbeille.")
                                }
                                PreferenceButton {
                                    HelpTip { text: qsTr("Applique ce profil à la photo ouverte.") }
                                    objectName: "useProfile_" + row.modelData.name
                                    text: qsTr("Utiliser")
                                    enabled: !row.used && !root.editor.busy
                                    onClicked: root.editor.setCameraProfile(row.modelData.path)
                                }
                            }
                        }
                    }
                }
            }
        }

        ColumnLayout {
            id: variantForm
            objectName: "variantForm"
            Layout.fillWidth: true
            visible: false
            spacing: 6
            component VariantSlider: RowLayout {
                id: setting
                property string label
                property string help
                property alias value: slider.value
                property alias sliderName: slider.objectName
                Layout.fillWidth: true
                spacing: 8
                Label {
                    Layout.preferredWidth: 110
                    text: setting.label
                    color: root.preferences.theme.text
                }
                Basic.Slider {
                    id: slider
                    Layout.fillWidth: true
                    from: -100
                    to: 100
                    stepSize: 1
                    HelpTip { text: setting.help }
                }
                Label {
                    Layout.preferredWidth: 40
                    horizontalAlignment: Text.AlignRight
                    text: slider.value > 0 ? "+" + slider.value : slider.value
                    color: root.preferences.theme.text
                }
            }
            Label {
                text: qsTr("Nouveau profil à partir d’un style d’IPR")
                font.bold: true
                color: root.preferences.theme.text
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                PreferenceComboBox {
                    id: styleSelector
                    objectName: "variantStyle"
                    HelpTip { text: qsTr("Choisit le style de départ.") }
                    Layout.preferredWidth: 180
                    textRole: "name"
                    model: root.styles()
                }
                TextField {
                    id: variantName
                    objectName: "variantName"
                    Layout.fillWidth: true
                    maximumLength: 40
                    placeholderText: qsTr("Nom du profil")
                    color: root.preferences.theme.text
                    placeholderTextColor: root.preferences.theme.secondaryText
                    background: Rectangle {
                        color: root.palette.base
                        radius: 4
                        border.color: variantName.activeFocus ? root.palette.text : root.palette.mid
                    }
                }
            }
            VariantSlider {
                id: contrast
                sliderName: "variantContrast"
                label: qsTr("Contraste")
                help: qsTr("Renforce ou adoucit le contraste autour du gris moyen.")
            }
            VariantSlider {
                id: saturation
                sliderName: "variantSaturation"
                label: qsTr("Saturation")
                help: qsTr("Renforce ou atténue les couleurs. À −100, l’image est en noir et blanc.")
            }
            PreferenceButton {
                HelpTip { text: qsTr("Enregistre le profil et l’applique à la photo ouverte.") }
                objectName: "createVariantButton"
                Layout.fillWidth: true
                text: qsTr("Créer et appliquer")
                enabled: variantName.text.trim() !== "" && styleSelector.currentIndex >= 0 && !root.editor.busy
                onClicked: {
                    const made = variantName.text.trim()
                    const error = root.editor.createCameraProfile(root.styles()[styleSelector.currentIndex].path, made,
                                                                  contrast.value, saturation.value)
                    root.message = error !== "" ? error : qsTr("Le profil « %1 » est créé.").arg(made)
                    if (error === "") variantName.text = ""
                }
            }
        }

        Label {
            objectName: "cameraProfilesMessage"
            Layout.fillWidth: true
            visible: text !== ""
            text: root.message
            wrapMode: Text.WordWrap
            color: root.preferences.theme.text
        }
    }

    footer: Flow {
        leftPadding: 14
        rightPadding: 14
        bottomPadding: 14
        spacing: 8
        PreferenceButton {
            HelpTip { text: qsTr("Ajoute un fichier .dcp fait pour le boîtier de cette photo.") }
            objectName: "importProfileButton"
            text: qsTr("Importer un profil…")
            enabled: root.editor.rawImage && !root.editor.busy
            onClicked: importDialog.open()
        }
        PreferenceButton {
            HelpTip { text: qsTr("Crée un profil à vous en changeant le contraste et la saturation d’un style d’IPR.") }
            objectName: "newVariantButton"
            text: qsTr("Créer un profil…")
            enabled: root.editor.rawImage && root.styles().length > 0
            onClicked: variantForm.visible = !variantForm.visible
        }
        PreferenceButton {
            HelpTip { text: qsTr("Ferme la fenêtre.") }
            objectName: "closeCameraProfilesButton"
            text: qsTr("Fermer")
            onClicked: root.close()
        }
    }

    FileDialog {
        id: importDialog
        title: qsTr("Importer un profil couleur")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("Profil couleur DCP (*.dcp)")]
        onAccepted: {
            const error = root.editor.importCameraProfile(selectedFile)
            root.message = error !== "" ? error : qsTr("Le profil est ajouté et appliqué à la photo.")
        }
    }
}
