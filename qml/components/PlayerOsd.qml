import QtQuick
import JellyfinTV 1.0

FocusScope {
    id: root
    property var playerItem: null
    property bool osdOpen: false
    property string activeDrawer: "" // "", "audio", "sub", "chapters", "preset", "version"

    signal requestCloseOsd()
    signal requestLockScreen()
    signal requestStopPlayer()

    visible: osdOpen || activeDrawer !== ""

    onOsdOpenChanged: {
        if (osdOpen && activeDrawer === "") {
            focusAction(0)
        }
    }

    function openDrawer(name) {
        activeDrawer = name
        drawerList.forceActiveFocus()
    }

    function closeDrawer() {
        activeDrawer = ""
        focusAction(0)
    }

    property int actionIndex: 0
    function focusAction(idx) {
        var count = actionRepeater.count
        if (count === 0) return
        actionIndex = Math.max(0, Math.min(count - 1, idx))
        var item = actionRepeater.itemAt(actionIndex)
        if (item) item.forceActiveFocus()
    }

    function frameGenShortLabel(mode) {
        var map = {
            "off": "Off",
            "tscale-oversample": "Oversample",
            "tscale-linear": "Linear",
            "tscale-catmull": "Catmull"
        }
        return map[mode] || "Oversample"
    }

    readonly property var actionButtons: {
        var arr = [
            { id: "playpause", label: (playerItem && playerItem.paused) ? "▶ Play" : "⏸ Pause" },
            { id: "audio", label: "Audio" },
            { id: "sub", label: "Subtitles" },
            { id: "chapters", label: "Chapters (" + Playback.chapters.length + ")" },
            { id: "shader", label: "Shader: " + (playerItem ? playerItem.shaderProfile : "off") }
        ]
        if (Qt.platform.os === "android") {
            arr.push({ id: "framegen", label: "Motion: " + frameGenShortLabel(AppConfig.frameGenMode) })
        }
        if (AiModels.supported) {
            arr.push({ id: "aifg", label: "AI FG: " + (AppConfig.aiFrameGenModel ? (AppConfig.aiFrameGenMultiplier + "x") : "Off") })
            arr.push({ id: "aiup", label: "AI Scale: " + (AppConfig.aiUpscaleModel ? AiModels.labelForPath(AppConfig.aiUpscaleModel) : "Off") })
        }
        arr.push({ id: "preset", label: "Preset" })
        arr.push({ id: "autoskip", label: "Auto-Skip: " + (AppConfig.autoSkipIntro ? "ON" : "OFF") })
        arr.push({ id: "sleep", label: Playback.sleepTimerMode === "off" ? "💤 Sleep: Off" : ("💤 " + Playback.sleepTimerLabel) })
        if (Playback.hasNextEpisode) {
            arr.push({ id: "next", label: "Next Ep" })
        }
        if (Playback.mediaSources.length > 1) {
            arr.push({ id: "version", label: "Version" })
        }
        arr.push({ id: "stop", label: "Exit" })
        return arr
    }

    function triggerAction(id) {
        Playback.noteUserActivity()
        var keepIdx = actionIndex
        if (id === "playpause" && playerItem) {
            playerItem.togglePause()
            Qt.callLater(function() { if (root.osdOpen && root.activeDrawer === "") root.focusAction(keepIdx) })
        } else if (id === "audio") {
            openDrawer("audio")
        } else if (id === "sub") {
            openDrawer("sub")
        } else if (id === "chapters") {
            openDrawer("chapters")
        } else if (id === "framegen") {
            openDrawer("framegen")
        } else if (id === "aifg") {
            AiModels.rescan()
            openDrawer("aifg")
        } else if (id === "aiup") {
            AiModels.rescan()
            openDrawer("aiup")
        } else if (id === "shader" && playerItem) {
            var cur = playerItem.shaderProfile
            var nxt = cur === "off" ? "anime4k-fast" : (cur === "anime4k-fast" ? "anime4k-hq" : "off")
            playerItem.setShaderProfile(nxt)
            Qt.callLater(function() { if (root.osdOpen && root.activeDrawer === "") root.focusAction(keepIdx) })
        } else if (id === "preset") {
            openDrawer("preset")
        } else if (id === "autoskip") {
            AppConfig.autoSkipIntro = !AppConfig.autoSkipIntro
            Qt.callLater(function() { if (root.osdOpen && root.activeDrawer === "") root.focusAction(keepIdx) })
        } else if (id === "sleep") {
            openDrawer("sleep")
        } else if (id === "next") {
            Playback.playNextEpisode()
        } else if (id === "version") {
            openDrawer("version")
        } else if (id === "stop") {
            root.requestStopPlayer()
        }
    }

    Keys.onBackPressed: {
        if (activeDrawer !== "") closeDrawer()
        else requestCloseOsd()
    }
    Keys.onEscapePressed: {
        if (activeDrawer !== "") closeDrawer()
        else requestCloseOsd()
    }

    // Bottom gradient + main OSD bar
    Rectangle {
        anchors.fill: parent
        color: "#55000000"

        MouseArea {
            anchors.fill: parent
            onClicked: {
                if (root.activeDrawer !== "") root.closeDrawer()
                else root.requestCloseOsd()
            }
        }
    }

    Rectangle {
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: Theme.px(160)
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#dd090b10" }
            GradientStop { position: 1.0; color: "#00090b10" }
        }

        Column {
            anchors.left: parent.left
            anchors.top: parent.top
            anchors.right: Playback.touchGesturesSupported ? mobileTopBar.left : parent.right
            anchors.margins: Theme.px(48)
            spacing: Theme.px(6)

            Text {
                width: parent.width
                text: Playback.title
                color: Theme.textPrimary
                font.pixelSize: Theme.px(34)
                font.bold: true
                elide: Text.ElideRight
            }
            Text {
                width: parent.width
                text: Playback.subtitle + (DisplayMode.currentMode ? ("   •   " + DisplayMode.currentMode) : "")
                color: Theme.textSecondary
                font.pixelSize: Theme.px(20)
                elide: Text.ElideRight
            }
            Text {
                visible: (Qt.platform.os === "android" && AppConfig.frameGenMode !== "off" && playerItem && playerItem.frameGenStats !== "")
                         || (AiModels.supported && playerItem && playerItem.winAiStats !== "")
                width: parent.width
                text: AiModels.supported ? (playerItem ? playerItem.winAiStats : "") : (playerItem ? playerItem.frameGenStats : "")
                color: "#38bdf8"
                font.pixelSize: Theme.px(16)
                elide: Text.ElideRight
            }
        }

        // Mobile-only gesture hint strip + Screen Lock button (hidden on Desktop and Android TV)
        Row {
            id: mobileTopBar
            visible: Playback.touchGesturesSupported
            anchors.top: parent.top
            anchors.right: parent.right
            anchors.margins: Theme.px(48)
            spacing: Theme.px(14)

            Rectangle {
                visible: AppConfig.touchGesturesEnabled
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(gestureHintTxt.implicitWidth + Theme.px(24), root.width * 0.44)
                height: Theme.px(38)
                radius: Theme.px(19)
                color: "#66121722"
                border.color: "#33ffffff"
                border.width: 1

                Text {
                    id: gestureHintTxt
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.leftMargin: Theme.px(12)
                    anchors.rightMargin: Theme.px(12)
                    text: "↕ Bright/Vol  •  ↔ Seek  •  2x Tap  •  Hold 2x  •  Pinch"
                    color: Theme.textSecondary
                    font.pixelSize: Theme.px(14)
                    elide: Text.ElideRight
                    horizontalAlignment: Text.AlignHCenter
                }
            }

            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: lockPillTxt.implicitWidth + Theme.px(28)
                height: Theme.px(42)
                radius: Theme.px(21)
                color: "#aa182032"
                border.color: Theme.accentSecondary
                border.width: 1

                Text {
                    id: lockPillTxt
                    anchors.centerIn: parent
                    text: "🔒 Lock"
                    color: Theme.textPrimary
                    font.pixelSize: Theme.px(16)
                    font.bold: true
                }

                MouseArea {
                    anchors.fill: parent
                    onClicked: root.requestLockScreen()
                }
            }
        }
    }

    // Mobile-only centered transport overlay (Skip Back / Play-Pause / Skip Forward)
    Row {
        id: mobileCenterControls
        visible: Playback.touchGesturesSupported && root.osdOpen && root.activeDrawer === ""
        anchors.centerIn: parent
        spacing: Theme.px(54)

        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: Theme.px(78)
            height: Theme.px(78)
            radius: Theme.px(39)
            color: backCenterArea.pressed ? "#cc222a3f" : "#bb101522"
            border.color: "#55ffffff"
            border.width: 2

            Column {
                anchors.centerIn: parent
                spacing: Theme.px(2)
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "⏪"
                    color: Theme.textPrimary
                    font.pixelSize: Theme.px(24)
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "-" + AppConfig.seekStepSec + "s"
                    color: Theme.textSecondary
                    font.pixelSize: Theme.px(13)
                    font.bold: true
                }
            }
            MouseArea {
                id: backCenterArea
                anchors.fill: parent
                onClicked: if (playerItem) { Playback.noteUserActivity(); playerItem.seekRelative(-AppConfig.seekStepSec) }
            }
        }

        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: Theme.px(110)
            height: Theme.px(110)
            radius: Theme.px(55)
            color: playCenterArea.pressed ? Theme.accentPrimary : "#cc121724"
            border.color: Theme.accentPrimary
            border.width: Theme.px(3)

            Text {
                anchors.centerIn: parent
                anchors.horizontalCenterOffset: (playerItem && playerItem.paused) ? Theme.px(4) : 0
                text: (playerItem && playerItem.paused) ? "▶" : "⏸"
                color: Theme.textPrimary
                font.pixelSize: Theme.px(44)
                font.bold: true
            }
            MouseArea {
                id: playCenterArea
                anchors.fill: parent
                onClicked: if (playerItem) { Playback.noteUserActivity(); playerItem.togglePause() }
            }
        }

        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: Theme.px(78)
            height: Theme.px(78)
            radius: Theme.px(39)
            color: fwdCenterArea.pressed ? "#cc222a3f" : "#bb101522"
            border.color: "#55ffffff"
            border.width: 2

            Column {
                anchors.centerIn: parent
                spacing: Theme.px(2)
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "⏩"
                    color: Theme.textPrimary
                    font.pixelSize: Theme.px(24)
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "+" + AppConfig.seekStepSec + "s"
                    color: Theme.textSecondary
                    font.pixelSize: Theme.px(13)
                    font.bold: true
                }
            }
            MouseArea {
                id: fwdCenterArea
                anchors.fill: parent
                onClicked: if (playerItem) { Playback.noteUserActivity(); playerItem.seekRelative(AppConfig.seekStepSec) }
            }
        }
    }

    Rectangle {
        id: bottomBar
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        height: Theme.px(260)
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#00090b10" }
            GradientStop { position: 0.35; color: "#cc090b10" }
            GradientStop { position: 1.0; color: "#f5090b10" }
        }

        MouseArea {
            anchors.fill: parent
            z: -1
            onClicked: {}
        }

        Column {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.margins: Theme.px(48)
            spacing: Theme.px(22)

            // Seekbar + Chapters + Segment highlights
            Column {
                width: parent.width
                spacing: Theme.px(10)

                Row {
                    width: parent.width
                    Text {
                        text: Theme.formatTime(playerItem ? playerItem.position : 0)
                        color: Theme.textPrimary
                        font.pixelSize: Theme.px(20)
                        font.bold: true
                    }
                    Item { width: parent.width - timeLeftW - timeRightW; height: 1
                        readonly property real timeLeftW: Theme.px(110)
                        readonly property real timeRightW: Theme.px(110)
                    }
                    Text {
                        text: Theme.formatTime(playerItem ? playerItem.duration : 0)
                        color: Theme.textSecondary
                        font.pixelSize: Theme.px(20)
                    }
                }

                FocusScope {
                    id: seekFocus
                    width: parent.width
                    height: Theme.px(26)

                    Keys.onLeftPressed: {
                        if (playerItem) playerItem.seekRelative(-AppConfig.seekStepSec)
                    }
                    Keys.onRightPressed: {
                        if (playerItem) playerItem.seekRelative(AppConfig.seekStepSec)
                    }
                    Keys.onDownPressed: root.focusAction(root.actionIndex)
                    Keys.onReturnPressed: if (playerItem) playerItem.togglePause()
                    Keys.onEnterPressed: if (playerItem) playerItem.togglePause()

                    Rectangle {
                        id: trackBg
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width
                        height: seekFocus.activeFocus ? Theme.px(14) : Theme.px(10)
                        radius: height / 2
                        color: "#44ffffff"
                        border.color: seekFocus.activeFocus ? Theme.accentFocusBorder : "transparent"
                        border.width: seekFocus.activeFocus ? 2 : 0

                        // Intro / Outro segment overlays
                        Repeater {
                            model: Playback.segments
                            Rectangle {
                                readonly property real dur: (playerItem && playerItem.duration > 0) ? playerItem.duration : 1
                                x: Math.max(0, (modelData.startSeconds / dur) * trackBg.width)
                                width: Math.max(Theme.px(4), ((modelData.endSeconds - modelData.startSeconds) / dur) * trackBg.width)
                                height: trackBg.height
                                radius: trackBg.radius
                                color: modelData.type === "Intro" ? "#aa34d399" : "#aafbbf24"
                            }
                        }

                        // Progress fill
                        Rectangle {
                            readonly property real dur: (playerItem && playerItem.duration > 0) ? playerItem.duration : 1
                            readonly property real pos: playerItem ? playerItem.position : 0
                            width: Math.min(trackBg.width, Math.max(0, (pos / dur) * trackBg.width))
                            height: trackBg.height
                            radius: trackBg.radius
                            color: Theme.accentPrimary
                        }

                        // Chapter markers (.chapters.txt + embedded)
                        Repeater {
                            model: Playback.chapters
                            Rectangle {
                                readonly property real dur: (playerItem && playerItem.duration > 0) ? playerItem.duration : 1
                                x: Math.max(0, Math.min(trackBg.width - 3, (modelData.startSeconds / dur) * trackBg.width))
                                width: Theme.px(3)
                                height: trackBg.height + Theme.px(8)
                                anchors.verticalCenter: parent.verticalCenter
                                color: "#ddffffff"
                            }
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        function seekAtX(xPos) {
                            if (playerItem && playerItem.duration > 0) {
                                var clamped = Math.max(0.0, Math.min(1.0, xPos / Math.max(width, 1)))
                                playerItem.seekAbsolute(clamped * playerItem.duration)
                            }
                        }
                        onPressed: function(mouse) { seekAtX(mouse.x) }
                        onPositionChanged: function(mouse) { if (pressed) seekAtX(mouse.x) }
                    }
                }
            }

            // Action bar
            Flow {
                width: parent.width
                spacing: Theme.px(12)

                Repeater {
                    id: actionRepeater
                    model: root.actionButtons

                    FocusScope {
                        id: actBtn
                        width: actLabel.implicitWidth + Theme.px(34)
                        height: Theme.px(52)

                        onActiveFocusChanged: {
                            if (activeFocus) root.actionIndex = index
                        }

                        Keys.onUpPressed: seekFocus.forceActiveFocus()
                        Keys.onLeftPressed: if (index > 0) root.focusAction(index - 1)
                        Keys.onRightPressed: if (index + 1 < actionRepeater.count) root.focusAction(index + 1)
                        Keys.onReturnPressed: root.triggerAction(modelData.id)
                        Keys.onEnterPressed: root.triggerAction(modelData.id)
                        Keys.onSpacePressed: root.triggerAction(modelData.id)

                        Rectangle {
                            anchors.fill: parent
                            radius: Theme.px(26)
                            color: actBtn.activeFocus ? Theme.accentPrimary : "#28ffffff"
                            border.color: actBtn.activeFocus ? Theme.accentFocusBorder : "transparent"
                            border.width: Theme.px(3)

                            Text {
                                id: actLabel
                                anchors.centerIn: parent
                                text: modelData.label
                                color: Theme.textPrimary
                                font.pixelSize: Theme.px(18)
                                font.weight: actBtn.activeFocus ? Font.Bold : Font.Medium
                            }
                        }

                        MouseArea {
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onPositionChanged: if (!actBtn.activeFocus) root.focusAction(index)
                            onClicked: {
                                root.focusAction(index)
                                root.triggerAction(modelData.id)
                            }
                        }
                    }
                }
            }
        }
    }

    // Drawer panel (Audio / Subtitles / Chapters / Preset / Version)
    Rectangle {
        id: drawerPanel
        visible: root.activeDrawer !== ""
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: Theme.px(560)
        color: "#f2111520"
        border.color: "#33ffffff"
        border.width: 1

        readonly property var drawerItems: {
            var list = []
            if (root.activeDrawer === "audio" && playerItem) {
                for (var i = 0; i < playerItem.audioTracks.length; ++i) {
                    var t = playerItem.audioTracks[i]
                    list.push({ kind: "audio", id: t.id, label: t.label, active: t.id === playerItem.currentAid })
                }
            } else if (root.activeDrawer === "sub" && playerItem) {
                list.push({ kind: "sub", id: 0, label: "Off (No Subtitles)", active: playerItem.currentSid === 0 })
                for (var j = 0; j < playerItem.subtitleTracks.length; ++j) {
                    var s = playerItem.subtitleTracks[j]
                    list.push({ kind: "sub", id: s.id, label: s.label, active: s.id === playerItem.currentSid })
                }
                list.push({ kind: "subdelay", delta: -0.1, label: "Subtitle Delay -0.1s (Now: " + playerItem.subDelay.toFixed(1) + "s)", active: false })
                list.push({ kind: "subdelay", delta: 0.1, label: "Subtitle Delay +0.1s (Now: " + playerItem.subDelay.toFixed(1) + "s)", active: false })
            } else if (root.activeDrawer === "chapters") {
                for (var c = 0; c < Playback.chapters.length; ++c) {
                    var ch = Playback.chapters[c]
                    var cname = ch.name || ("Chapter " + (c + 1))
                    list.push({ kind: "chapter", idx: c, label: Theme.formatTime(ch.startSeconds) + "  —  " + cname, active: false })
                }
            } else if (root.activeDrawer === "preset") {
                for (var p = 0; p < Presets.presets.length; ++p) {
                    var pr = Presets.presets[p]
                    list.push({ kind: "preset_apply", id: pr.id, label: "Apply: " + pr.name, active: pr.id === Playback.activePresetId })
                    if (Playback.seriesId !== "") {
                        list.push({ kind: "preset_save", id: pr.id, label: "Apply & Remember for Series: " + pr.name, active: Presets.seriesOverride(Playback.seriesId) === pr.id })
                    }
                }
            } else if (root.activeDrawer === "version") {
                for (var v = 0; v < Playback.mediaSources.length; ++v) {
                    var ms = Playback.mediaSources[v]
                    list.push({ kind: "version", id: ms.id, label: ms.name || ms.container, active: ms.id === Playback.activeMediaSourceId })
                }
            } else if (root.activeDrawer === "sleep") {
                list.push({ kind: "sleep", mode: "off", mins: 0, label: "Off", active: Playback.sleepTimerMode === "off" })
                list.push({ kind: "sleep", mode: "episode", mins: 0, label: "After Current Episode", active: Playback.sleepTimerMode === "episode" })
                var sleepOpts = [15, 30, 45, 60, 90, 120]
                for (var si = 0; si < sleepOpts.length; ++si) {
                    var m = sleepOpts[si]
                    list.push({ kind: "sleep", mode: "timed", mins: m, label: m + " minutes", active: false })
                }
            } else if (root.activeDrawer === "framegen") {
                var fgModes = [
                    { mode: "off", label: "Off (Native Timing)" },
                    { mode: "tscale-oversample", label: "mpv Cadence (Oversample)" },
                    { mode: "tscale-linear", label: "mpv Blend (Linear)" },
                    { mode: "tscale-catmull", label: "mpv Blend (Catmull-Rom)" }
                ]
                for (var fi = 0; fi < fgModes.length; ++fi) {
                    var fg = fgModes[fi]
                    list.push({ kind: "framegen", mode: fg.mode, label: fg.label, active: AppConfig.frameGenMode === fg.mode })
                }
            } else if (root.activeDrawer === "aifg") {
                list.push({ kind: "aimulti", mult: 2, label: "Multiplier: 2x (48fps on 24fps)", active: AppConfig.aiFrameGenMultiplier === 2 })
                list.push({ kind: "aimulti", mult: 3, label: "Multiplier: 3x (72fps on 24fps)", active: AppConfig.aiFrameGenMultiplier === 3 })
                list.push({ kind: "aimulti", mult: 4, label: "Multiplier: 4x (96fps on 24fps)", active: AppConfig.aiFrameGenMultiplier === 4 })
                list.push({ kind: "aifg", path: "", label: "Off (Disable AI Frame Gen)", active: AppConfig.aiFrameGenModel === "" })
                for (var af = 0; af < AiModels.frameGenModels.length; ++af) {
                    var fgm = AiModels.frameGenModels[af]
                    list.push({ kind: "aifg", path: fgm.path, label: fgm.label + " [" + fgm.kind.toUpperCase() + "]", active: AppConfig.aiFrameGenModel === fgm.path })
                }
                if (AiModels.frameGenModels.length === 0) {
                    list.push({ kind: "noop", label: "No .onnx found — set folder in Settings or copy to models/", active: false })
                }
            } else if (root.activeDrawer === "aiup") {
                list.push({ kind: "aiup", path: "", label: "Off (Disable AI Upscaler)", active: AppConfig.aiUpscaleModel === "" })
                for (var au = 0; au < AiModels.upscaleModels.length; ++au) {
                    var upm = AiModels.upscaleModels[au]
                    list.push({ kind: "aiup", path: upm.path, label: upm.label + " (x" + upm.scaleHint + ")", active: AppConfig.aiUpscaleModel === upm.path })
                }
                if (AiModels.upscaleModels.length === 0) {
                    list.push({ kind: "noop", label: "No .onnx found — set folder in Settings or copy to models/", active: false })
                }
            }
            return list
        }

        Column {
            anchors.fill: parent
            anchors.margins: Theme.px(36)
            spacing: Theme.px(20)

            Text {
                text: {
                    if (root.activeDrawer === "audio") return "Audio Tracks"
                    if (root.activeDrawer === "sub") return "Subtitles"
                    if (root.activeDrawer === "chapters") return "Chapters"
                    if (root.activeDrawer === "preset") return "Stream & Shader Presets"
                    if (root.activeDrawer === "version") return "Media Version"
                    if (root.activeDrawer === "sleep") return "Sleep Timer"
                    if (root.activeDrawer === "framegen") return "Motion Smoothing"
                    if (root.activeDrawer === "aifg") return "AI Frame Gen (DirectML)"
                    if (root.activeDrawer === "aiup") return "AI Upscaler / Restorer (DirectML)"
                    return ""
                }
                color: Theme.textPrimary
                font.pixelSize: Theme.px(30)
                font.bold: true
            }

            Text {
                visible: (root.activeDrawer === "framegen" || root.activeDrawer === "aifg" || root.activeDrawer === "aiup") && playerItem !== null
                width: parent.width
                text: {
                    if (root.activeDrawer === "framegen") {
                        return (playerItem && playerItem.frameGenStats !== "")
                                   ? playerItem.frameGenStats
                                   : ("Display: " + (playerItem ? Math.round(playerItem.displayRefreshHz) : 0) + "Hz")
                    }
                    return (playerItem && playerItem.winAiStats !== "")
                               ? playerItem.winAiStats
                               : AiModels.activeModelsSummary
                }
                color: "#38bdf8"
                font.pixelSize: Theme.px(16)
                wrapMode: Text.Wrap
            }

            ListView {
                id: drawerList
                width: parent.width
                height: parent.height - Theme.px((root.activeDrawer === "framegen" || root.activeDrawer === "aifg" || root.activeDrawer === "aiup") ? 115 : 70)
                spacing: Theme.px(12)
                clip: true
                model: drawerPanel.drawerItems

                Keys.onLeftPressed: root.closeDrawer()
                Keys.onBackPressed: root.closeDrawer()
                Keys.onEscapePressed: root.closeDrawer()

                delegate: FocusScope {
                    id: dRow
                    width: drawerList.width
                    height: Theme.px(62)

                    function activate() {
                        if (modelData.kind === "audio" && playerItem) {
                            playerItem.selectAudioTrack(modelData.id)
                            root.closeDrawer()
                        } else if (modelData.kind === "sub" && playerItem) {
                            playerItem.selectSubtitleTrack(modelData.id)
                            root.closeDrawer()
                        } else if (modelData.kind === "subdelay" && playerItem) {
                            playerItem.setSubDelay(playerItem.subDelay + modelData.delta)
                        } else if (modelData.kind === "chapter") {
                            Playback.jumpToChapter(modelData.idx)
                            root.closeDrawer()
                        } else if (modelData.kind === "preset_apply") {
                            Playback.applyPresetNow(modelData.id, false)
                            root.closeDrawer()
                        } else if (modelData.kind === "preset_save") {
                            Playback.applyPresetNow(modelData.id, true)
                            root.closeDrawer()
                        } else if (modelData.kind === "version") {
                            Playback.switchMediaSource(modelData.id)
                            root.closeDrawer()
                        } else if (modelData.kind === "sleep") {
                            if (modelData.mode === "off") Playback.clearSleepTimer()
                            else if (modelData.mode === "episode") Playback.setSleepAfterEpisode()
                            else Playback.setSleepTimerMinutes(modelData.mins)
                            root.closeDrawer()
                        } else if (modelData.kind === "framegen") {
                            AppConfig.frameGenMode = modelData.mode
                            if (playerItem) playerItem.setFrameGenMode(modelData.mode)
                            root.closeDrawer()
                        } else if (modelData.kind === "aimulti") {
                            AppConfig.aiFrameGenMultiplier = modelData.mult
                            if (playerItem) playerItem.setAiFrameGenMultiplier(modelData.mult)
                        } else if (modelData.kind === "aifg") {
                            AppConfig.aiFrameGenModel = modelData.path
                            if (playerItem) playerItem.setAiFrameGenModel(modelData.path)
                            root.closeDrawer()
                        } else if (modelData.kind === "aiup") {
                            AppConfig.aiUpscaleModel = modelData.path
                            if (playerItem) playerItem.setAiUpscaleModel(modelData.path)
                            root.closeDrawer()
                        }
                    }

                    Keys.onReturnPressed: activate()
                    Keys.onEnterPressed: activate()
                    Keys.onSpacePressed: activate()

                    Rectangle {
                        anchors.fill: parent
                        radius: Theme.radiusSm
                        color: dRow.activeFocus ? Theme.accentPrimary : (modelData.active ? "#3334d399" : Theme.bgElevated)
                        border.color: dRow.activeFocus ? Theme.accentFocusBorder : "transparent"
                        border.width: Theme.px(3)

                        Row {
                            anchors.fill: parent
                            anchors.leftMargin: Theme.px(18)
                            anchors.rightMargin: Theme.px(18)
                            spacing: Theme.px(12)

                            Text {
                                text: modelData.active ? "●" : " "
                                color: Theme.accentSuccess
                                font.pixelSize: Theme.px(18)
                                anchors.verticalCenter: parent.verticalCenter
                            }
                            Text {
                                text: modelData.label
                                color: Theme.textPrimary
                                font.pixelSize: Theme.px(20)
                                elide: Text.ElideRight
                                width: parent.width - Theme.px(36)
                                anchors.verticalCenter: parent.verticalCenter
                            }
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onPositionChanged: {
                            if (drawerList.currentIndex !== index || !dRow.activeFocus) {
                                drawerList.currentIndex = index
                                dRow.forceActiveFocus()
                            }
                        }
                        onClicked: {
                            dRow.forceActiveFocus()
                            dRow.activate()
                        }
                    }
                }
            }
        }
    }
}
