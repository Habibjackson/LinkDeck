pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C
import QtQuick.Templates as T

FocusScope {
    id: gallery
    objectName: "photoGallery"
    property bool loading: false
    readonly property var media: Service.selectedMedia
    readonly property int columns: Theme.photoGrid ? Math.max(2, Math.floor(list.width / 166)) : 1
    property string cursor: ""
    readonly property int position: media.findIndex(item => key(item) === cursor)
    readonly property var current: media[position] || ({})
    property bool selecting: false
    property var chosen: []
    property var pending: []
    property var rejected: []
    property int requested: 0
    property string feedback: ""
    readonly property bool busy: pending.length > 0
    readonly property var selection: media.filter(item => chosen.includes(key(item)) && eligible(item))
    readonly property var rows: {
        const result = [];
        for (let i = 0; i < media.length;) {
            const first = media[i];
            let count = 1;
            while (count < columns && i + count < media.length && media[i + count].captureDate === first.captureDate)
                ++count;
            result.push({id: result.length, start: i, count, heading: i === 0 || first.captureDate !== media[i - 1].captureDate});
            i += count;
        }
        return result;
    }
    function key(item: var): string {
        return JSON.stringify([item.deviceId, item.id]);
    }
    function eligible(item: var): bool {
        return !["queued", "processing", "completed"].includes(item.importState);
    }
    function dateLabel(value: string): string {
        const day = new Date(value + "T12:00:00");
        return isNaN(day.getTime()) ? qsTr("Date unknown") : day.toLocaleDateString(Qt.locale(), "dddd, d MMMM yyyy");
    }
    function scrollToTop(): void {
        list.forceLayout();
        list.positionViewAtBeginning();
    }
    readonly property int cursorRow: rows.findIndex(entry => position >= entry.start && position < entry.start + entry.count)
    function reveal(): void {
        list.forceLayout();
        const row = cursorRow;
        if (row >= 0)
            list.positionViewAtIndex(row, ListView.Contain);
    }
    function move(step: int): void {
        if (!media.length)
            return;
        const index = position < 0 ? 0 : Math.max(0, Math.min(position + step, media.length - 1));
        cursor = key(media[index]);
        reveal();
    }
    function moveRow(direction: int): void {
        const row = cursorRow;
        if (row < 0) {
            move(0);
            return;
        }
        const next = rows[row + direction];
        if (next) {
            const column = Math.min(position - rows[row].start, next.count - 1);
            move(next.start + column - position);
        }
    }
    function toggle(item: var): void {
        if (busy || !eligible(item))
            return;
        selecting = true;
        feedback = "";
        const id = key(item);
        if (!chosen.includes(id) && selection.filter(other => other.deviceId === item.deviceId).length >= 20) {
            feedback = qsTr("Select up to 20 originals per phone in one batch.");
            return;
        }
        chosen = chosen.includes(id) ? chosen.filter(value => value !== id) : chosen.concat(id);
    }
    function preview(item: var): void {
        cursor = key(item);
        viewer.showFullScreen();
        viewer.requestActivate();
        previewControls.forceActiveFocus();
    }
    function download(entries: var): void {
        if (!Service.available || busy || !entries.length)
            return;
        requested = entries.length;
        rejected = [];
        feedback = "";
        pending = entries.map(item => key(item));
        for (const entry of entries)
            Service.queueSelectedMediaImport(String(entry.deviceId), String(entry.id));
    }
    Connections {
        target: Service
        function onPhotoImportRequested(deviceId: string, assetId: string, accepted: bool): void {
            const id = gallery.key({deviceId, id: assetId});
            if (!gallery.pending.includes(id))
                return;
            if (!accepted)
                gallery.rejected = gallery.rejected.concat(id);
            gallery.pending = gallery.pending.filter(value => value !== id);
            if (gallery.busy)
                return;
            gallery.chosen = gallery.rejected;
            gallery.selecting = gallery.rejected.length > 0;
            gallery.feedback = gallery.selecting
                ? qsTr("%1 of %2 queued. Check phone access or wait for queue space, then retry.").arg(gallery.requested - gallery.rejected.length).arg(gallery.requested)
                : qsTr("Queued for download · %1").arg(gallery.requested);
        }
    }
    onMediaChanged: {
        if (!busy)
            chosen = selection.map(item => key(item));
        if (viewer.visible && position < 0)
            viewer.close();
    }
    onVisibleChanged: {
        if (!visible)
            viewer.close();
    }
    onColumnsChanged: Qt.callLater(restorePosition)
    function restorePosition(): void {
        list.forceLayout();
        const row = cursorRow;
        if (row < 0 || (row === 1 && !Theme.photoGrid && !rows[row].heading))
            scrollToTop();
        else
            list.positionViewAtIndex(row, ListView.Beginning);
    }
    SnapshotListModel {
        id: strips
        items: gallery.rows
    }
    Timer {
        interval: 6000
        running: gallery.feedback !== "" && !gallery.selecting
        onTriggered: gallery.feedback = ""
    }
    component Label: Text {
        font.family: Theme.fontFamily
        font.pixelSize: 14
        textFormat: Text.PlainText
        color: Theme.text
        elide: Text.ElideRight
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 10
        RowLayout {
            spacing: 4
            Label {
                Layout.fillWidth: true
                text: gallery.selecting ? qsTr("%1 selected").arg(gallery.selection.length) : qsTr("Photos")
                font.pixelSize: gallery.selecting ? 19 : 26
                font.weight: Font.DemiBold
            }
            NavButton {
                objectName: "photoDownload"
                visible: gallery.selecting
                current: true
                label: qsTr("Download")
                symbol: "download"
                enabled: !gallery.busy && gallery.selection.length > 0 && Service.available
                onClicked: gallery.download(gallery.selection)
            }
            NavButton {
                objectName: "photoSelect"
                label: gallery.selecting ? qsTr("Cancel") : qsTr("Select")
                symbol: gallery.selecting ? "close" : "check"
                enabled: !gallery.busy && (gallery.selecting || gallery.media.length > 0)
                onClicked: {
                    gallery.chosen = [];
                    gallery.feedback = "";
                    gallery.selecting = !gallery.selecting;
                    list.forceActiveFocus();
                }
            }
            IconButton {
                visible: !gallery.selecting
                label: qsTr("Sync photos")
                iconName: "refresh"
                enabled: Service.available && Service.deviceInfo.some(phone => phone.online)
                onClicked: {
                    const phone = Service.deviceInfo.find(entry => entry.online);
                    if (phone)
                        Service.syncPhone(String(phone.id));
                    Service.refreshSelectedMedia();
                }
            }
            IconButton {
                objectName: "photoListMode"
                label: qsTr("List view")
                iconName: "list"
                selected: !Theme.photoGrid
                onClicked: Theme.photoGrid = false
            }
            IconButton {
                objectName: "photoGridMode"
                label: qsTr("Grid view")
                iconName: "grid"
                selected: Theme.photoGrid
                onClicked: Theme.photoGrid = true
            }
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: gallery.rejected.length && gallery.feedback ? Theme.warning : Theme.secondaryText
            text: gallery.busy ? qsTr("Requesting originals…") : gallery.feedback
                || (gallery.selecting ? qsTr("Originals will be saved in Pictures/LinkDeck by capture date.")
                : qsTr("On your phone · %1 loaded").arg(gallery.media.length))
        }
        ListView {
            id: list
            objectName: "photoGrid"
            Layout.fillWidth: true
            Layout.fillHeight: true
            activeFocusOnTab: true
            keyNavigationEnabled: false
            clip: true
            spacing: 8
            reuseItems: true
            C.ScrollBar.vertical: C.ScrollBar {}
            model: gallery.visible ? strips : null
            Keys.onLeftPressed: gallery.move(-1)
            Keys.onRightPressed: gallery.move(1)
            Keys.onUpPressed: gallery.moveRow(-1)
            Keys.onDownPressed: gallery.moveRow(1)
            Keys.onSpacePressed: {
                if (gallery.position < 0)
                    gallery.move(0);
                if (gallery.position >= 0)
                    gallery.toggle(gallery.current);
            }
            Keys.onReturnPressed: if (gallery.position >= 0) gallery.preview(gallery.current)
            Keys.onEnterPressed: if (gallery.position >= 0) gallery.preview(gallery.current)
            Keys.onEscapePressed: if (!gallery.busy) {
                gallery.selecting = false;
                gallery.chosen = [];
                gallery.feedback = "";
            }
            Label {
                anchors.centerIn: parent
                visible: !gallery.media.length
                width: parent.width - 24
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                color: Theme.secondaryText
                text: gallery.loading ? qsTr("Loading phone photos…") : qsTr("Allow photo access in LinkDeck on your phone to see photos here.")
            }
            delegate: Column {
                id: strip
                required property var modelData
                width: list.width - 10
                Label {
                    objectName: "captureDay" + strip.modelData.start
                    visible: strip.modelData.heading
                    height: 42
                    verticalAlignment: Text.AlignVCenter
                    text: gallery.dateLabel(String(gallery.media[strip.modelData.start]?.captureDate || ""))
                    font.weight: Font.DemiBold
                    font.pixelSize: 16
                }
                Row {
                    spacing: 8
                    Repeater {
                        model: strip.modelData.count
                        delegate: T.AbstractButton {
                            id: tile
                            required property int index
                            readonly property int offset: strip.modelData.start + index
                            readonly property var entry: gallery.media[offset] || ({})
                            readonly property string identity: gallery.key(entry)
                            readonly property bool marked: gallery.chosen.includes(identity)
                            readonly property bool available: gallery.eligible(entry)
                            objectName: "photoTile" + offset
                            width: (strip.width + 8) / gallery.columns - 8
                            height: Theme.photoGrid ? width : 76
                            padding: 3
                            hoverEnabled: true
                            activeFocusOnTab: false
                            Accessible.name: String(entry.fileName || "")
                            Accessible.selected: marked
                            onClicked: {
                                if (gallery.selecting && !available)
                                    return;
                                list.forceActiveFocus();
                                gallery.cursor = identity;
                                if (gallery.selecting)
                                    gallery.toggle(entry);
                                else
                                    gallery.preview(entry);
                            }
                            background: Rectangle {
                                radius: Theme.radius
                                color: tile.marked ? Theme.accentSoft : tile.hovered ? Theme.rowHover : Theme.contentSurface
                                border.width: tile.marked || (list.activeFocus && tile.identity === gallery.cursor) ? 3 : 0
                                border.color: Theme.accent
                            }
                            contentItem: RowLayout {
                                spacing: 12
                                Rectangle {
                                    Layout.fillHeight: true
                                    Layout.fillWidth: Theme.photoGrid
                                    Layout.preferredWidth: 76
                                    color: Theme.surfaceRaised
                                    clip: true
                                    Image {
                                        id: thumbnail
                                        anchors.fill: parent
                                        source: String(tile.entry.thumbnailUrl || "")
                                        sourceSize: Qt.size(420, 420)
                                        fillMode: Image.PreserveAspectCrop
                                        asynchronous: true
                                    }
                                    LineIcon {
                                        anchors.centerIn: parent
                                        visible: thumbnail.status !== Image.Ready
                                        name: "photos"
                                    }
                                    Rectangle {
                                        visible: Theme.photoGrid && (tile.hovered || (list.activeFocus && gallery.cursor === tile.identity))
                                        anchors.bottom: parent.bottom
                                        width: parent.width
                                        height: 34
                                        color: Theme.photoCaption
                                        Label {
                                            anchors.fill: parent
                                            anchors.margins: 8
                                            color: "white"
                                            text: String(tile.entry.fileName || "")
                                            font.pixelSize: 12
                                        }
                                    }
                                }
                                ColumnLayout {
                                    visible: !Theme.photoGrid
                                    Layout.fillWidth: true
                                    Layout.rightMargin: 48
                                    Label {
                                        Layout.fillWidth: true
                                        text: String(tile.entry.fileName || "")
                                        font.weight: Font.DemiBold
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        text: [tile.entry.deviceName, Theme.fileSize(tile.entry.size || 0)].filter(Boolean).join(" · ")
                                        color: Theme.secondaryText
                                    }
                                }
                            }
                            Rectangle {
                                visible: gallery.selecting || !tile.available
                                anchors.right: parent.right
                                anchors.top: parent.top
                                anchors.margins: 10
                                width: 26
                                height: 26
                                radius: 13
                                color: tile.marked ? Theme.accent : Theme.surface
                                border.color: tile.marked ? Theme.accent : Theme.outline
                                LineIcon {
                                    anchors.centerIn: parent
                                    width: 16
                                    height: 16
                                    visible: tile.marked || !tile.available
                                    name: tile.entry.importState === "completed" || tile.marked ? "check" : "download"
                                    color: tile.marked ? Theme.accentText : Theme.secondaryText
                                }
                            }
                        }
                    }
                }
            }
        }
        NavButton {
            visible: Service.selectedMediaHasMore
            Layout.alignment: Qt.AlignHCenter
            objectName: "loadMorePhotos"
            label: qsTr("Load more")
            symbol: "download"
            onClicked: Service.loadMoreSelectedMedia()
        }
    }

    Window {
        id: viewer
        objectName: "photoViewer"
        title: qsTr("Photo preview")
        modality: Qt.WindowModal
        color: Theme.canvas
        readonly property var original: visible ? Service.photos.find(item => item.isImage && gallery.key(item) === gallery.cursor) : null
        readonly property string sourceUrl: String(original?.previewUrl || gallery.current.previewUrl || gallery.current.thumbnailUrl || "")
        readonly property bool waiting: ["queued", "processing"].includes(gallery.current.previewState)
        property string previewKey: ""
        onActiveChanged: if (active) previewControls.forceActiveFocus()
        onVisibleChanged: if (!visible) {
            previewKey = "";
            gallery.reveal();
            list.forceActiveFocus();
            // A hidden modal viewer can otherwise retain keyboard activation.
            Qt.callLater(function () {
                const owner = gallery.Window.window;
                if (!viewer.visible && owner?.visible && owner.visibility !== Window.Minimized)
                    owner.requestActivate();
            });
        }
        ColumnLayout {
            id: previewControls
            anchors.fill: parent
            anchors.margins: 20
            spacing: 12
            focus: true
            Keys.onLeftPressed: gallery.move(-1)
            Keys.onRightPressed: gallery.move(1)
            Keys.onEscapePressed: viewer.close()
            RowLayout {
                Label {
                    Layout.fillWidth: true
                    text: String(gallery.current.fileName || "")
                    font.weight: Font.DemiBold
                    font.pixelSize: 18
                }
                Label {
                    text: qsTr("%1 of %2").arg(gallery.position + 1).arg(gallery.media.length)
                    color: Theme.secondaryText
                }
                IconButton {
                    label: qsTr("Close preview")
                    iconName: "close"
                    onClicked: viewer.close()
                }
            }
            RowLayout {
                Layout.fillHeight: true
                IconButton {
                    iconName: "forward"
                    rotation: 180
                    label: qsTr("Previous photo")
                    enabled: gallery.position > 0
                    onClicked: gallery.move(-1)
                }
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Image {
                        id: previewImage
                        anchors.fill: parent
                        source: viewer.visible ? viewer.sourceUrl : ""
                        sourceSize: Qt.size(2560, 2560)
                        asynchronous: true
                        autoTransform: true
                        cache: false
                        fillMode: Image.PreserveAspectFit
                    }
                    Label {
                        anchors.centerIn: parent
                        visible: previewImage.status === Image.Error || previewImage.status === Image.Null
                        text: qsTr("Preview unavailable")
                    }
                }
                IconButton {
                    iconName: "forward"
                    label: qsTr("Next photo")
                    enabled: gallery.position + 1 < gallery.media.length
                    onClicked: gallery.move(1)
                }
            }
            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: viewer.waiting ? qsTr("Waiting for the phone to send a preview…")
                    : viewer.previewKey === gallery.cursor && Service.photoPreviewStatus ? Service.photoPreviewStatus
                    : gallery.current.previewState === "failed" ? qsTr("Preview unavailable. Try again when connected.")
                    : [gallery.current.deviceName, gallery.current.captureDate, Theme.fileSize(gallery.current.size || 0)].filter(Boolean).join(" · ")
                color: Theme.secondaryText
            }
            RowLayout {
                Layout.alignment: Qt.AlignHCenter
                NavButton {
                    visible: !viewer.original && !gallery.current.previewUrl && !gallery.current.isVideo && gallery.current.size <= 67108864
                    objectName: "fullQuality"
                    label: qsTr("Full quality")
                    symbol: "maximize"
                    enabled: Service.available && !viewer.waiting
                    onClicked: {
                        viewer.previewKey = gallery.cursor;
                        Service.queueSelectedMediaPreview(gallery.current.deviceId, gallery.current.id);
                    }
                }
                NavButton {
                    label: qsTr("Open original")
                    symbol: "outgoing"
                    enabled: Service.available
                    onClicked: {
                        Service.openPhonePhoto(gallery.current.deviceId, gallery.current.id);
                        viewer.close();
                    }
                }
                NavButton {
                    visible: !gallery.selecting
                    label: gallery.current.importState === "completed" ? qsTr("Downloaded")
                        : gallery.eligible(gallery.current) ? qsTr("Download") : qsTr("Queued")
                    current: true
                    symbol: "download"
                    enabled: Service.available && !gallery.busy && gallery.eligible(gallery.current)
                    onClicked: {
                        gallery.download([gallery.current]);
                        viewer.close();
                    }
                }
            }
        }
    }
}
