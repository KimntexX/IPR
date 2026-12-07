import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQml.Models

RowLayout {
    id: root
    required property var editor
    property var sources: null
    spacing: 6
    property int currentIndex: -1
    readonly property int imageCount: folderItems.items.count
    readonly property string previousName: nameAt(currentIndex - 1)
    readonly property string nextName: nameAt(currentIndex + 1)

    // DelegateModel exposes role data without constructing image delegates or
    // loading thumbnails. Navigation therefore remains cheap with a hidden ribbon.
    DelegateModel {
        id: folderItems
        model: root.editor.imageModel
        delegate: Item { }
    }

    function nameAt(index) {
        return index >= 0 && index < imageCount
                ? folderItems.items.get(index).model.fileName : ""
    }
    function synchronize() {
        currentIndex = -1
        if (!editor.hasImage)
            return
        const name = editor.imageDetails.name
        for (let index = 0; index < imageCount; ++index) {
            const row = folderItems.items.get(index).model
            const rowName = sources && sources.active && row.fileUrl
                            ? decodeURIComponent(row.fileUrl.toString().split('/').pop()) : nameAt(index)
            if (rowName === name) {
                currentIndex = index
                return
            }
        }
    }
    function navigate(direction) {
        const target = currentIndex + direction
        if (editor.busy || currentIndex < 0 || target < 0 || target >= imageCount)
            return
        const row = folderItems.items.get(target).model
        if (sources && sources.active) sources.openPhoto(row.remoteId)
        else editor.loadImage(row.fileUrl)
    }
    onImageCountChanged: synchronize()
    Component.onCompleted: synchronize()
    Connections {
        target: root.editor
        function onImageInfoChanged() { root.synchronize() }
        function onHasImageChanged() { root.synchronize() }
        function onFolderChanged() { root.synchronize() }
    }

    Repeater {
        model: [-1, 1]
        PreferenceButton {
            id: arrow
            required property int modelData
            objectName: modelData < 0 ? "previousImageButton" : "nextImageButton"
            readonly property string targetName: modelData < 0 ? root.previousName : root.nextName
            text: modelData < 0 ? "‹" : "›"
            font.pixelSize: 22
            Layout.minimumWidth: 28
            Layout.preferredWidth: 28
            Layout.maximumWidth: 28
            Layout.minimumHeight: 28
            Layout.preferredHeight: 28
            Layout.maximumHeight: 28
            padding: 0
            leftPadding: 0
            rightPadding: 0
            topPadding: 0
            bottomPadding: 0
            enabled: !root.editor.busy && root.currentIndex >= 0 && targetName.length > 0
            hoverEnabled: true
            Accessible.name: modelData < 0 ? qsTr("Image précédente") : qsTr("Image suivante")
            Accessible.description: targetName
            HelpTip {
                text: arrow.modelData < 0 ? qsTr("Ouvre la photo précédente (%1).").arg(arrow.targetName)
                                         : qsTr("Ouvre la photo suivante (%1).").arg(arrow.targetName)
            }
            onClicked: root.navigate(modelData)
            contentItem: ChevronIcon {
                objectName: arrow.modelData < 0 ? "previousImageChevron" : "nextImageChevron"
                direction: arrow.modelData < 0 ? "left" : "right"
                strokeColor: arrow.palette.buttonText
                opacity: arrow.enabled ? 1 : 0.4
            }
            background: Rectangle {
                radius: 4
                color: arrow.hovered ? arrow.palette.mid : arrow.palette.button
                border.color: arrow.palette.mid
            }
        }
    }
}
