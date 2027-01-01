import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts

StandardDialog {
    id: root
    required property var editor
    // Object detection service (B5); null when the host provides none.
    property var segmentation: null
    property var lensService: null
    property var displayManager: null
    title: qsTr("Préférences")
    width: Math.min(parent ? parent.width - 40 : 680, 680)
    height: Math.min(parent ? parent.height - 40 : 700, 700)
    buttons: [
        PreferenceButton {
            HelpTip { text: qsTr("Ferme la fenêtre. Les préférences sont enregistrées au fil des changements.") }
            objectName: "closePreferencesButton"
            Layout.preferredWidth: 90
            text: qsTr("Fermer")
            onClicked: root.close()
        }
    ]
    // The page under the tabs, lighter than the window: the chosen tab takes its colour and
    // opens onto it, as a divider in a binder.
    readonly property color pageColor: Qt.lighter(preferences.theme.panel, 1.12)
    contentItem: ColumnLayout {
        spacing: 0
        Basic.TabBar {
            id: navigation
            objectName: "preferencesTabs"
            Layout.fillWidth: true
            spacing: 4
            z: 1
            background: Item { }
            component PreferenceTab: Basic.TabButton {
                id: tab
                property string helpText
                HelpTip { text: tab.helpText }
                implicitHeight: 36
                leftPadding: 12
                rightPadding: 12
                contentItem: Text {
                    text: tab.text
                    font: tab.font
                    color: root.preferences.theme.text
                    opacity: tab.checked ? 1 : 0.75
                    elide: Text.ElideRight
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
                // Rounded on top only, its bottom edge open onto the page when chosen.
                background: Item {
                    Rectangle {
                        anchors.fill: parent
                        anchors.bottomMargin: tab.checked ? -1 : 0
                        radius: 6
                        color: tab.checked ? root.pageColor
                                           : (tab.hovered ? root.midColor : root.fieldColor)
                        border.color: tab.activeFocus ? root.preferences.theme.text : root.midColor
                    }
                    Rectangle {   // squares the bottom corners
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: tab.checked ? -1 : 0
                        height: 8
                        color: tab.checked ? root.pageColor
                                           : (tab.hovered ? root.midColor : root.fieldColor)
                        border.color: tab.activeFocus ? root.preferences.theme.text : root.midColor
                        Rectangle {   // hides the inner edge of the border
                            anchors.fill: parent
                            anchors.leftMargin: 1
                            anchors.rightMargin: 1
                            anchors.topMargin: 0
                            anchors.bottomMargin: tab.checked ? 0 : 1
                            color: parent.color
                        }
                    }
                }
            }
            PreferenceTab {
                text: qsTr("Interface")
                helpText: qsTr("Règle les panneaux visibles, leur taille et l’aide au survol.")
            }
            PreferenceTab {
                text: qsTr("Apparence")
                helpText: qsTr("Choisit la palette de l’interface et le fond de la zone image.")
            }
            PreferenceTab {
                text: qsTr("Avancé · RAW")
                helpText: qsTr("Configure les options de développement RAW et autorise les outils IA.")
            }
            PreferenceTab {
                text: qsTr("Écran")
                helpText: qsTr("Montre le profil couleur de chaque écran et celui que suit l’aperçu.")
            }
            PreferenceTab {
                text: qsTr("Objectifs")
                helpText: qsTr("Choisit d’où viennent les corrections des objectifs et installe les bases qui manquent.")
            }
            PreferenceTab {
                text: qsTr("Raccourcis")
                helpText: qsTr("Permet de consulter et de modifier les raccourcis clavier.")
            }
        }
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.topMargin: -1
            color: root.pageColor
            border.color: root.midColor
            radius: 6
            Rectangle {   // a square top-left corner, under the first tab
                width: 8
                height: 8
                color: root.pageColor
                border.color: root.midColor
                Rectangle { anchors.fill: parent; anchors.leftMargin: 1; anchors.topMargin: 1; color: parent.color }
            }
        StackLayout {
            anchors.fill: parent
            // 20 pixels between the page's left edge and its contents.
            anchors.leftMargin: 20
            anchors.rightMargin: 8
            anchors.topMargin: 16
            anchors.bottomMargin: 8
            currentIndex: navigation.currentIndex
            PreferenceScrollView {
                id: interfaceScroll
                objectName: "interfacePreferencesPage"
                InterfacePreferencesPane {
                    width: interfaceScroll.availableWidth
                    preferences: root.preferences
                }
            }
            PreferenceScrollView {
                id: appearanceScroll
                objectName: "appearancePreferencesPage"
                AppearancePreferencesPane {
                    width: appearanceScroll.availableWidth
                    preferences: root.preferences
                }
            }
            PreferenceScrollView {
                id: rawScroll
                objectName: "advancedRawPreferencesPage"
                AdvancedRawPreferencesPane {
                    width: rawScroll.availableWidth
                    preferences: root.preferences
                    editor: root.editor
                    segmentation: root.segmentation
                }
            }
            PreferenceScrollView {
                id: displayScroll
                objectName: "displayPreferencesPage"
                DisplayPreferencesPane {
                    width: displayScroll.availableWidth
                    preferences: root.preferences
                    display: root.displayManager
                }
            }
            PreferenceScrollView {
                id: opticsScroll
                objectName: "opticsPreferencesPage"
                OpticsPreferencesPane {
                    width: opticsScroll.availableWidth
                    preferences: root.preferences
                    service: root.lensService
                }
            }
            PreferenceScrollView {
                id: shortcutsScroll
                objectName: "shortcutsPreferencesPage"
                ShortcutsPreferencesPane {
                    width: shortcutsScroll.availableWidth
                    preferences: root.preferences
                }
            }
        }
        }
        Label {
            Layout.fillWidth: true
            Layout.topMargin: 8
            visible: !root.preferences.writable
            text: qsTr("Préférences en lecture seule : format invalide, plus récent ou fichier inaccessible.")
            wrapMode: Text.WordWrap
            color: root.preferences.theme.text
        }
    }
}
