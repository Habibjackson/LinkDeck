pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

C.Popup {
    id: center
    required property var notices
    property string selectedApp: ""
    property string selectedName: ""
    property bool busy: false
    property string feedback: ""
    property var pending: []
    readonly property var mutedKeys: Object.keys(Service.mutedNotificationApps)
    readonly property bool muted: mutedKeys.includes(selectedApp)
    readonly property string query: search.text.trim().toLocaleLowerCase()
    readonly property var apps: {
        const names = new Map();
        if (visible) {
            for (const key of mutedKeys)
                names.set(key, Service.mutedNotificationApps[key]);
            for (const item of notices)
                if (item.packageName)
                    names.set(item.packageName, item.app);
            if (selectedApp && !names.has(selectedApp))
                names.set(selectedApp, selectedName);
        }
        const options = [];
        names.forEach((name, key) => options.push({
            key, name, label: name + (mutedKeys.includes(key) ? qsTr(" · Muted") : "")
        }));
        options.sort((a, b) => a.name.localeCompare(b.name));
        return [{key: "", name: "", label: qsTr("All apps")}].concat(options);
    }
    readonly property var matches: visible ? notices.filter(item => {
        if (selectedApp && item.packageName !== selectedApp)
            return false;
        return !query || [item.app, item.title, item.body].some(value => String(value || "").toLocaleLowerCase().includes(query));
    }) : []
    property string highlighted: ""
    function reveal(entry: var): void {
        highlighted = JSON.stringify([entry.deviceId, entry.sourceKey]);
        open();
        Qt.callLater(function () {
            const index = center.matches.findIndex(item => JSON.stringify([item.deviceId, item.sourceKey]) === center.highlighted);
            if (index >= 0) list.positionViewAtIndex(index, ListView.Beginning);
        });
    }
    function selectApp(key: string, name: string): void {
        selectedName = name;
        selectedApp = key;
        feedback = "";
        list.positionViewAtBeginning();
    }
    parent: C.Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(660, parent.width - 32)
    height: Math.min(720, parent.height - 32)
    padding: height < 560 ? 16 : Theme.space3
    modal: true
    focus: true
    onOpened: {
        search.forceActiveFocus();
        Service.refresh();
    }
    onClosed: {
        highlighted = "";
        confirm.close();
        search.clear();
        selectApp("", "");
    }
    Connections {
        target: Service
        function onNotificationUpdateFinished(success: bool): void {
            if (!center.busy)
                return;
            center.busy = false;
            center.feedback = success ? "" : qsTr("Couldn’t save this change. Review the list and try again.");
        }
    }
    component Panel: Rectangle {
        radius: Theme.panelRadius
        color: Theme.surfaceRaised
        border.color: Theme.outline
    }
    component Label: Text {
        font.family: Theme.fontFamily
        font.pixelSize: 14
        textFormat: Text.PlainText
        color: Theme.text
        elide: Text.ElideRight
    }
    background: Panel {}
    contentItem: ColumnLayout {
        spacing: 10
        RowLayout {
            Label {
                Layout.fillWidth: true
                text: qsTr("Notifications")
                font.pixelSize: Theme.titleSize
                font.weight: Font.DemiBold
            }
            NavButton {
                label: qsTr("Close")
                compact: true
                symbol: "close"
                onClicked: center.close()
            }
        }
        RowLayout {
            spacing: 10
            C.TextField {
                id: search
                objectName: "notificationSearch"
                Layout.fillWidth: true
                Layout.preferredHeight: 44
                placeholderText: qsTr("Search apps and messages")
                Accessible.name: placeholderText
                leftPadding: 38
                rightPadding: 44
                color: Theme.text
                placeholderTextColor: Theme.secondaryText
                selectionColor: Theme.accent
                selectedTextColor: Theme.accentText
                font.pixelSize: 14
                onTextChanged: list.positionViewAtBeginning()
                background: Rectangle {
                    color: Theme.contentSurface
                    radius: Theme.radius
                    border.color: search.activeFocus ? Theme.accent : Theme.outline
                }
                LineIcon {
                    anchors.left: parent.left
                    anchors.leftMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    name: "search"
                    color: Theme.secondaryText
                    width: 18
                    height: 18
                }
                IconButton {
                    anchors.right: parent.right
                    visible: search.text.length > 0
                    iconName: "close"
                    label: qsTr("Clear search")
                    onClicked: search.clear()
                }
            }
            C.ComboBox {
                id: picker
                objectName: "notificationApp"
                Layout.preferredWidth: 204
                Layout.preferredHeight: 44
                model: center.apps
                textRole: "label"
                currentIndex: center.apps.findIndex(app => app.key === center.selectedApp)
                onActivated: index => center.selectApp(center.apps[index].key, center.apps[index].name)
                Accessible.name: qsTr("Filter by app")
                indicator: LineIcon {
                    anchors.right: parent.right
                    anchors.rightMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    name: "forward"
                    rotation: 90
                    color: Theme.text
                }
                palette.text: Theme.text
                palette.buttonText: Theme.text
                palette.windowText: Theme.text
                palette.window: Theme.surfaceRaised
                palette.base: Theme.surfaceRaised
                palette.button: Theme.contentSurface
                palette.highlight: Theme.accent
                palette.highlightedText: Theme.accentText
                background: Rectangle {
                    color: Theme.contentSurface
                    radius: Theme.radius
                    border.color: picker.visualFocus ? Theme.accent : Theme.outline
                }
            }
        }
        RowLayout {
            visible: center.selectedApp !== ""
            Label {
                Layout.fillWidth: true
                text: center.muted ? qsTr("Pop-ups muted on this PC. Messages still appear here.") : qsTr("Mute desktop pop-ups for this app across all phones.")
                wrapMode: Text.Wrap
                color: Theme.secondaryText
            }
            NavButton {
                objectName: "muteNotifications"
                label: center.muted ? qsTr("Unmute") : qsTr("Mute app")
                symbol: center.muted ? "notifications" : "silent"
                enabled: Service.available && !center.busy
                onClicked: {
                    center.busy = true;
                    Service.setNotificationMuted(center.selectedApp, center.selectedName, !center.muted);
                }
            }
        }
        ListView {
            id: list
            objectName: "notificationResults"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 8
            boundsBehavior: Flickable.StopAtBounds
            C.ScrollBar.vertical: C.ScrollBar {}
            model: SnapshotListModel {
                keyRoles: ["deviceId", "sourceKey"]
                items: center.matches
            }
            delegate: Rectangle {
                id: row
                required property var modelData
                width: ListView.view.width - 10
                implicitHeight: content.implicitHeight + 24
                color: center.highlighted === JSON.stringify([row.modelData.deviceId, row.modelData.sourceKey])
                    ? Theme.accentSoft : Theme.contentSurface
                radius: Theme.radius
                RowLayout {
                    id: content
                    x: 12
                    y: 12
                    width: parent.width - 24
                    spacing: 12
                    AppIcon {
                        Layout.alignment: Qt.AlignTop
                        appName: String(row.modelData.app || "")
                        source: String(row.modelData.iconUrl || "")
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 4
                        RowLayout {
                            Label {
                                Layout.fillWidth: true
                                color: Theme.secondaryText
                                text: [row.modelData.app, row.modelData.deviceName].filter(Boolean).join("  ·  ")
                                font.pixelSize: 12
                            }
                            Label {
                                text: new Date(row.modelData.postedAt).toLocaleString(Qt.locale(), "d MMM, hh:mm")
                                color: Theme.secondaryText
                                font.pixelSize: 12
                            }
                        }
                        Label {
                            visible: text !== ""
                            Layout.fillWidth: true
                            text: String(row.modelData.title || "")
                            font.weight: Font.DemiBold
                        }
                        Label {
                            visible: text !== ""
                            Layout.fillWidth: true
                            text: String(row.modelData.body || "")
                            wrapMode: Text.Wrap
                            color: Theme.secondaryText
                        }
                    }
                    IconButton {
                        iconName: "close"
                        label: qsTr("Dismiss from LinkDeck")
                        enabled: Service.available && !center.busy
                        onClicked: Service.dismissNotification(row.modelData.deviceId, row.modelData.sourceKey)
                    }
                }
            }
            Label {
                anchors.centerIn: parent
                visible: list.count === 0
                color: Theme.secondaryText
                text: center.query || center.selectedApp ? qsTr("No matching notifications") : qsTr("No notifications yet")
            }
        }
        Label {
            Layout.fillWidth: true
            visible: text !== ""
            text: Service.available ? center.feedback : qsTr("Desktop service unavailable")
            color: Theme.warning
            wrapMode: Text.Wrap
        }
        RowLayout {
            Label {
                Layout.fillWidth: true
                text: qsTr("%1 of %2 recent notifications").arg(list.count).arg(center.notices.length)
                color: Theme.secondaryText
            }
            NavButton {
                objectName: "dismissMatches"
                label: qsTr("Dismiss results")
                symbol: "close"
                enabled: Service.available && !center.busy && list.count > 0 && center.matches.every(item => !!item.dismissalToken)
                onClicked: {
                    center.pending = center.matches.map(item => item.dismissalToken);
                    confirm.open();
                }
            }
        }
    }
    C.Popup {
        id: confirm
        parent: C.Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(420, parent.width - 48)
        padding: Theme.space3
        modal: true
        focus: true
        onOpened: cancel.forceActiveFocus()
        onClosed: center.pending = []
        background: Panel {}
        contentItem: ColumnLayout {
            spacing: Theme.space2
            Label {
                font.pixelSize: 20
                font.weight: Font.DemiBold
                text: qsTr("Dismiss from LinkDeck?")
            }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("This will dismiss %1 of %2 recent notifications on this PC. Notifications on your phone stay in place.").arg(center.pending.length).arg(center.notices.length)
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                NavButton {
                    id: cancel
                    label: qsTr("Cancel")
                    symbol: "back"
                    onClicked: confirm.close()
                }
                NavButton {
                    objectName: "confirmDismiss"
                    label: qsTr("Dismiss")
                    symbol: "check"
                    current: true
                    enabled: Service.available && !center.busy
                    onClicked: {
                        center.busy = true;
                        Service.dismissNotifications(center.pending);
                        confirm.close();
                    }
                }
            }
        }
    }
}
