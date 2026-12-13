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

    readonly property bool canSearch: !needsPairing && !pairingOpen && !fileDialog.visible
        && !shareDialog.visible && !diagnostics.visible && !notificationCenter.visible && pendingRevokeId === ""
    function openSearch(): void {
        if (!canSearch) return;
        contactsDrawer.close();
        phoneDrawer.close();
        globalSearch.open();
    }
    Shortcut {
        sequence: "Ctrl+K"
        enabled: root.canSearch && !globalSearch.visible
        onActivated: root.openSearch()
    }
    GlobalSearch {
        id: globalSearch
        notices: root.visibleNotifications
        drafts: messageComposer.drafts
        onChosen: (kind, entry) => {
            if (kind === "notice") {
                notificationCenter.reveal(entry);
            } else if (kind === "photo") {
                root.page = 3;
                listPane.previewPhoto(entry);
            } else if (kind === "transfer") {
                root.page = 2;
                transfersPane.revealTransfer(entry.id);
            } else if (kind === "contact") {
                root.showContacts();
                const key = root.itemKey(entry);
                const index = root.contextItems.findIndex(item => root.itemKey(item) === key);
                listPane.revealContact(entry, index);
                root.selectedItemKey = key;
                root.selectedIndex = index;
                if (index < 0) root.dialerEntryOverride = entry;
            } else if (kind === "draft" || kind === "compose") {
                root.page = 6;
                root.openCommunication("message", entry);
            }
        }
    }
    onCanSearchChanged: if (!canSearch && globalSearch?.visible) globalSearch.close()
    ConnectionDialog { id: diagnostics }
    NotificationCenter {
        id: notificationCenter
        notices: root.visibleNotifications
    }
    ShareDialog { id: shareDialog }
    onVisibleChanged: if (!visible) {
        globalSearch.close();
        if (shareDialog.clipboardMode) shareDialog.close();
    }
    Shortcut {
        sequence: "Ctrl+Shift+V"
        enabled: !globalSearch.visible && !root.needsPairing && !root.pairingOpen && !fileDialog.visible && !diagnostics.visible
            && !notificationCenter.visible && root.pendingRevokeId === "" && !shareDialog.sending
        onActivated: {
            phoneDrawer.close();
            contactsDrawer.close();
            shareDialog.clipboardMode = true;
            shareDialog.open();
        }
    }
    FileSendDialog {
        id: fileDialog
        onQueued: {
            root.page = 2;
            transfersPane.resetView();
        }
    }
    DropArea {
        id: fileDrop
        objectName: "windowFileDrop"
        anchors.fill: parent
        z: 20
        enabled: !globalSearch.visible && !fileDialog.visible && !root.needsPairing && !root.pairingOpen && root.pendingRevokeId === ""
            && !shareDialog.visible && !diagnostics.visible && !notificationCenter.visible
            && !phoneDrawer.visible && !contactsDrawer.visible
        onEntered: drag => drag.accepted = drag.hasUrls && !!(drag.supportedActions & Qt.CopyAction)
        onDropped: drop => {
            Service.addFiles(drop.urls);
            drop.accept(Qt.CopyAction);
            fileDialog.open();
        }
        Rectangle {
            visible: fileDrop.containsDrag
            anchors.fill: parent
            color: Theme.scrim
            Rectangle {
                anchors.centerIn: parent
                width: 360
                height: 152
                color: Theme.surfaceRaised
                radius: Theme.panelRadius
                border.color: Theme.accent
                border.width: 2
                ColumnLayout {
                    anchors.centerIn: parent
                    spacing: 14
                    LineIcon {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.preferredWidth: 36
                        Layout.preferredHeight: 36
                        name: "files"
                        color: Theme.accent
                    }
                    Text {
                        text: qsTr("Drop to review files")
                        color: Theme.text
                        font.pixelSize: 20
                        font.weight: Font.DemiBold
                    }
                }
            }
        }
    }

    property int page: 0
    property var notificationDrafts: ({})
    property int selectedIndex: -1
    property bool trayAvailable: false
    property string pendingRevokeId: ""
    property bool pairingOpen: false
    readonly property bool needsPairing: Service.deviceCount === 0
    property bool initialLoading: true
    readonly property bool compact: width < 1300
    readonly property bool sidebarCollapsed: width < 1120
    readonly property bool shortSidebar: height < 700
    onShortSidebarChanged: phoneSidebar.keepTopAnchored()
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
    function trayAction(action: string): void {
        if (needsPairing || pairingOpen || pendingRevokeId !== "" || fileDialog.visible)
            return;
        globalSearch.close();
        notificationCenter.close();
        diagnostics.close();
        phoneDrawer.close();
        contactsDrawer.close();
        if (action === "share") {
            shareDialog.open();
            return;
        }
        shareDialog.close();
        if (action === "settings") {
            page = 7;
        } else if (action === "send") {
            page = 2;
            fileDialog.open();
        } else if (action === "transfers") {
            page = 2;
            const pending = Service.transfers.find(item => item.state === "awaiting_approval");
            if (pending)
                transfersPane.revealTransfer(String(pending.id));
        }
    }

    function startPairing() {
        root.pairingOpen = true;
    }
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
            0: { label: qsTr("Home"), detail: "" },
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
        items: root.peoplePage ? root.contextItems : []
    }

    onPageChanged: {
        contactsDrawer.close();
        selectedItemKey = "";
        selectedIndex = -1;
        composingMessage = false;
        dialerEntryOverride = null;
        callSearch = "";
        listPane.resetForPage(page);
        Qt.callLater(function () {
            listPane.scrollToTop();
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
        sequence: "Ctrl+Shift+N"
        enabled: !globalSearch.visible && !fileDialog.visible && !root.needsPairing && !root.pairingOpen && !shareDialog.visible && !diagnostics.visible
            && !notificationCenter.visible && root.pendingRevokeId === ""
        onActivated: {
            phoneDrawer.close();
            contactsDrawer.close();
            notificationCenter.open();
        }
    }
    Shortcut {
        sequence: "Ctrl+0"
        enabled: !globalSearch.visible && !fileDialog.visible && !root.needsPairing && !root.pairingOpen && !shareDialog.opened
        onActivated: root.page = 0
    }
    Shortcut {
        sequence: "Ctrl+1"
        enabled: !globalSearch.visible && !fileDialog.visible && !root.needsPairing && !root.pairingOpen
        onActivated: root.page = 5
    }
    Shortcut {
        sequence: "Ctrl+2"
        enabled: !globalSearch.visible && !fileDialog.visible && !root.needsPairing && !root.pairingOpen
        onActivated: root.page = 3
    }
    Shortcut {
        sequence: "Ctrl+3"
        enabled: !globalSearch.visible && !fileDialog.visible && !root.needsPairing && !root.pairingOpen
        onActivated: root.page = 6
    }
    Shortcut {
        sequence: "Ctrl+4"
        enabled: !globalSearch.visible && !fileDialog.visible && !root.needsPairing && !root.pairingOpen
        onActivated: root.page = 2
    }
    Shortcut {
        sequence: "Ctrl+5"
        enabled: !globalSearch.visible && !fileDialog.visible && !root.needsPairing && !root.pairingOpen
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
                        phoneSidebar.showTop();
                    }
                    onNotificationsRequested: {
                        phoneDrawer.open();
                        if (root.visibleNotifications.length)
                            phoneSidebar.showFirstNotification();
                    }
                }
                PhoneSidebar {
                    id: phoneSidebar
                    parent: root.sidebarCollapsed ? phoneDrawer.contentItem : sidebarSlot
                    anchors.fill: parent
                    shortLayout: root.shortSidebar
                    notificationCount: root.visibleNotifications.length
                    onManageRequested: {
                        phoneDrawer.close();
                        notificationCenter.open();
                    }
                    notifications: noticesModel
                    initialLoading: root.initialLoading
                    drafts: root.notificationDrafts
                    onPairRequested: root.startPairing()
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0
                AppHeader {
                    Layout.fillWidth: true
                    Layout.preferredHeight: Theme.headerHeight
                    page: root.page
                    onPageRequested: function (target) {
                        root.page = target;
                    }
                    onSearchRequested: root.openSearch()
                    onActiveCallsRequested: {
                        callWindow.raise();
                        callWindow.requestActivate();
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
                        ContextListPane {
                            id: listPane
                            parent: root.compactPeople ? contactsDrawer.contentItem : listSlot
                            anchors.fill: parent
                            page: root.page
                            peoplePage: root.peoplePage
                            items: root.contextItems
                            selectedIndex: root.selectedIndex
                            initialLoading: root.initialLoading
                            listModel: contextModel
                            onItemSelected: function (index) {
                                root.selectItem(index);
                            }
                            onPageRequested: function (target) {
                                root.page = target;
                            }
                            onContactsRequested: root.showContacts()
                            onCallSearchEdited: function (text) {
                                root.callSearch = text;
                            }
                            onCommunicationRequested: function (mode, entry) {
                                root.openCommunication(mode, entry);
                            }
                            onDismissRequested: contactsDrawer.close()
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

                                    Loader {
                                        active: root.page === 0 && !root.needsPairing
                                        visible: active
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        sourceComponent: HomePane {
                                            onDiagnosticsRequested: diagnostics.open()
                                            onShareRequested: shareDialog.open()
                                            onPageRequested: target => root.page = target
                                            onFileRequested: fileDialog.open()
                                            onTransferRequested: function (fileId) {
                                                root.page = 2;
                                                transfersPane.revealTransfer(fileId);
                                            }
                                            onPhotoRequested: function (entry) {
                                                root.page = 3;
                                                listPane.previewPhoto(entry);
                                            }
                                            onCallRequested: function (entry) {
                                                root.page = 5;
                                                root.selectItem(root.contextItems.findIndex(item => root.itemKey(item) === root.itemKey(entry)));
                                            }
                                        }
                                    }

                                    TransfersPane {
                                        id: transfersPane
                                        onRetryRequested: (fileId, deviceId, fileName) => {
                                            Service.reviewRetry(fileId);
                                            fileDialog.retryDevice = deviceId;
                                            fileDialog.retryName = fileName;
                                            fileDialog.open();
                                        }
                                        onFileRequested: fileDialog.open()
                                        visible: root.page === 2
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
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

                                    SettingsPane {
                                        onDiagnosticsRequested: diagnostics.open()
                                        onNotificationsRequested: notificationCenter.open()
                                        visible: root.page === 7
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        onPairRequested: root.startPairing()
                                        onUnpairRequested: function (deviceId) {
                                            root.pendingRevokeId = deviceId;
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
                onDiagnosticsRequested: diagnostics.open()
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
            UnpairDialog {
                onCancelled: root.pendingRevokeId = ""
                onConfirmed: {
                    Service.revokeDevice(root.pendingRevokeId);
                    root.pendingRevokeId = "";
                }
            }
        }
    }
}
