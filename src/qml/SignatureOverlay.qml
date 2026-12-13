import QtQuick

// A signature drawn over an image, as the export writes it (PhotoSignature::draw): the font
// size and the margin are fractions of the image's shorter side, the place one of nine anchors.
// `style` holds the values of PhotoSignature::toVariant.
Item {
    id: root
    objectName: "signatureOverlay"
    property var style: ({})
    // The image's rectangle in this item.
    property real imageX: 0
    property real imageY: 0
    property real imageWidth: width
    property real imageHeight: height

    readonly property real shorterSide: Math.max(0, Math.min(imageWidth, imageHeight))
    readonly property real fontPixels: shorterSide * Number(style.size || 3) / 100
    readonly property real marginPixels: shorterSide * Number(style.margin === undefined ? 2 : style.margin) / 100
    readonly property int anchorIndex: Math.max(0, Math.min(8, Number(style.anchor === undefined ? 8 : style.anchor)))
    readonly property string text: String(style.text || "")
    readonly property bool drawable: text.trim().length > 0 && fontPixels >= 1

    visible: drawable
    clip: true

    Item {
        id: area
        x: root.imageX + root.marginPixels
        y: root.imageY + root.marginPixels
        width: Math.max(0, root.imageWidth - 2 * root.marginPixels)
        height: Math.max(0, root.imageHeight - 2 * root.marginPixels)
        opacity: Number(root.style.opacity || 80) / 100

        component SignatureText: Text {
            anchors.fill: parent
            text: root.text
            textFormat: Text.PlainText
            wrapMode: Text.NoWrap
            font.family: root.style.font ? String(root.style.font) : Qt.application.font.family
            font.pixelSize: Math.max(1, Math.round(root.fontPixels))
            font.bold: Boolean(root.style.bold)
            font.italic: Boolean(root.style.italic)
            horizontalAlignment: [Text.AlignLeft, Text.AlignHCenter, Text.AlignRight][root.anchorIndex % 3]
            verticalAlignment: [Text.AlignTop, Text.AlignVCenter, Text.AlignBottom][Math.floor(root.anchorIndex / 3)]
        }

        SignatureText {
            objectName: "signatureShadow"
            visible: root.style.shadow !== false
            color: "black"
            opacity: 0.6
            anchors.leftMargin: offset
            anchors.topMargin: offset
            anchors.rightMargin: -offset
            anchors.bottomMargin: -offset
            readonly property real offset: Math.max(1, root.fontPixels * 0.06)
        }
        SignatureText {
            objectName: "signatureText"
            color: root.style.color || "white"
        }
    }
}
