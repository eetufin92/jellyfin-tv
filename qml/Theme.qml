pragma Singleton
import QtQuick

QtObject {
    // Dynamic scale relative to 1440p TV base * user scale multiplier
    property real baseScale: 1.0
    property real userScale: 1.45
    readonly property real uiScale: baseScale * userScale

    function px(v) { return Math.round(v * uiScale) }

    // Palette — crisp cinema dark theme with Jellyfin purple/cyan focus accents
    readonly property color bgBase: "#0b0d13"
    readonly property color bgSurface: "#141824"
    readonly property color bgCard: "#1a2030"
    readonly property color bgElevated: "#222a3f"
    readonly property color bgOverlay: "#cc0a0c12"

    readonly property color accentPrimary: "#7c5cff"
    readonly property color accentSecondary: "#00c2ff"
    readonly property color accentFocusBorder: "#ffffff"
    readonly property color accentSuccess: "#34d399"
    readonly property color accentWarning: "#fbbf24"
    readonly property color accentDanger: "#f87171"

    readonly property color textPrimary: "#f4f6fb"
    readonly property color textSecondary: "#a7b1c8"
    readonly property color textMuted: "#6f7a94"

    readonly property int radiusSm: px(8)
    readonly property int radiusMd: px(14)
    readonly property int radiusLg: px(20)

    function formatTime(seconds) {
        if (!seconds || seconds < 0) return "0:00"
        var total = Math.floor(seconds)
        var h = Math.floor(total / 3600)
        var m = Math.floor((total % 3600) / 60)
        var s = total % 60
        var mm = h > 0 && m < 10 ? "0" + m : "" + m
        var ss = s < 10 ? "0" + s : "" + s
        return h > 0 ? (h + ":" + mm + ":" + ss) : (mm + ":" + ss)
    }

    function formatItemSubtitle(item) {
        if (!item) return ""
        if (item.type === "Episode") {
            var ep = ""
            if (item.parentIndexNumber >= 0 && item.indexNumber >= 0) {
                var sStr = item.parentIndexNumber < 10 ? "0" + item.parentIndexNumber : "" + item.parentIndexNumber
                var eStr = item.indexNumber < 10 ? "0" + item.indexNumber : "" + item.indexNumber
                ep = "S" + sStr + "E" + eStr + " • "
            }
            return (item.seriesName ? item.seriesName + " — " : "") + ep + (item.name || "")
        }
        return item.productionYear > 0 ? ("" + item.productionYear) : (item.type || "")
    }
}
