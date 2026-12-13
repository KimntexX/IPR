import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Basic as Basic
import QtQuick.Dialogs
import QtQuick.Layouts

// Édition > Signatures… : the user's named signatures, their style and place, and the one written
// on every export when asked. Each change is kept by the library at once.
Basic.Dialog {
    id: root
    objectName: "signatureDialog"
    required property var library
    title: qsTr("Signatures")
    modal: true
    padding: 14
    standardButtons: Dialog.Close
    background: Rectangle { color: root.palette.window; border.color: root.palette.mid; radius: 6 }

    readonly property var signatures: library ? library.signatures : []
    property string currentId: ""
    readonly property var current: {
        for (let index = 0; index < signatures.length; ++index)
            if (signatures[index].id === currentId) return signatures[index]
        return null
    }
    // The fonts offered: the interface's first, then the system's.
    readonly property var fontFamilies: [""].concat(Qt.fontFamilies())

    function selectFirstIfNeeded() {
        if (!current && signatures.length > 0)
            currentId = signatures[0].id
    }
    function change(key, value) {
        if (!library || !current) return
        const values = {}
        values[key] = value
        library.update(currentId, values)
    }

    onOpened: selectFirstIfNeeded()
    onSignaturesChanged: selectFirstIfNeeded()

    ColorDialog {
        id: colorDialog
        title: qsTr("Couleur de la signature")
        onAccepted: root.change("color", selectedColor.toString())
    }

    contentItem: ColumnLayout {
        spacing: 12

        RowLayout {
            spacing: 14
            Layout.fillWidth: true

            // The signatures, and what makes or removes one.
            ColumnLayout {
                Layout.preferredWidth: 200
                Layout.fillHeight: true
                spacing: 6
                Label {
                    text: root.signatures.length > 0 ? qsTr("Vos signatures") : qsTr("Aucune signature pour l’instant.")
                    font.bold: true
                    wrapMode: Text.WordWrap
                    Layout.fillWidth: true
                }
                ListView {
                    id: list
                    objectName: "signatureList"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumHeight: 160
                    clip: true
                    model: root.signatures
                    delegate: ItemDelegate {
                        required property var modelData
                        width: ListView.view.width
                        highlighted: modelData.id === root.currentId
                        text: modelData.name.length > 0 ? modelData.name : qsTr("(sans nom)")
                        onClicked: root.currentId = modelData.id
                    }
                }
                RowLayout {
                    spacing: 4
                    Button {
                        objectName: "newSignatureButton"
                        text: qsTr("Nouvelle")
                        enabled: Boolean(root.library)
                        onClicked: root.currentId = root.library.create()
                        HelpTip { text: qsTr("Crée une signature, que vous pouvez ensuite nommer et régler.") }
                    }
                    Button {
                        text: qsTr("Dupliquer")
                        enabled: Boolean(root.current)
                        onClicked: root.currentId = root.library.duplicate(root.currentId)
                        HelpTip { text: qsTr("Crée une copie de la signature choisie, pour en faire une variante.") }
                    }
                    Button {
                        objectName: "removeSignatureButton"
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
            }

            // The chosen signature: its name, its text, its style and its place.
            GridLayout {
                objectName: "signatureForm"
                Layout.fillWidth: true
                columns: 2
                columnSpacing: 10
                rowSpacing: 6
                enabled: Boolean(root.current)

                Label { text: qsTr("Nom") }
                TextField {
                    objectName: "signatureNameField"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Par exemple : Perso, Club, Client")
                    text: root.current ? root.current.name : ""
                    onTextEdited: root.change("name", text)
                    HelpTip { text: qsTr("Le nom qui distingue cette signature dans les listes. Il n’est pas écrit sur la photo.") }
                }

                Label { text: qsTr("Texte") }
                TextField {
                    objectName: "signatureTextField"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Par exemple : © 2026 Prénom Nom")
                    text: root.current ? root.current.text : ""
                    onTextEdited: root.change("text", text)
                    HelpTip { text: qsTr("Le texte écrit sur la photo exportée, sur une seule ligne.") }
                }

                Label { text: qsTr("Police") }
                ComboBox {
                    objectName: "signatureFontBox"
                    Layout.fillWidth: true
                    model: root.fontFamilies
                    displayText: currentIndex <= 0 ? qsTr("Police de l’interface") : currentText
                    currentIndex: root.current ? Math.max(0, root.fontFamilies.indexOf(root.current.font)) : 0
                    delegate: ItemDelegate {
                        required property var modelData
                        required property int index
                        width: ListView.view ? ListView.view.width : implicitWidth
                        text: index === 0 ? qsTr("Police de l’interface") : modelData
                        font.family: index === 0 ? Qt.application.font.family : modelData
                    }
                    onActivated: (index) => root.change("font", root.fontFamilies[index])
                }

                Label { text: qsTr("Taille") }
                RowLayout {
                    Slider {
                        objectName: "signatureSizeSlider"
                        Layout.fillWidth: true
                        from: 0.5
                        to: 20
                        stepSize: 0.1
                        value: root.current ? root.current.size : 3
                        onMoved: root.change("size", value)
                        HelpTip { text: qsTr("La hauteur du texte, en pourcentage du petit côté de la photo : elle reste la même à toute taille d’export.") }
                    }
                    Label {
                        Layout.preferredWidth: 52
                        text: qsTr("%1 %").arg(Number(root.current ? root.current.size : 3).toLocaleString(Qt.locale(), "f", 1))
                    }
                }

                Label { text: qsTr("Couleur") }
                RowLayout {
                    spacing: 6
                    Repeater {
                        model: ["#ffffff", "#d9d9d9", "#808080", "#202020", "#000000"]
                        delegate: Rectangle {
                            required property string modelData
                            width: 22
                            height: 22
                            radius: 3
                            color: modelData
                            border.width: root.current && root.current.color === modelData ? 3 : 1
                            border.color: root.current && root.current.color === modelData ? root.palette.highlight : root.palette.mid
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.change("color", parent.modelData)
                            }
                        }
                    }
                    Button {
                        text: qsTr("Autre…")
                        onClicked: {
                            colorDialog.selectedColor = root.current ? root.current.color : "white"
                            colorDialog.open()
                        }
                        HelpTip { text: qsTr("Choisit n’importe quelle couleur pour le texte.") }
                    }
                    Rectangle {
                        width: 22
                        height: 22
                        radius: 3
                        color: root.current ? root.current.color : "white"
                        border.color: root.palette.mid
                    }
                }

                Label { text: qsTr("Opacité") }
                RowLayout {
                    Slider {
                        objectName: "signatureOpacitySlider"
                        Layout.fillWidth: true
                        from: 5
                        to: 100
                        stepSize: 1
                        value: root.current ? root.current.opacity : 80
                        onMoved: root.change("opacity", Math.round(value))
                    }
                    Label {
                        Layout.preferredWidth: 52
                        text: qsTr("%1 %").arg(root.current ? root.current.opacity : 80)
                    }
                }

                Label { text: qsTr("Style") }
                RowLayout {
                    CheckBox {
                        text: qsTr("Gras")
                        checked: Boolean(root.current && root.current.bold)
                        onToggled: root.change("bold", checked)
                    }
                    CheckBox {
                        text: qsTr("Italique")
                        checked: Boolean(root.current && root.current.italic)
                        onToggled: root.change("italic", checked)
                    }
                    CheckBox {
                        text: qsTr("Ombre")
                        checked: Boolean(root.current && root.current.shadow)
                        onToggled: root.change("shadow", checked)
                        HelpTip { text: qsTr("Ajoute une ombre douce sous le texte, pour le lire sur un fond clair.") }
                    }
                }

                Label { text: qsTr("Position") }
                Grid {
                    objectName: "signatureAnchorGrid"
                    columns: 3
                    spacing: 3
                    Repeater {
                        model: [qsTr("En haut à gauche"), qsTr("En haut au centre"), qsTr("En haut à droite"),
                                qsTr("Au milieu à gauche"), qsTr("Au centre"), qsTr("Au milieu à droite"),
                                qsTr("En bas à gauche"), qsTr("En bas au centre"), qsTr("En bas à droite")]
                        delegate: Button {
                            required property string modelData
                            required property int index
                            width: 30
                            height: 24
                            checkable: true
                            checked: root.current ? root.current.anchor === index : index === 8
                            onClicked: root.change("anchor", index)
                            Accessible.name: modelData
                            HelpTip { text: parent.modelData }
                            Rectangle {
                                anchors.centerIn: parent
                                width: 8
                                height: 8
                                radius: 4
                                color: parent.checked ? root.palette.highlight : root.palette.mid
                            }
                        }
                    }
                }

                Label { text: qsTr("Marge") }
                RowLayout {
                    Slider {
                        objectName: "signatureMarginSlider"
                        Layout.fillWidth: true
                        from: 0
                        to: 20
                        stepSize: 0.1
                        value: root.current ? root.current.margin : 2
                        onMoved: root.change("margin", value)
                        HelpTip { text: qsTr("La distance aux bords, en pourcentage du petit côté de la photo.") }
                    }
                    Label {
                        Layout.preferredWidth: 52
                        text: qsTr("%1 %").arg(Number(root.current ? root.current.margin : 2).toLocaleString(Qt.locale(), "f", 1))
                    }
                }
            }
        }

        // What an export of a 3:2 photo would look like.
        Rectangle {
            objectName: "signaturePreview"
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: 300
            Layout.preferredHeight: 200
            visible: Boolean(root.current)
            gradient: Gradient {
                GradientStop { position: 0; color: "#6f8fae" }
                GradientStop { position: 0.6; color: "#c9b48a" }
                GradientStop { position: 1; color: "#4a4a3c" }
            }
            SignatureOverlay {
                anchors.fill: parent
                style: root.current || ({})
            }
            Label {
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.margins: 4
                text: qsTr("Aperçu")
                color: "white"
                font.pixelSize: 10
            }
        }

        // The signature of every export.
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 4
            RowLayout {
                CheckBox {
                    objectName: "automaticSignatureBox"
                    text: qsTr("Signer automatiquement chaque export avec")
                    enabled: root.signatures.length > 0
                    checked: Boolean(root.library && root.library.automatic)
                    onToggled: root.library.automatic = checked
                    HelpTip { text: qsTr("Écrit cette signature sur chaque export JPEG, PNG ou TIFF, et sur chaque envoi vers un drive. Le DNG n’est jamais signé.") }
                }
                ComboBox {
                    objectName: "defaultSignatureBox"
                    Layout.fillWidth: true
                    enabled: root.signatures.length > 0
                    model: root.signatures
                    textRole: "name"
                    currentIndex: {
                        for (let index = 0; index < root.signatures.length; ++index)
                            if (root.library && root.signatures[index].id === root.library.defaultId) return index
                        return -1
                    }
                    onActivated: (index) => root.library.defaultId = root.signatures[index].id
                }
            }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                font.pixelSize: 11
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
}
