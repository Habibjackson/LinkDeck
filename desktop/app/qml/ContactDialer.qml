pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import QtQuick.Controls.Basic as C

Item {
    id: dialer
    objectName: "contactDialer"
    property var selectedEntry: null
    property var chosenEntry: null
    readonly property var activeEntry: chosenEntry || selectedEntry
    readonly property var numbers: activeEntry && activeEntry.numbers ? activeEntry.numbers : activeEntry && activeEntry.number ? [String(activeEntry.number)] : []
    readonly property var suggestions: Service.dialerQuery === numberInput.text ? Service.dialerMatches : []
    readonly property var recipient: {
        const digits = numberKey(numberInput.text);
        if (digits === "")
            return null;
        if (activeEntry && numbers.some(function (number) {
            return dialer.numberKey(String(number)) === digits;
        }))
            return activeEntry;
        const matches = suggestions.filter(function (contact) {
            return !!contact.exactMatch;
        });
        return matches.length === 1 ? matches[0] : null;
    }
    readonly property bool compact: height < 570
    readonly property bool tight: height < 420
    readonly property string contactKey: selectedEntry ? String(selectedEntry.deviceId) + "/" + String(selectedEntry.id) : ""
    readonly property string recipientName: recipient ? String(recipient.name || "") : ""
    readonly property string recipientPhoto: recipient ? String(recipient.photoUrl || "") : ""
    readonly property bool validNumber: /^\+?[0-9]{1,32}$/.test(numberInput.text.replace(/[ ().-]/g, ""))
    signal callRequested(string number)
    signal messageRequested(string number)
    function numberKey(number) {
        return number.replace(/[\s().-]/g, "").replace(/^\+/, "");
    }
    function selectContactNumber() {
        numberInput.text = numbers.length ? String(numbers[0]) : "";
    }
    onContactKeyChanged: {
        chosenEntry = null;
        Qt.callLater(selectContactNumber);
    }
    Component.onCompleted: Qt.callLater(selectContactNumber)
    Component.onDestruction: Service.findDialerContacts("")
    function chooseSuggestion(contact) {
        chosenEntry = contact;
        numberInput.text = String(contact.matchedNumber);
        numberInput.forceActiveFocus();
        suggestionsPopup.close();
    }
    function appendDigit(digit) {
        if (numberInput.text.length < 80)
            numberInput.insert(numberInput.cursorPosition, digit);
    }
    function revealInView(item) {
        const point = item.mapToItem(content, 0, 0);
        if (point.y < dialerScroll.contentY)
            dialerScroll.contentY = point.y;
        else if (point.y + item.height > dialerScroll.contentY + dialerScroll.height)
            dialerScroll.contentY = Math.max(0, point.y + item.height - dialerScroll.height);
    }
    Flickable {
        id: dialerScroll
        objectName: "dialerScroll"
        anchors.fill: parent
        anchors.bottomMargin: callActions.implicitHeight + (dialer.tight ? 8 : Theme.space2)
        contentWidth: width
        contentHeight: content.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Flickable.VerticalFlick
        C.ScrollBar.vertical: C.ScrollBar {
            policy: C.ScrollBar.AsNeeded
        }
        ColumnLayout {
            id: content
            width: dialerScroll.width
            spacing: dialer.tight ? 4 : dialer.compact ? Theme.space1 : Theme.space2
            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.space2
                PersonAvatar {
                    name: dialer.recipientName
                    source: dialer.recipientPhoto
                    size: dialer.tight ? 32 : dialer.compact ? 40 : 52
                    Layout.preferredWidth: size
                    Layout.preferredHeight: size
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 3
                    Text {
                        Layout.fillWidth: true
                        text: dialer.recipientName || qsTr("Dial a number")
                        textFormat: Text.PlainText
                        color: Theme.text
                        font.family: Theme.fontFamily
                        font.pixelSize: dialer.compact ? 18 : 22
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                    }
                    Text {
                        Layout.fillWidth: true
                        visible: !dialer.tight
                        text: dialer.recipient ? qsTr("Saved contact") : qsTr("Type a number to find a contact")
                        wrapMode: Text.WordWrap
                        color: Theme.secondaryText
                        font.pointSize: 10
                    }
                }
            }
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                visible: !dialer.tight
                color: Theme.divider
            }
            PhoneConnection {
                Layout.fillWidth: true
            }
            ColumnLayout {
                Layout.alignment: Qt.AlignHCenter
                Layout.fillWidth: true
                Layout.maximumWidth: 332
                spacing: 8
                C.ComboBox {
                    id: numberPicker
                    visible: dialer.numbers.length > 1
                    Layout.fillWidth: true
                    Layout.preferredHeight: 44
                    model: dialer.numbers
                    onActivated: numberInput.text = currentText
                    Accessible.name: qsTr("Contact phone number")
                    palette.text: Theme.text
                    palette.buttonText: Theme.text
                    palette.window: Theme.surface
                    background: Rectangle {
                        color: Theme.surface
                        radius: Theme.radius
                        border.color: Theme.outline
                    }
                }
                RowLayout {
                    id: numberRow
                    Layout.fillWidth: true
                    spacing: 0
                    T.TextField {
                        id: numberInput
                        objectName: "dialerNumberInput"
                        Layout.fillWidth: true
                        Layout.preferredHeight: dialer.tight ? 40 : dialer.compact ? 44 : 54
                        maximumLength: 80
                        placeholderText: qsTr("Enter a number")
                        Accessible.name: placeholderText
                        color: Theme.text
                        font.family: Theme.fontFamily
                        font.pointSize: 19
                        horizontalAlignment: Text.AlignHCenter
                        selectionColor: Theme.accent
                        selectedTextColor: Theme.accentText
                        padding: 8
                        inputMethodHints: Qt.ImhDialableCharactersOnly
                        onTextChanged: Service.findDialerContacts(text)
                        Keys.onDownPressed: if (suggestionsPopup.visible) {
                            suggestionsList.currentIndex = 0;
                            suggestionsList.forceActiveFocus();
                        }
                        onActiveFocusChanged: if (activeFocus)
                            dialer.revealInView(numberInput)
                        Text {
                            anchors.centerIn: parent
                            visible: numberInput.text.length === 0
                            text: numberInput.placeholderText
                            color: Theme.mutedText
                            font.pointSize: 16
                        }
                        background: Rectangle {
                            color: "transparent"
                            radius: Theme.radius
                            border.width: numberInput.activeFocus ? 1 : 0
                            border.color: Theme.accent
                        }
                    }
                    IconButton {
                        iconName: "backspace"
                        label: qsTr("Delete last digit")
                        enabled: numberInput.text.length > 0
                        onClicked: numberInput.remove(Math.max(0, numberInput.cursorPosition - 1), numberInput.cursorPosition)
                    }
                }
                GridLayout {
                    objectName: "dialerKeypad"
                    Layout.fillWidth: true
                    columns: 3
                    rowSpacing: dialer.tight ? 4 : dialer.compact ? 6 : 8
                    columnSpacing: 12
                    Repeater {
                        model: [
                            {
                                digit: "1",
                                letters: ""
                            },
                            {
                                digit: "2",
                                letters: "ABC"
                            },
                            {
                                digit: "3",
                                letters: "DEF"
                            },
                            {
                                digit: "4",
                                letters: "GHI"
                            },
                            {
                                digit: "5",
                                letters: "JKL"
                            },
                            {
                                digit: "6",
                                letters: "MNO"
                            },
                            {
                                digit: "7",
                                letters: "PQRS"
                            },
                            {
                                digit: "8",
                                letters: "TUV"
                            },
                            {
                                digit: "9",
                                letters: "WXYZ"
                            },
                            {
                                digit: "+",
                                letters: ""
                            },
                            {
                                digit: "0",
                                letters: ""
                            },
                            {
                                digit: "clear",
                                letters: ""
                            }
                        ]
                        delegate: T.AbstractButton {
                            id: key
                            required property var modelData
                            Layout.fillWidth: true
                            Layout.preferredHeight: dialer.tight ? 40 : dialer.compact ? 44 : 60
                            padding: 4
                            activeFocusOnTab: true
                            onActiveFocusChanged: if (activeFocus)
                                dialer.revealInView(key)
                            Accessible.name: modelData.digit === "clear" ? qsTr("Clear number") : modelData.digit
                            onClicked: {
                                if (modelData.digit === "clear")
                                    numberInput.text = "";
                                else
                                    dialer.appendDigit(modelData.digit);
                            }
                            background: Rectangle {
                                radius: 20
                                visible: key.enabled
                                color: key.pressed ? Theme.selectedRow : key.hovered ? Theme.accentSoft : Theme.dialKey
                                border.width: key.visualFocus ? 2 : 0
                                border.color: Theme.accent
                                Behavior on color {
                                    ColorAnimation {
                                        duration: Theme.motionFast
                                    }
                                }
                            }
                            contentItem: Item {
                                Column {
                                    anchors.centerIn: parent
                                    width: parent.width
                                    spacing: 1
                                    Text {
                                        width: parent.width
                                        text: key.modelData.digit === "clear" ? qsTr("Clear") : key.modelData.digit
                                        color: Theme.text
                                        font.pointSize: key.modelData.digit === "clear" ? 10 : dialer.tight ? 16 : dialer.compact ? 19 : 22
                                        horizontalAlignment: Text.AlignHCenter
                                    }
                                    Text {
                                        width: parent.width
                                        visible: text !== ""
                                        text: key.modelData.letters
                                        color: Theme.mutedText
                                        font.pointSize: dialer.compact ? 7 : 8
                                        font.letterSpacing: 2
                                        horizontalAlignment: Text.AlignHCenter
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    C.Popup {
        id: suggestionsPopup
        objectName: "dialerSuggestionsPopup"
        parent: dialer
        x: numberRow.parent.x + numberRow.x
        y: content.y + numberRow.parent.y + numberRow.y + numberRow.height - dialerScroll.contentY
        width: numberRow.width
        padding: 4
        visible: dialer.visible && !dialer.recipient && dialer.suggestions.length > 0 && (numberInput.activeFocus || suggestionsPopup.activeFocus || hoveredSuggestions.hovered)
        closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside
        background: Rectangle {
            color: Theme.surfaceRaised
            radius: Theme.radius
            border.color: Theme.outline
        }
        HoverHandler {
            id: hoveredSuggestions
        }
        contentItem: ListView {
            id: suggestionsList
            objectName: "dialerSuggestions"
            implicitHeight: Math.min(count, 3) * 56
            currentIndex: -1
            keyNavigationEnabled: true
            Keys.onReturnPressed: if (currentIndex >= 0 && currentIndex < dialer.suggestions.length)
                dialer.chooseSuggestion(dialer.suggestions[currentIndex])
            model: dialer.suggestions
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            C.ScrollBar.vertical: C.ScrollBar {
                policy: C.ScrollBar.AsNeeded
            }
            delegate: T.AbstractButton {
                id: suggestion
                required property var modelData
                required property int index
                width: suggestionsList.width
                height: 56
                padding: 8
                activeFocusOnTab: true
                hoverEnabled: true
                onActiveFocusChanged: if (activeFocus) {
                    suggestionsList.positionViewAtIndex(index, ListView.Contain);
                }
                Accessible.name: qsTr("Use %1, %2").arg(modelData.name).arg(modelData.matchedNumber)
                onClicked: {
                    dialer.chooseSuggestion(modelData);
                }
                background: Rectangle {
                    radius: Theme.radius
                    color: suggestion.pressed ? Theme.selectedRow : suggestion.hovered ? Theme.rowHover : Theme.surfaceRaised
                    border.color: suggestion.visualFocus ? Theme.accent : "transparent"
                }
                contentItem: RowLayout {
                    spacing: Theme.space1
                    PersonAvatar {
                        name: String(suggestion.modelData.name)
                        source: String(suggestion.modelData.photoUrl || "")
                        size: 32
                        Layout.preferredWidth: 32
                        Layout.preferredHeight: 32
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Text {
                            Layout.fillWidth: true
                            text: String(suggestion.modelData.name)
                            textFormat: Text.PlainText
                            color: Theme.text
                            font.pixelSize: 13
                            elide: Text.ElideRight
                        }
                        Text {
                            Layout.fillWidth: true
                            text: String(suggestion.modelData.matchedNumber)
                            textFormat: Text.PlainText
                            color: Theme.secondaryText
                            font.pixelSize: 12
                            elide: Text.ElideRight
                        }
                    }
                }
            }
        }
    }
    RowLayout {
        id: callActions
        objectName: "dialerCallActions"
        anchors.bottom: parent.bottom
        anchors.horizontalCenter: parent.horizontalCenter
        width: Math.min(dialer.width, 332)
        spacing: 12
        T.AbstractButton {
            id: callButton
            Layout.fillWidth: true
            Layout.preferredHeight: dialer.tight ? 44 : 48
            enabled: dialer.validNumber
            activeFocusOnTab: true
            Accessible.name: qsTr("Call this number")
            onClicked: dialer.callRequested(numberInput.text)
            background: Rectangle {
                radius: 24
                color: !callButton.enabled ? Theme.surfaceRaised : callButton.pressed ? Theme.accentHover : Theme.accent
                border.width: callButton.visualFocus ? 2 : 0
                border.color: Theme.text
            }
            contentItem: Row {
                spacing: 9
                leftPadding: (width - 64) / 2
                topPadding: 13
                LineIcon {
                    name: "calls"
                    width: 20
                    height: 20
                    color: callButton.enabled ? Theme.accentText : Theme.mutedText
                }
                Text {
                    text: qsTr("Call")
                    color: callButton.enabled ? Theme.accentText : Theme.mutedText
                    font.pointSize: 11
                }
            }
        }
        IconButton {
            iconName: "messages"
            label: qsTr("Message this number")
            enabled: dialer.validNumber
            onClicked: dialer.messageRequested(numberInput.text)
        }
    }
}
