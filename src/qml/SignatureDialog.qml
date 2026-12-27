import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts

// Édition > Signatures… : the user's named signatures, the one chosen in the list shown in a form to
// change it, and the one written on every export when asked. Each change is kept by the library at
// once. Drawn as the Preferences: the window's palette, its title, its page and its buttons.
Basic.Dialog {
    id: root
    objectName: "signatureDialog"
    required property var library
    required property var preferences
    title: qsTr("Signatures")
    anchors.centerIn: Overlay.overlay
    width: Math.min(parent ? parent.width - 40 : 940, 940)
    height: Math.min(parent ? parent.height - 40 : 760, 760)
    padding: 14
    modal: true
    standardButtons: Dialog.NoButton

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
    font.pointSize: 12
    background: Rectangle {
        color: root.preferences.theme.panel
        border.color: root.palette.mid
        radius: 6
    }
    header: Label {
        text: root.title
        leftPadding: 20
        rightPadding: 14
        topPadding: 14
        bottomPadding: 8
        font.bold: true
        font.pointSize: 14
        color: root.preferences.theme.text
        background: Item { }
    }
    footer: RowLayout {
        spacing: 12
        Item { Layout.fillWidth: true }
        PreferenceButton {
            objectName: "closeSignaturesButton"
            Layout.rightMargin: 14
            Layout.bottomMargin: 12
            Layout.preferredWidth: 90
            text: qsTr("Fermer")
            onClicked: root.close()
            HelpTip { text: qsTr("Ferme la fenêtre. Les signatures sont enregistrées au fil des changements.") }
        }
    }

    // The page of the form, lighter than the window, as the Preferences' pages.
    readonly property color pageColor: Qt.lighter(preferences.theme.panel, 1.12)
    readonly property var signatures: library ? library.signatures : []
    property string currentId: ""
    readonly property var current: signatureOf(currentId)
    // The fonts offered: the interface's first, then the system's.
    readonly property var fonts: [{ label: qsTr("Police de l’interface"), family: "" }].concat(
        Qt.fontFamilies().map(family => ({ label: family, family: family })))
    readonly property var anchorNames: [
        qsTr("En haut à gauche"), qsTr("En haut au centre"), qsTr("En haut à droite"),
        qsTr("Au milieu à gauche"), qsTr("Au centre"), qsTr("Au milieu à droite"),
        qsTr("En bas à gauche"), qsTr("En bas au centre"), qsTr("En bas à droite")]

    function signatureOf(id) {
        for (let index = 0; index < signatures.length; ++index)
            if (signatures[index].id === id) return signatures[index]
        return null
    }
    // Opens on a signature of the list, to change it; the first one when none is given.
    function openOn(id) {
        currentId = id || ""
        open()
    }
    function selectFirstIfNeeded() {
        if (!current)
            currentId = signatures.length > 0 ? signatures[0].id : ""
    }
    // A value shown again (another signature chosen) is no change: nothing is written for it.
    function change(key, value) {
        if (!library || !current || current[key] === value) return
        const values = {}
        values[key] = value
        library.update(currentId, values)
    }
    // The sliders follow the signature chosen; they keep their own value while it is changed. Read
    // from the list, not from current, whose binding may not have followed currentId yet.
    function showCurrent() {
        const shown = signatureOf(currentId)
        if (!shown) return
        sizeControl.value = shown.size
        opacityControl.value = shown.opacity
        marginControl.value = shown.margin
    }

    onOpened: selectFirstIfNeeded()
    onSignaturesChanged: selectFirstIfNeeded()
    onCurrentIdChanged: showCurrent()

    ColorPickerDialog {
        id: colorDialog
        title: qsTr("Couleur de la signature")
        preferences: root.preferences
        onAccepted: root.change("color", colorDialog.hexOf(colorDialog.selectedColor))
    }

    contentItem: ColumnLayout {
        spacing: 12

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 14

            // The signatures: the one chosen is the one the form changes.
            ColumnLayout {
                Layout.preferredWidth: 230
                Layout.maximumWidth: 230
                Layout.fillHeight: true
                spacing: 8
                Label {
                    Layout.fillWidth: true
                    text: root.signatures.length > 0 ? qsTr("Vos signatures") : qsTr("Aucune signature pour l’instant.")
                    font.bold: true
                    color: root.preferences.theme.text
                    wrapMode: Text.WordWrap
                }
                ListView {
                    id: list
                    objectName: "signatureList"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumHeight: 120
                    clip: true
                    spacing: 2
                    model: root.signatures
                    delegate: Basic.ItemDelegate {
                        id: entry
                        required property var modelData
                        required property int index
                        objectName: "signatureEntry" + index
                        width: ListView.view.width
                        height: 30
                        leftPadding: 10
                        hoverEnabled: true
                        readonly property bool chosen: modelData.id === root.currentId
                        text: modelData.name.length > 0 ? modelData.name : qsTr("(sans nom)")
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
                            color: entry.chosen ? root.pageColor : entry.hovered ? root.palette.mid : "transparent"
                            border.color: entry.chosen ? root.palette.mid : "transparent"
                        }
                        HelpTip { text: qsTr("Choisit cette signature pour la modifier à droite.") }
                    }
                }
                SectionNote {
                    text: root.signatures.length > 0
                          ? qsTr("Cliquez sur une signature pour la modifier.")
                          : qsTr("Créez une signature pour la régler.")
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    PreferenceButton {
                        objectName: "newSignatureButton"
                        Layout.fillWidth: true
                        text: qsTr("Nouvelle")
                        enabled: Boolean(root.library)
                        onClicked: root.currentId = root.library.create()
                        HelpTip { text: qsTr("Crée une signature, que vous pouvez ensuite nommer et régler.") }
                    }
                    PreferenceButton {
                        objectName: "duplicateSignatureButton"
                        Layout.fillWidth: true
                        text: qsTr("Dupliquer")
                        enabled: Boolean(root.current)
                        onClicked: root.currentId = root.library.duplicate(root.currentId)
                        HelpTip { text: qsTr("Crée une copie de la signature choisie, pour en faire une variante.") }
                    }
                }
                PreferenceButton {
                    objectName: "removeSignatureButton"
                    Layout.fillWidth: true
                    text: qsTr("Supprimer")
                    enabled: Boolean(root.current)
                    onClicked: {
                        root.library.remove(root.currentId)
                        root.currentId = ""
                        root.selectFirstIfNeeded()
                    }
                    HelpTip { text: qsTr("Supprime la signature de la liste. Les photos qui la portent déjà la gardent.") }
                }
            }

            // The signature chosen: its preview, its name, its text, its style and its place.
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: root.pageColor
                border.color: root.palette.mid
                radius: 6

                PreferenceScrollView {
                    id: formScroll
                    anchors.fill: parent
                    anchors.leftMargin: 20
                    anchors.rightMargin: 8
                    anchors.topMargin: 16
                    anchors.bottomMargin: 8

                    ColumnLayout {
                        objectName: "signatureForm"
                        width: formScroll.availableWidth
                        spacing: 10
                        enabled: Boolean(root.current)

                        Label {
                            Layout.fillWidth: true
                            text: root.current ? qsTr("Modifier « %1 »").arg(root.current.name) : qsTr("Aucune signature choisie")
                            textFormat: Text.PlainText
                            font.bold: true
                            color: root.preferences.theme.text
                            elide: Text.ElideRight
                        }

                        // The text and its size on the left; the preview, the colour and the place on the right.
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 20
                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.preferredWidth: 1
                                Layout.alignment: Qt.AlignTop
                                spacing: 10
                                Label { text: qsTr("Nom"); color: root.preferences.theme.secondaryText }
                                PreferenceTextField {
                                    objectName: "signatureNameField"
                                    Layout.fillWidth: true
                                    placeholderText: qsTr("Par exemple : Perso, Club, Client")
                                    Accessible.name: qsTr("Nom")
                                    text: root.current ? root.current.name : ""
                                    onTextEdited: root.change("name", text)
                                    HelpTip { text: qsTr("Le nom qui distingue cette signature dans les listes. Il n’est pas écrit sur la photo.") }
                                }

                                Label { text: qsTr("Texte"); color: root.preferences.theme.secondaryText }
                                PreferenceTextField {
                                    objectName: "signatureTextField"
                                    Layout.fillWidth: true
                                    placeholderText: qsTr("Par exemple : © 2026 Prénom Nom")
                                    Accessible.name: qsTr("Texte")
                                    text: root.current ? root.current.text : ""
                                    onTextEdited: root.change("text", text)
                                    HelpTip { text: qsTr("Le texte écrit sur la photo exportée, sur une seule ligne.") }
                                }

                                Label { text: qsTr("Police"); color: root.preferences.theme.secondaryText }
                                PreferenceComboBox {
                                    objectName: "signatureFontBox"
                                    Layout.fillWidth: true
                                    model: root.fonts
                                    textRole: "label"
                                    Accessible.name: qsTr("Police")
                                    currentIndex: {
                                        if (!root.current) return 0
                                        for (let index = 0; index < root.fonts.length; ++index)
                                            if (root.fonts[index].family === root.current.font) return index
                                        return 0
                                    }
                                    onActivated: (index) => root.change("font", root.fonts[index].family)
                                    HelpTip { text: qsTr("La police du texte écrit sur la photo.") }
                                }

                                AdjustmentControl {
                                    id: sizeControl
                                    objectName: "signatureSizeSlider"
                                    historyGestures: false
                                    textColor: root.preferences.theme.text
                                    secondaryTextColor: root.preferences.theme.secondaryText
                                    label: qsTr("Taille (%)")
                                    helpText: qsTr("La hauteur du texte, en pourcentage du petit côté de la photo : elle reste la même à toute taille d’export.")
                                    valueText: Number(value).toLocaleString(Qt.locale(), "f", 1)
                                    minimumValue: 0.5
                                    maximumValue: 20
                                    increment: 0.1
                                    value: 3
                                    resetValue: 3
                                    adjustmentEnabled: Boolean(root.current)
                                    onValueEdited: (value) => root.change("size", Math.round(value * 10) / 10)
                                }
                                AdjustmentControl {
                                    id: opacityControl
                                    objectName: "signatureOpacitySlider"
                                    historyGestures: false
                                    textColor: root.preferences.theme.text
                                    secondaryTextColor: root.preferences.theme.secondaryText
                                    label: qsTr("Opacité (%)")
                                    helpText: qsTr("Rend le texte plus ou moins transparent.")
                                    valueText: Math.round(value)
                                    minimumValue: 5
                                    maximumValue: 100
                                    value: 80
                                    resetValue: 80
                                    adjustmentEnabled: Boolean(root.current)
                                    onValueEdited: (value) => root.change("opacity", Math.round(value))
                                }
                                AdjustmentControl {
                                    id: marginControl
                                    objectName: "signatureMarginSlider"
                                    historyGestures: false
                                    textColor: root.preferences.theme.text
                                    secondaryTextColor: root.preferences.theme.secondaryText
                                    label: qsTr("Marge (%)")
                                    helpText: qsTr("La distance aux bords, en pourcentage du petit côté de la photo.")
                                    valueText: Number(value).toLocaleString(Qt.locale(), "f", 1)
                                    minimumValue: 0
                                    maximumValue: 20
                                    increment: 0.1
                                    value: 2
                                    resetValue: 2
                                    adjustmentEnabled: Boolean(root.current)
                                    onValueEdited: (value) => root.change("margin", Math.round(value * 10) / 10)
                                }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.preferredWidth: 1
                                Layout.alignment: Qt.AlignTop
                                spacing: 10
                                // What an export of a 3:2 photo would look like.
                                Rectangle {
                                    objectName: "signaturePreview"
                                    Layout.fillWidth: true
                                    Layout.maximumWidth: 280
                                    Layout.preferredHeight: width * 2 / 3
                                    visible: Boolean(root.current)
                                    radius: 4
                                    gradient: Gradient {
                                        GradientStop { position: 0; color: "#6f8fae" }
                                        GradientStop { position: 0.6; color: "#c9b48a" }
                                        GradientStop { position: 1; color: "#4a4a3c" }
                                    }
                                    SignatureOverlay {
                                        anchors.fill: parent
                                        style: root.current || ({})
                                    }
                                }

                                Label { text: qsTr("Couleur"); color: root.preferences.theme.secondaryText }
                                RowLayout {
                                    spacing: 6
                                    Repeater {
                                        model: ["#ffffff", "#d9d9d9", "#808080", "#202020", "#000000"]
                                        delegate: Rectangle {
                                            required property string modelData
                                            readonly property bool chosen: Boolean(root.current) && root.current.color === modelData
                                            implicitWidth: 26
                                            implicitHeight: 26
                                            radius: 4
                                            color: modelData
                                            border.width: chosen ? 2 : 1
                                            border.color: chosen ? root.preferences.theme.text : root.palette.mid
                                            Accessible.role: Accessible.Button
                                            Accessible.name: modelData
                                            MouseArea {
                                                anchors.fill: parent
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: root.change("color", parent.modelData)
                                            }
                                        }
                                    }
                                    PreferenceButton {
                                        objectName: "otherColorButton"
                                        text: qsTr("Autre…")
                                        onClicked: {
                                            colorDialog.selectedColor = root.current ? root.current.color : "white"
                                            colorDialog.open()
                                        }
                                        HelpTip { text: qsTr("Choisit n’importe quelle couleur pour le texte.") }
                                    }
                                    Rectangle {
                                        implicitWidth: 26
                                        implicitHeight: 26
                                        radius: 4
                                        color: root.current ? root.current.color : "white"
                                        border.color: root.palette.mid
                                    }
                                }

                                Label { text: qsTr("Style"); color: root.preferences.theme.secondaryText }
                                RowLayout {
                                    spacing: 12
                                    PreferenceCheckBox {
                                        text: qsTr("Gras")
                                        checked: Boolean(root.current && root.current.bold)
                                        onToggled: root.change("bold", checked)
                                    }
                                    PreferenceCheckBox {
                                        text: qsTr("Italique")
                                        checked: Boolean(root.current && root.current.italic)
                                        onToggled: root.change("italic", checked)
                                    }
                                    PreferenceCheckBox {
                                        text: qsTr("Ombre")
                                        checked: Boolean(root.current && root.current.shadow)
                                        onToggled: root.change("shadow", checked)
                                        HelpTip { text: qsTr("Ajoute une ombre douce sous le texte, pour le lire sur un fond clair.") }
                                    }
                                }

                                Label { text: qsTr("Position"); color: root.preferences.theme.secondaryText }
                                Grid {
                                    objectName: "signatureAnchorGrid"
                                    columns: 3
                                    spacing: 4
                                    Repeater {
                                        model: root.anchorNames
                                        delegate: Basic.Button {
                                            id: place
                                            required property string modelData
                                            required property int index
                                            readonly property bool chosen: root.current ? root.current.anchor === index : index === 8
                                            implicitWidth: 40
                                            implicitHeight: 30
                                            hoverEnabled: true
                                            onClicked: root.change("anchor", index)
                                            Accessible.name: modelData
                                            HelpTip { text: place.modelData }
                                            contentItem: Item {
                                                Rectangle {
                                                    anchors.centerIn: parent
                                                    width: 8
                                                    height: 8
                                                    radius: 4
                                                    color: root.preferences.theme.text
                                                    opacity: place.chosen ? 1 : 0.35
                                                }
                                            }
                                            background: Rectangle {
                                                radius: 4
                                                color: place.chosen || place.down || place.hovered ? root.palette.mid : root.palette.button
                                                border.color: place.chosen || place.activeFocus ? root.palette.text : root.palette.mid
                                                border.width: place.chosen || place.activeFocus ? 2 : 1
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        // The signature of every export.
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            PreferenceCheckBox {
                objectName: "automaticSignatureBox"
                text: qsTr("Signer automatiquement chaque export avec")
                enabled: root.signatures.length > 0
                checked: Boolean(root.library && root.library.automatic)
                onToggled: root.library.automatic = checked
                HelpTip { text: qsTr("Écrit cette signature sur chaque export JPEG, PNG ou TIFF, et sur chaque envoi vers un drive. Le DNG n’est jamais signé.") }
            }
            PreferenceComboBox {
                objectName: "defaultSignatureBox"
                Layout.fillWidth: true
                enabled: root.signatures.length > 0
                model: root.signatures
                textRole: "name"
                Accessible.name: qsTr("Signature des exports")
                currentIndex: {
                    for (let index = 0; index < root.signatures.length; ++index)
                        if (root.library && root.signatures[index].id === root.library.defaultId) return index
                    return -1
                }
                onActivated: (index) => root.library.defaultId = root.signatures[index].id
            }
        }
        SectionNote {
            text: qsTr("Une photo à laquelle vous avez ajouté ou retiré une signature, par le clic droit, garde ce choix.")
        }
        Label {
            Layout.fillWidth: true
            visible: text.length > 0
            wrapMode: Text.WordWrap
            color: "#e06c6c"
            text: root.library ? root.library.saveError : ""
        }
    }
}
