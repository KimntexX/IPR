import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

StandardDialog {
    id: root
    property string format: "TIFF"
    property int quality: 92
    property string dimensions: ""
    property url target
    property bool exportEnabled: false
    property string unavailableReason: ""
    readonly property string encoding: format === "DNG" ? qsTr("Rendu linéaire, 16 bits — primaires sRGB")
        : (format === "JPEG" ? qsTr("sRGB, 8 bits — qualité %1").arg(quality) : qsTr("sRGB, 16 bits"))
    signal exportConfirmed()
    function confirm() {
        if (!exportEnabled) return
        exportConfirmed()
        close()
    }
    title: qsTr("Vérifier l’export")
    width: Math.min(Overlay.overlay ? Overlay.overlay.width - 24 : 520, 520)
    height: Math.min(Overlay.overlay ? Overlay.overlay.height - 24 : 560, 560)
    contentItem: PreferenceScrollView {
        ColumnLayout {
            width: parent.width
            spacing: 12
            Repeater {
                model: [qsTr("Format : %1").arg(root.format),
                        root.encoding,
                        qsTr("Dimensions : %1").arg(root.dimensions || qsTr("indisponibles")),
                        qsTr("Destination demandée :\n%1").arg(root.target)]
                Label {
                    required property string modelData
                    Layout.fillWidth: true
                    text: modelData
                    color: root.palette.text
                    wrapMode: Text.WrapAnywhere
                    lineHeight: 1.5
                    textFormat: Text.PlainText
                }
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("L’extension sera adaptée au format. Un numéro sera ajouté si le nom est pris ; aucun fichier existant ne sera remplacé.")
                color: root.palette.windowText
                wrapMode: Text.WordWrap
                lineHeight: 1.5
            }
            Label {
                Layout.fillWidth: true
                visible: root.format === "DNG"
                text: qsTr("Ce DNG contient le rendu développé, pas la mosaïque RAW d’origine.")
                color: root.palette.windowText
                wrapMode: Text.WordWrap
                lineHeight: 1.5
            }
            Label {
                Layout.fillWidth: true
                visible: !root.exportEnabled
                text: root.unavailableReason
                color: root.palette.windowText
                wrapMode: Text.WordWrap
                lineHeight: 1.5
            }
        }
    }
    buttons: [
        PreferenceButton {
            HelpTip { text: qsTr("Ferme la vérification sans exporter.") }
            objectName: "cancelExportButton"
            Layout.minimumWidth: 100
            Layout.preferredHeight: 36
            text: qsTr("Annuler")
            onClicked: root.close()
        },
        PreferenceButton {
            HelpTip { text: qsTr("Exporte l’image avec ces réglages.") }
            objectName: "confirmExportButton"
            Layout.minimumWidth: 100
            Layout.preferredHeight: 36
            text: qsTr("Exporter")
            enabled: root.exportEnabled
            onClicked: root.confirm()
        }
    ]
}
