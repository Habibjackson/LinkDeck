pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T

// The middle column: photo list or grid, recent calls, or contacts, with
// its search field and paging control.
Rectangle {
    id: pane
    // The page shown by the window: 2 transfers, 3 photos, 5 recent calls,
    // 6 contacts, 8 messages.
    property int page: 0
    property bool peoplePage: false
    property var items: []
    property var callThreads: []
    property int selectedIndex: -1
    property bool initialLoading: false
    property var sections: ({})
    required property SnapshotListModel listModel
    readonly property var section: pane.sections[pane.page] || ({})

    signal itemSelected(int index)
    signal pageRequested(int target)
    signal contactsRequested
    signal callSearchEdited(string text)
    signal communicationRequested(string mode, var entry)
    // Asks the owner to close the drawer that hosts this pane on narrow windows.
    signal dismissRequested

    // Clears the search for a page change. The new page is passed in because
    // the page binding may not have updated yet when the window calls this.
    function resetForPage(newPage) {
        contactSearch.text = "";
        if (newPage === 6 || newPage === 8)
            searchDelay.restart();
    }
    function scrollToTop() {
        contextList.positionViewAtBeginning();
        peopleList.positionViewAtBeginning();
        photoGrid.positionViewAtBeginning();
    }

    objectName: "listPane"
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
        visible: pane.page === 3 && Service.photoImportStatus !== ""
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
            visible: !pane.peoplePage
            Layout.fillWidth: true
            Layout.leftMargin: Theme.space3
            Layout.rightMargin: Theme.space2
            Layout.topMargin: Theme.space4
            spacing: 0
            Text {
                Layout.fillWidth: true
                text: pane.section.label
                color: Theme.text
                font.family: Theme.fontFamily
                font.pointSize: 24
                font.weight: Font.DemiBold
            }
            IconButton {
                visible: pane.page === 3
                label: qsTr("Sync photos")
                iconName: "refresh"
                onClicked: if (Service.deviceInfo.length)
                    Service.syncPhone(String(Service.deviceInfo[0].id))
            }
            IconButton {
                visible: pane.page === 3
                label: qsTr("List view")
                iconName: "list"
                selected: !Theme.photoGrid
                onClicked: Theme.photoGrid = false
            }
            IconButton {
                visible: pane.page === 3
                label: qsTr("Grid view")
                iconName: "grid"
                selected: Theme.photoGrid
                onClicked: Theme.photoGrid = true
            }
        }
        Text {
            visible: !pane.peoplePage
            Layout.fillWidth: true
            Layout.leftMargin: Theme.space3
            Layout.rightMargin: Theme.space3
            Layout.topMargin: 9
            Layout.bottomMargin: Theme.space2
            text: pane.page === 5 ? qsTr("Recent") : pane.page === 3 ? qsTr("On your phone") : pane.page === 6 ? qsTr("People") : pane.section.detail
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
            visible: pane.page === 5 || pane.page === 6
            Layout.fillWidth: true
            Layout.leftMargin: Theme.space3
            Layout.rightMargin: Theme.space3
            Layout.topMargin: Theme.space2
            spacing: 6
            NavButton {
                Layout.fillWidth: true
                label: qsTr("Recents")
                symbol: "calls"
                current: pane.page === 5
                onClicked: pane.pageRequested(5)
            }
            NavButton {
                objectName: "contactsTab"
                Layout.fillWidth: true
                label: qsTr("Contacts")
                symbol: "contacts"
                current: pane.page === 6
                onClicked: pane.contactsRequested()
            }
        }
        T.TextField {
            id: contactSearch
            visible: pane.peoplePage
            Layout.fillWidth: true
            Layout.leftMargin: Theme.space3
            Layout.rightMargin: Theme.space3
            Layout.topMargin: Theme.space3
            Layout.bottomMargin: Theme.space2
            Layout.preferredHeight: 44
            placeholderText: pane.page === 5 ? qsTr("Search recent calls") : qsTr("Search contacts")
            leftPadding: 38
            rightPadding: 12
            font.family: Theme.fontFamily
            font.pointSize: 10
            color: Theme.text
            selectionColor: Theme.accent
            Accessible.name: placeholderText
            onTextChanged: {
                pane.itemSelected(-1);
                if (pane.page === 5)
                    pane.callSearchEdited(text);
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
            onTriggered: if (pane.page === 6 || pane.page === 8)
                Service.searchPhoneContacts(contactSearch.text)
        }
        Text {
            visible: pane.items.length === 0
            Layout.fillWidth: true
            Layout.leftMargin: Theme.space3
            Layout.rightMargin: Theme.space3
            Layout.topMargin: Theme.space3
            text: pane.initialLoading && Service.deviceCount > 0 ? qsTr("Loading your phone data…") : pane.page === 3 ? qsTr("Allow photos in the Android app to see them here.") : (pane.page === 6 || pane.page === 8) ? qsTr("Allow contacts in the Android app to see them here.") : pane.page === 5 ? qsTr("Recent calls will appear here after Android access is granted.") : qsTr("Choose a section or use the controls on the right.")
            color: Theme.mutedText
            wrapMode: Text.WordWrap
            font.pointSize: 10
        }
        ListView {
            id: contextList
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: pane.items.length > 0 && !pane.peoplePage && (pane.page !== 3 || !Theme.photoGrid)
            model: pane.listModel
            onVisibleChanged: if (visible && pane.page === 3)
                Qt.callLater(function () {
                    contextList.forceLayout();
                    contextList.positionViewAtIndex(pane.selectedIndex, ListView.Contain);
                })
            spacing: 0
            clip: true
            reuseItems: true
            delegate: T.AbstractButton {
                id: contextCard
                required property int index
                required property var modelData
                readonly property string primaryText: pane.page === 3 || pane.page === 2 ? String(modelData.fileName || "") : pane.page === 6 || pane.page === 5 ? String(modelData.name || modelData.number || "") : pane.page === 4 ? String(modelData.title || modelData.app || "") : String(modelData.text || "")
                readonly property bool repeatedCallerName: pane.page === 5 && pane.callThreads.filter(function (call) {
                    return String(call.name || "") === String(contextCard.modelData.name || "");
                }).length > 1
                width: ListView.view.width
                height: 92
                leftPadding: Theme.space3
                rightPadding: Theme.space3
                activeFocusOnTab: true
                Accessible.name: primaryText
                onClicked: {
                    pane.itemSelected(index);
                    if (pane.page === 3)
                        Service.openPhonePhoto(String(modelData.deviceId), String(modelData.id));
                }
                background: Rectangle {
                    color: pane.selectedIndex === contextCard.index ? Theme.selectedRow : contextCard.hovered ? Theme.surfaceRaised : "transparent"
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
                        height: pane.selectedIndex === contextCard.index ? 28 : 0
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
                        visible: pane.page === 5 || pane.page === 6
                        name: contextCard.primaryText
                        Layout.preferredWidth: 46
                        Layout.preferredHeight: 46
                        size: 46
                    }
                    Rectangle {
                        visible: !pane.peoplePage
                        Layout.preferredWidth: 50
                        Layout.preferredHeight: 50
                        radius: 7
                        color: Theme.accentSoft
                        clip: true
                        Image {
                            id: listThumbnail
                            anchors.fill: parent
                            visible: pane.page === 3
                            source: visible ? String(contextCard.modelData.thumbnailUrl || "") : ""
                            sourceSize: Qt.size(120, 120)
                            asynchronous: true
                            fillMode: Image.PreserveAspectCrop
                        }
                        AppIcon {
                            anchors.fill: parent
                            anchors.margins: 5
                            visible: pane.page === 4
                            appName: String(contextCard.modelData.app || "")
                            source: String(contextCard.modelData.iconUrl || "")
                        }
                        LineIcon {
                            anchors.centerIn: parent
                            visible: pane.page !== 4 && (pane.page !== 3 || listThumbnail.status !== Image.Ready)
                            name: pane.page === 3 ? "photos" : pane.page === 4 ? "notifications" : pane.page === 2 ? "files" : "send"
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
                                visible: pane.page === 5
                                text: pane.page === 5 ? Theme.shortDate(contextCard.modelData.atMs) : ""
                                color: Theme.mutedText
                                font.pointSize: 9
                            }
                        }
                        Text {
                            Layout.fillWidth: true
                            text: pane.page === 3 ? String(contextCard.modelData.captureDate || "") : pane.page === 6 ? String(contextCard.modelData.numbers || "") : pane.page === 5 ? contextCard.repeatedCallerName ? String(contextCard.modelData.number || "") : Theme.callLabel(String(contextCard.modelData.type || "")) : pane.page === 4 ? String(contextCard.modelData.body || contextCard.modelData.app || "") : String(contextCard.modelData.deviceName || "")
                            textFormat: Text.PlainText
                            color: pane.page === 5 && contextCard.modelData.type === "missed" ? Theme.danger : Theme.secondaryText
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
            visible: pane.peoplePage && pane.items.length > 0
            model: pane.listModel
            Layout.leftMargin: Theme.space2
            Layout.rightMargin: Theme.space2
            clip: true
            reuseItems: true
            section.property: pane.page === 5 ? "dateGroup" : ""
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
                subtitle: pane.page === 5 ? Theme.shortCallLabel(String(modelData.type || "")) : String((modelData.numbers || []).join(" · "))
                callType: pane.page === 5 ? String(modelData.type || "") : ""
                timestamp: pane.page === 5 ? Theme.recentDate(modelData.atMs) : ""
                selected: pane.selectedIndex === index
                missed: pane.page === 5 && modelData.type === "missed"
                onSelectedByUser: {
                    pane.itemSelected(index);
                    pane.dismissRequested();
                }
                photoSource: String(modelData.photoUrl || "")
                onCallRequested: {
                    pane.itemSelected(index);
                    pane.dismissRequested();
                    pane.communicationRequested("call", modelData);
                }
                onMessageRequested: {
                    pane.itemSelected(index);
                    pane.dismissRequested();
                    pane.communicationRequested("message", modelData);
                }
            }
        }
        GridView {
            id: photoGrid
            objectName: "photoGrid"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.margins: Theme.space1
            visible: pane.page === 3 && Theme.photoGrid && pane.items.length > 0
            model: pane.listModel
            cellWidth: width / Math.max(2, Math.floor(width / 180))
            onVisibleChanged: if (visible)
                Qt.callLater(function () {
                    photoGrid.forceLayout();
                    photoGrid.positionViewAtIndex(pane.selectedIndex, GridView.Contain);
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
                    pane.itemSelected(index);
                    Service.openPhonePhoto(String(modelData.deviceId), String(modelData.id));
                }
                background: Rectangle {
                    anchors.fill: parent
                    anchors.margins: 3
                    radius: Theme.radius
                    color: pane.selectedIndex === photoTile.index ? Theme.selectedRow : photoTile.hovered ? Theme.rowHover : "transparent"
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
            visible: pane.page === 3 && Service.selectedMediaHasMore || (pane.page === 6 || pane.page === 8) && Service.phoneContactsHasMore
            Layout.fillWidth: true
            Layout.leftMargin: Theme.space3
            Layout.rightMargin: Theme.space3
            Layout.bottomMargin: Theme.space2
            label: qsTr("Load more")
            symbol: "↓"
            onClicked: {
                if (pane.page === 3)
                    Service.loadMoreSelectedMedia();
                else
                    Service.loadMorePhoneContacts();
            }
        }
        Item {
            Layout.fillHeight: pane.items.length === 0
        }
    }
}
