pragma Singleton
import QtQuick

QtObject {
    property bool dark: true

    readonly property color canvas: dark ? "#101c23" : "#f3f6f4"
    readonly property color rail: dark ? "#14242b" : "#e9efec"
    readonly property color surface: dark ? "#1b3038" : "#ffffff"
    readonly property color surfaceRaised: dark ? "#243c43" : "#f8fbf9"
    readonly property color text: dark ? "#eef6f3" : "#173139"
    readonly property color secondaryText: dark ? "#a2bbb7" : "#536c68"
    readonly property color mutedText: dark ? "#7e9a98" : "#718884"
    readonly property color accent: dark ? "#72ddba" : "#137b65"
    readonly property color accentSoft: dark ? "#244d45" : "#d4eee4"
    readonly property color outline: dark ? "#345057" : "#d2dfda"
    readonly property color warning: dark ? "#f1b96c" : "#985d21"

    readonly property int space1: 8
    readonly property int space2: 16
    readonly property int space3: 24
    readonly property int space4: 32
    readonly property int radius: 16
    readonly property int bodySize: 16
    readonly property int titleSize: 29
    readonly property string fontFamily: "Noto Sans"
}
