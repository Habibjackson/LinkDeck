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
    property int selectedIndex: -1
    property bool initialLoading: false
    required property SnapshotListModel listModel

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
        photos.scrollToTop();
        peopleList.positionViewAtBeginning();
    }
    function revealContact(entry: var, index: int): void {
        contactSearch.text = index < 0 ? String(entry.name || entry.numbers?.[0] || "") : "";
        Qt.callLater(function () {
            if (pane.selectedIndex >= 0)
                peopleList.positionViewAtIndex(pane.selectedIndex, ListView.Contain);
        });
    }
    function previewPhoto(entry: var): void {
        photos.preview(entry);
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
        PhotosView {
            id: photos
            visible: pane.page === 3
            Layout.fillWidth: true
            Layout.fillHeight: true
            loading: pane.initialLoading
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
            visible: pane.peoplePage && pane.items.length === 0
            Layout.fillWidth: true
            Layout.leftMargin: Theme.space3
            Layout.rightMargin: Theme.space3
            Layout.topMargin: Theme.space3
            text: pane.initialLoading && Service.deviceCount > 0 ? qsTr("Loading your phone data…") : (pane.page === 6 || pane.page === 8) ? qsTr("Allow contacts in the Android app to see them here.") : pane.page === 5 ? qsTr("Recent calls will appear here after Android access is granted.") : qsTr("Choose a section or use the controls on the right.")
            color: Theme.mutedText
            wrapMode: Text.WordWrap
            font.pointSize: 10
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
        NavButton {
            visible: (pane.page === 6 || pane.page === 8) && Service.phoneContactsHasMore
            Layout.fillWidth: true
            Layout.leftMargin: Theme.space3
            Layout.rightMargin: Theme.space3
            Layout.bottomMargin: Theme.space2
            label: qsTr("Load more")
            symbol: "↓"
            onClicked: Service.loadMorePhoneContacts()
        }
        Item {
            Layout.fillHeight: pane.peoplePage && pane.items.length === 0
        }
    }
}
