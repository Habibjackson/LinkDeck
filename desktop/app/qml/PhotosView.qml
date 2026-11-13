pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

Item {
    id: gallery
    property bool detailMode: false
    property bool loading: false
    property bool importsOpen: false
    property var selectedAsset: null
    property string previewUrl: ""
    property string previewName: ""
    property string previewDeviceId: ""
    property string previewAssetId: ""
    property string previewState: ""
    property string previewError: ""
    onPreviewNameChanged: {
        if (previewName !== "") {
            if (Theme.reducedMotion) {
                previewEntrance.stop()
                previewPanel.opacity = 1
                previewPanel.scale = 1
            } else {
                previewEntrance.restart()
            }
        }
    }
    ParallelAnimation {
        id: previewEntrance
        NumberAnimation { target: previewPanel; property: "opacity"; from: 0; to: 1; duration: Theme.motionNormal }
        NumberAnimation {
            target: previewPanel
            property: "scale"
            from: 0.97
            to: 1
            duration: Theme.motionSlow
            easing.type: Easing.OutCubic
        }
    }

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
            visible: !gallery.detailMode
            Layout.fillWidth: true
            Text {
                Layout.fillWidth: true
                text: qsTr("Photos on your phone")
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
            visible: !gallery.detailMode
            text: qsTr("Allow all or selected photos in the Android app. This page shows the photos Android lets LinkDeck read. Originals stay on your phone until you import them.")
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
            text: gallery.loading ? qsTr("Loading phone photos…")
                : qsTr("No phone photos are available yet. Allow photo access in the Android app.")
            color: Theme.mutedText
        }
        Item {
            visible: gallery.detailMode && !gallery.importsOpen
                && gallery.selectedAsset !== null
            Layout.fillWidth: true
            Layout.fillHeight: true

            ColumnLayout {
                anchors.fill: parent
                spacing: Theme.space2
                RowLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: 0
                    spacing: Theme.space2
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 4
                        Text {
                            Layout.fillWidth: true
                            text: gallery.selectedAsset
                                ? String(gallery.selectedAsset.fileName || "") : ""
                            textFormat: Text.PlainText
                            color: Theme.text
                            font.family: Theme.fontFamily
                            font.pointSize: 22
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                        }
                        Text {
                            text: gallery.selectedAsset
                                ? qsTr("%1 · %2").arg(String(gallery.selectedAsset.captureDate || ""))
                                    .arg(Theme.fileSize(gallery.selectedAsset.size)) : ""
                            textFormat: Text.PlainText
                            color: Theme.secondaryText
                            font.pointSize: 10
                        }
                    }
                    NavButton {
                        compact: gallery.width < 480
                        label: qsTr("Imported media")
                        symbol: "▧"
                        onClicked: gallery.importsOpen = true
                    }
                }
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 1
                    color: Theme.divider
                    Accessible.ignored: true
                }
                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: 7
                    color: "transparent"
                    Accessible.ignored: true
                    Image {
                        id: detailThumbnail
                        anchors.fill: parent
                        anchors.margins: Theme.space3
                        source: gallery.selectedAsset
                            ? String(gallery.selectedAsset.thumbnailUrl || "") : ""
                        sourceSize.width: 640
                        sourceSize.height: 640
                        asynchronous: true
                        fillMode: Image.PreserveAspectFit
                        opacity: status === Image.Ready ? 1 : 0
                        Behavior on opacity { NumberAnimation { duration: Theme.motionNormal } }
                    }
                    Column {
                        visible: detailThumbnail.status === Image.Error
                            || detailThumbnail.source.toString() === ""
                        anchors.centerIn: parent
                        spacing: Theme.space2
                        LineIcon {
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: 40
                            height: 40
                            name: "photos"
                            color: Theme.mutedText
                        }
                        Text {
                            text: qsTr("Preview unavailable")
                            color: Theme.secondaryText
                            font.pointSize: 10
                        }
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: Theme.space1
                    Text {
                        Layout.fillWidth: true
                        text: qsTr("Original on your phone")
                        wrapMode: Text.WordWrap
                        color: Theme.secondaryText
                        font.pointSize: 10
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.space1
                        Item { Layout.fillWidth: true }
                        NavButton {
                            visible: !!gallery.selectedAsset
                                && !gallery.selectedAsset.isVideo
                            label: qsTr("Preview original")
                            symbol: "↗"
                            onClicked: {
                                gallery.previewUrl = ""
                                gallery.previewName = String(gallery.selectedAsset.fileName)
                                gallery.previewDeviceId = String(gallery.selectedAsset.deviceId)
                                gallery.previewAssetId = String(gallery.selectedAsset.id)
                                gallery.previewState = "queued"
                                gallery.previewError = ""
                                Service.queueSelectedMediaPreview(
                                    gallery.previewDeviceId, gallery.previewAssetId)
                            }
                        }
                        NavButton {
                            visible: !!gallery.selectedAsset
                                && gallery.selectedAsset.importState !== "queued"
                                && gallery.selectedAsset.importState !== "processing"
                                && gallery.selectedAsset.importState !== "completed"
                            label: qsTr("Import original")
                            symbol: "↓"
                            current: true
                            onClicked: Service.queueSelectedMediaImport(
                                String(gallery.selectedAsset.deviceId),
                                String(gallery.selectedAsset.id))
                        }
                        Text {
                            visible: !!gallery.selectedAsset
                                && (gallery.selectedAsset.importState === "queued"
                                    || gallery.selectedAsset.importState === "processing"
                                    || gallery.selectedAsset.importState === "completed")
                            text: gallery.selectedAsset
                                && gallery.selectedAsset.importState === "completed"
                                ? qsTr("Imported") : qsTr("Import in progress")
                            color: Theme.accent
                        }
                    }
                }
            }
        }
        ListView {
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(228, contentHeight)
            visible: !gallery.detailMode && Service.selectedMedia.length > 0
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
                Accessible.name: qsTr("%1 on %2")
                    .arg(String(modelData.fileName))
                    .arg(String(modelData.deviceName))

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
                            text: qsTr("%1 · %2 bytes · %3")
                                .arg(String(selectedDelegate.modelData.deviceName))
                                .arg(String(selectedDelegate.modelData.size))
                                .arg(String(selectedDelegate.modelData.captureDate))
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
            visible: !gallery.detailMode && Service.selectedMediaHasMore
            label: qsTr("Load more")
            symbol: "↓"
            onClicked: Service.loadMoreSelectedMedia()
        }

        RowLayout {
            visible: !gallery.detailMode || gallery.importsOpen
            Layout.fillWidth: true
            Text {
                Layout.fillWidth: true
                text: qsTr("Imported photos and videos")
                color: Theme.text
                font.family: Theme.fontFamily
                font.pointSize: 17
                font.weight: Font.DemiBold
            }
            NavButton {
                visible: gallery.detailMode
                label: qsTr("Back to phone")
                symbol: "←"
                onClicked: gallery.importsOpen = false
            }
        }
        Text {
            Layout.fillWidth: true
            visible: !gallery.detailMode || gallery.importsOpen
            text: qsTr("Request an original above or share it from Android. Imports are saved under Pictures/LinkDeck by capture date when available.")
            color: Theme.secondaryText
            wrapMode: Text.WordWrap
            textFormat: Text.PlainText
        }
        Text {
            visible: (!gallery.detailMode || gallery.importsOpen)
                && Service.photos.length === 0
            Layout.fillWidth: true
            text: qsTr("No media imported yet. Request an original above, or share a photo from Android to your PC.")
            color: Theme.mutedText
            wrapMode: Text.WordWrap
        }
        ListView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: (!gallery.detailMode || gallery.importsOpen)
                && Service.photos.length > 0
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
        id: previewPanel
        anchors.fill: parent
        visible: gallery.previewName !== ""
        z: 5
        color: Theme.contentSurface
        border.color: Theme.glassBorder
        radius: Theme.panelRadius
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
