pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

ColumnLayout {
    id: pane
    signal fileRequested()
    signal retryRequested(string fileId, string deviceId, string fileName)
    property int filter: 0
    property bool clearing: false
    spacing: 8

    // A queued file also has a history record. Prefer live counters until
    // Android acknowledges the save, even for files older than the history limit.
    readonly property var rows: {
        const queued = Service.outgoingFiles.map(file => Object.assign({}, file, {
            direction: "outgoing", state: file.sentBytes >= 0 ? "sending" : "queued"
        }));
        const ids = new Set(queued.map(file => file.id));
        const records = Service.transfers.filter(file => !ids.has(file.id) && file.state !== "queued");
        return records.filter(file => file.state === "awaiting_approval")
            .concat(records.filter(file => file.state === "receiving"),
                    queued.filter(file => file.state === "sending"),
                    queued.filter(file => file.state === "queued"),
                    records.filter(file => !pane.active(file)));
    }
    readonly property int activeCount: rows.filter(file => pane.active(file)).length
    readonly property var results: {
        const term = search.text.trim().toLocaleLowerCase();
        return rows.filter(file => (filter === 0 || pane.active(file) === (filter === 1))
            && [file.fileName, file.deviceName, pane.status(file)].some(value =>
                String(value || "").toLocaleLowerCase().includes(term)));
    }
    function active(file: var): bool {
        return ["queued", "sending", "receiving", "awaiting_approval"].includes(file.state);
    }
    function status(file: var): string {
        switch (file.state) {
        case "queued": return qsTr("Waiting on phone")
        case "sending": return file.sentBytes >= file.size ? qsTr("Waiting for confirmation") : qsTr("Sending")
        case "receiving": return file.confirmedBytes >= file.size ? qsTr("Verifying") : qsTr("Receiving")
        case "awaiting_approval": return qsTr("Needs approval")
        case "completed": return file.direction === "outgoing" ? qsTr("Saved on phone") : qsTr("Received")
        case "declined": return file.direction === "outgoing" ? qsTr("Canceled") : qsTr("Declined")
        case "interrupted": return file.direction === "outgoing" ? qsTr("Interrupted") : qsTr("Interrupted · Retry on phone")
        case "failed":
            if (file.errorCode === "CONFLICT") return qsTr("Already imported");
            if (file.errorCode === "SIZE_LIMIT") return qsTr("Not enough space");
            if (file.errorCode === "HASH_MISMATCH") return qsTr("Failed verification");
            return qsTr("Transfer failed");
        default: return qsTr("Waiting")
        }
    }
    function estimate(seconds: real): string {
        if (seconds < 60) return qsTr("~%1 s left").arg(Math.ceil(seconds));
        if (seconds < 3600) return qsTr("~%1 min left").arg(Math.ceil(seconds / 60));
        return qsTr("~%1 h left").arg(Math.ceil(seconds / 3600));
    }
    function resetView(): void {
        search.clear();
        filter = 0;
        clearing = false;
        history.positionViewAtBeginning();
    }
    function revealTransfer(fileId: string): void {
        resetView();
        Qt.callLater(function () {
            const index = pane.results.findIndex(entry => entry.id === fileId);
            if (index >= 0) {
                history.currentIndex = index;
                history.positionViewAtIndex(index, ListView.Beginning);
            }
        });
    }
    onVisibleChanged: if (!visible) clearing = false

    component Label: Text {
        Layout.fillWidth: true
        font.family: Theme.fontFamily
        font.pixelSize: 13
        textFormat: Text.PlainText
        color: Theme.secondaryText
        elide: Text.ElideRight
    }
    RowLayout {
        C.TextField {
            id: search
            objectName: "transferSearch"
            Layout.fillWidth: true
            Layout.preferredHeight: 44
            placeholderText: qsTr("Search files, phones or status")
            Accessible.name: placeholderText
            color: Theme.text
            placeholderTextColor: Theme.secondaryText
            leftPadding: 40
            rightPadding: 44
            selectByMouse: true
            onTextChanged: history.positionViewAtBeginning()
            Keys.onEscapePressed: clear()
            background: Rectangle {
                radius: Theme.radius
                color: Theme.canvas
                border.color: search.activeFocus ? Theme.accent : Theme.outline
            }
            LineIcon {
                x: 12
                anchors.verticalCenter: parent.verticalCenter
                name: "search"
            }
            IconButton {
                visible: search.text.length > 0
                anchors.right: parent.right
                label: qsTr("Clear search")
                iconName: "close"
                onClicked: search.clear()
            }
        }
        NavButton {
            objectName: "transferSend"
            label: qsTr("Choose files")
            symbol: "+"
            current: true
            enabled: Service.available
            onClicked: pane.fileRequested()
        }
    }
    RowLayout {
        visible: !pane.clearing
        spacing: 4
        Repeater {
            model: [qsTr("All"), qsTr("Active (%1)").arg(pane.activeCount), qsTr("History")]
            delegate: C.Button {
                id: tab
                required property int index
                required property string modelData
                objectName: "transferFilter" + index
                text: modelData
                checked: pane.filter === index
                implicitHeight: 40
                horizontalPadding: 14
                contentItem: Text {
                    text: tab.text
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    color: tab.checked ? Theme.accent : Theme.secondaryText
                    font.weight: tab.checked ? Font.DemiBold : Font.Normal
                }
                background: Rectangle {
                    radius: Theme.radius
                    color: tab.checked || tab.hovered ? Theme.accentSoft : "transparent"
                    border.color: tab.visualFocus ? Theme.accent : "transparent"
                }
                onClicked: {
                    pane.filter = index;
                    history.positionViewAtBeginning();
                }
            }
        }
        Item { Layout.fillWidth: true }
        NavButton {
            visible: pane.rows.length > pane.activeCount
            label: qsTr("Clear history")
            symbol: "close"
            enabled: Service.available
            onClicked: pane.clearing = true
        }
    }
    RowLayout {
        visible: pane.clearing
        Label {
            text: qsTr("Clear all history? Files and active transfers stay.")
            wrapMode: Text.Wrap
        }
        NavButton {
            label: qsTr("Keep")
            symbol: "close"
            onClicked: pane.clearing = false
        }
        NavButton {
            label: qsTr("Clear all")
            symbol: "check"
            onClicked: {
                pane.clearing = false;
                Service.clearTransferHistory();
            }
        }
    }
    Label {
        visible: Service.fileStatus.length > 0
        text: Service.fileStatus
        color: Theme.accent
    }
    ListView {
        id: history
        objectName: "transferHistory"
        currentIndex: -1
        Layout.fillWidth: true
        Layout.fillHeight: true
        model: SnapshotListModel { items: pane.results }
        spacing: 8
        clip: true
        C.ScrollBar.vertical: C.ScrollBar {}
        Text {
            anchors.centerIn: parent
            width: parent.width - 24
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            visible: !history.count
            color: Theme.secondaryText
            text: search.text.trim() ? qsTr("No matches. Try another file or phone.")
                : pane.filter === 2 ? qsTr("No transfer history yet.")
                : pane.filter === 1 ? qsTr("No active transfers.")
                : qsTr("Drop files anywhere in LinkDeck or choose files to send.")
        }
        delegate: Rectangle {
            id: row
            required property var modelData
            readonly property var file: modelData
            readonly property bool sending: file.direction === "outgoing"
            readonly property bool moving: file.state === "sending" || file.state === "receiving"
            readonly property bool approval: file.state === "awaiting_approval"
            readonly property real done: Number((sending ? file.sentBytes : file.confirmedBytes) || 0)
            readonly property real fraction: file.size > 0 ? Math.min(1, Math.max(0, done / file.size)) : 0
            readonly property real rate: Number(file.bytesPerSecond || 0)
            width: ListView.view.width - 10
            height: moving ? 108 : 80
            radius: Theme.radius
            color: Theme.surfaceRaised
            RowLayout {
                anchors.fill: parent
                anchors.margins: 12
                spacing: 10
                LineIcon {
                    name: row.sending ? "outgoing" : "incoming"
                    color: pane.active(row.file) ? Theme.accent : Theme.secondaryText
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 5
                    Label {
                        text: String(row.file.fileName)
                        font.pixelSize: 15
                        font.weight: Font.DemiBold
                        color: Theme.text
                        elide: Text.ElideMiddle
                    }
                    Label {
                        text: [pane.status(row.file), Theme.fileSize(row.file.size || 0),
                            row.file.deviceName].filter(value => !!value).join(" · ")
                        color: row.approval ? Theme.accent : Theme.secondaryText
                    }
                    Rectangle {
                        visible: row.moving
                        Layout.fillWidth: true
                        implicitHeight: 5
                        color: Theme.outline
                        radius: 3
                        Rectangle {
                            height: parent.height
                            width: parent.width * row.fraction
                            radius: 3
                            color: Theme.accent
                        }
                    }
                    Label {
                        visible: row.moving
                        objectName: "progress-" + row.file.id
                        text: !row.moving ? "" : Math.floor(row.fraction * 100) + "% · " + Theme.fileSize(row.done)
                            + (row.rate > 0 ? " · " + Theme.fileSize(row.rate) + qsTr("/s") + " · "
                                + pane.estimate((row.file.size - row.done) / row.rate) : "")
                    }
                }
                Label {
                    Layout.fillWidth: false
                    visible: !pane.active(row.file) && !!row.file.startedAt
                    text: visible ? Theme.shortDate(Date.parse(row.file.startedAt)) : ""
                }
                NavButton {
                    objectName: "stop-" + row.file.id
                    visible: row.approval || (row.sending && pane.active(row.file))
                        || (row.moving && row.file.purpose !== "photo" && row.file.purpose !== "preview")
                    label: row.approval ? qsTr("Decline") : row.sending ? qsTr("Cancel") : qsTr("Stop")
                    symbol: "close"
                    enabled: Service.available
                    onClicked: {
                        if (row.approval) Service.rejectTransfer(row.file.id);
                        else if (row.sending) Service.cancelOutgoingFile(row.file.deviceId, row.file.id);
                        else Service.stopIncomingFile(row.file.id);
                    }
                }
                NavButton {
                    visible: row.approval
                    label: row.file.purpose === "photo" ? qsTr("Import") : qsTr("Accept")
                    symbol: "download"
                    current: true
                    enabled: Service.available
                    onClicked: Service.approveTransfer(row.file.id)
                }
                NavButton {
                    objectName: "retry-" + row.file.id
                    visible: row.sending && ["declined", "failed", "interrupted"].includes(row.file.state)
                    label: qsTr("Retry")
                    symbol: "refresh"
                    enabled: Service.available
                    onClicked: pane.retryRequested(row.file.id, row.file.deviceId, row.file.fileName)
                }
            }
        }
    }
    Label {
        text: qsTr("Inbox · %1").arg(Service.transferInbox || qsTr("Downloads"))
        elide: Text.ElideMiddle
    }
}
