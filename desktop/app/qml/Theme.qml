pragma Singleton
import QtQuick
import QtCore

QtObject {
    property Settings preferences: Settings {
        id: preferences
        category: "Appearance"
        property bool darkMode: true
        property bool transparency: true
        property bool depthEffects: true
        property bool reducedMotion: false
        property bool photoGrid: true
    }
    property alias dark: preferences.darkMode
    property alias transparencyEnabled: preferences.transparency
    property alias effectsEnabled: preferences.depthEffects
    property alias reducedMotion: preferences.reducedMotion
    property alias photoGrid: preferences.photoGrid
    property bool graphicsEffectsAvailable: false
    readonly property bool useEffects: effectsEnabled && graphicsEffectsAvailable
    readonly property int motionFast: reducedMotion ? 0 : 130
    readonly property int motionNormal: reducedMotion ? 0 : 220
    readonly property int motionSlow: reducedMotion ? 0 : 340

    readonly property color canvas: dark ? "#202124" : "#f3f3f3"
    readonly property color header: transparencyEnabled ? dark ? "#96202124" : "#baf3f3f3" : canvas
    readonly property color rail: dark ? "#303030" : "#eceeef"
    readonly property color sidebarGlassTop: transparencyEnabled ? dark ? "#b32b2c2e" : "#cceff1f3" : rail
    readonly property color sidebarGlassBottom: transparencyEnabled ? dark ? "#ba383838" : "#cce6e9ec" : rail
    readonly property color dialKey: dark ? "#383838" : "#eeeeee"
    readonly property color phoneFrame: "#101010"
    readonly property color phoneFrameEdge: dark ? "#777777" : "#747b82"
    readonly property color phoneScreen: "#090a0c"
    readonly property color phoneHomeIndicator: "#99ffffff"
    readonly property color surface: dark ? "#2d2c2b" : "#fafafa"
    readonly property color listPane: transparencyEnabled ? dark ? "#b3272727" : "#cff8f8f8" : dark ? "#272727" : "#f8f8f8"
    readonly property color contentSurface: dark ? "#303030" : "#ffffff"
    readonly property color workspaceSurface: transparencyEnabled ? dark ? "#a62d2b2a" : "#c9fdfdfd" : dark ? "#2d2b2a" : "#fdfdfd"
    readonly property color divider: dark ? "#48202020" : "#18000000"
    readonly property color surfaceRaised: dark ? "#383838" : "#ededed"
    readonly property color selectedRow: dark ? "#3a3a3a" : "#e6eef2"
    readonly property color rowHover: dark ? "#323232" : "#eceff1"
    readonly property color text: dark ? "#f4f4f4" : "#202020"
    readonly property color secondaryText: dark ? "#bababa" : "#585858"
    readonly property color mutedText: dark ? "#a5a5a5" : "#666666"
    readonly property color accent: dark ? "#4cc2ff" : "#006da6"
    readonly property color accentSoft: dark ? "#264352" : "#dceff9"
    readonly property color accentHover: dark ? "#6dccfa" : "#005f91"
    readonly property color accentText: dark ? "#092535" : "#ffffff"
    readonly property color outline: dark ? "#4c4c4c" : "#d5d5d5"
    readonly property color warning: dark ? "#efc27d" : "#89591c"
    readonly property color success: dark ? "#75ca66" : "#307b29"
    readonly property color callEnd: "#d84058"
    readonly property color callAnswer: "#23885f"
    readonly property color danger: dark ? "#ee8585" : "#ad344c"
    readonly property color notificationCard: transparencyEnabled ? dark ? "#db3b3b3b" : "#dcffffff" : surfaceRaised
    readonly property color glassTop: transparencyEnabled ? dark ? "#e62d2d2d" : "#efffffff" : rail
    readonly property color glassBottom: transparencyEnabled ? dark ? "#e6303030" : "#eff3f4f5" : rail
    readonly property color glassCard: notificationCard
    readonly property color glassBorder: dark ? "#48535353" : "#b3ffffff"
    readonly property color sheen: dark ? "#0cffffff" : "#66ffffff"
    readonly property color shadow: dark ? "#60000000" : "#22000000"
    readonly property color scrim: dark ? "#99000000" : "#66000000"
    readonly property color backdropEnd: dark ? "#373737" : "#e5e9ec"
    readonly property color glowBlue: dark ? "#52585b" : "#d7e0e7"
    readonly property color glowCyan: dark ? "#46403c" : "#e8e3dd"
    readonly property color wallpaperVeil: dark ? "#30202124" : "#80f3f3f3"
    readonly property color photoCaption: "#c0000000"
    readonly property int headerHeight: 46
    readonly property int peopleRowHeight: 64
    readonly property int avatarSize: 32
    readonly property int sidebarInset: 24

    readonly property var iconPaths: ({
        "transfers": "M3 8H20L15 3 M21 16H4L9 21",
        "home": "M3 10.5Q3 9.4 4 8.6L10.5 3.5Q12 2.3 13.5 3.5L20 8.6Q21 9.4 21 10.5V19Q21 21 19 21H5Q3 21 3 19Z M9.5 17H14.5",
        "forward": "M9.5 5.5L16 12L9.5 18.5",
        "minimize": "M5 17h14",
        "maximize": "M5 5h14v14H5z",
        "restore": "M8 8h12v12H8z M5 16H3V3h13v2",
        "dnd": "M21 12a9 9 0 1 1-18 0 9 9 0 0 1 18 0z M8 12h8",
        "sound": "M4 9h4l5-4v14l-5-4H4z M16 8a6 6 0 0 1 0 8 M19 5a10 10 0 0 1 0 14",
        "silent": "M4 9h4l5-4v14l-5-4H4z M17 9l5 6 M22 9l-5 6",
        "vibrate": "M8 4h8v16H8z M4 7l-2 3 2 4-2 3 M20 7l2 3-2 4 2 3",
        "music": "M9 18V5l11-2v13 M9 8l11-2 M9 18a3 2 0 1 1-3-2 3 2 0 0 1 3 2 M20 16a3 2 0 1 1-3-2 3 2 0 0 1 3 2",
        "ring": "M8 4h8v16H8z M3 8a6 6 0 0 0 0 8 M21 8a6 6 0 0 1 0 8 M11 17h2",
        "play": "M7 4l14 8-14 8z",
        "pause": "M7 4v16 M17 4v16",
        "next": "M5 5l11 7-11 7z M19 5v14",
        "previous": "M19 5L8 12l11 7z M5 5v14",
        "bluetooth": "M12 2v20l7-5-14-10 M5 17L19 7l-7-5",
        "wifi": "M3 8a15 15 0 0 1 18 0 M6 12a10 10 0 0 1 12 0 M9 16a5 5 0 0 1 6 0 M12 20h.01",
        "warning": "M12 8v5 M12 17h.01 M10 3a2 2 0 0 1 4 0l8 16a2 2 0 0 1-2 3H4a2 2 0 0 1-2-3l8-16z",
        "mic": "M9 5a3 3 0 0 1 6 0v7a3 3 0 0 1-6 0V5z M5 10v2a7 7 0 0 0 14 0v-2 M12 19v3 M8 22h8",
        "micOff": "M3 3l18 18 M9 9v3a3 3 0 0 0 5 2 M9 5a3 3 0 0 1 6 0v4 M5 10v2a7 7 0 0 0 12 5 M19 10v2 M12 19v3 M8 22h8",
        "computer": "M5 3.5H19Q21.5 3.5 21.5 6V14Q21.5 16.5 19 16.5H5Q2.5 16.5 2.5 14V6Q2.5 3.5 5 3.5Z M12 17V20.5 M7.5 20.5H16.5",
        "hangup": "M3 15v-4a16 16 0 0 1 18 0v4h-5v-4a12 12 0 0 0-8 0v4H3z",
        "pin": "M9 3h6l-1 6 4 4v2H6v-2l4-4-1-6z M12 15v6",
        "backspace": "M9 5h12v14H9l-7-7 7-7z M12 9l6 6 M18 9l-6 6",
        "messages": "M8 3.5H16Q21.5 3.5 21.5 9V13Q21.5 18.5 16 18.5H10L4.5 21L5 17.7Q2.5 16.4 2.5 13V9Q2.5 3.5 8 3.5Z M7.5 9H16.5 M7.5 13H13",
        "grid": "M3 3h7v7H3z M14 3h7v7h-7z M3 14h7v7H3z M14 14h7v7h-7z",
        "list": "M4 5h2 M10 5h10 M4 12h2 M10 12h10 M4 19h2 M10 19h10",
        "phone": "M8.5 2.5H15.5Q18.5 2.5 18.5 5.5V18.5Q18.5 21.5 15.5 21.5H8.5Q5.5 21.5 5.5 18.5V5.5Q5.5 2.5 8.5 2.5Z M10.5 18H13.5",
        "calls": "M4.5 3H7Q8 3 8.4 4L10 8Q10.3 9 9.5 9.7L8 11Q9.7 14.4 13 16L14.4 14.5Q15.1 13.7 16 14L20 15.6Q21 16 21 17V19.5Q21 21.3 18.7 21C10.6 20 4 13.4 3 5.3Q2.7 3 4.5 3Z",
        "photos": "M7 3H17Q21 3 21 7V17Q21 21 17 21H7Q3 21 3 17V7Q3 3 7 3Z M3.5 17L8 12.5Q9 11.5 10 12.5L16.5 19 M13.5 16L16 13.5Q17 12.5 18 13.5L21 16.5 M16.5 8.5A1.5 1.5 0 1 1 13.5 8.5A1.5 1.5 0 1 1 16.5 8.5Z",
        "contacts": "M16 7.5A4 4 0 1 1 8 7.5A4 4 0 1 1 16 7.5Z M4.5 20.5Q5 15 12 15Q19 15 19.5 20.5",
        "files": "M2.5 7Q2.5 4 5.5 4H9L12 7H18.5Q21.5 7 21.5 10V17Q21.5 20 18.5 20H5.5Q2.5 20 2.5 17Z M3 10H21",
        "more": "M5 12h.01 M12 12h.01 M19 12h.01",
        "settings": "M3 7H6 M12 7H21 M3 17H12 M18 17H21 M12 7A3 3 0 1 1 6 7A3 3 0 1 1 12 7Z M18 17A3 3 0 1 1 12 17A3 3 0 1 1 18 17Z",
        "refresh": "M20 10a8 8 0 0 0-14-5L3 8 M3 3v5h5 M4 14a8 8 0 0 0 14 5l3-3 M16 16h5v5",
        "close": "M6 6l12 12 M18 6L6 18",
        "plus": "M12 5v14 M5 12h14",
        "minus": "M5 12h14",
        "download": "M12 3V15 M7.5 10.5L12 15L16.5 10.5 M3.5 15V18Q3.5 21 6.5 21H17.5Q20.5 21 20.5 18V15",
        "outgoing": "M6 18L18 6 M8 6h10v10",
        "incoming": "M18 6L6 18 M6 8v10h10",
        "copy": "M8 8h12v13H8z M16 8V3H3v13h5",
        "back": "M19 12H5 M11 6l-6 6 6 6",
        "send": "M3 10L20 3Q21.5 2.5 21 4L14 21L10.5 13.5Z M10.5 13.5L16 8",
        "check": "M5 12l4 4L19 6",
        "theme": "M20 15A9 9 0 0 1 9 4a9 9 0 1 0 11 11z",
        "search": "M17 10A7 7 0 1 1 3 10A7 7 0 1 1 17 10Z M15 15L21 21",
        "notifications": "M4 17Q6 14 6 10C6 1 18 1 18 10Q18 14 20 17Z M10 20Q12 22 14 20"
    })
    readonly property var symbolIcons: ({
        "↻": "refresh", "↺": "refresh", "×": "close", "+": "plus",
        "−": "minus", "↓": "download", "↗": "outgoing", "↙": "incoming",
        "⧉": "copy", "←": "back", "→": "send", "✓": "check",
        "◐": "theme", "…": "more", "▧": "photos", "◎": "contacts"
    })

    function initials(name) {
        const words = name.trim().split(/\s+/).filter(function(word) { return word.length > 0 })
        if (words.length === 0) return "?"
        if (/^[+\d]/.test(words[0])) return "#"
        return String(words[0][0] + (words.length > 1 ? words[words.length - 1][0] : "")).toUpperCase()
    }
    function avatarIndex(name) {
        let value = 0
        for (let i = 0; i < name.length; ++i) value = (value + name.charCodeAt(i)) % 4
        return value
    }
    function avatarFill(name) {
        return dark ? ["#007db7", "#ac3faf", "#2b5bdf", "#d85f0a"][avatarIndex(name)]
            : ["#e0eff7", "#f1e4f3", "#e6eafa", "#faebdf"][avatarIndex(name)]
    }
    function avatarInk(name) {
        return dark ? "#ffffff" : ["#21628d", "#7d3687", "#375db6", "#995016"][avatarIndex(name)]
    }
    function callDateGroup(value) {
        const date = new Date(Number(value))
        const today = new Date()
        if (date.toDateString() === today.toDateString()) return qsTr("Today")
        const yesterday = new Date(today.getFullYear(), today.getMonth(), today.getDate() - 1)
        if (date.toDateString() === yesterday.toDateString()) return qsTr("Yesterday")
        if (date.getMonth() === today.getMonth() && date.getFullYear() === today.getFullYear()) return qsTr("This month")
        const lastMonth = new Date(today.getFullYear(), today.getMonth() - 1, 1)
        if (date.getMonth() === lastMonth.getMonth() && date.getFullYear() === lastMonth.getFullYear()) return qsTr("Last month")
        return date.toLocaleDateString(Qt.locale(), "MMMM yyyy")
    }
    function recentDate(value) {
        const date = new Date(Number(value))
        return date.toDateString() === new Date().toDateString()
            ? date.toLocaleTimeString(Qt.locale(), "h:mm AP")
            : date.toLocaleDateString(Qt.locale(), "M/d")
    }
    function shortCallLabel(type) {
        const labels = { incoming: qsTr("Incoming"), outgoing: qsTr("Outgoing"), missed: qsTr("Missed"),
            rejected: qsTr("Declined"), blocked: qsTr("Blocked"), voicemail: qsTr("Voicemail") }
        return labels[type] || qsTr("Call")
    }
    function shortDate(value) {
        const date = new Date(Number(value))
        return date.toDateString() === new Date().toDateString()
            ? date.toLocaleTimeString(Qt.locale(), "h:mm AP")
            : date.toLocaleDateString(Qt.locale(), "d MMM")
    }
    function fileSize(value) {
        const bytes = Number(value)
        if (bytes < 1024) return qsTr("%1 B").arg(bytes)
        if (bytes < 1048576) return qsTr("%1 KB").arg((bytes / 1024).toFixed(1))
        if (bytes < 1073741824) return qsTr("%1 MB").arg((bytes / 1048576).toFixed(1))
        return qsTr("%1 GB").arg((bytes / 1073741824).toFixed(1))
    }
    function callLabel(type) {
        const labels = { incoming: qsTr("Incoming call"), outgoing: qsTr("Outgoing call"),
            missed: qsTr("Missed call"), rejected: qsTr("Declined call"),
            blocked: qsTr("Blocked call"), voicemail: qsTr("Voicemail"),
            answered_externally: qsTr("Answered on another device") }
        return labels[type] || qsTr("Call")
    }

    readonly property int space1: 8
    readonly property int space2: 16
    readonly property int space3: 24
    readonly property int space4: 32
    readonly property int radius: 6
    readonly property int panelRadius: 12
    readonly property int bodySize: 14
    readonly property int titleSize: 24
    readonly property string fontFamily: "Noto Sans"
}
