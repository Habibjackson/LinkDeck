pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: frame
    required property Window targetWindow
    visible: targetWindow.visibility !== Window.Maximized && targetWindow.visibility !== Window.FullScreen
    Repeater {
        model: [Qt.LeftEdge | Qt.TopEdge, Qt.RightEdge | Qt.TopEdge, Qt.LeftEdge | Qt.BottomEdge, Qt.RightEdge | Qt.BottomEdge, Qt.LeftEdge, Qt.RightEdge, Qt.TopEdge, Qt.BottomEdge]
        delegate: Item {
            id: edge
            required property int modelData
            readonly property bool atLeft: !!(modelData & Qt.LeftEdge)
            readonly property bool atRight: !!(modelData & Qt.RightEdge)
            readonly property bool atTop: !!(modelData & Qt.TopEdge)
            readonly property bool atBottom: !!(modelData & Qt.BottomEdge)
            readonly property bool corner: (atLeft || atRight) && (atTop || atBottom)
            width: atLeft || atRight ? 6 : frame.width - 12
            height: atTop || atBottom ? 6 : frame.height - 12
            x: atRight ? frame.width - width : atLeft ? 0 : 6
            y: atBottom ? frame.height - height : atTop ? 0 : 6
            HoverHandler {
                cursorShape: edge.corner ? edge.atLeft === edge.atTop ? Qt.SizeFDiagCursor : Qt.SizeBDiagCursor : edge.atLeft || edge.atRight ? Qt.SizeHorCursor : Qt.SizeVerCursor
            }
            TapHandler {
                onPressedChanged: if (pressed)
                    frame.targetWindow.startSystemResize(edge.modelData)
            }
        }
    }
}
