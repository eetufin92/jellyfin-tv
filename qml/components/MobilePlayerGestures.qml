import QtQuick
import JellyfinTV 1.0
import ".."

Item {
    id: root
    property var playerItem: null
    property bool osdOpen: false
    property bool screenLocked: false

    signal toggleOsd()
    signal unlockScreen()

    // State machine: "", "seek", "brightness", "volume", "speed2x", "pinch"
    property string dragMode: ""
    property real startX: 0
    property real startY: 0
    property bool edgeIgnored: false

    // Seek drag state
    property double seekStartPos: 0
    property double seekTargetPos: 0
    property double seekDeltaSec: 0

    // Brightness / volume drag state (0.0 .. 1.0)
    property double startLevel: 0.5
    property double currentLevel: 0.5
    property string activeMeterKind: "" // "brightness", "volume", or ""

    // Double-tap state
    property int pendingTapZone: -1 // 0=left, 1=center, 2=right
    property int activeSkipSide: -1 // 0=left, 2=right
    property int skipAccumSec: 0
    property real lastTapTimeMs: 0
    property int lastTapZone: -1

    // Pinch state
    property bool pinchApplied: false

    // Center & lock HUD state
    property string centerHudText: ""
    property bool lockHintVisible: false

    function cancelOngoingGesture(restoreSpeed) {
        holdTimer.stop()
        if (restoreSpeed && dragMode === "speed2x" && playerItem) {
            playerItem.setPlaybackSpeed(1.0)
        }
        if (dragMode === "brightness" || dragMode === "volume" || dragMode === "seek") {
            meterHudTimer.restart()
        }
        dragMode = ""
    }

    onEnabledChanged: {
        if (!enabled) {
            singleTapTimer.stop()
            cancelOngoingGesture(true)
        }
    }
    onOsdOpenChanged: {
        if (osdOpen) {
            singleTapTimer.stop()
            cancelOngoingGesture(true)
        }
    }
    onScreenLockedChanged: {
        singleTapTimer.stop()
        cancelOngoingGesture(true)
        if (!screenLocked) {
            lockHintVisible = false
            lockHintTimer.stop()
        } else {
            lockHintVisible = true
            lockHintTimer.restart()
        }
    }

    Component.onDestruction: {
        if (dragMode === "speed2x" && playerItem) {
            playerItem.setPlaybackSpeed(1.0)
        }
    }

    function showCenterHud(label) {
        centerHudText = label
        centerHudTimer.restart()
    }

    function zoneForX(xPos) {
        if (xPos < width * 0.35) return 0
        if (xPos > width * 0.65) return 2
        return 1
    }

    function performSideSeek(zone) {
        if (!playerItem) return
        Playback.noteUserActivity()
        var step = AppConfig.seekStepSec
        var delta = (zone === 0) ? -step : step
        playerItem.seekRelative(delta)
        if (activeSkipSide === zone && skipHudTimer.running) {
            skipAccumSec += delta
        } else {
            activeSkipSide = zone
            skipAccumSec = delta
        }
        skipHudTimer.restart()
    }

    Timer {
        id: holdTimer
        interval: 380
        repeat: false
        onTriggered: {
            if (root.screenLocked || root.osdOpen || !root.enabled || root.edgeIgnored) return
            if (root.dragMode === "" && root.playerItem && root.playerItem.mediaLoaded && !root.playerItem.paused) {
                root.dragMode = "speed2x"
                root.playerItem.setPlaybackSpeed(2.0)
                singleTapTimer.stop()
                root.lastTapZone = -1
            }
        }
    }

    Timer {
        id: singleTapTimer
        interval: 220
        repeat: false
        onTriggered: {
            root.lastTapZone = -1
            if (!root.screenLocked) {
                root.toggleOsd()
            }
        }
    }

    Timer {
        id: skipHudTimer
        interval: 750
        repeat: false
        onTriggered: {
            root.activeSkipSide = -1
            root.skipAccumSec = 0
        }
    }

    Timer {
        id: meterHudTimer
        interval: 850
        repeat: false
        onTriggered: root.activeMeterKind = ""
    }

    Timer {
        id: centerHudTimer
        interval: 950
        repeat: false
        onTriggered: root.centerHudText = ""
    }

    Timer {
        id: lockHintTimer
        interval: 2800
        repeat: false
        onTriggered: root.lockHintVisible = false
    }

    PinchHandler {
        id: pinchHandler
        target: null
        enabled: root.enabled && !root.screenLocked && !root.osdOpen
        acceptedDevices: PointerDevice.TouchScreen
        grabPermissions: PointerHandler.CanTakeOverFromAnything

        onActiveChanged: {
            if (active) {
                holdTimer.stop()
                singleTapTimer.stop()
                root.lastTapZone = -1
                if (root.dragMode === "speed2x" && root.playerItem) {
                    root.playerItem.setPlaybackSpeed(1.0)
                }
                root.dragMode = "pinch"
                root.pinchApplied = false
            } else if (root.dragMode === "pinch") {
                root.dragMode = ""
                root.pinchApplied = false
            }
        }

        onActiveScaleChanged: {
            if (!active || root.pinchApplied || !root.playerItem) return
            if (activeScale > 1.15) {
                root.playerItem.setPanscan(1.0)
                root.showCenterHud("🔍 Fill Screen")
                root.pinchApplied = true
            } else if (activeScale < 0.85) {
                root.playerItem.setPanscan(0.0)
                root.showCenterHud("🔍 Fit Screen")
                root.pinchApplied = true
            }
        }
    }

    MouseArea {
        id: gestureArea
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton

        onPressed: function(mouse) {
            if (root.screenLocked) {
                root.lockHintVisible = true
                lockHintTimer.restart()
                return
            }
            var edgeX = Math.max(24, root.width * 0.025)
            var edgeY = Math.max(28, root.height * 0.06)
            root.edgeIgnored = (mouse.x < edgeX || mouse.x > root.width - edgeX ||
                                mouse.y < edgeY || mouse.y > root.height - edgeY)
            root.startX = mouse.x
            root.startY = mouse.y
            root.dragMode = ""
            if (!root.edgeIgnored) {
                holdTimer.restart()
            }
        }

        onPositionChanged: function(mouse) {
            if (root.screenLocked || root.edgeIgnored || root.dragMode === "pinch") return

            var dx = mouse.x - root.startX
            var dy = mouse.y - root.startY
            var threshold = Theme.px(22)

            if (root.dragMode === "") {
                if (Math.abs(dx) < threshold && Math.abs(dy) < threshold) {
                    return
                }
                holdTimer.stop()
                singleTapTimer.stop()
                root.lastTapZone = -1

                if (Math.abs(dx) > Math.abs(dy) * 1.15) {
                    if (!root.playerItem || root.playerItem.duration <= 0) return
                    root.dragMode = "seek"
                    root.seekStartPos = root.playerItem.position
                    root.seekTargetPos = root.seekStartPos
                    root.seekDeltaSec = 0
                    meterHudTimer.stop()
                } else if (root.startX < root.width * 0.45) {
                    root.dragMode = "brightness"
                    root.activeMeterKind = "brightness"
                    root.startLevel = Playback.getWindowBrightness()
                    root.currentLevel = root.startLevel
                    meterHudTimer.stop()
                } else if (root.startX > root.width * 0.55) {
                    root.dragMode = "volume"
                    root.activeMeterKind = "volume"
                    root.startLevel = Playback.getMediaVolume()
                    root.currentLevel = root.startLevel
                    meterHudTimer.stop()
                } else {
                    return
                }
            }

            if (root.dragMode === "seek") {
                var spanSec = Math.min(180.0, Math.max(60.0, root.playerItem.duration * 0.15))
                var rawDelta = (dx / Math.max(root.width, 1)) * spanSec
                var clampedTarget = Math.max(0.0, Math.min(root.playerItem.duration, root.seekStartPos + rawDelta))
                root.seekTargetPos = clampedTarget
                root.seekDeltaSec = clampedTarget - root.seekStartPos
            } else if (root.dragMode === "brightness") {
                var bSpan = Math.max(root.height * 0.60, 1.0)
                var bVal = Math.max(0.01, Math.min(1.0, root.startLevel + (-dy / bSpan)))
                root.currentLevel = bVal
                Playback.setWindowBrightness(bVal)
            } else if (root.dragMode === "volume") {
                var vSpan = Math.max(root.height * 0.60, 1.0)
                var vVal = Math.max(0.0, Math.min(1.0, root.startLevel + (-dy / vSpan)))
                root.currentLevel = vVal
                Playback.setMediaVolume(vVal)
            }
        }

        onReleased: function(mouse) {
            holdTimer.stop()
            if (root.screenLocked || root.edgeIgnored) {
                root.edgeIgnored = false
                return
            }
            if (root.dragMode === "speed2x") {
                if (root.playerItem) root.playerItem.setPlaybackSpeed(1.0)
                root.dragMode = ""
                return
            }
            if (root.dragMode === "seek") {
                if (root.playerItem && Math.abs(root.seekDeltaSec) >= 0.5) {
                    Playback.noteUserActivity()
                    root.playerItem.seekAbsolute(root.seekTargetPos)
                }
                root.dragMode = ""
                return
            }
            if (root.dragMode === "brightness" || root.dragMode === "volume") {
                meterHudTimer.restart()
                root.dragMode = ""
                return
            }
            if (root.dragMode === "pinch") {
                return
            }

            // Quick tap -> double-tap seek/play-pause, chained skip, or single-tap OSD toggle
            var zone = root.zoneForX(mouse.x)
            var now = Date.now()

            // Rapid follow-up tap while side-skip HUD is visible keeps accumulating
            if ((zone === 0 || zone === 2) && root.activeSkipSide === zone && skipHudTimer.running) {
                singleTapTimer.stop()
                root.lastTapZone = zone
                root.lastTapTimeMs = now
                root.performSideSeek(zone)
                return
            }

            if (root.lastTapZone === zone && (now - root.lastTapTimeMs) <= 260) {
                singleTapTimer.stop()
                root.lastTapZone = -1
                root.lastTapTimeMs = 0
                if (zone === 1) {
                    if (root.playerItem) {
                        Playback.noteUserActivity()
                        var wasPaused = root.playerItem.paused
                        root.playerItem.togglePause()
                        root.showCenterHud(wasPaused ? "▶ Playing" : "⏸ Paused")
                    }
                } else {
                    root.performSideSeek(zone)
                }
            } else {
                root.lastTapZone = zone
                root.lastTapTimeMs = now
                root.pendingTapZone = zone
                singleTapTimer.restart()
            }
        }

        onCanceled: {
            holdTimer.stop()
            if (root.dragMode === "speed2x" && root.playerItem) {
                root.playerItem.setPlaybackSpeed(1.0)
            }
            if (root.dragMode === "brightness" || root.dragMode === "volume" || root.dragMode === "seek") {
                meterHudTimer.restart()
            }
            root.dragMode = ""
            root.edgeIgnored = false
        }
    }

    // 2x Speed Hold indicator
    Rectangle {
        visible: root.dragMode === "speed2x"
        anchors.top: parent.top
        anchors.topMargin: Theme.px(36)
        anchors.horizontalCenter: parent.horizontalCenter
        width: speedTxt.implicitWidth + Theme.px(40)
        height: Theme.px(52)
        radius: Theme.px(26)
        color: "#e6101522"
        border.color: Theme.accentSecondary
        border.width: 2

        Text {
            id: speedTxt
            anchors.centerIn: parent
            text: "⏩ 2x Speed"
            color: Theme.textPrimary
            font.pixelSize: Theme.px(21)
            font.bold: true
        }
    }

    // Brightness / Volume meter HUD
    Rectangle {
        visible: root.activeMeterKind === "brightness" || root.activeMeterKind === "volume"
        anchors.centerIn: parent
        width: Theme.px(300)
        height: Theme.px(88)
        radius: Theme.radiusLg
        color: "#e6101522"
        border.color: (root.activeMeterKind === "brightness") ? Theme.accentWarning : Theme.accentSecondary
        border.width: 2

        Column {
            anchors.centerIn: parent
            width: parent.width - Theme.px(44)
            spacing: Theme.px(12)

            Row {
                width: parent.width
                Text {
                    id: meterKindTxt
                    text: root.activeMeterKind === "brightness"
                          ? "☀ Brightness"
                          : (root.currentLevel <= 0.01 ? "🔇 Muted" : "🔊 Volume")
                    color: Theme.textPrimary
                    font.pixelSize: Theme.px(20)
                    font.bold: true
                }
                Item { width: Math.max(8, parent.width - meterKindTxt.implicitWidth - pctTxt.implicitWidth); height: 1 }
                Text {
                    id: pctTxt
                    text: Math.round(root.currentLevel * 100) + "%"
                    color: Theme.accentSecondary
                    font.pixelSize: Theme.px(20)
                    font.bold: true
                }
            }

            Rectangle {
                width: parent.width
                height: Theme.px(8)
                radius: Theme.px(4)
                color: "#33ffffff"

                Rectangle {
                    width: Math.max(0, Math.min(parent.width, parent.width * root.currentLevel))
                    height: parent.height
                    radius: parent.radius
                    color: root.activeMeterKind === "brightness" ? Theme.accentWarning : Theme.accentPrimary
                }
            }
        }
    }

    // Horizontal Seek Scrub HUD
    Rectangle {
        visible: root.dragMode === "seek"
        anchors.centerIn: parent
        width: Math.max(Theme.px(280), seekCol.implicitWidth + Theme.px(56))
        height: Theme.px(100)
        radius: Theme.radiusLg
        color: "#e6101522"
        border.color: Theme.accentPrimary
        border.width: 2

        Column {
            id: seekCol
            anchors.centerIn: parent
            spacing: Theme.px(6)

            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                readonly property int absDelta: Math.round(Math.abs(root.seekDeltaSec))
                text: (root.seekDeltaSec >= 0 ? "⏩ +" : "⏪ -") + Theme.formatTime(absDelta)
                color: root.seekDeltaSec >= 0 ? Theme.accentSecondary : Theme.accentWarning
                font.pixelSize: Theme.px(28)
                font.bold: true
            }

            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: Theme.formatTime(root.seekTargetPos) + " / " + Theme.formatTime(root.playerItem ? root.playerItem.duration : 0)
                color: Theme.textSecondary
                font.pixelSize: Theme.px(19)
                font.weight: Font.Medium
            }
        }
    }

    // Double-tap Left / Right Skip Pill
    Rectangle {
        visible: root.activeSkipSide === 0 || root.activeSkipSide === 2
        anchors.verticalCenter: parent.verticalCenter
        x: root.activeSkipSide === 0 ? Theme.px(84) : (parent.width - width - Theme.px(84))
        width: skipPillTxt.implicitWidth + Theme.px(52)
        height: Theme.px(74)
        radius: Theme.px(37)
        color: "#dd101522"
        border.color: Theme.accentSecondary
        border.width: 2

        Text {
            id: skipPillTxt
            anchors.centerIn: parent
            text: (root.skipAccumSec >= 0 ? "⏩ +" : "⏪ ") + root.skipAccumSec + "s"
            color: Theme.textPrimary
            font.pixelSize: Theme.px(26)
            font.bold: true
        }
    }

    // Center Play/Pause or Pinch Fit/Fill HUD
    Rectangle {
        visible: root.centerHudText !== ""
        anchors.centerIn: parent
        width: centerHudLbl.implicitWidth + Theme.px(52)
        height: Theme.px(68)
        radius: Theme.px(34)
        color: "#e6101522"
        border.color: Theme.accentPrimary
        border.width: 2

        Text {
            id: centerHudLbl
            anchors.centerIn: parent
            text: root.centerHudText
            color: Theme.textPrimary
            font.pixelSize: Theme.px(24)
            font.bold: true
        }
    }

    // Screen Locked Unlock pill
    Rectangle {
        visible: root.screenLocked && root.lockHintVisible
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Theme.px(48)
        anchors.horizontalCenter: parent.horizontalCenter
        width: lockBtnTxt.implicitWidth + Theme.px(52)
        height: Theme.px(60)
        radius: Theme.px(30)
        color: "#ee141925"
        border.color: Theme.accentPrimary
        border.width: 2

        Text {
            id: lockBtnTxt
            anchors.centerIn: parent
            text: "🔒 Screen Locked  •  Tap to Unlock"
            color: Theme.textPrimary
            font.pixelSize: Theme.px(20)
            font.bold: true
        }

        MouseArea {
            anchors.fill: parent
            onClicked: root.unlockScreen()
        }
    }
}
