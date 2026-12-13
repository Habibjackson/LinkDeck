pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import QtQuick.Controls.Basic as C

Item {
    id: chrome
    required property Window targetWindow
    implicitHeight: 36
    function toggleMaximized() {
        if (targetWindow.visibility === Window.Maximized)
            targetWindow.showNormal();
        else
            targetWindow.showMaximized();
    }
    Item {
        anchors.fill: parent
        anchors.rightMargin: windowButtons.width
        DragHandler {
            target: null
            onActiveChanged: if (active)
                chrome.targetWindow.startSystemMove()
        }
        TapHandler {
            onDoubleTapped: chrome.toggleMaximized()
        }
        Row {
            anchors.left: parent.left
            anchors.leftMargin: Theme.space2
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            Image {
                objectName: "windowBrand"
                source: "assets/linkdeck.svg"
                sourceSize: Qt.size(48, 48)
                width: 18
                height: 18
                Accessible.ignored: true
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("LinkDeck")
                color: Theme.secondaryText
                font.pixelSize: 12
            }
        }
    }
    Row {
        id: windowButtons
        anchors.right: parent.right
        height: parent.height
        Repeater {
            model: ["minimize", "maximize", "close"]
            delegate: T.AbstractButton {
                id: windowControl
                hoverEnabled: true
                required property string modelData
                readonly property string controlLabel: modelData === "minimize" ? qsTr("Minimize") : modelData === "close" ? qsTr("Close") : chrome.targetWindow.visibility === Window.Maximized ? qsTr("Restore window") : qsTr("Maximize")
                objectName: "window" + modelData
                width: 46
                height: chrome.height
                activeFocusOnTab: true
                Accessible.name: controlLabel
                C.ToolTip.visible: hovered
                C.ToolTip.text: controlLabel
                C.ToolTip.delay: 600
                onClicked: {
                    if (modelData === "minimize")
                        chrome.targetWindow.showMinimized();
                    else if (modelData === "maximize")
                        chrome.toggleMaximized();
                    else
                        chrome.targetWindow.close();
                }
                background: Rectangle {
                    color: windowControl.hovered || windowControl.pressed ? windowControl.modelData === "close" ? Theme.callEnd : Theme.rowHover : "transparent"
                    border.color: windowControl.visualFocus ? Theme.accent : "transparent"
                }
                contentItem: Item {
                    LineIcon {
                        anchors.centerIn: parent
                        width: 16
                        height: 16
                        name: windowControl.modelData === "maximize" && chrome.targetWindow.visibility === Window.Maximized ? "restore" : windowControl.modelData
                        color: windowControl.modelData === "close" && windowControl.hovered ? "white" : Theme.text
                    }
                }
            }
        }
    }
}
