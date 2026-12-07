import QtQuick
import JellyfinTV 1.0
import "../components"

FocusScope {
    id: root
    property bool osdOpen: false
    property bool screenLocked: false
    property bool cursorHidden: false
    readonly property bool keepAwakeActive: visible && Playback.active && !mpvPlayer.paused && !Playback.waitingForDisplaySync

    onKeepAwakeActiveChanged: Playback.setKeepScreenOn(keepAwakeActive)

    Connections {
        target: Qt.application
        function onStateChanged() {
            if (Qt.application.state === Qt.ApplicationActive) {
                Playback.setKeepScreenOn(root.keepAwakeActive)
            }
        }
    }

    function wakeCursor() {
        if (Qt.platform.os === "android") return
        cursorHidden = false
        if (visible && !osdOpen && !Playback.showUpNext && !Playback.showSkipButton) {
            cursorHideTimer.restart()
        } else {
            cursorHideTimer.stop()
        }
    }

    Timer {
        id: cursorHideTimer
        interval: 2500
        repeat: false
        onTriggered: {
            if (Qt.platform.os !== "android" && root.visible && !root.osdOpen && !Playback.showUpNext && !Playback.showSkipButton) {
                root.cursorHidden = true
            }
        }
    }

    onOsdOpenChanged: wakeCursor()
    onVisibleChanged: {
        if (!visible) {
            cursorHidden = false
            cursorHideTimer.stop()
        } else {
            wakeCursor()
        }
    }

    Component.onCompleted: Playback.attachPlayer(mpvPlayer)
    Component.onDestruction: {
        cursorHideTimer.stop()
        Playback.setKeepScreenOn(false)
        Playback.resetWindowBrightness()
    }

    onActiveFocusChanged: {
        if (activeFocus) {
            updateFocusTarget()
        }
    }

    function updateFocusTarget() {
        if (osdOpen) {
            osd.forceActiveFocus()
        } else if (Playback.showUpNext) {
            upNextPlayBtn.forceActiveFocus()
        } else if (Playback.showSkipButton) {
            skipIntroBtn.forceActiveFocus()
        } else {
            playerKeyCatcher.forceActiveFocus()
        }
    }

    Connections {
        target: Playback
        function onShowSkipButtonChanged() { updateFocusTarget() }
        function onShowUpNextChanged() { updateFocusTarget() }
        function onPlayerOpened() {
            osdOpen = false
            screenLocked = false
            Playback.setKeepScreenOn(root.keepAwakeActive)
            wakeCursor()
            updateFocusTarget()
        }
        function onPlayerClosed() {
            screenLocked = false
            cursorHidden = false
            cursorHideTimer.stop()
            Playback.setKeepScreenOn(false)
            Playback.resetWindowBrightness()
            DisplayMode.restoreDesktopMode()
            LosslessScaling.setPlaybackActive(false)
        }
    }

    function syncDisplayMode() {
        DisplayMode.updatePlaybackState(mpvPlayer.mediaLoaded,
                                        mpvPlayer.videoHeight,
                                        mpvPlayer.containerFps,
                                        mpvPlayer.shaderProfile)
        LosslessScaling.setPlaybackActive(mpvPlayer.mediaLoaded)
    }

    Rectangle {
        anchors.fill: parent
        color: "#000000"
    }

    MpvPlayerItem {
        id: mpvPlayer
        anchors.fill: parent
        onMediaLoadedChanged: root.syncDisplayMode()
        onVideoParamsChanged: root.syncDisplayMode()
        onShaderProfileChanged: root.syncDisplayMode()
        onAiConfigChanged: root.syncDisplayMode()
    }

    FrameAnimation {
        id: androidFrameGenDriver
        running: root.visible
                 && mpvPlayer.mediaLoaded
                 && !mpvPlayer.paused
                 && ((Qt.platform.os === "android" && AppConfig.frameGenMode !== "off")
                     || mpvPlayer.winAiActive)
        onTriggered: mpvPlayer.tickFrameGen()
    }

    // Key handler when OSD is hidden
    FocusScope {
        id: playerKeyCatcher
        anchors.fill: parent

        Keys.onReturnPressed: { Playback.noteUserActivity(); root.osdOpen = true; osd.forceActiveFocus() }
        Keys.onEnterPressed: { Playback.noteUserActivity(); root.osdOpen = true; osd.forceActiveFocus() }
        Keys.onUpPressed: { Playback.noteUserActivity(); root.osdOpen = true; osd.forceActiveFocus() }
        Keys.onDownPressed: { Playback.noteUserActivity(); root.osdOpen = true; osd.forceActiveFocus() }
        Keys.onLeftPressed: {
            Playback.noteUserActivity()
            if (Playback.showUndoSkipToast) Playback.undoLastSkip()
            else mpvPlayer.seekRelative(-AppConfig.seekStepSec)
        }
        Keys.onRightPressed: { Playback.noteUserActivity(); mpvPlayer.seekRelative(AppConfig.seekStepSec) }
        Keys.onSpacePressed: { Playback.noteUserActivity(); mpvPlayer.togglePause() }
        Keys.onBackPressed: {
            if (root.screenLocked) root.screenLocked = false
            else Playback.stop()
        }
        Keys.onEscapePressed: {
            if (root.screenLocked) root.screenLocked = false
            else Playback.stop()
        }
        Keys.onPressed: function(e) {
            if (e.key === Qt.Key_MediaTogglePlayPause || e.key === Qt.Key_MediaPlay || e.key === Qt.Key_MediaPause) {
                mpvPlayer.togglePause()
                e.accepted = true
            } else if (e.key === Qt.Key_MediaStop) {
                Playback.stop()
                e.accepted = true
            }
        }

        MouseArea {
            anchors.fill: parent
            enabled: !Playback.touchGesturesSupported || (!AppConfig.touchGesturesEnabled && !root.screenLocked)
            hoverEnabled: Qt.platform.os !== "android"
            cursorShape: (Qt.platform.os !== "android" && root.cursorHidden && !root.osdOpen) ? Qt.BlankCursor : Qt.ArrowCursor
            onPositionChanged: root.wakeCursor()
            onExited: {
                root.cursorHidden = false
                cursorHideTimer.stop()
            }
            onClicked: {
                Playback.noteUserActivity()
                root.wakeCursor()
                root.osdOpen = !root.osdOpen
                root.updateFocusTarget()
            }
        }

        Loader {
            id: mobileGesturesLoader
            anchors.fill: parent
            active: Playback.touchGesturesSupported
            visible: active && !root.osdOpen && !Playback.waitingForDisplaySync
            sourceComponent: MobilePlayerGestures {
                anchors.fill: parent
                enabled: root.screenLocked || (!root.osdOpen && !Playback.waitingForDisplaySync && AppConfig.touchGesturesEnabled)
                playerItem: mpvPlayer
                osdOpen: root.osdOpen
                screenLocked: root.screenLocked
                onToggleOsd: {
                    Playback.noteUserActivity()
                    root.osdOpen = !root.osdOpen
                    root.updateFocusTarget()
                }
                onUnlockScreen: {
                    Playback.noteUserActivity()
                    root.screenLocked = false
                }
            }
        }
    }

    // Manual Skip Intro / Segment button (when auto-skip is off or non-Intro segment)
    FocusScope {
        id: skipIntroBtn
        visible: Playback.showSkipButton && !root.osdOpen && !Playback.showUpNext
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: Theme.px(56)
        width: skipTxt.implicitWidth + Theme.px(48)
        height: Theme.px(62)

        Keys.onReturnPressed: Playback.skipActiveSegment()
        Keys.onEnterPressed: Playback.skipActiveSegment()
        Keys.onUpPressed: { root.osdOpen = true; osd.forceActiveFocus() }
        Keys.onBackPressed: {
            if (root.screenLocked) root.screenLocked = false
            else Playback.stop()
        }
        Keys.onEscapePressed: {
            if (root.screenLocked) root.screenLocked = false
            else Playback.stop()
        }

        Rectangle {
            anchors.fill: parent
            radius: Theme.px(31)
            color: skipIntroBtn.activeFocus ? Theme.accentPrimary : "#ee161b28"
            border.color: skipIntroBtn.activeFocus ? Theme.accentFocusBorder : Theme.accentSecondary
            border.width: Theme.px(3)

            Text {
                id: skipTxt
                anchors.centerIn: parent
                text: "Skip " + (Playback.activeSegmentType || "Intro")
                color: Theme.textPrimary
                font.pixelSize: Theme.px(22)
                font.bold: true
            }
        }
        MouseArea {
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onPositionChanged: if (!skipIntroBtn.activeFocus) skipIntroBtn.forceActiveFocus()
            onClicked: Playback.skipActiveSegment()
        }
    }

    // Auto-skip Undo toast
    Rectangle {
        visible: Playback.showUndoSkipToast && !root.osdOpen
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: Theme.px(56)
        width: undoRow.implicitWidth + Theme.px(44)
        height: Theme.px(56)
        radius: Theme.px(28)
        color: "#ee141925"
        border.color: Theme.accentSuccess
        border.width: 2

        Row {
            id: undoRow
            anchors.centerIn: parent
            spacing: Theme.px(12)
            Text {
                text: "Auto-skipped Intro  •  Press Left to Undo"
                color: Theme.textPrimary
                font.pixelSize: Theme.px(19)
                font.weight: Font.Medium
            }
        }
        MouseArea { anchors.fill: parent; onClicked: Playback.undoLastSkip() }
    }

    // Up Next Episode card
    Rectangle {
        id: upNextCard
        visible: Playback.showUpNext && !root.osdOpen
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: Theme.px(56)
        width: Theme.px(560)
        height: Theme.px(210)
        radius: Theme.radiusLg
        color: "#f0131722"
        border.color: Theme.accentPrimary
        border.width: 2

        Column {
            anchors.fill: parent
            anchors.margins: Theme.px(26)
            spacing: Theme.px(14)

            Text {
                text: AppConfig.autoPlayNext
                      ? ("Up Next in " + Playback.upNextCountdown + "s")
                      : "Up Next"
                color: Theme.accentSecondary
                font.pixelSize: Theme.px(18)
                font.bold: true
            }

            Text {
                width: parent.width
                text: Theme.formatItemSubtitle(Playback.nextEpisode)
                color: Theme.textPrimary
                font.pixelSize: Theme.px(24)
                font.bold: true
                elide: Text.ElideRight
            }

            Row {
                spacing: Theme.px(16)

                FocusScope {
                    id: upNextPlayBtn
                    width: Theme.px(190)
                    height: Theme.px(52)
                    Keys.onRightPressed: upNextCancelBtn.forceActiveFocus()
                    Keys.onReturnPressed: Playback.playNextEpisode()
                    Keys.onEnterPressed: Playback.playNextEpisode()
                    Keys.onBackPressed: Playback.dismissUpNext()
                    Keys.onEscapePressed: Playback.dismissUpNext()

                    Rectangle {
                        anchors.fill: parent
                        radius: Theme.px(26)
                        color: upNextPlayBtn.activeFocus ? Theme.accentPrimary : Theme.bgElevated
                        border.color: upNextPlayBtn.activeFocus ? Theme.accentFocusBorder : "transparent"
                        border.width: Theme.px(3)
                        Text { anchors.centerIn: parent; text: "▶ Play Now"; color: Theme.textPrimary; font.pixelSize: Theme.px(20); font.bold: true }
                    }
                    MouseArea {
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onPositionChanged: if (!upNextPlayBtn.activeFocus) upNextPlayBtn.forceActiveFocus()
                        onClicked: Playback.playNextEpisode()
                    }
                }

                FocusScope {
                    id: upNextCancelBtn
                    width: Theme.px(150)
                    height: Theme.px(52)
                    Keys.onLeftPressed: upNextPlayBtn.forceActiveFocus()
                    Keys.onReturnPressed: Playback.dismissUpNext()
                    Keys.onEnterPressed: Playback.dismissUpNext()
                    Keys.onBackPressed: Playback.dismissUpNext()
                    Keys.onEscapePressed: Playback.dismissUpNext()

                    Rectangle {
                        anchors.fill: parent
                        radius: Theme.px(26)
                        color: upNextCancelBtn.activeFocus ? Theme.accentDanger : Theme.bgElevated
                        border.color: upNextCancelBtn.activeFocus ? Theme.accentFocusBorder : "transparent"
                        border.width: Theme.px(3)
                        Text { anchors.centerIn: parent; text: "Dismiss"; color: Theme.textPrimary; font.pixelSize: Theme.px(20) }
                    }
                    MouseArea {
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onPositionChanged: if (!upNextCancelBtn.activeFocus) upNextCancelBtn.forceActiveFocus()
                        onClicked: Playback.dismissUpNext()
                    }
                }
            }
        }
    }

    // Solid black curtain while TV finishes switching mode (hides any pre-switch frame)
    Rectangle {
        visible: Playback.waitingForDisplaySync
        anchors.fill: parent
        color: "#000000"
        z: 10

        Rectangle {
            anchors.centerIn: parent
            width: syncTxt.implicitWidth + Theme.px(56)
            height: Theme.px(68)
            radius: Theme.px(34)
            color: "#dd121722"
            border.color: Theme.accentSecondary
            border.width: 2

            Text {
                id: syncTxt
                anchors.centerIn: parent
                text: DisplayMode.targetMode !== ""
                      ? ("Switching resolutions (" + DisplayMode.targetMode + ")…")
                      : "Switching resolutions…"
                color: Theme.textPrimary
                font.pixelSize: Theme.px(24)
                font.weight: Font.Medium
            }
        }
    }

    PlayerOsd {
        id: osd
        anchors.fill: parent
        playerItem: mpvPlayer
        osdOpen: root.osdOpen
        onRequestCloseOsd: {
            root.osdOpen = false
            root.updateFocusTarget()
        }
        onRequestLockScreen: {
            root.osdOpen = false
            root.screenLocked = true
            root.updateFocusTarget()
        }
        onRequestStopPlayer: Playback.stop()
    }
}
