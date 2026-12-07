import QtQuick
import QtQuick.Dialogs
import JellyfinTV 1.0

FocusScope {
    id: root
    signal focusTopBar()

    onActiveFocusChanged: {
        if (activeFocus) {
            if (settingsList.currentIndex < 0 && settingsModel.count > 0) {
                settingsList.currentIndex = 0
            }
            settingsList.forceActiveFocus()
        }
    }

    Component.onCompleted: syncModel(true)

    Connections {
        target: AppConfig
        function onConfigChanged() { syncModel(false) }
    }
    Connections {
        target: LosslessScaling
        function onStateChanged() { syncModel(false) }
    }
    Connections {
        target: Presets
        function onPresetsChanged() { syncModel(false) }
    }
    Connections {
        target: AiModels
        function onModelsChanged() { syncModel(false) }
    }
    FolderDialog {
        id: aiFolderDialog
        title: "Select Folder Containing .onnx AI Models (e.g. mpv/vs-plugins/models)"
        onAccepted: AiModels.setCustomModelsDir(selectedFolder)
    }
    Connections {
        target: Jellyfin
        function onHomeUpdated() { syncModel(true) }
    }

    ListModel {
        id: settingsModel
    }

    function buildRows() {
        var rows = [
            {
                rowId: "uiscale",
                libId: "",
                title: "UI & Text Size",
                subtitle: "Adjust overall interface and text scaling for TV viewing distance",
                value: Math.round(AppConfig.uiScaleMultiplier * 100) + "%"
            }
        ]

        if (Qt.platform.os !== "android") {
            rows.push({
                rowId: "windowmode",
                libId: "",
                title: "Window Mode",
                subtitle: "Switch between Fullscreen and resizable Windowed mode (F11 / Alt+Enter)",
                value: AppConfig.windowMode === "windowed" ? "Windowed" : "Fullscreen"
            })
        }

        rows.push(
            {
                rowId: "autoskip",
                libId: "",
                title: "Auto-Skip Intro",
                subtitle: "Automatically skip Intro chapters & MediaSegments",
                value: AppConfig.autoSkipIntro ? "ON" : "OFF"
            },
            {
                rowId: "autoplay",
                libId: "",
                title: "Auto-Play Next Episode",
                subtitle: "Show Up Next countdown at Outro / end of episode",
                value: AppConfig.autoPlayNext ? ("ON (" + AppConfig.nextUpCountdownSec + "s)") : "OFF"
            },
            {
                rowId: "maxautoplay",
                libId: "",
                title: "Auto-Play Episode Limit (Sleep Guard)",
                subtitle: "Stop unattended episode auto-play after N consecutive episodes without input",
                value: AppConfig.maxAutoPlayEpisodes === 0 ? "Unlimited" : (AppConfig.maxAutoPlayEpisodes + " episodes")
            },
            {
                rowId: "countdown",
                libId: "",
                title: "Up Next Countdown",
                subtitle: "Seconds before auto-playing next episode",
                value: AppConfig.nextUpCountdownSec + "s"
            },
            {
                rowId: "seekstep",
                libId: "",
                title: "Seek Step",
                subtitle: "Left/Right skip interval during playback",
                value: AppConfig.seekStepSec + "s"
            },
            {
                rowId: "globalpreset",
                libId: "",
                title: "Default Stream & Shader Preset",
                subtitle: "Fallback preset when no library or series override is set",
                value: Presets.presetName(Presets.globalDefaultId)
            }
        )

        if (DisplayMode.available) {
            rows.push({
                rowId: "displaymode",
                libId: "",
                title: "Dynamic Resolution & Refresh Switching",
                subtitle: "Matches display resolution and/or refresh rate to video FPS during playback",
                value: AppConfig.displayModePolicy === "cinema"
                       ? "Cinema Match (Res + Hz)"
                       : (AppConfig.displayModePolicy === "refresh" ? "Refresh Rate Only" : "Off")
            })
            rows.push({
                rowId: "modedelay",
                libId: "",
                title: "Mode Switch Playback Delay",
                subtitle: "Pause briefly after switching resolution/refresh rate so audio/video syncs",
                value: AppConfig.modeSwitchDelayMs === 0 ? "Off (0s)" : ((AppConfig.modeSwitchDelayMs / 1000.0).toFixed(1) + "s")
            })
        }

        if (Qt.platform.os !== "android") {
            rows.push({
                rowId: "resample",
                libId: "",
                title: "mpv Display Resample Interpolation",
                subtitle: "Smooths 23.976fps pans when not in 1:1 Cinema Match mode",
                value: AppConfig.useDisplayResample ? "ON" : "OFF"
            })
        } else {
            rows.push({
                rowId: "framegen",
                libId: "",
                title: "Motion Smoothing",
                subtitle: "Uses mpv display-fps-override temporal resampling locked to screen refresh",
                value: {
                    "off": "Off",
                    "tscale-oversample": "mpv Cadence (Oversample)",
                    "tscale-linear": "mpv Blend (Linear)",
                    "tscale-catmull": "mpv Blend (Catmull-Rom)"
                }[AppConfig.frameGenMode] || "mpv Cadence (Oversample)"
            })
        }

        rows.push({
            rowId: "hdrtonemap",
            libId: "",
            title: "HDR → SDR Tone Mapping",
            subtitle: "Controls how HDR video maps to SDR/FBO displays (Fast skips dynamic peak compute)",
            value: {
                "auto": "Auto",
                "bt.2446a": "BT.2446a (Fast)",
                "bt.2446a-hq": "BT.2446a (HQ Peak)",
                "spline": "Spline (Fast)",
                "spline-hq": "Spline (HQ Peak)",
                "clip": "Clip"
            }[AppConfig.hdrToneMapping] || "Auto"
        })

        if (Playback.touchGesturesSupported) {
            rows.push({
                rowId: "touchgestures",
                libId: "",
                title: "Video Touch Gestures",
                subtitle: "Swipe for brightness, volume & seek; double-tap to skip/pause; hold for 2x; pinch to fill",
                value: AppConfig.touchGesturesEnabled ? "ON" : "OFF"
            })
        }

        if (LosslessScaling.installed) {
            rows.push({
                rowId: "losslessscaling",
                libId: "",
                title: "Lossless Scaling (Windows)",
                subtitle: LosslessScaling.statusText + " — Borderless keeps window capturable; Auto toggles " + LosslessScaling.hotkeyText + " during playback",
                value: AppConfig.losslessScalingMode === "auto"
                       ? ("Auto (" + LosslessScaling.hotkeyText + ")")
                       : (AppConfig.losslessScalingMode === "borderless" ? "Borderless Only" : "Off")
            })
        }

        if (AiModels.supported) {
            rows.push({
                rowId: "aimodelsdir",
                libId: "",
                title: "AI ONNX Models Folder (DirectML)",
                subtitle: AiModels.activeModelsSummary,
                value: AppConfig.aiModelsDir ? AppConfig.aiModelsDir : "Default (models/)"
            })
            if (AppConfig.aiModelsDir !== "") {
                rows.push({
                    rowId: "aimodelsreset",
                    libId: "",
                    title: "Reset AI Models Folder",
                    subtitle: "Use bundled models/ folder next to jellyfin-tv.exe and rescan",
                    value: "Reset"
                })
            }
            rows.push({
                rowId: "aiframegen",
                libId: "",
                title: "AI Frame Generation (RIFE / DRBA)",
                subtitle: AiModels.frameGenModels.length > 0
                              ? "DirectML GPU interpolation using discovered .onnx models (no Python)"
                              : "No RIFE/DRBA .onnx models found yet in models/ or custom folder",
                value: AppConfig.aiFrameGenModel ? AiModels.labelForPath(AppConfig.aiFrameGenModel) : "Off"
            })
            rows.push({
                rowId: "aimulti",
                libId: "",
                title: "AI Frame Gen Multiplier",
                subtitle: "2x gives 48fps on 24fps; 3x/4x generates more intermediate frames",
                value: AppConfig.aiFrameGenMultiplier + "x"
            })
            rows.push({
                rowId: "aiupscale",
                libId: "",
                title: "AI Anime Upscaler / Restorer (UAI)",
                subtitle: AiModels.upscaleModels.length > 0
                              ? "DirectML single-frame .onnx restoration/upscaling (AnimeJaNai / Ani4Kv2 / etc.)"
                              : "No upscaler .onnx models found yet in models/ or custom folder",
                value: AppConfig.aiUpscaleModel ? AiModels.labelForPath(AppConfig.aiUpscaleModel) : "Off"
            })
        }

        for (var i = 0; i < Jellyfin.views.length; ++i) {
            var v = Jellyfin.views[i]
            var libDef = Presets.libraryDefault(v.id)
            rows.push({
                rowId: "libpreset",
                libId: v.id,
                title: "Library Preset: " + v.name,
                subtitle: "Default audio, subtitle & Anime4K shader preset for this library",
                value: libDef ? Presets.presetName(libDef) : "Use Global Default"
            })
        }

        rows.push({
            rowId: "clearcache",
            libId: "",
            title: "Clear Image Cache",
            subtitle: "Remove cached posters and backdrops from disk",
            value: "Clear"
        })
        rows.push({
            rowId: "logout",
            libId: "",
            title: "Sign Out (" + AppConfig.username + ")",
            subtitle: "Server: " + AppConfig.serverUrl,
            value: "Sign Out"
        })
        return rows
    }

    function syncModel(forceRebuild) {
        var rows = buildRows()
        if (forceRebuild || settingsModel.count !== rows.length) {
            var keepIdx = settingsList.currentIndex
            var keepY = settingsList.contentY
            settingsModel.clear()
            for (var i = 0; i < rows.length; ++i) {
                settingsModel.append(rows[i])
            }
            if (keepIdx >= 0 && settingsModel.count > 0) {
                settingsList.currentIndex = Math.min(keepIdx, settingsModel.count - 1)
                settingsList.contentY = keepY
            }
            return
        }
        // Update values in-place so ListView never resets scroll or destroys delegates
        for (var j = 0; j < rows.length; ++j) {
            var r = rows[j]
            var cur = settingsModel.get(j)
            if (cur.value !== r.value) settingsModel.setProperty(j, "value", r.value)
            if (cur.title !== r.title) settingsModel.setProperty(j, "title", r.title)
            if (cur.subtitle !== r.subtitle) settingsModel.setProperty(j, "subtitle", r.subtitle)
        }
    }

    function cyclePresetId(currentId, allowEmpty) {
        var all = Presets.presets
        if (!all || all.length === 0) return ""
        if (currentId === "") return all[0].id
        for (var i = 0; i < all.length; ++i) {
            if (all[i].id === currentId) {
                if (i + 1 < all.length) return all[i + 1].id
                return allowEmpty ? "" : all[0].id
            }
        }
        return all[0].id
    }

    function activateRow(row) {
        if (row.rowId === "uiscale") {
            var scaleSteps = [0.85, 1.0, 1.15, 1.25, 1.45, 1.65, 1.85]
            var cur = AppConfig.uiScaleMultiplier
            var nextScale = scaleSteps[0]
            for (var si = 0; si < scaleSteps.length; ++si) {
                if (scaleSteps[si] > cur + 0.03) { nextScale = scaleSteps[si]; break }
            }
            AppConfig.uiScaleMultiplier = nextScale
        } else if (row.rowId === "windowmode") {
            AppConfig.windowMode = (AppConfig.windowMode === "windowed") ? "fullscreen" : "windowed"
        } else if (row.rowId === "autoskip") {
            AppConfig.autoSkipIntro = !AppConfig.autoSkipIntro
        } else if (row.rowId === "autoplay") {
            AppConfig.autoPlayNext = !AppConfig.autoPlayNext
        } else if (row.rowId === "maxautoplay") {
            var mSteps = [2, 3, 5, 0]
            var mIdx = mSteps.indexOf(AppConfig.maxAutoPlayEpisodes)
            AppConfig.maxAutoPlayEpisodes = mSteps[(mIdx + 1) % mSteps.length]
        } else if (row.rowId === "countdown") {
            var c = AppConfig.nextUpCountdownSec
            AppConfig.nextUpCountdownSec = c === 5 ? 10 : (c === 10 ? 15 : 5)
        } else if (row.rowId === "seekstep") {
            var s = AppConfig.seekStepSec
            AppConfig.seekStepSec = s === 5 ? 10 : (s === 10 ? 15 : (s === 15 ? 30 : 5))
        } else if (row.rowId === "globalpreset") {
            Presets.globalDefaultId = cyclePresetId(Presets.globalDefaultId, false)
        } else if (row.rowId === "displaymode") {
            var dp = AppConfig.displayModePolicy
            AppConfig.displayModePolicy = (dp === "off") ? "cinema" : (dp === "cinema" ? "refresh" : "off")
        } else if (row.rowId === "modedelay") {
            var d = AppConfig.modeSwitchDelayMs
            var steps = [0, 1000, 1500, 2000, 2500, 3000, 4000, 5000]
            var next = steps[0]
            for (var k = 0; k < steps.length; ++k) {
                if (steps[k] > d) { next = steps[k]; break }
            }
            AppConfig.modeSwitchDelayMs = next
        } else if (row.rowId === "resample") {
            AppConfig.useDisplayResample = !AppConfig.useDisplayResample
        } else if (row.rowId === "framegen") {
            var fgOrder = ["off", "tscale-oversample", "tscale-linear", "tscale-catmull"]
            var fgIdx = fgOrder.indexOf(AppConfig.frameGenMode)
            AppConfig.frameGenMode = fgOrder[(fgIdx + 1) % fgOrder.length]
        } else if (row.rowId === "hdrtonemap") {
            var tmOrder = ["auto", "bt.2446a", "bt.2446a-hq", "spline", "spline-hq", "clip"]
            var tmIdx = tmOrder.indexOf(AppConfig.hdrToneMapping)
            AppConfig.hdrToneMapping = tmOrder[(tmIdx + 1) % tmOrder.length]
        } else if (row.rowId === "touchgestures") {
            AppConfig.touchGesturesEnabled = !AppConfig.touchGesturesEnabled
        } else if (row.rowId === "losslessscaling") {
            var ls = AppConfig.losslessScalingMode
            AppConfig.losslessScalingMode = (ls === "off") ? "borderless" : (ls === "borderless" ? "auto" : "off")
        } else if (row.rowId === "aimodelsdir") {
            aiFolderDialog.open()
        } else if (row.rowId === "aimodelsreset") {
            AiModels.clearCustomDir()
            AiModels.rescan()
        } else if (row.rowId === "aiframegen") {
            var fgList = [""]
            for (var fi = 0; fi < AiModels.frameGenModels.length; ++fi) {
                fgList.push(AiModels.frameGenModels[fi].path)
            }
            var curFgIdx = fgList.indexOf(AppConfig.aiFrameGenModel)
            AppConfig.aiFrameGenModel = fgList[(curFgIdx + 1) % fgList.length]
        } else if (row.rowId === "aimulti") {
            var m = AppConfig.aiFrameGenMultiplier
            AppConfig.aiFrameGenMultiplier = (m === 2) ? 3 : (m === 3 ? 4 : 2)
        } else if (row.rowId === "aiupscale") {
            var upList = [""]
            for (var ui = 0; ui < AiModels.upscaleModels.length; ++ui) {
                upList.push(AiModels.upscaleModels[ui].path)
            }
            var curUpIdx = upList.indexOf(AppConfig.aiUpscaleModel)
            AppConfig.aiUpscaleModel = upList[(curUpIdx + 1) % upList.length]
        } else if (row.rowId === "libpreset") {
            var nextLib = cyclePresetId(Presets.libraryDefault(row.libId), true)
            Presets.setLibraryDefault(row.libId, nextLib)
        } else if (row.rowId === "clearcache") {
            ImageCache.clearCache()
        } else if (row.rowId === "logout") {
            Jellyfin.logout()
        }
    }

    Column {
        anchors.fill: parent
        anchors.topMargin: Theme.px(116)
        anchors.leftMargin: Theme.px(80)
        anchors.rightMargin: Theme.px(80)
        anchors.bottomMargin: Theme.px(40)
        spacing: Theme.px(24)

        Text {
            text: "Settings & Presets"
            color: Theme.textPrimary
            font.pixelSize: Theme.px(38)
            font.bold: true
        }

        ListView {
            id: settingsList
            focus: true
            width: parent.width
            height: parent.height - Theme.px(74)
            spacing: Theme.px(14)
            topMargin: Theme.px(6)
            bottomMargin: Theme.px(6)
            clip: true
            highlightMoveDuration: 65
            preferredHighlightBegin: Theme.px(12)
            preferredHighlightEnd: Math.max(Theme.px(120), height - Theme.px(110))
            highlightRangeMode: ListView.ApplyRange
            model: settingsModel

            Keys.onPressed: function(e) {
                if (e.key === Qt.Key_Up) {
                    settingsList.highlightMoveDuration = e.isAutoRepeat ? 0 : 65
                    if (currentIndex > 0) currentIndex--
                    else if (!e.isAutoRepeat) root.focusTopBar()
                    e.accepted = true
                } else if (e.key === Qt.Key_Down) {
                    settingsList.highlightMoveDuration = e.isAutoRepeat ? 0 : 65
                    if (currentIndex + 1 < count) currentIndex++
                    e.accepted = true
                }
            }
            Keys.onReleased: function(e) {
                if (e.key === Qt.Key_Up || e.key === Qt.Key_Down) {
                    settingsList.highlightMoveDuration = 65
                }
            }

            delegate: FocusScope {
                id: sRow
                width: settingsList.width
                height: Theme.px(88)

                Keys.onReturnPressed: root.activateRow(model)
                Keys.onEnterPressed: root.activateRow(model)
                Keys.onSpacePressed: root.activateRow(model)

                Rectangle {
                    anchors.fill: parent
                    anchors.leftMargin: Theme.px(4)
                    anchors.rightMargin: Theme.px(4)
                    radius: Theme.radiusMd
                    color: sRow.activeFocus ? Theme.bgElevated : Theme.bgCard
                    border.color: sRow.activeFocus ? Theme.accentFocusBorder : "#1cffffff"
                    border.width: sRow.activeFocus ? Theme.px(3) : 1

                    Row {
                        anchors.fill: parent
                        anchors.leftMargin: Theme.px(28)
                        anchors.rightMargin: Theme.px(28)

                        Column {
                            width: parent.width - Theme.px(340)
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: Theme.px(4)
                            Text {
                                text: model.title
                                color: Theme.textPrimary
                                font.pixelSize: Theme.px(22)
                                font.bold: sRow.activeFocus
                            }
                            Text {
                                text: model.subtitle
                                color: Theme.textSecondary
                                font.pixelSize: Theme.px(16)
                                elide: Text.ElideRight
                                width: parent.width
                            }
                        }

                        Rectangle {
                            width: Theme.px(320)
                            height: Theme.px(48)
                            radius: Theme.px(24)
                            anchors.verticalCenter: parent.verticalCenter
                            color: sRow.activeFocus ? Theme.accentPrimary : "#22ffffff"

                            Text {
                                anchors.centerIn: parent
                                text: model.value
                                color: Theme.textPrimary
                                font.pixelSize: Theme.px(19)
                                font.bold: true
                            }
                        }
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onPositionChanged: {
                        if (settingsList.currentIndex !== index || !sRow.activeFocus) {
                            settingsList.highlightMoveDuration = 0
                            settingsList.currentIndex = index
                            sRow.forceActiveFocus()
                            settingsList.highlightMoveDuration = 65
                        }
                    }
                    onClicked: {
                        settingsList.currentIndex = index
                        sRow.forceActiveFocus()
                        root.activateRow(model)
                    }
                }
            }
        }
    }
}
