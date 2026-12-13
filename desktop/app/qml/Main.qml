pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import QtQuick.Controls.Basic as C

Window {
    id: root
    width: 1280
    height: 800
    minimumWidth: 640
    minimumHeight: 520
    visible: true
    title: qsTr("LinkDeck")
    color: Theme.canvas
    flags: Qt.Window | Qt.FramelessWindowHint

    ShareDialog { id: shareDialog }

    property int page: 6
    property var notificationDrafts: ({})
    property int selectedIndex: -1
    property bool trayAvailable: false
    property string pendingRevokeId: ""
    property bool pairingOpen: false
    readonly property bool needsPairing: Service.deviceCount === 0
    property bool fileSendOpen: false
    property bool initialLoading: true
    readonly property bool compact: width < 1300
    readonly property bool sidebarCollapsed: width < 1120
    readonly property bool shortSidebar: height < 700
    onShortSidebarChanged: {
        if (notificationList.contentY <= notificationList.originY + 1)
            Qt.callLater(function () {
                notificationList.positionViewAtBeginning();
            });
    }
    readonly property int sidebarWidth: sidebarCollapsed ? 76 : 336
    readonly property bool compactPeople: peoplePage && width - sidebarWidth < 700
    readonly property int panelInset: width < 900 || height < 640 ? 16 : 24
    property string selectedItemKey: ""
    function itemKey(item) {
        return item ? String(item.deviceId || "") + "/" + String(item.id || "") : "";
    }
    function selectItem(index) {
        selectedItemKey = itemKey(contextItems[index]);
        selectedIndex = index;
    }
    onSidebarCollapsedChanged: if (!sidebarCollapsed)
        phoneDrawer.close()
    onCompactPeopleChanged: if (!compactPeople)
        contactsDrawer.close()
    property string callSearch: ""
    readonly property bool peoplePage: page === 5 || page === 6 || page === 8
    property bool composingMessage: false
    property var dialerEntryOverride: null
    function showContacts() {
        root.page = 6;
        root.composingMessage = false;
        root.dialerEntryOverride = null;
    }
    function openCommunication(mode, entry) {
        if (mode === "call")
            messageComposer.showCallError = root.composingMessage || root.page === 8;
        const numbers = entry.numbers && entry.numbers.length ? entry.numbers : entry.number ? [String(entry.number)] : [];
        if (mode === "message") {
            if (!root.peoplePage)
                root.page = 8;
            root.composingMessage = true;
            messageComposer.open(entry);
        } else if (Communication.calls.length > 0 || Communication.pendingCall.number) {
            callWindow.raise();
            callWindow.requestActivate();
        } else if (numbers.length === 1) {
            Communication.dial(String(numbers[0]), String(entry.name || ""), String(entry.photoUrl || ""));
        } else {
            root.page = 6;
            root.composingMessage = false;
            root.dialerEntryOverride = entry;
        }
    }
    readonly property var visibleNotifications: Service.notifications.filter(function (notice) {
        return String(notice.title || "").trim() !== "" || String(notice.body || "").trim() !== "";
    })
    readonly property var callThreads: Service.recentPhoneCalls.filter(function (call) {
        const query = root.callSearch.trim().toLocaleLowerCase();
        return query === "" || String(call.name || "").toLocaleLowerCase().indexOf(query) >= 0 || String(call.number || "").indexOf(query) >= 0;
    }).map(function (call) {
        return Object.assign({}, call, {
            dateGroup: Theme.callDateGroup(call.atMs)
        });
    })
    readonly property var contextItems: page === 2 ? Service.transfers : page === 3 ? Service.selectedMedia : page === 5 ? root.callThreads : page === 6 || page === 8 ? Service.phoneContacts : []
    readonly property var sections: ({
            2: {
                label: qsTr("Transfers"),
                detail: qsTr("Files sent and received")
            },
            3: {
                label: qsTr("Photos"),
                detail: qsTr("Browse your phone library")
            },
            5: {
                label: qsTr("Calls"),
                detail: qsTr("Recent call history")
            },
            6: {
                label: qsTr("Contacts"),
                detail: qsTr("People on your phone")
            },
            7: {
                label: qsTr("Settings"),
                detail: qsTr("Phone and appearance")
            },
            8: {
                label: qsTr("Messages"),
                detail: qsTr("Send an SMS from your PC")
            }
        })

    SnapshotListModel {
        id: noticesModel
        keyRoles: ["deviceId", "sourceKey"]
        items: root.visibleNotifications
    }
    SnapshotListModel {
        id: contextModel
        items: root.contextItems
    }

    onPageChanged: {
        contactsDrawer.close();
        selectedItemKey = "";
        selectedIndex = -1;
        composingMessage = false;
        dialerEntryOverride = null;
        callSearch = "";
        contactSearch.text = "";
        if (page === 6 || page === 8)
            searchDelay.restart();
        Qt.callLater(function () {
            contextList.positionViewAtBeginning();
            peopleList.positionViewAtBeginning();
            photoGrid.positionViewAtBeginning();
            root.revealDetail();
            if (root.page === 8) {
                root.selectItem(root.contextItems.length ? 0 : -1);
                root.selectMessageContact();
            }
        });
    }

    onSelectedIndexChanged: {
        dialerEntryOverride = null;
        Qt.callLater(function () {
            root.selectMessageContact();
        });
    }

    function selectMessageContact() {
        if (root.page !== 8)
            return;
        const entry = root.selectedIndex >= 0 && root.selectedIndex < root.contextItems.length ? root.contextItems[root.selectedIndex] : ({});
        if (String(messageComposer.entry.id || "") !== String(entry.id || "") || String(messageComposer.entry.deviceId || "") !== String(entry.deviceId || ""))
            messageComposer.open(entry);
    }
    onContextItemsChanged: {
        if (selectedItemKey !== "")
            selectedIndex = contextItems.findIndex(function (item) {
                return root.itemKey(item) === root.selectedItemKey;
            });
        if (root.page === 8 && root.selectedIndex < 0 && root.contextItems.length)
            root.selectItem(0);
        root.selectMessageContact();
    }
    function revealDetail() {
        if (Theme.reducedMotion) {
            detailReveal.stop();
            detailPane.opacity = 1;
        } else {
            detailReveal.restart();
        }
    }

    ParallelAnimation {
        id: detailReveal
        NumberAnimation {
            target: detailPane
            property: "opacity"
            from: 0.85
            to: 1
            duration: Theme.motionNormal
        }
    }
    Connections {
        target: Theme
        function onReducedMotionChanged() {
            if (Theme.reducedMotion)
                root.revealDetail();
        }
    }

    onClosing: function (close) {
        close.accepted = false;
        if (root.trayAvailable || Communication.calls.length > 0 || Communication.pendingCall.number)
            root.hide();
        else
            Qt.quit();
    }

    Timer {
        interval: 4000
        running: true
        repeat: false
        onTriggered: root.initialLoading = false
    }

    Shortcut {
        sequence: "Ctrl+1"
        enabled: !root.needsPairing && !root.pairingOpen
        onActivated: root.page = 5
    }
    Shortcut {
        sequence: "Ctrl+2"
        enabled: !root.needsPairing && !root.pairingOpen
        onActivated: root.page = 3
    }
    Shortcut {
        sequence: "Ctrl+3"
        enabled: !root.needsPairing && !root.pairingOpen
        onActivated: root.page = 6
    }
    Shortcut {
        sequence: "Ctrl+4"
        enabled: !root.needsPairing && !root.pairingOpen
        onActivated: root.page = 2
    }
    Shortcut {
        sequence: "Ctrl+5"
        enabled: !root.needsPairing && !root.pairingOpen
        onActivated: root.page = 8
    }

    Item {
        id: scene
        anchors.fill: parent
        clip: true
        Binding {
            target: Theme
            property: "graphicsEffectsAvailable"
            value: scene.GraphicsInfo.api !== GraphicsInfo.Software && scene.GraphicsInfo.api !== GraphicsInfo.Unknown && scene.GraphicsInfo.api !== GraphicsInfo.Null
        }
        AmbientBackdrop {
            id: ambientBackdrop
            anchors.fill: parent
            scene: root.page
            wallpaper: Service.deviceInfo.length ? String((Service.deviceInfo[0].phoneState || {}).wallpaperUrl || "") : ""
        }
        GlassSurface {
            anchors.fill: parent
            radius: 0
            topColor: "transparent"
            bottomColor: "transparent"
            edgeColor: "transparent"
        }

        WindowChrome {
            id: windowChrome
            objectName: "windowChrome"
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            targetWindow: root
        }

        RowLayout {
            id: appScene
            visible: !root.needsPairing
            enabled: !root.pairingOpen
            anchors.fill: parent
            anchors.topMargin: windowChrome.height
            spacing: 0

            Item {
                id: sidebarSlot
                objectName: "sidebarSlot"
                Layout.fillHeight: true
                Layout.minimumWidth: root.sidebarWidth
                Layout.maximumWidth: root.sidebarWidth
                Layout.preferredWidth: root.sidebarWidth
                CompactPhoneRail {
                    anchors.fill: parent
                    visible: root.sidebarCollapsed
                    expanded: phoneDrawer.opened
                    notificationCount: root.visibleNotifications.length
                    onPhoneRequested: {
                        phoneDrawer.open();
                        notificationList.positionViewAtBeginning();
                    }
                    onNotificationsRequested: {
                        phoneDrawer.open();
                        if (root.visibleNotifications.length)
                            notificationList.positionViewAtIndex(0, ListView.Beginning);
                    }
                }
                Item {
                    id: phoneSidebar
                    objectName: "phoneSidebar"
                    parent: root.sidebarCollapsed ? phoneDrawer.contentItem : sidebarSlot
                    anchors.fill: parent

                    GlassSurface {
                        anchors.fill: parent
                        radius: 0
                        topColor: Theme.sidebarGlassTop
                        bottomColor: Theme.sidebarGlassBottom
                        edgeColor: "transparent"
                    }

                    Rectangle {
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.bottom: parent.bottom
                        width: 1
                        color: Theme.divider
                        Accessible.ignored: true
                    }

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: Theme.sidebarInset
                        spacing: 12

                        Item {
                            id: phoneHeaderSlot
                            visible: !root.shortSidebar
                            Layout.fillWidth: true
                            Layout.preferredHeight: phoneHeader.implicitHeight
                            ColumnLayout {
                                id: phoneHeader
                                parent: root.shortSidebar && notificationList.headerItem ? notificationList.headerItem : phoneHeaderSlot
                                width: parent.width
                                spacing: 12
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    Layout.topMargin: 0
                                    spacing: 4
                                    Text {
                                        visible: Service.deviceCount === 0
                                        Layout.fillWidth: true
                                        text: qsTr("Your phone")
                                        color: Theme.text
                                        font.family: Theme.fontFamily
                                        font.pointSize: 17
                                        font.weight: Font.DemiBold
                                    }
                                    Text {
                                        visible: Service.deviceCount === 0
                                        Layout.fillWidth: true
                                        text: qsTr("Pair a phone to get started")
                                        color: Theme.secondaryText
                                        font.family: Theme.fontFamily
                                        font.pointSize: 10
                                    }
                                    ListView {
                                        Layout.fillWidth: true
                                        Layout.preferredHeight: Math.min(Service.deviceCount * 104, 208)
                                        visible: Service.deviceCount > 0
                                        model: Service.devices
                                        clip: true
                                        reuseItems: true
                                        delegate: RowLayout {
                                            id: phoneStatus
                                            required property string deviceId
                                            required property string deviceName
                                            required property bool online
                                            required property string lastSeen
                                            required property var phoneState
                                            width: ListView.view.width
                                            height: 104
                                            spacing: Theme.space2
                                            Accessible.name: qsTr("%1, %2").arg(deviceName).arg(online ? qsTr("connected") : qsTr("offline"))
                                            PhonePreview {
                                                Layout.preferredWidth: 50
                                                Layout.preferredHeight: 96
                                                deviceId: phoneStatus.deviceId
                                                deviceName: phoneStatus.deviceName
                                                wallpaperSource: String(phoneStatus.phoneState.wallpaperUrl || "")
                                                wallpaperState: String(phoneStatus.phoneState.wallpaperState || "off")
                                            }
                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                spacing: 8
                                                Text {
                                                    Layout.fillWidth: true
                                                    text: phoneStatus.deviceName
                                                    textFormat: Text.PlainText
                                                    elide: Text.ElideRight
                                                    color: Theme.text
                                                    font.family: Theme.fontFamily
                                                    font.pixelSize: 14
                                                    font.weight: Font.DemiBold
                                                }
                                                RowLayout {
                                                    spacing: 8
                                                    LineIcon {
                                                        name: "wifi"
                                                        color: phoneStatus.online ? Theme.secondaryText : Theme.outline
                                                        Layout.preferredWidth: 16
                                                        Layout.preferredHeight: 16
                                                    }
                                                    LineIcon {
                                                        name: "bluetooth"
                                                        color: Communication.callReady ? Theme.secondaryText : Theme.outline
                                                        Layout.preferredWidth: 16
                                                        Layout.preferredHeight: 16
                                                    }
                                                    Text {
                                                        text: phoneStatus.phoneState.battery >= 0 ? qsTr("%1% battery").arg(phoneStatus.phoneState.battery) : qsTr("Android")
                                                        color: Theme.secondaryText
                                                        font.pixelSize: 12
                                                    }
                                                }
                                                T.AbstractButton {
                                                    id: connectionPill
                                                    Layout.fillWidth: true
                                                    Layout.minimumWidth: 0
                                                    Layout.preferredWidth: 172
                                                    Layout.preferredHeight: 44
                                                    padding: 10
                                                    activeFocusOnTab: true
                                                    Accessible.name: qsTr("Refresh connection to %1").arg(phoneStatus.deviceName)
                                                    onClicked: {
                                                        Service.syncPhone(phoneStatus.deviceId);
                                                        Communication.refresh();
                                                    }
                                                    background: Rectangle {
                                                        radius: Theme.radius
                                                        color: connectionPill.hovered ? Theme.outline : Theme.surfaceRaised
                                                        border.color: connectionPill.visualFocus ? Theme.accent : "transparent"
                                                    }
                                                    contentItem: RowLayout {
                                                        spacing: 7
                                                        Rectangle {
                                                            Layout.preferredWidth: 16
                                                            Layout.preferredHeight: 16
                                                            radius: 8
                                                            color: phoneStatus.online ? Theme.success : Theme.mutedText
                                                            LineIcon {
                                                                anchors.centerIn: parent
                                                                name: phoneStatus.online ? "check" : "minus"
                                                                width: 12
                                                                height: 12
                                                                color: Theme.canvas
                                                            }
                                                        }
                                                        Text {
                                                            Layout.fillWidth: true
                                                            text: !Service.available ? qsTr("Reconnecting…") : phoneStatus.online ? (phoneStatus.phoneState.syncing ? qsTr("Syncing…") : qsTr("Connected")) : phoneStatus.phoneState.connection === "reconnecting" ? qsTr("Reconnecting…") : qsTr("Offline")
                                                            color: Theme.text
                                                            font.pixelSize: 13
                                                            elide: Text.ElideRight
                                                        }
                                                        LineIcon {
                                                            name: "refresh"
                                                            Layout.preferredWidth: 16
                                                            Layout.preferredHeight: 16
                                                            color: Theme.secondaryText
                                                        }
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }

                                Text {
                                    objectName: "phoneSyncStatus"
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 32
                                    Layout.minimumHeight: 32
                                    Layout.maximumHeight: 32
                                    text: Service.syncStatus || (Service.deviceInfo.length && !Service.deviceInfo[0].online && Service.deviceInfo[0].lastSeen ? qsTr("Last connected %1").arg(new Date(Service.deviceInfo[0].lastSeen).toLocaleString(Qt.locale(), Locale.ShortFormat)) : "")
                                    textFormat: Text.PlainText
                                    wrapMode: Text.WordWrap
                                    maximumLineCount: 2
                                    elide: Text.ElideRight
                                    color: Theme.secondaryText
                                    font.pixelSize: 12
                                }
                                NavButton {
                                    visible: Service.deviceCount === 0
                                    label: qsTr("Pair a phone")
                                    symbol: "+"
                                    current: true
                                    onClicked: {
                                        root.pairingOpen = true;
                                    }
                                }
                                PhoneActions {
                                    Layout.fillWidth: true
                                    visible: Service.deviceInfo.length > 0
                                    readonly property var phone: Service.deviceInfo.length ? Service.deviceInfo[0] : ({})
                                    deviceId: String(phone.id || "")
                                    online: !!phone.online
                                    phoneState: phone.phoneState || ({})
                                }
                                Rectangle {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 1
                                    color: Theme.divider
                                    Accessible.ignored: true
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    Text {
                                        Layout.fillWidth: true
                                        text: qsTr("Notifications")
                                        color: Theme.text
                                        font.family: Theme.fontFamily
                                        font.pointSize: 15
                                        font.weight: Font.DemiBold
                                    }
                                    T.AbstractButton {
                                        id: clearNotices
                                        enabled: Service.available
                                        visible: root.visibleNotifications.length > 0
                                        Layout.preferredWidth: 64
                                        Layout.preferredHeight: 44
                                        text: qsTr("Clear all")
                                        Accessible.name: text
                                        onClicked: Service.clearNotifications()
                                        activeFocusOnTab: true
                                        background: Rectangle {
                                            radius: Theme.radius
                                            color: clearNotices.hovered ? Theme.rowHover : "transparent"
                                            border.color: clearNotices.visualFocus ? Theme.accent : "transparent"
                                        }
                                        contentItem: Text {
                                            text: clearNotices.text
                                            color: Theme.accent
                                            font.pointSize: 9
                                            horizontalAlignment: Text.AlignRight
                                            verticalAlignment: Text.AlignVCenter
                                        }
                                    }
                                }

                                Text {
                                    visible: root.visibleNotifications.length === 0
                                    Layout.fillWidth: true
                                    text: root.initialLoading && Service.deviceCount > 0 ? qsTr("Loading notifications…") : qsTr("Notifications from your chosen Android apps appear here.")
                                    color: Theme.secondaryText
                                    wrapMode: Text.WordWrap
                                    font.pointSize: 10
                                }
                            }
                        }

                        ListView {
                            id: notificationList
                            objectName: "notificationList"
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            model: noticesModel
                            boundsBehavior: Flickable.StopAtBounds
                            C.ScrollBar.vertical: C.ScrollBar {
                                policy: C.ScrollBar.AsNeeded
                            }
                            header: Item {
                                id: notificationHeader
                                width: notificationList.width
                                height: root.shortSidebar ? phoneHeader.implicitHeight + 12 : 0
                            }
                            add: Transition {
                                NumberAnimation {
                                    property: "opacity"
                                    from: 0
                                    to: 1
                                    duration: Theme.motionNormal
                                }
                            }
                            spacing: 10
                            clip: true
                            reuseItems: false
                            delegate: NotificationCard {
                                required property var modelData
                                width: ListView.view.width
                                height: implicitHeight
                                notice: modelData
                                drafts: root.notificationDrafts
                            }
                        }
                    }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0
                Item {
                    id: appHeader
                    Layout.fillWidth: true
                    Layout.preferredHeight: Theme.headerHeight

                    Rectangle {
                        anchors.fill: parent
                        color: Theme.header
                    }
                    Rectangle {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        height: 1
                        color: Theme.divider
                        Accessible.ignored: true
                    }

                    RowLayout {
                        anchors.fill: parent
                        spacing: 0

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            Layout.leftMargin: Theme.space1
                            spacing: 4
                            Repeater {
                                model: [
                                    {
                                        page: 5,
                                        label: qsTr("Calls"),
                                        symbol: "calls"
                                    },
                                    {
                                        page: 8,
                                        label: qsTr("Messages"),
                                        symbol: "messages"
                                    },
                                    {
                                        page: 3,
                                        label: qsTr("Photos"),
                                        symbol: "photos"
                                    }
                                ]
                                delegate: T.AbstractButton {
                                    id: topTab
                                    required property var modelData
                                    Layout.preferredWidth: topTab.modelData.page === 8 ? 118 : 98
                                    Layout.fillHeight: true
                                    readonly property bool tabSelected: root.page === modelData.page || (modelData.page === 5 && root.page === 6)
                                    text: modelData.label
                                    activeFocusOnTab: true
                                    Accessible.name: text
                                    onClicked: root.page = modelData.page
                                    scale: pressed ? 0.97 : 1
                                    Behavior on scale {
                                        NumberAnimation {
                                            duration: Theme.motionFast
                                            easing.type: Easing.OutCubic
                                        }
                                    }
                                    background: Item {
                                        Rectangle {
                                            anchors.fill: parent
                                            anchors.margins: 8
                                            radius: Theme.radius
                                            color: topTab.pressed ? Theme.selectedRow : topTab.hovered ? Theme.accentSoft : "transparent"
                                            border.width: topTab.visualFocus ? 2 : 0
                                            border.color: Theme.accent
                                            Behavior on color {
                                                ColorAnimation {
                                                    duration: Theme.motionFast
                                                }
                                            }
                                        }
                                        Rectangle {
                                            anchors.horizontalCenter: parent.horizontalCenter
                                            anchors.bottom: parent.bottom
                                            anchors.bottomMargin: 6
                                            width: topTab.tabSelected ? 18 : 0
                                            height: 3
                                            radius: 2
                                            color: Theme.accent
                                            Behavior on width {
                                                NumberAnimation {
                                                    duration: Theme.motionNormal
                                                    easing.type: Easing.OutCubic
                                                }
                                            }
                                        }
                                    }
                                    contentItem: Item {
                                        Row {
                                            anchors.centerIn: parent
                                            spacing: 9
                                            LineIcon {
                                                width: 20
                                                height: 20
                                                anchors.verticalCenter: parent.verticalCenter
                                                name: topTab.modelData.symbol
                                                color: Theme.text
                                            }
                                            Text {
                                                text: topTab.text
                                                color: topTab.tabSelected ? Theme.text : Theme.secondaryText
                                                font.family: Theme.fontFamily
                                                font.pointSize: 11
                                                font.weight: Font.Normal
                                            }
                                        }
                                    }
                                }
                            }
                            Item {
                                Layout.fillWidth: true
                            }
                            IconButton {
                                visible: Communication.calls.length > 0 || !!Communication.pendingCall.number
                                label: qsTr("Active calls")
                                iconName: "calls"
                                selected: true
                                onClicked: {
                                    callWindow.raise();
                                    callWindow.requestActivate();
                                }
                            }
                            IconButton {
                                label: qsTr("Transfers")
                                iconName: "files"
                                selected: root.page === 2
                                onClicked: root.page = 2
                            }
                            IconButton {
                                Layout.rightMargin: Theme.space2
                                label: qsTr("Settings")
                                iconName: "settings"
                                selected: root.page === 7
                                onClicked: root.page = 7
                            }
                        }
                    }
                }

                RowLayout {
                    id: workspace
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.fillHeight: true
                    spacing: 0

                    Item {
                        id: listSlot
                        Layout.fillHeight: true
                        visible: root.page === 3 || (root.peoplePage && !root.compactPeople)
                        Layout.fillWidth: root.page === 3
                        Layout.minimumWidth: root.page === 3 ? 0 : 280
                        Layout.preferredWidth: root.page === 3 ? -1 : Math.round(workspace.width * 0.56)
                        Rectangle {
                            id: listPane
                            objectName: "listPane"
                            parent: root.compactPeople ? contactsDrawer.contentItem : listSlot
                            anchors.fill: parent
                            color: Theme.listPane
                            Behavior on color {
                                ColorAnimation {
                                    duration: Theme.motionNormal
                                }
                            }

                            Rectangle {
                                anchors.right: parent.right
                                anchors.top: parent.top
                                anchors.bottom: parent.bottom
                                width: 1
                                color: Theme.divider
                                z: 1
                                Accessible.ignored: true
                            }

                            Rectangle {
                                visible: root.page === 3 && Service.photoImportStatus !== ""
                                anchors.horizontalCenter: parent.horizontalCenter
                                anchors.bottom: parent.bottom
                                anchors.bottomMargin: 56
                                width: Math.min(parent.width - 32, 520)
                                height: photoStatusRow.implicitHeight + 16
                                color: Theme.surfaceRaised
                                radius: Theme.radius
                                z: 3
                                RowLayout {
                                    id: photoStatusRow
                                    anchors.fill: parent
                                    anchors.margins: 8
                                    Text {
                                        Layout.fillWidth: true
                                        text: Service.photoImportStatus
                                        textFormat: Text.PlainText
                                        wrapMode: Text.WordWrap
                                        color: Theme.secondaryText
                                        font.pixelSize: 12
                                    }
                                    NavButton {
                                        visible: Service.photoOpening
                                        label: qsTr("Cancel")
                                        symbol: "×"
                                        onClicked: Service.cancelPhotoOpen()
                                    }
                                }
                            }

                            ColumnLayout {
                                anchors.fill: parent
                                spacing: 0
                                RowLayout {
                                    visible: !root.peoplePage
                                    Layout.fillWidth: true
                                    Layout.leftMargin: Theme.space3
                                    Layout.rightMargin: Theme.space2
                                    Layout.topMargin: Theme.space4
                                    spacing: 0
                                    Text {
                                        Layout.fillWidth: true
                                        text: root.sections[root.page].label
                                        color: Theme.text
                                        font.family: Theme.fontFamily
                                        font.pointSize: 24
                                        font.weight: Font.DemiBold
                                    }
                                    IconButton {
                                        visible: root.page === 3
                                        label: qsTr("Sync photos")
                                        iconName: "refresh"
                                        onClicked: if (Service.deviceInfo.length)
                                            Service.syncPhone(String(Service.deviceInfo[0].id))
                                    }
                                    IconButton {
                                        visible: root.page === 3
                                        label: qsTr("List view")
                                        iconName: "list"
                                        selected: !Theme.photoGrid
                                        onClicked: Theme.photoGrid = false
                                    }
                                    IconButton {
                                        visible: root.page === 3
                                        label: qsTr("Grid view")
                                        iconName: "grid"
                                        selected: Theme.photoGrid
                                        onClicked: Theme.photoGrid = true
                                    }
                                }
                                Text {
                                    visible: !root.peoplePage
                                    Layout.fillWidth: true
                                    Layout.leftMargin: Theme.space3
                                    Layout.rightMargin: Theme.space3
                                    Layout.topMargin: 9
                                    Layout.bottomMargin: Theme.space2
                                    text: root.page === 5 ? qsTr("Recent") : root.page === 3 ? qsTr("On your phone") : root.page === 6 ? qsTr("People") : root.sections[root.page].detail
                                    color: Theme.secondaryText
                                    font.pointSize: 10
                                }
                                Rectangle {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 1
                                    color: Theme.divider
                                    Accessible.ignored: true
                                }
                                RowLayout {
                                    visible: root.page === 5 || root.page === 6
                                    Layout.fillWidth: true
                                    Layout.leftMargin: Theme.space3
                                    Layout.rightMargin: Theme.space3
                                    Layout.topMargin: Theme.space2
                                    spacing: 6
                                    NavButton {
                                        Layout.fillWidth: true
                                        label: qsTr("Recents")
                                        symbol: "calls"
                                        current: root.page === 5
                                        onClicked: root.page = 5
                                    }
                                    NavButton {
                                        objectName: "contactsTab"
                                        Layout.fillWidth: true
                                        label: qsTr("Contacts")
                                        symbol: "contacts"
                                        current: root.page === 6
                                        onClicked: root.showContacts()
                                    }
                                }
                                T.TextField {
                                    id: contactSearch
                                    visible: root.peoplePage
                                    Layout.fillWidth: true
                                    Layout.leftMargin: Theme.space3
                                    Layout.rightMargin: Theme.space3
                                    Layout.topMargin: Theme.space3
                                    Layout.bottomMargin: Theme.space2
                                    Layout.preferredHeight: 44
                                    placeholderText: root.page === 5 ? qsTr("Search recent calls") : qsTr("Search contacts")
                                    leftPadding: 38
                                    rightPadding: 12
                                    font.family: Theme.fontFamily
                                    font.pointSize: 10
                                    color: Theme.text
                                    selectionColor: Theme.accent
                                    Accessible.name: placeholderText
                                    onTextChanged: {
                                        root.selectItem(-1);
                                        if (root.page === 5)
                                            root.callSearch = text;
                                        else
                                            searchDelay.restart();
                                    }
                                    LineIcon {
                                        anchors.left: parent.left
                                        anchors.leftMargin: 12
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: 17
                                        height: 17
                                        name: "search"
                                    }
                                    Text {
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.leftMargin: 38
                                        anchors.rightMargin: 12
                                        anchors.verticalCenter: parent.verticalCenter
                                        visible: contactSearch.text.length === 0
                                        text: contactSearch.placeholderText
                                        color: Theme.mutedText
                                        font: contactSearch.font
                                        elide: Text.ElideRight
                                        Accessible.ignored: true
                                    }
                                    background: Rectangle {
                                        radius: Theme.radius
                                        color: Theme.surfaceRaised
                                        border.color: contactSearch.activeFocus ? Theme.accent : "transparent"
                                        Rectangle {
                                            anchors.left: parent.left
                                            anchors.right: parent.right
                                            anchors.bottom: parent.bottom
                                            height: 1
                                            color: contactSearch.activeFocus ? Theme.accent : Theme.mutedText
                                        }
                                    }
                                }
                                Timer {
                                    id: searchDelay
                                    interval: 250
                                    onTriggered: if (root.page === 6 || root.page === 8)
                                        Service.searchPhoneContacts(contactSearch.text)
                                }
                                Text {
                                    visible: root.contextItems.length === 0
                                    Layout.fillWidth: true
                                    Layout.leftMargin: Theme.space3
                                    Layout.rightMargin: Theme.space3
                                    Layout.topMargin: Theme.space3
                                    text: root.initialLoading && Service.deviceCount > 0 ? qsTr("Loading your phone data…") : root.page === 3 ? qsTr("Allow photos in the Android app to see them here.") : (root.page === 6 || root.page === 8) ? qsTr("Allow contacts in the Android app to see them here.") : root.page === 5 ? qsTr("Recent calls will appear here after Android access is granted.") : qsTr("Choose a section or use the controls on the right.")
                                    color: Theme.mutedText
                                    wrapMode: Text.WordWrap
                                    font.pointSize: 10
                                }
                                ListView {
                                    id: contextList
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    visible: root.contextItems.length > 0 && !root.peoplePage && (root.page !== 3 || !Theme.photoGrid)
                                    model: contextModel
                                    onVisibleChanged: if (visible && root.page === 3)
                                        Qt.callLater(function () {
                                            contextList.forceLayout();
                                            contextList.positionViewAtIndex(root.selectedIndex, ListView.Contain);
                                        })
                                    spacing: 0
                                    clip: true
                                    reuseItems: true
                                    delegate: T.AbstractButton {
                                        id: contextCard
                                        required property int index
                                        required property var modelData
                                        readonly property string primaryText: root.page === 3 || root.page === 2 ? String(modelData.fileName || "") : root.page === 6 || root.page === 5 ? String(modelData.name || modelData.number || "") : root.page === 4 ? String(modelData.title || modelData.app || "") : String(modelData.text || "")
                                        readonly property bool repeatedCallerName: root.page === 5 && root.callThreads.filter(function (call) {
                                            return String(call.name || "") === String(contextCard.modelData.name || "");
                                        }).length > 1
                                        width: ListView.view.width
                                        height: 92
                                        leftPadding: Theme.space3
                                        rightPadding: Theme.space3
                                        activeFocusOnTab: true
                                        Accessible.name: primaryText
                                        onClicked: {
                                            root.selectItem(index);
                                            if (root.page === 3)
                                                Service.openPhonePhoto(String(modelData.deviceId), String(modelData.id));
                                        }
                                        background: Rectangle {
                                            color: root.selectedIndex === contextCard.index ? Theme.selectedRow : contextCard.hovered ? Theme.surfaceRaised : "transparent"
                                            Behavior on color {
                                                ColorAnimation {
                                                    duration: Theme.motionFast
                                                }
                                            }
                                            border.color: Theme.accent
                                            border.width: contextCard.visualFocus ? 2 : 0
                                            Rectangle {
                                                anchors.left: parent.left
                                                anchors.verticalCenter: parent.verticalCenter
                                                width: 3
                                                height: root.selectedIndex === contextCard.index ? 28 : 0
                                                radius: 2
                                                color: Theme.accent
                                                Behavior on height {
                                                    NumberAnimation {
                                                        duration: Theme.motionNormal
                                                        easing.type: Easing.OutCubic
                                                    }
                                                }
                                            }
                                        }
                                        contentItem: RowLayout {
                                            spacing: Theme.space2
                                            PersonAvatar {
                                                visible: root.page === 5 || root.page === 6
                                                name: contextCard.primaryText
                                                Layout.preferredWidth: 46
                                                Layout.preferredHeight: 46
                                                size: 46
                                            }
                                            Rectangle {
                                                visible: !root.peoplePage
                                                Layout.preferredWidth: 50
                                                Layout.preferredHeight: 50
                                                radius: 7
                                                color: Theme.accentSoft
                                                clip: true
                                                Image {
                                                    id: listThumbnail
                                                    anchors.fill: parent
                                                    visible: root.page === 3
                                                    source: visible ? String(contextCard.modelData.thumbnailUrl || "") : ""
                                                    sourceSize: Qt.size(120, 120)
                                                    asynchronous: true
                                                    fillMode: Image.PreserveAspectCrop
                                                }
                                                AppIcon {
                                                    anchors.fill: parent
                                                    anchors.margins: 5
                                                    visible: root.page === 4
                                                    appName: String(contextCard.modelData.app || "")
                                                    source: String(contextCard.modelData.iconUrl || "")
                                                }
                                                LineIcon {
                                                    anchors.centerIn: parent
                                                    visible: root.page !== 4 && (root.page !== 3 || listThumbnail.status !== Image.Ready)
                                                    name: root.page === 3 ? "photos" : root.page === 4 ? "notifications" : root.page === 2 ? "files" : "send"
                                                    color: Theme.accent
                                                }
                                            }
                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                spacing: 6
                                                RowLayout {
                                                    Layout.fillWidth: true
                                                    spacing: Theme.space1
                                                    Text {
                                                        Layout.fillWidth: true
                                                        text: contextCard.primaryText
                                                        textFormat: Text.PlainText
                                                        color: Theme.text
                                                        font.family: Theme.fontFamily
                                                        font.pointSize: 11
                                                        font.weight: Font.DemiBold
                                                        elide: Text.ElideRight
                                                    }
                                                    Text {
                                                        visible: root.page === 5
                                                        text: root.page === 5 ? Theme.shortDate(contextCard.modelData.atMs) : ""
                                                        color: Theme.mutedText
                                                        font.pointSize: 9
                                                    }
                                                }
                                                Text {
                                                    Layout.fillWidth: true
                                                    text: root.page === 3 ? String(contextCard.modelData.captureDate || "") : root.page === 6 ? String(contextCard.modelData.numbers || "") : root.page === 5 ? contextCard.repeatedCallerName ? String(contextCard.modelData.number || "") : Theme.callLabel(String(contextCard.modelData.type || "")) : root.page === 4 ? String(contextCard.modelData.body || contextCard.modelData.app || "") : String(contextCard.modelData.deviceName || "")
                                                    textFormat: Text.PlainText
                                                    color: root.page === 5 && contextCard.modelData.type === "missed" ? Theme.danger : Theme.secondaryText
                                                    font.family: Theme.fontFamily
                                                    font.pointSize: 10
                                                    elide: Text.ElideRight
                                                }
                                            }
                                        }
                                    }
                                }
                                ListView {
                                    id: peopleList
                                    objectName: "peopleList"
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    visible: root.peoplePage && root.contextItems.length > 0
                                    model: contextModel
                                    Layout.leftMargin: Theme.space2
                                    Layout.rightMargin: Theme.space2
                                    clip: true
                                    reuseItems: true
                                    section.property: root.page === 5 ? "dateGroup" : ""
                                    section.delegate: Text {
                                        required property string section
                                        width: peopleList.width
                                        height: 38
                                        leftPadding: 8
                                        text: section
                                        color: Theme.secondaryText
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 13
                                        verticalAlignment: Text.AlignVCenter
                                    }
                                    delegate: PeopleRow {
                                        required property int index
                                        required property var modelData
                                        width: ListView.view.width
                                        height: implicitHeight
                                        name: String(modelData.name || modelData.number || "")
                                        subtitle: root.page === 5 ? Theme.shortCallLabel(String(modelData.type || "")) : String((modelData.numbers || []).join(" · "))
                                        callType: root.page === 5 ? String(modelData.type || "") : ""
                                        timestamp: root.page === 5 ? Theme.recentDate(modelData.atMs) : ""
                                        selected: root.selectedIndex === index
                                        missed: root.page === 5 && modelData.type === "missed"
                                        onSelectedByUser: {
                                            root.selectItem(index);
                                            contactsDrawer.close();
                                        }
                                        photoSource: String(modelData.photoUrl || "")
                                        onCallRequested: {
                                            root.selectItem(index);
                                            contactsDrawer.close();
                                            root.openCommunication("call", modelData);
                                        }
                                        onMessageRequested: {
                                            root.selectItem(index);
                                            contactsDrawer.close();
                                            root.openCommunication("message", modelData);
                                        }
                                    }
                                }
                                GridView {
                                    id: photoGrid
                                    objectName: "photoGrid"
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    Layout.margins: Theme.space1
                                    visible: root.page === 3 && Theme.photoGrid && root.contextItems.length > 0
                                    model: contextModel
                                    cellWidth: width / Math.max(2, Math.floor(width / 180))
                                    onVisibleChanged: if (visible)
                                        Qt.callLater(function () {
                                            photoGrid.forceLayout();
                                            photoGrid.positionViewAtIndex(root.selectedIndex, GridView.Contain);
                                        })
                                    cellHeight: cellWidth
                                    clip: true
                                    reuseItems: true
                                    delegate: T.AbstractButton {
                                        id: photoTile
                                        hoverEnabled: true
                                        objectName: "photoTile"
                                        required property int index
                                        required property var modelData
                                        width: photoGrid.cellWidth
                                        height: photoGrid.cellHeight
                                        padding: 4
                                        activeFocusOnTab: true
                                        Accessible.name: qsTr("Open %1 in image viewer").arg(String(modelData.fileName || ""))
                                        onClicked: {
                                            root.selectItem(index);
                                            Service.openPhonePhoto(String(modelData.deviceId), String(modelData.id));
                                        }
                                        background: Rectangle {
                                            anchors.fill: parent
                                            anchors.margins: 3
                                            radius: Theme.radius
                                            color: root.selectedIndex === photoTile.index ? Theme.selectedRow : photoTile.hovered ? Theme.rowHover : "transparent"
                                            border.color: Theme.accent
                                            border.width: photoTile.visualFocus ? 2 : 0
                                        }
                                        contentItem: Rectangle {
                                            color: Theme.surfaceRaised
                                            radius: Theme.radius
                                            clip: true
                                            Image {
                                                id: gridThumbnail
                                                anchors.fill: parent
                                                source: String(photoTile.modelData.thumbnailUrl || "")
                                                sourceSize: Qt.size(320, 320)
                                                asynchronous: true
                                                fillMode: Image.PreserveAspectCrop
                                            }
                                            LineIcon {
                                                anchors.centerIn: parent
                                                name: "photos"
                                                visible: gridThumbnail.status !== Image.Ready
                                            }
                                            Rectangle {
                                                objectName: "photoHoverLabel"
                                                anchors.left: parent.left
                                                anchors.right: parent.right
                                                anchors.bottom: parent.bottom
                                                height: 46
                                                color: Theme.photoCaption
                                                opacity: photoTile.hovered || photoTile.visualFocus ? 1 : 0
                                                Behavior on opacity {
                                                    NumberAnimation {
                                                        duration: Theme.motionFast
                                                    }
                                                }
                                                Column {
                                                    anchors.fill: parent
                                                    anchors.margins: 8
                                                    spacing: 2
                                                    Text {
                                                        width: parent.width
                                                        text: String(photoTile.modelData.fileName || "")
                                                        textFormat: Text.PlainText
                                                        color: "white"
                                                        elide: Text.ElideRight
                                                        font.pixelSize: 12
                                                    }
                                                    Text {
                                                        width: parent.width
                                                        text: String(photoTile.modelData.captureDate || "")
                                                        color: "#dddddd"
                                                        elide: Text.ElideRight
                                                        font.pixelSize: 10
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                                NavButton {
                                    visible: root.page === 3 && Service.selectedMediaHasMore || (root.page === 6 || root.page === 8) && Service.phoneContactsHasMore
                                    Layout.fillWidth: true
                                    Layout.leftMargin: Theme.space3
                                    Layout.rightMargin: Theme.space3
                                    Layout.bottomMargin: Theme.space2
                                    label: qsTr("Load more")
                                    symbol: "↓"
                                    onClicked: {
                                        if (root.page === 3)
                                            Service.loadMoreSelectedMedia();
                                        else
                                            Service.loadMorePhoneContacts();
                                    }
                                }
                                Item {
                                    Layout.fillHeight: root.contextItems.length === 0
                                }
                            }
                        }
                    }

                    Rectangle {
                        id: detailSurface
                        objectName: "detailSurface"
                        visible: root.page !== 3
                        Layout.minimumWidth: 0
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        color: Theme.workspaceSurface
                        clip: true
                        Behavior on color {
                            ColorAnimation {
                                duration: Theme.motionNormal
                            }
                        }

                        ColumnLayout {
                            id: detailPane
                            anchors.fill: parent
                            spacing: 0
                            NavButton {
                                objectName: "browseContactsButton"
                                visible: root.compactPeople
                                Layout.fillWidth: true
                                Layout.leftMargin: root.panelInset
                                Layout.rightMargin: root.panelInset
                                label: root.page === 5 ? qsTr("Browse recent calls") : qsTr("Browse contacts")
                                symbol: root.page === 5 ? "calls" : "contacts"
                                onClicked: contactsDrawer.open()
                            }

                            RowLayout {
                                visible: root.page === 2 || root.page === 7
                                Layout.fillWidth: true
                                Layout.leftMargin: root.panelInset
                                Layout.rightMargin: root.panelInset
                                Layout.topMargin: Theme.space3
                                Layout.bottomMargin: Theme.space2
                                spacing: Theme.space2

                                Column {
                                    Layout.fillWidth: true
                                    spacing: 5
                                    Text {
                                        visible: root.page !== 2 || detailPane.width >= 370
                                        text: root.sections[root.page].detail
                                        color: Theme.secondaryText
                                        font.family: Theme.fontFamily
                                        font.pointSize: 9
                                    }
                                    Text {
                                        text: root.sections[root.page].label
                                        color: Theme.text
                                        font.family: Theme.fontFamily
                                        font.pointSize: Theme.titleSize
                                        font.weight: Font.DemiBold
                                    }
                                }

                                NavButton {
                                    objectName: "openShares"
                                    visible: root.page === 2
                                    compact: detailPane.width < 440
                                    label: qsTr("Text and links")
                                    symbol: "copy"
                                    onClicked: shareDialog.open()
                                }
                                NavButton {
                                    Layout.preferredWidth: 52
                                    compact: true
                                    label: qsTr("Refresh")
                                    symbol: "↻"
                                    onClicked: Service.refresh()
                                }
                            }

                            Item {
                                Layout.fillWidth: true
                                Layout.fillHeight: true

                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.margins: root.panelInset
                                    spacing: Theme.space2

                                    ColumnLayout {
                                        visible: root.page === 2
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        spacing: Theme.space2
                                        RowLayout {
                                            Layout.fillWidth: true
                                            Text {
                                                Layout.fillWidth: true
                                                text: qsTr("Send to phone")
                                                color: Theme.text
                                                font.family: Theme.fontFamily
                                                font.pointSize: 17
                                                font.weight: Font.DemiBold
                                            }
                                            NavButton {
                                                label: root.fileSendOpen ? qsTr("Hide") : qsTr("Choose file")
                                                symbol: root.fileSendOpen ? "−" : "+"
                                                onClicked: root.fileSendOpen = !root.fileSendOpen
                                            }
                                        }
                                        Text {
                                            visible: root.fileSendOpen
                                            Layout.fillWidth: true
                                            text: qsTr("Choose a target phone, then a local file. The phone must open LinkDeck and save it.")
                                            color: Theme.secondaryText
                                            wrapMode: Text.WordWrap
                                        }
                                        ListView {
                                            visible: root.fileSendOpen && Service.deviceCount > 0
                                            Layout.fillWidth: true
                                            Layout.preferredHeight: visible ? Math.min(Service.deviceCount * 52, 104) : 0
                                            model: Service.devices
                                            clip: true
                                            delegate: RowLayout {
                                                id: sendTarget
                                                required property string deviceId
                                                required property string deviceName
                                                width: ListView.view.width
                                                height: 52
                                                Text {
                                                    Layout.fillWidth: true
                                                    text: sendTarget.deviceName
                                                    textFormat: Text.PlainText
                                                    color: Theme.secondaryText
                                                    elide: Text.ElideRight
                                                }
                                                NavButton {
                                                    label: qsTr("Select file")
                                                    symbol: "→"
                                                    onClicked: Service.chooseFile(sendTarget.deviceId)
                                                }
                                            }
                                        }
                                        Text {
                                            visible: Service.fileStatus.length > 0
                                            Layout.fillWidth: true
                                            text: Service.fileStatus
                                            color: Theme.accent
                                            wrapMode: Text.WordWrap
                                        }
                                        Text {
                                            visible: Service.outgoingFiles.length > 0
                                            text: qsTr("Waiting on phones: %1").arg(Service.outgoingFiles.length)
                                            color: Theme.secondaryText
                                            font.pointSize: 9
                                        }
                                        ListView {
                                            visible: Service.outgoingFiles.length > 0
                                            Layout.fillWidth: true
                                            Layout.preferredHeight: visible ? Math.min(Service.outgoingFiles.length * 62, 124) : 0
                                            model: Service.outgoingFiles
                                            clip: true
                                            delegate: RowLayout {
                                                id: outboundDelegate
                                                required property var modelData
                                                width: ListView.view.width
                                                height: 62
                                                Text {
                                                    Layout.fillWidth: true
                                                    text: String(outboundDelegate.modelData.fileName) + " · " + String(outboundDelegate.modelData.deviceName)
                                                    textFormat: Text.PlainText
                                                    color: Theme.text
                                                    elide: Text.ElideRight
                                                }
                                                NavButton {
                                                    label: qsTr("Cancel")
                                                    symbol: "×"
                                                    onClicked: Service.cancelOutgoingFile(String(outboundDelegate.modelData.deviceId), String(outboundDelegate.modelData.id))
                                                }
                                            }
                                        }
                                        RowLayout {
                                            Layout.fillWidth: true
                                            Text {
                                                Layout.fillWidth: true
                                                text: qsTr("Transfer history")
                                                color: Theme.text
                                                font.family: Theme.fontFamily
                                                font.pointSize: 17
                                                font.weight: Font.DemiBold
                                            }
                                            NavButton {
                                                visible: Service.transfers.length > 0
                                                label: qsTr("Clear history")
                                                symbol: "×"
                                                onClicked: Service.clearTransferHistory()
                                            }
                                        }
                                        Text {
                                            Layout.fillWidth: true
                                            text: qsTr("Approved incoming files go to %1; selected media goes to Pictures/LinkDeck by date. Existing files receive a safe new name.").arg(Service.transferInbox || qsTr("your Downloads folder"))
                                            color: Theme.secondaryText
                                            textFormat: Text.PlainText
                                            wrapMode: Text.WordWrap
                                        }
                                        Text {
                                            visible: Service.transfers.length === 0
                                            text: qsTr("No transfers yet. Choose files in the Android app or send one from here.")
                                            color: Theme.mutedText
                                            wrapMode: Text.WordWrap
                                            Layout.fillWidth: true
                                        }
                                        ListView {
                                            Layout.fillWidth: true
                                            Layout.fillHeight: true
                                            visible: Service.transfers.length > 0
                                            model: Service.transfers
                                            spacing: Theme.space1
                                            clip: true
                                            delegate: Rectangle {
                                                id: transferDelegate
                                                required property var modelData
                                                width: ListView.view.width
                                                height: 110
                                                radius: Theme.radius
                                                color: Theme.surfaceRaised
                                                RowLayout {
                                                    anchors.fill: parent
                                                    anchors.margins: Theme.space2
                                                    spacing: Theme.space2
                                                    ColumnLayout {
                                                        Layout.fillWidth: true
                                                        Text {
                                                            Layout.fillWidth: true
                                                            text: String(transferDelegate.modelData.fileName) + " · " + String(transferDelegate.modelData.deviceName)
                                                            textFormat: Text.PlainText
                                                            color: Theme.text
                                                            font.pointSize: 11
                                                            font.weight: Font.DemiBold
                                                            elide: Text.ElideRight
                                                        }
                                                        Text {
                                                            text: transferDelegate.modelData.state === "queued" ? qsTr("Waiting on phone") : transferDelegate.modelData.state === "awaiting_approval" ? qsTr("Waiting for your approval") : transferDelegate.modelData.state === "completed" ? transferDelegate.modelData.direction === "outgoing" ? qsTr("Saved on phone") : qsTr("Completed") : transferDelegate.modelData.state === "interrupted" ? qsTr("Interrupted — retry on phone") : transferDelegate.modelData.state === "declined" ? transferDelegate.modelData.direction === "outgoing" ? qsTr("Canceled") : qsTr("Declined") : transferDelegate.modelData.state === "failed" ? transferDelegate.modelData.errorCode === "CONFLICT" ? qsTr("Already imported") : transferDelegate.modelData.errorCode === "SIZE_LIMIT" ? qsTr("Not enough space") : transferDelegate.modelData.errorCode === "HASH_MISMATCH" ? qsTr("Failed verification") : qsTr("Transfer failed") : qsTr("%1 / %2 bytes received").arg(transferDelegate.modelData.confirmedBytes).arg(transferDelegate.modelData.size)
                                                            color: Theme.secondaryText
                                                            font.pointSize: 9
                                                        }
                                                    }
                                                    NavButton {
                                                        visible: transferDelegate.modelData.state === "awaiting_approval"
                                                        label: qsTr("Decline")
                                                        symbol: "×"
                                                        onClicked: Service.rejectTransfer(String(transferDelegate.modelData.id))
                                                    }
                                                    NavButton {
                                                        visible: transferDelegate.modelData.state === "awaiting_approval"
                                                        label: transferDelegate.modelData.purpose === "photo" ? qsTr("Import") : qsTr("Accept")
                                                        symbol: "↓"
                                                        current: true
                                                        onClicked: Service.approveTransfer(String(transferDelegate.modelData.id))
                                                    }
                                                }
                                            }
                                        }
                                    }

                                    MessageComposer {
                                        id: messageComposer
                                        visible: root.page === 8 || (root.composingMessage && root.peoplePage)
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        onClosed: {
                                            if (root.page === 8)
                                                root.page = 6;
                                            else
                                                root.composingMessage = false;
                                        }
                                    }

                                    Loader {
                                        id: dialerLoader
                                        objectName: "dialerLoader"
                                        active: root.page === 5 || root.page === 6
                                        visible: active && !root.composingMessage
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        sourceComponent: ContactDialer {
                                            id: contactsDialer
                                            selectedEntry: root.dialerEntryOverride || (root.selectedIndex >= 0 && root.contextItems.length > root.selectedIndex ? root.contextItems[root.selectedIndex] : null)
                                            onCallRequested: function (number) {
                                                root.openCommunication("call", {
                                                    name: contactsDialer.recipientName,
                                                    number: number,
                                                    photoUrl: contactsDialer.recipientPhoto
                                                });
                                            }
                                            onMessageRequested: function (number) {
                                                root.openCommunication("message", {
                                                    name: contactsDialer.recipientName,
                                                    number: number,
                                                    photoUrl: contactsDialer.recipientPhoto
                                                });
                                            }
                                        }
                                    }

                                    Flickable {
                                        id: settingsScroll
                                        visible: root.page === 7
                                        onVisibleChanged: {
                                            if (visible)
                                                Service.refreshStartup();
                                        }
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        clip: true
                                        contentHeight: settingsColumn.implicitHeight
                                        boundsBehavior: Flickable.StopAtBounds
                                        Column {
                                            id: settingsColumn
                                            width: settingsScroll.width
                                            spacing: Theme.space2
                                            ColumnLayout {
                                                width: settingsColumn.width
                                                spacing: Theme.space2

                                                Text {
                                                    text: qsTr("Your phone")
                                                    color: Theme.text
                                                    font.family: Theme.fontFamily
                                                    font.pointSize: 17
                                                    font.weight: Font.DemiBold
                                                }
                                                Text {
                                                    visible: Service.deviceCount === 0
                                                    text: qsTr("No devices are paired yet. Create an invitation to connect your phone.")
                                                    wrapMode: Text.WordWrap
                                                    color: Theme.secondaryText
                                                    font.family: Theme.fontFamily
                                                    font.pointSize: 11
                                                }
                                                NavButton {
                                                    label: qsTr("Pair a phone")
                                                    symbol: "+"
                                                    current: true
                                                    onClicked: {
                                                        root.pairingOpen = true;
                                                    }
                                                }
                                                ListView {
                                                    Layout.fillWidth: true
                                                    Layout.preferredHeight: Math.min(3, Service.deviceCount) * 74
                                                    visible: Service.deviceCount > 0
                                                    model: Service.devices
                                                    reuseItems: true
                                                    spacing: Theme.space1
                                                    delegate: Rectangle {
                                                        id: deviceDelegate
                                                        required property string deviceId
                                                        required property string deviceName
                                                        required property string platform
                                                        required property string lastSeen
                                                        required property bool online
                                                        width: ListView.view.width
                                                        height: 66
                                                        radius: 12
                                                        color: Theme.surfaceRaised

                                                        RowLayout {
                                                            anchors.fill: parent
                                                            anchors.margins: Theme.space1
                                                            Text {
                                                                Layout.fillWidth: true
                                                                text: deviceDelegate.deviceName + " · " + deviceDelegate.platform
                                                                textFormat: Text.PlainText
                                                                color: Theme.text
                                                                font.family: Theme.fontFamily
                                                                font.pointSize: 11
                                                            }
                                                            Text {
                                                                text: deviceDelegate.online ? qsTr("Connected") : qsTr("Offline")
                                                                color: deviceDelegate.online ? Theme.accent : Theme.mutedText
                                                                font.pointSize: 9
                                                            }
                                                            NavButton {
                                                                Layout.preferredWidth: 128
                                                                label: qsTr("Unpair")
                                                                symbol: "×"
                                                                onClicked: root.pendingRevokeId = deviceDelegate.deviceId
                                                            }
                                                        }
                                                    }
                                                }
                                            }
                                            Text {
                                                text: qsTr("Appearance")
                                                color: Theme.text
                                                font.family: Theme.fontFamily
                                                font.pointSize: 17
                                                font.weight: Font.DemiBold
                                            }
                                            SettingsToggle {
                                                width: Math.min(parent.width, 620)
                                                label: qsTr("Dark appearance")
                                                description: qsTr("Charcoal surfaces with a soft cyan accent.")
                                                checked: Theme.dark
                                                onToggled: Theme.dark = checked
                                            }
                                            SettingsToggle {
                                                width: Math.min(parent.width, 620)
                                                label: qsTr("Transparency")
                                                description: qsTr("Let soft color show through the glass panels.")
                                                checked: Theme.transparencyEnabled
                                                onToggled: Theme.transparencyEnabled = checked
                                            }
                                            SettingsToggle {
                                                width: Math.min(parent.width, 620)
                                                label: qsTr("Depth and blur")
                                                description: qsTr("Add soft shadows and frosted menus.")
                                                checked: Theme.effectsEnabled
                                                onToggled: Theme.effectsEnabled = checked
                                            }
                                            SettingsToggle {
                                                width: Math.min(parent.width, 620)
                                                label: qsTr("Reduce motion")
                                                description: qsTr("Keep transitions and movement to a minimum.")
                                                checked: Theme.reducedMotion
                                                onToggled: Theme.reducedMotion = checked
                                            }
                                            Text {
                                                text: qsTr("Background connection")
                                                color: Theme.text
                                                font.family: Theme.fontFamily
                                                font.pointSize: 17
                                                font.weight: Font.DemiBold
                                            }
                                            Text {
                                                width: Math.min(parent.width, 560)
                                                text: qsTr("The phone connection runs independently of this window. Choose whether the service starts when you log in.")
                                                color: Theme.secondaryText
                                                font.family: Theme.fontFamily
                                                font.pointSize: 10
                                                wrapMode: Text.WordWrap
                                            }
                                            NavButton {
                                                visible: Service.startupAvailable
                                                enabled: !Service.startupBusy
                                                label: Service.startupEnabled ? qsTr("Turn off login startup") : qsTr("Start at login")
                                                symbol: Service.startupEnabled ? "×" : "↗"
                                                onClicked: Service.setStartupEnabled(!Service.startupEnabled)
                                            }
                                            Text {
                                                width: Math.min(parent.width, 560)
                                                text: Service.startupStatus
                                                color: Theme.secondaryText
                                                font.family: Theme.fontFamily
                                                font.pointSize: 10
                                                wrapMode: Text.WordWrap
                                            }
                                            Text {
                                                text: qsTr("Notification history")
                                                color: Theme.text
                                                font.family: Theme.fontFamily
                                                font.pointSize: 17
                                                font.weight: Font.DemiBold
                                            }
                                            Text {
                                                text: qsTr("Active notifications remain visible. Removed items are kept for the selected period.")
                                                color: Theme.secondaryText
                                                font.family: Theme.fontFamily
                                                font.pointSize: 10
                                                wrapMode: Text.WordWrap
                                                width: Math.min(parent.width, 560)
                                            }
                                            Flow {
                                                width: parent.width
                                                spacing: Theme.space1
                                                NavButton {
                                                    label: qsTr("Off")
                                                    symbol: "0"
                                                    current: Service.notificationRetentionDays === 0
                                                    onClicked: Service.setNotificationRetentionDays(0)
                                                }
                                                NavButton {
                                                    label: qsTr("7 days")
                                                    symbol: "7"
                                                    current: Service.notificationRetentionDays === 7
                                                    onClicked: Service.setNotificationRetentionDays(7)
                                                }
                                                NavButton {
                                                    label: qsTr("30 days")
                                                    symbol: "30"
                                                    current: Service.notificationRetentionDays === 30
                                                    onClicked: Service.setNotificationRetentionDays(30)
                                                }
                                            }
                                            Text {
                                                width: parent.width
                                                wrapMode: Text.WordWrap
                                                text: qsTr("Desktop alerts show the app icon, title, and notification details.")
                                                color: Theme.secondaryText
                                                font.family: Theme.fontFamily
                                                font.pointSize: 11
                                            }
                                            Text {
                                                text: qsTr("Incoming file folder")
                                                color: Theme.text
                                                font.family: Theme.fontFamily
                                                font.pointSize: 17
                                                font.weight: Font.DemiBold
                                            }
                                            Text {
                                                width: Math.min(parent.width, 560)
                                                text: Service.transferInbox
                                                textFormat: Text.PlainText
                                                wrapMode: Text.WrapAnywhere
                                                color: Theme.secondaryText
                                                font.pointSize: 10
                                            }
                                            Flow {
                                                width: parent.width
                                                spacing: Theme.space1
                                                NavButton {
                                                    label: qsTr("Choose folder")
                                                    symbol: "…"
                                                    onClicked: Service.chooseTransferInbox()
                                                }
                                                NavButton {
                                                    label: qsTr("Use default")
                                                    symbol: "↺"
                                                    onClicked: Service.resetTransferInbox()
                                                }
                                            }
                                            Text {
                                                visible: Service.inboxStatus !== ""
                                                width: Math.min(parent.width, 560)
                                                text: Service.inboxStatus
                                                textFormat: Text.PlainText
                                                color: Theme.secondaryText
                                                wrapMode: Text.WordWrap
                                            }
                                            Text {
                                                text: qsTr("About and licenses")
                                                color: Theme.text
                                                font.family: Theme.fontFamily
                                                font.pointSize: 17
                                                font.weight: Font.DemiBold
                                            }
                                            Text {
                                                width: Math.min(parent.width, 560)
                                                text: qsTr("LinkDeck source: Apache-2.0. This application uses dynamically linked Qt 6 under LGPLv3. Package license files are installed in /usr/share/doc/linkdeck.")
                                                color: Theme.secondaryText
                                                font.family: Theme.fontFamily
                                                font.pointSize: 10
                                                wrapMode: Text.WordWrap
                                            }
                                        }
                                    }
                                }
                            }

                            RowLayout {
                                visible: root.page === 7
                                Layout.fillWidth: true
                                Layout.leftMargin: root.panelInset
                                Layout.rightMargin: root.panelInset
                                Layout.bottomMargin: Theme.space2
                                Text {
                                    Layout.fillWidth: true
                                    text: qsTr("LOCAL ONLY  ·  NO ACCOUNT REQUIRED")
                                    color: Theme.mutedText
                                    font.family: Theme.fontFamily
                                    font.pointSize: 8
                                    font.letterSpacing: 1
                                }
                                T.AbstractButton {
                                    id: quitButton
                                    implicitWidth: implicitContentWidth + 24
                                    implicitHeight: 44
                                    padding: 12
                                    text: qsTr("Quit LinkDeck")
                                    Accessible.name: text
                                    onClicked: Service.quitAll()
                                    contentItem: Text {
                                        text: quitButton.text
                                        color: Theme.secondaryText
                                        font.family: Theme.fontFamily
                                        font.pointSize: 9
                                        verticalAlignment: Text.AlignVCenter
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    C.Drawer {
        id: phoneDrawer
        objectName: "phoneDrawer"
        parent: scene
        width: Math.min(360, root.width - 32)
        height: root.height - windowChrome.height
        y: windowChrome.height
        edge: Qt.LeftEdge
        modal: true
        interactive: root.sidebarCollapsed
        padding: 0
        contentItem: Item {}
        background: Rectangle {
            color: Theme.rail
        }
        enter: Transition {
            NumberAnimation {
                property: "position"
                duration: Theme.motionNormal
                easing.type: Easing.OutCubic
            }
        }
        exit: Transition {
            NumberAnimation {
                property: "position"
                duration: Theme.motionFast
            }
        }
    }
    C.Drawer {
        id: contactsDrawer
        objectName: "contactsDrawer"
        parent: scene
        width: Math.min(380, root.width - 32)
        height: root.height - windowChrome.height - Theme.headerHeight
        y: windowChrome.height + Theme.headerHeight
        edge: Qt.LeftEdge
        modal: true
        interactive: root.compactPeople
        padding: 0
        contentItem: Item {}
        background: Rectangle {
            color: Theme.surface
        }
        enter: Transition {
            NumberAnimation {
                property: "position"
                duration: Theme.motionNormal
                easing.type: Easing.OutCubic
            }
        }
        exit: Transition {
            NumberAnimation {
                property: "position"
                duration: Theme.motionFast
            }
        }
    }

    WindowResizeEdges {
        anchors.fill: parent
        targetWindow: root
        z: 20
    }

    CallWindow {
        id: callWindow
    }

    Loader {
        anchors.fill: parent
        anchors.topMargin: windowChrome.height
        active: root.needsPairing || root.pairingOpen
        z: 9
        sourceComponent: Component {
            PairingDialog {
                onboarding: root.needsPairing
                backdropSource: scene
                onClosed: root.pairingOpen = false
            }
        }
    }

    Loader {
        anchors.fill: parent
        active: root.pendingRevokeId !== ""
        z: 10
        sourceComponent: Component {
            Rectangle {
                color: "#b0101c23"
                Accessible.role: Accessible.Dialog
                Accessible.name: qsTr("Unpair device confirmation")

                Rectangle {
                    width: 390
                    height: 188
                    anchors.centerIn: parent
                    radius: Theme.radius
                    color: Theme.surfaceRaised
                    border.color: Theme.outline

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: Theme.space3
                        Text {
                            text: qsTr("Unpair this device?")
                            color: Theme.text
                            font.family: Theme.fontFamily
                            font.pointSize: 17
                            font.weight: Font.DemiBold
                        }
                        Text {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: qsTr("The device will lose access and must pair again to reconnect.")
                            color: Theme.secondaryText
                            font.family: Theme.fontFamily
                            font.pointSize: 10
                        }
                        Item {
                            Layout.fillHeight: true
                        }
                        RowLayout {
                            Layout.alignment: Qt.AlignRight
                            NavButton {
                                label: qsTr("Cancel")
                                symbol: "×"
                                onClicked: root.pendingRevokeId = ""
                            }
                            NavButton {
                                label: qsTr("Unpair")
                                symbol: "−"
                                current: true
                                onClicked: {
                                    Service.revokeDevice(root.pendingRevokeId);
                                    root.pendingRevokeId = "";
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
