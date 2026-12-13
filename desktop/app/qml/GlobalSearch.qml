pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

C.Popup {
    id: panel
    required property var notices
    required property var drafts
    signal chosen(string kind, var entry)
    parent: C.Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(680, parent.width - 32)
    height: Math.min(560, parent.height - 32)
    padding: 16
    modal: true
    focus: true

    readonly property string term: input.text.trim().toLocaleLowerCase()
    readonly property var categories: [qsTr("All"), qsTr("Contacts"), qsTr("Drafts"),
        qsTr("Notifications"), qsTr("Photos"), qsTr("Transfers")]
    property int category: 0
    property var contacts: []
    property string picked: ""
    property bool looking: false
    function lookup(): void {
        delay.stop();
        Service.lookupSearchContacts("");
        contacts = [];
        looking = visible && term.length > 0 && (category === 0 || category === 1);
        if (looking) delay.restart();
    }
    Timer {
        id: delay
        interval: 140
        onTriggered: Service.lookupSearchContacts(panel.term)
    }
    Connections {
        target: Service
        enabled: panel.visible
        function onSearchContactsReady(items: var): void {
            panel.contacts = items;
            panel.looking = false;
        }
        function onPhonePeopleChanged(): void { panel.lookup(); }
    }
    onOpened: input.forceActiveFocus()
    onClosed: {
        input.clear();
        category = 0;
        picked = "";
        lookup();
    }
    onTermChanged: resetSelection()
    onCategoryChanged: resetSelection()
    function resetSelection(): void {
        picked = "";
        lookup();
        list.positionViewAtBeginning();
    }
    function matches(values: var): bool {
        return values.some(value => String(value || "").toLocaleLowerCase().includes(term));
    }
    readonly property var results: {
        if (!visible || !term) return [];
        const rows = [];
        const seen = new Set();
        const limit = category === 0 ? 8 : 100;
        const include = group => category === 0 || category === group;
        function append(group, icon, title, detail, entry) {
            const key = JSON.stringify([group, entry.deviceId, entry.sourceKey || entry.id]);
            if (seen.has(key)) return false;
            seen.add(key);
            rows.push({key, group, icon, title, detail, entry});
            return true;
        }
        if (include(1)) {
            let count = 0;
            const digits = term.replace(/[ ().+-]/g, "");
            for (const person of Service.phoneContacts.concat(contacts)) {
                const numbers = person.numbers || [];
                if (!matches([person.name, ...numbers]) && !(digits && numbers.some(number =>
                    String(number).replace(/[ ().+-]/g, "").includes(digits)))) continue;
                if (append(1, "contacts", person.name || numbers[0], [numbers.join(", "), person.deviceName].filter(Boolean).join(" · "), person)
                        && ++count >= limit) break;
            }
        }
        if (include(2)) {
            const prefix = Communication.phoneAddress + "|";
            let count = 0;
            for (const key of Object.keys(drafts)) {
                const number = key.slice(prefix.length);
                if (!key.startsWith(prefix) || !number || !drafts[key].trim()) continue;
                const recipient = Service.phoneContacts.find(person => (person.numbers || []).some(value =>
                    String(value).replace(/[ ().-]/g, "") === number));
                const name = recipient?.name || "";
                if (!matches([name, number, drafts[key]])) continue;
                append(2, "messages", name ? name + " · " + number : number, drafts[key], {id: key, number, name});
                if (++count >= limit) break;
            }
        }
        if (include(3)) {
            let count = 0;
            for (const notice of notices) {
                if (!matches([notice.app, notice.title, notice.body, notice.deviceName])) continue;
                append(3, "notifications", notice.title || notice.app, [notice.app, notice.body].filter(Boolean).join(" · "), notice);
                if (++count >= limit) break;
            }
        }
        if (include(4)) {
            let count = 0;
            for (const photo of Service.selectedMedia) {
                if (!matches([photo.fileName, photo.captureDate, photo.deviceName])) continue;
                append(4, "photos", photo.fileName, [photo.captureDate, photo.deviceName].filter(Boolean).join(" · "), photo);
                if (++count >= limit) break;
            }
        }
        if (include(5)) {
            let count = 0;
            for (const file of Service.outgoingFiles.concat(Service.transfers)) {
                if (!matches([file.fileName, file.deviceName])) continue;
                if (append(5, "files", file.fileName, [file.deviceName, Theme.fileSize(file.size || 0)].filter(Boolean).join(" · "), file)
                        && ++count >= limit) break;
            }
        }
        return rows;
    }
    readonly property int position: !results.length ? -1 : Math.max(0, results.findIndex(row => row.key === picked))
    function move(step: int): void {
        if (!results.length) return;
        const next = (position + step + results.length) % results.length;
        picked = results[next].key;
        list.positionViewAtIndex(next, ListView.Contain);
    }
    function openResult(index: int): void {
        const result = results[index];
        if (!result) return;
        const kind = ["", "contact", "draft", "notice", "photo", "transfer"][result.group];
        close();
        chosen(kind, result.entry);
    }
    background: Rectangle {
        color: Theme.surfaceRaised
        radius: Theme.panelRadius
        border.color: Theme.outline
    }
    component Label: Text {
        font.family: Theme.fontFamily
        font.pixelSize: 14
        color: Theme.secondaryText
        textFormat: Text.PlainText
        elide: Text.ElideRight
    }
    contentItem: ColumnLayout {
        spacing: 10
        RowLayout {
            spacing: 12
            LineIcon { name: "search"; color: Theme.accent }
            C.TextField {
                id: input
                objectName: "globalQuery"
                Layout.fillWidth: true
                Layout.preferredHeight: 46
                font.pixelSize: 18
                color: Theme.text
                placeholderTextColor: Theme.secondaryText
                placeholderText: qsTr("Search LinkDeck")
                Accessible.name: placeholderText
                selectByMouse: true
                maximumLength: 100
                background: Item {}
                Keys.onDownPressed: panel.move(1)
                Keys.onUpPressed: panel.move(-1)
                Keys.onReturnPressed: panel.openResult(panel.position)
                Keys.onEnterPressed: panel.openResult(panel.position)
            }
            IconButton {
                visible: input.text.length > 0
                label: qsTr("Clear search")
                iconName: "close"
                onClicked: { input.clear(); input.forceActiveFocus(); }
            }
            IconButton {
                label: qsTr("Close search")
                iconName: "close"
                visible: !input.text.length
                onClicked: panel.close()
            }
        }
        RowLayout {
            spacing: 3
            Repeater {
                model: panel.categories
                delegate: C.Button {
                    id: tab
                    required property int index
                    required property string modelData
                    objectName: "globalCategory" + index
                    text: modelData
                    checked: panel.category === index
                    horizontalPadding: panel.width < 640 ? 9 : 13
                    implicitHeight: 40
                    contentItem: Label {
                        text: tab.text
                        font.pixelSize: 13
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        color: tab.checked ? Theme.accent : Theme.secondaryText
                    }
                    background: Rectangle {
                        radius: Theme.radius
                        color: tab.hovered || tab.checked ? Theme.accentSoft : "transparent"
                        border.color: tab.visualFocus ? Theme.accent : "transparent"
                    }
                    onClicked: { panel.category = index; input.forceActiveFocus(); }
                }
            }
            Item { Layout.fillWidth: true }
        }
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.divider }
        ListView {
            id: list
            objectName: "globalResults"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: panel.results
            currentIndex: panel.position
            spacing: 4
            C.ScrollBar.vertical: C.ScrollBar {}
            delegate: C.ItemDelegate {
                id: result
                required property var modelData
                required property int index
                width: ListView.view.width - 10
                height: 62
                padding: 10
                focusPolicy: Qt.NoFocus
                Accessible.name: modelData.title + " " + modelData.detail
                onClicked: panel.openResult(index)
                background: Rectangle {
                    radius: Theme.radius
                    color: result.ListView.isCurrentItem ? Theme.accentSoft : result.hovered ? Theme.selectedRow : "transparent"
                }
                contentItem: RowLayout {
                    spacing: 12
                    LineIcon { name: result.modelData.icon; color: Theme.accent }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label {
                            Layout.fillWidth: true
                            color: Theme.text
                            font.weight: Font.DemiBold
                            maximumLineCount: 1
                            text: String(result.modelData.title || "")
                        }
                        Label {
                            Layout.fillWidth: true
                            maximumLineCount: 1
                            font.pixelSize: 13
                            text: String(result.modelData.detail || "")
                        }
                    }
                    IconButton {
                        objectName: "searchCompose" + result.index
                        visible: result.modelData.group === 1
                        label: qsTr("Write a message")
                        iconName: "messages"
                        onClicked: {
                            const person = result.modelData.entry;
                            panel.close();
                            panel.chosen("compose", person);
                        }
                    }
                    Label { text: panel.categories[result.modelData.group]; font.pixelSize: 12 }
                    LineIcon { name: "forward" }
                }
            }
            ColumnLayout {
                anchors.centerIn: parent
                width: parent.width - 32
                visible: !list.count
                spacing: 10
                LineIcon {
                    Layout.alignment: Qt.AlignHCenter
                    name: "search"
                    color: Theme.accent
                    Layout.preferredWidth: 32
                    Layout.preferredHeight: 32
                }
                Label {
                    Layout.alignment: Qt.AlignHCenter
                    font.pixelSize: 18
                    color: Theme.text
                    font.weight: Font.DemiBold
                    text: !panel.term ? qsTr("Find something on this PC") : panel.looking ? qsTr("Searching…") : qsTr("No matches")
                }
                Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: !panel.term ? qsTr("Try a contact, a message from a notification, or a file name.")
                        : panel.looking ? "" : qsTr("Try a shorter search or choose another category.")
                }
            }
        }
        Label {
            Layout.fillWidth: true
            text: list.count ? qsTr("↑ ↓  Navigate     Enter  Open     Esc  Close")
                : qsTr("Local results only · Search clears when you close this window")
            font.pixelSize: 12
        }
    }
}
