pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

Item {
    id: gallery
    property string previewUrl: ""
    property string previewName: ""
    property string previewDeviceId: ""
    property string previewAssetId: ""
    property string previewState: ""
    property string previewError: ""

    function syncSelectedPreview() {
        if (gallery.previewAssetId === "")
            return
        if (Service.photoPreviewStatus !== "") {
            gallery.previewState = "failed"
            gallery.previewError = Service.photoPreviewStatus
            return
        }
        for (const item of Service.selectedMedia) {
            if (String(item.deviceId) !== gallery.previewDeviceId
                || String(item.id) !== gallery.previewAssetId)
                continue
            gallery.previewState = String(item.previewState || "queued")
            gallery.previewError = String(item.previewError || "")
            gallery.previewUrl = String(item.previewUrl || "")
            return
        }
        gallery.previewUrl = ""
        gallery.previewState = "failed"
        gallery.previewError = qsTr("Selection is no longer available")
    }

    Connections {
        target: Service
        function onSelectedMediaChanged() { gallery.syncSelectedPreview() }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: Theme.space2

        RowLayout {
            Layout.fillWidth: true
            Text {
                Layout.fillWidth: true
                text: qsTr("Selected phone media")
                color: Theme.text
                font.family: Theme.fontFamily
                font.pointSize: 17
                font.weight: Font.DemiBold
            }
            NavButton {
                label: qsTr("Refresh")
                symbol: "↻"
                onClicked: Service.refreshSelectedMedia()
            }
            NavButton {
                label: qsTr("Clear desktop catalog")
                symbol: "×"
                onClicked: Service.clearSelectedMedia()
            }
        }
        Text {
            Layout.fillWidth: true
            text: qsTr("Choose photos for browsing in the Android app. Only selected items and small previews appear here; originals stay on the phone until you import them.")
            color: Theme.secondaryText
            wrapMode: Text.WordWrap
            textFormat: Text.PlainText
        }
        Text {
            Layout.fillWidth: true
            visible: Service.photoImportStatus !== ""
            text: Service.photoImportStatus
            color: Theme.secondaryText
            wrapMode: Text.WordWrap
        }
        Text {
            visible: Service.selectedMedia.length === 0
            Layout.fillWidth: true
            text: qsTr("No phone media selected for browsing yet.")
            color: Theme.mutedText
        }
        ListView {
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(228, contentHeight)
            visible: Service.selectedMedia.length > 0
            model: Service.selectedMedia
            spacing: Theme.space1
            clip: true
            reuseItems: true
            delegate: Rectangle {
                id: selectedDelegate
                required property var modelData
                width: ListView.view.width
                height: 72
                radius: Theme.radius
                color: Theme.surfaceRaised
                Accessible.name: qsTr("%1 on %2").arg(
                    String(modelData.fileName), String(modelData.deviceName))

                RowLayout {
                    anchors.fill: parent
                    anchors.margins: Theme.space1
                    spacing: Theme.space2
                    Rectangle {
                        Layout.preferredWidth: 72
                        Layout.fillHeight: true
                        radius: 6
                        color: Theme.surface
                        clip: true
                        Image {
                            anchors.fill: parent
                            source: String(selectedDelegate.modelData.thumbnailUrl || "")
                            sourceSize.width: 160
                            sourceSize.height: 160
                            asynchronous: true
                            fillMode: Image.PreserveAspectCrop
                        }
                        Text {
                            anchors.centerIn: parent
                            visible: !selectedDelegate.modelData.thumbnailUrl
                            text: selectedDelegate.modelData.isVideo ? qsTr("VIDEO")
                                : qsTr("PHOTO")
                            color: Theme.accent
                            font.pointSize: 8
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        Text {
                            Layout.fillWidth: true
                            text: String(selectedDelegate.modelData.fileName)
                            textFormat: Text.PlainText
                            color: Theme.text
                            elide: Text.ElideRight
                            font.weight: Font.DemiBold
                        }
                        Text {
                            text: qsTr("%1 · %2 bytes · %3").arg(
                                String(selectedDelegate.modelData.deviceName),
                                String(selectedDelegate.modelData.size),
                                String(selectedDelegate.modelData.captureDate))
                            textFormat: Text.PlainText
                            color: Theme.secondaryText
                            font.pointSize: 8
                        }
                        Text {
                            visible: selectedDelegate.modelData.importState === "failed"
                            text: qsTr("Import failed. Check Transfers, then retry.")
                            color: Theme.secondaryText
                            font.pointSize: 8
                        }
                    }
                    NavButton {
                        visible: !selectedDelegate.modelData.isVideo
                        label: qsTr("Preview original")
                        symbol: "↗"
                        onClicked: {
                            gallery.previewUrl = ""
                            gallery.previewName = String(selectedDelegate.modelData.fileName)
                            gallery.previewDeviceId = String(selectedDelegate.modelData.deviceId)
                            gallery.previewAssetId = String(selectedDelegate.modelData.id)
                            gallery.previewState = "queued"
                            gallery.previewError = ""
                            Service.queueSelectedMediaPreview(
                                gallery.previewDeviceId, gallery.previewAssetId)
                        }
                    }
                    NavButton {
                        visible: selectedDelegate.modelData.importState !== "queued"
                            && selectedDelegate.modelData.importState !== "processing"
                            && selectedDelegate.modelData.importState !== "completed"
                        label: qsTr("Import original")
                        symbol: "↓"
                        onClicked: Service.queueSelectedMediaImport(
                            String(selectedDelegate.modelData.deviceId),
                            String(selectedDelegate.modelData.id))
                    }
                    Text {
                        visible: selectedDelegate.modelData.importState === "queued"
                            || selectedDelegate.modelData.importState === "processing"
                            || selectedDelegate.modelData.importState === "completed"
                        text: selectedDelegate.modelData.importState === "queued"
                            ? qsTr("Waiting on phone")
                            : selectedDelegate.modelData.importState === "processing"
                                ? qsTr("Importing") : qsTr("Imported")
                        color: Theme.secondaryText
                    }
                }
            }
        }
        NavButton {
            visible: Service.selectedMediaHasMore
            label: qsTr("Load more")
            symbol: "↓"
            onClicked: Service.loadMoreSelectedMedia()
        }

        Text {
            text: qsTr("Imported photos and videos")
            color: Theme.text
            font.family: Theme.fontFamily
            font.pointSize: 17
            font.weight: Font.DemiBold
        }
        Text {
            Layout.fillWidth: true
            text: qsTr("Choose media in the Android app, or request an original above. Imports are saved under Pictures/LinkDeck by capture date when available.")
            color: Theme.secondaryText
            wrapMode: Text.WordWrap
            textFormat: Text.PlainText
        }
        Text {
            visible: Service.photos.length === 0
            Layout.fillWidth: true
            text: qsTr("No media imported yet. Open LinkDeck on your phone and choose photos or videos to import.")
            color: Theme.mutedText
            wrapMode: Text.WordWrap
        }
        ListView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: Service.photos.length > 0
            model: Service.photos
            spacing: Theme.space1
            clip: true
            reuseItems: true
            delegate: Rectangle {
                id: mediaDelegate
                required property var modelData
                width: ListView.view.width
                height: 104
                radius: Theme.radius
                color: Theme.surfaceRaised
                Accessible.name: String(modelData.fileName) + ", "
                    + String(modelData.deviceName)

                RowLayout {
                    anchors.fill: parent
                    anchors.margins: Theme.space1
                    spacing: Theme.space2
                    Rectangle {
                        Layout.preferredWidth: 118
                        Layout.preferredHeight: 86
                        radius: 8
                        color: Theme.surface
                        clip: true
                        Image {
                            anchors.fill: parent
                            visible: Boolean(mediaDelegate.modelData.isImage)
                            source: visible ? String(mediaDelegate.modelData.previewUrl) : ""
                            sourceSize.width: 160
                            sourceSize.height: 120
                            asynchronous: true
                            fillMode: Image.PreserveAspectCrop
                        }
                        Text {
                            anchors.centerIn: parent
                            visible: !mediaDelegate.modelData.isImage
                            text: mediaDelegate.modelData.isVideo ? qsTr("VIDEO")
                                : qsTr("FILE")
                            color: Theme.accent
                            font.pointSize: 9
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        Text {
                            Layout.fillWidth: true
                            text: String(mediaDelegate.modelData.fileName)
                            textFormat: Text.PlainText
                            color: Theme.text
                            elide: Text.ElideRight
                            font.pointSize: 11
                            font.weight: Font.DemiBold
                        }
                        Text {
                            text: String(mediaDelegate.modelData.deviceName)
                            textFormat: Text.PlainText
                            color: Theme.secondaryText
                            font.pointSize: 9
                        }
                        Text {
                            text: qsTr("Imported %1").arg(
                                String(mediaDelegate.modelData.importedAt))
                            color: Theme.mutedText
                            font.pointSize: 8
                        }
                    }
                    NavButton {
                        visible: Boolean(mediaDelegate.modelData.isImage)
                        label: qsTr("Preview")
                        symbol: "↗"
                        onClicked: {
                            gallery.previewDeviceId = ""
                            gallery.previewAssetId = ""
                            gallery.previewState = ""
                            gallery.previewError = ""
                            gallery.previewUrl = String(mediaDelegate.modelData.previewUrl)
                            gallery.previewName = String(mediaDelegate.modelData.fileName)
                        }
                    }
                }
            }
        }
    }

    Rectangle {
        anchors.fill: parent
        visible: gallery.previewName !== ""
        z: 5
        color: Theme.canvas
        border.color: Theme.outline
        radius: Theme.radius
        Accessible.role: Accessible.Dialog
        Accessible.name: qsTr("Photo preview")

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: Theme.space2
            spacing: Theme.space2
            RowLayout {
                Layout.fillWidth: true
                Text {
                    Layout.fillWidth: true
                    text: gallery.previewName
                    textFormat: Text.PlainText
                    color: Theme.text
                    elide: Text.ElideRight
                    font.pointSize: 12
                }
                NavButton {
                    label: qsTr("Close")
                    symbol: "×"
                    onClicked: {
                        gallery.previewUrl = ""
                        gallery.previewName = ""
                        gallery.previewDeviceId = ""
                        gallery.previewAssetId = ""
                        gallery.previewState = ""
                        gallery.previewError = ""
                    }
                }
            }
            Text {
                Layout.fillWidth: true
                visible: gallery.previewAssetId !== "" && gallery.previewUrl === ""
                text: gallery.previewState === "failed"
                    ? qsTr("Preview failed: %1").arg(gallery.previewError)
                    : qsTr("Waiting for the phone to send the preview…")
                color: Theme.secondaryText
                wrapMode: Text.WordWrap
            }
            Image {
                id: previewImage
                Layout.fillWidth: true
                Layout.fillHeight: true
                visible: gallery.previewUrl !== ""
                source: gallery.previewUrl
                sourceSize.width: 1600
                sourceSize.height: 1200
                asynchronous: true
                cache: false
                fillMode: Image.PreserveAspectFit
            }
            Text {
                Layout.fillWidth: true
                visible: previewImage.status === Image.Error
                text: qsTr("This image could not be displayed.")
                color: Theme.secondaryText
            }
        }
    }
}
