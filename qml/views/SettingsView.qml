import QtQuick
import QtQuick.Dialogs
import JellyfinTV 1.0

FocusScope {
    id: root
    signal focusTopBar()

    property string activeCategory: "all"
    property bool categoryBarFocused: false

    // Inline editor overlay state for text/preset settings
    property bool editOpen: false
    property string editKey: ""
    property string editTitle: ""
    property string editHint: ""
    property var editPresets: []

    readonly property var categories: [
        { id: "all", label: "All" },
        { id: "interface", label: "Interface" },
        { id: "playback", label: "Playback" },
        { id: "display", label: "Display & Sway" },
        { id: "ai", label: "AI & Shaders" },
        { id: "libraries", label: "Libraries" },
        { id: "system", label: "System" }
    ]

    onActiveFocusChanged: {
        if (activeFocus) {
            if (editOpen) {
                editInput.forceActiveFocus()
                return
            }
            if (settingsList.currentIndex < 0 && settingsModel.count > 0) {
                settingsList.currentIndex = 0
            }
            categoryBarFocused = false
            settingsList.forceActiveFocus()
        }
    }

    Component.onCompleted: syncModel(true)

    Connections {
        target: AppConfig
        function onConfigChanged() { syncModel(false) }
    }
    Connections {
        target: DisplayMode
        function onCurrentModeChanged() { syncModel(false) }
        function onDesktopModeChanged() { syncModel(false) }
        function onOutputNameChanged() { syncModel(false) }
        function onAvailableChanged() { syncModel(false) }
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

    function openTextEditor(key, title, hint, initialValue, presets) {
        editKey = key
        editTitle = title
        editHint = hint
        editInput.text = initialValue || ""
        editPresets = presets || []
        editOpen = true
        editInput.forceActiveFocus()
    }

    function commitEditor() {
        var val = editInput.text.trim()
        if (editKey === "displayDefaultOutput") {
            if (val.length > 0) AppConfig.displayDefaultOutput = val
        } else if (editKey === "displayFallbackMode") {
            if (val.length > 0) AppConfig.displayFallbackMode = val
        } else if (editKey === "displayIgnoredOutputs") {
            AppConfig.displayIgnoredOutputsText = val
        } else if (editKey === "displaySplitStateFile") {
            AppConfig.displaySplitStateFile = val
        } else if (editKey === "displayCinemaHdMode") {
            if (val.length > 0) AppConfig.displayCinemaHdMode = val
        } else if (editKey === "displayCinemaUhdMode") {
            if (val.length > 0) AppConfig.displayCinemaUhdMode = val
        }
        closeEditor()
    }

    function closeEditor() {
        editOpen = false
        editKey = ""
        settingsList.forceActiveFocus()
    }

    function buildRows() {
        var rows = []
        function add(cat, catTitle, rowId, title, subtitle, value, libId) {
            if (activeCategory !== "all" && activeCategory !== cat) return
            rows.push({
                category: cat,
                categoryTitle: catTitle,
                rowId: rowId,
                libId: libId || "",
                title: title,
                subtitle: subtitle,
                value: value
            })
        }

        // --- Interface ---
        add("interface", "Interface", "uiscale",
            "UI & Text Size",
            "Adjust overall interface and text scaling for TV viewing distance",
            Math.round(AppConfig.uiScaleMultiplier * 100) + "%")

        if (Qt.platform.os !== "android") {
            add("interface", "Interface", "windowmode",
                "Window Mode",
                "Switch between Fullscreen and resizable Windowed mode (F11 / Alt+Enter)",
                AppConfig.windowMode === "windowed" ? "Windowed" : "Fullscreen")
        }

        if (Playback.touchGesturesSupported) {
            add("interface", "Interface", "touchgestures",
                "Video Touch Gestures",
                "Swipe for brightness, volume & seek; double-tap to skip/pause; hold for 2x; pinch to fill",
                AppConfig.touchGesturesEnabled ? "ON" : "OFF")
        }

        // --- Playback ---
        add("playback", "Playback", "autoskip",
            "Auto-Skip Intro",
            "Automatically skip Intro chapters & MediaSegments",
            AppConfig.autoSkipIntro ? "ON" : "OFF")

        add("playback", "Playback", "autoplay",
            "Auto-Play Next Episode",
            "Show Up Next countdown at Outro / end of episode",
            AppConfig.autoPlayNext ? ("ON (" + AppConfig.nextUpCountdownSec + "s)") : "OFF")

        add("playback", "Playback", "maxautoplay",
            "Auto-Play Episode Limit (Sleep Guard)",
            "Stop unattended episode auto-play after N consecutive episodes without input",
            AppConfig.maxAutoPlayEpisodes === 0 ? "Unlimited" : (AppConfig.maxAutoPlayEpisodes + " episodes"))

        add("playback", "Playback", "countdown",
            "Up Next Countdown",
            "Seconds before auto-playing next episode",
            AppConfig.nextUpCountdownSec + "s")

        add("playback", "Playback", "seekstep",
            "Seek Step",
            "Left/Right skip interval during playback",
            AppConfig.seekStepSec + "s")

        add("playback", "Playback", "hdrtonemap",
            "HDR → SDR Tone Mapping",
            "Controls how HDR video maps to SDR/FBO displays (Fast skips dynamic peak compute)",
            ({
                "auto": "Auto",
                "bt.2446a": "BT.2446a (Fast)",
                "bt.2446a-hq": "BT.2446a (HQ Peak)",
                "spline": "Spline (Fast)",
                "spline-hq": "Spline (HQ Peak)",
                "clip": "Clip"
            }[AppConfig.hdrToneMapping] || "Auto"))

        if (Qt.platform.os !== "android") {
            add("playback", "Playback", "resample",
                "mpv Display Resample Interpolation",
                "Smooths 23.976fps pans when not in 1:1 Cinema Match mode",
                AppConfig.useDisplayResample ? "ON" : "OFF")
        } else {
            add("playback", "Playback", "framegen",
                "Motion Smoothing",
                "Uses mpv display-fps-override temporal resampling locked to screen refresh",
                ({
                    "off": "Off",
                    "tscale-oversample": "mpv Cadence (Oversample)",
                    "tscale-linear": "mpv Blend (Linear)",
                    "tscale-catmull": "mpv Blend (Catmull-Rom)"
                }[AppConfig.frameGenMode] || "mpv Cadence (Oversample)"))
        }

        // --- Display & Sway ---
        if (DisplayMode.available || Qt.platform.os !== "android") {
            add("display", "Display & Sway", "displaymode",
                "Dynamic Resolution & Refresh Switching",
                DisplayMode.available
                    ? ("Active output: " + DisplayMode.outputName + " (" + DisplayMode.currentMode + ")")
                    : "Matches display resolution and/or refresh rate to video FPS during playback",
                AppConfig.displayModePolicy === "cinema"
                    ? "Cinema Match (Res + Hz)"
                    : (AppConfig.displayModePolicy === "refresh" ? "Refresh Rate Only" : "Off"))

            add("display", "Display & Sway", "modedelay",
                "Mode Switch Playback Delay",
                "Pause briefly after switching resolution/refresh rate so audio/video syncs",
                AppConfig.modeSwitchDelayMs === 0 ? "Off (0s)" : ((AppConfig.modeSwitchDelayMs / 1000.0).toFixed(1) + "s"))

            add("display", "Display & Sway", "avoiddci4k",
                "Avoid DCI 4K (4096×2160)",
                "Skip wide 17:9 DCI 4096×2160 EDID modes in favor of 16:9 3840×2160",
                AppConfig.displayAvoidDci4k ? "ON" : "OFF")

            add("display", "Display & Sway", "cinema4kmin",
                "Cinema 4K Trigger Height",
                "Videos taller than this height (or with Anime4K shaders) select 4K Cinema mode",
                AppConfig.displayCinema4kMinHeight >= 2160
                    ? "Shaders Only"
                    : (">" + AppConfig.displayCinema4kMinHeight + "p"))

            add("display", "Display & Sway", "cinemahd",
                "Cinema HD Target Resolution",
                "Preferred resolution when Cinema Match plays ≤1080p/1440p content (click to edit)",
                AppConfig.displayCinemaHdMode)

            add("display", "Display & Sway", "cinemauhd",
                "Cinema 4K Target Resolution",
                "Preferred resolution when Cinema Match plays 4K or shader-upscaled content (click to edit)",
                AppConfig.displayCinemaUhdMode)

            add("display", "Display & Sway", "minhealthyhz",
                "Minimum Healthy Desktop Refresh",
                "Modes below this Hz on startup are treated as stuck cinema modes and auto-recovered",
                AppConfig.displayMinHealthyHz === 0 ? "Off (Allow All)" : (AppConfig.displayMinHealthyHz + " Hz"))

            add("display", "Display & Sway", "maxdesktophz",
                "Max Auto-Recovery Refresh",
                "Prefer desktop recovery modes at or below this refresh rate when multiple exist",
                AppConfig.displayMaxDesktopHz + " Hz")

            add("display", "Display & Sway", "defaultoutput",
                "Default Output Name",
                "Initial Sway output name before active window detection responds (e.g. DP-1)",
                AppConfig.displayDefaultOutput)

            add("display", "Display & Sway", "fallbackmode",
                "Fallback Desktop Mode",
                "Default desktop mode before querying output or when policy is Off",
                AppConfig.displayFallbackMode)

            var activeOut = DisplayMode.outputName || AppConfig.displayDefaultOutput
            var savedMode = AppConfig.displayDesktopModeForOutput(activeOut)
            add("display", "Display & Sway", "capturemode",
                "Saved Desktop Mode (" + activeOut + ")",
                "Recorded automatically when idle in a healthy mode; activate to save current mode",
                savedMode ? savedMode : "Not Saved Yet")

            add("display", "Display & Sway", "ignoredoutputs",
                "Ignored Sway Outputs (Prefixes)",
                "Comma-separated output prefixes ignored for mode switching (e.g. HEADLESS)",
                AppConfig.displayIgnoredOutputsText ? AppConfig.displayIgnoredOutputsText : "None")

            add("display", "Display & Sway", "splitstatefile",
                "Sway Split / PiP Lock File",
                "Pause mode switching while this file exists in $XDG_RUNTIME_DIR (empty disables)",
                AppConfig.displaySplitStateFile ? AppConfig.displaySplitStateFile : "Disabled")

            if (DisplayMode.available) {
                add("display", "Display & Sway", "restoredesktop",
                    "Restore Desktop Mode Now",
                    "Immediately switch " + activeOut + " back to " + DisplayMode.desktopMode,
                    "Restore")
            }

            add("display", "Display & Sway", "resetdisplay",
                "Reset Display Rules to Defaults",
                "Restore original Cinema targets, HEADLESS filter, and clear per-output saved modes",
                "Reset")
        }

        // --- AI & Shaders ---
        add("ai", "AI & Shaders", "globalpreset",
            "Default Stream & Shader Preset",
            "Fallback preset when no library or series override is set",
            Presets.presetName(Presets.globalDefaultId))

        var allPresets = Presets.presets
        for (var pi = 0; pi < allPresets.length; ++pi) {
            var pr = allPresets[pi]
            var shLabel = pr.shaderProfile === "anime4k-hq"
                              ? "Anime4K HQ"
                              : (pr.shaderProfile === "anime4k-fast" ? "Anime4K Fast" : "Off")
            add("ai", "AI & Shaders", "presetshader",
                "Default Shader (" + pr.name + ")",
                "Shader profile loaded whenever preset '" + pr.name + "' is selected",
                shLabel,
                pr.id)
        }

        if (LosslessScaling.installed) {
            add("ai", "AI & Shaders", "losslessscaling",
                "Lossless Scaling (Windows)",
                LosslessScaling.statusText + " — Borderless keeps window capturable; Auto toggles " + LosslessScaling.hotkeyText + " during playback",
                AppConfig.losslessScalingMode === "auto"
                    ? ("Auto (" + LosslessScaling.hotkeyText + ")")
                    : (AppConfig.losslessScalingMode === "borderless" ? "Borderless Only" : "Off"))
        }

        if (AiModels.supported) {
            add("ai", "AI & Shaders", "aimodelsdir",
                "AI ONNX Models Folder (DirectML)",
                AiModels.activeModelsSummary,
                AppConfig.aiModelsDir ? AppConfig.aiModelsDir : "Default (models/)")

            if (AppConfig.aiModelsDir !== "") {
                add("ai", "AI & Shaders", "aimodelsreset",
                    "Reset AI Models Folder",
                    "Use bundled models/ folder next to jellyfin-tv.exe and rescan",
                    "Reset")
            }

            add("ai", "AI & Shaders", "aiframegen",
                "AI Frame Generation (RIFE / DRBA)",
                AiModels.frameGenModels.length > 0
                    ? "DirectML GPU interpolation using discovered .onnx models (no Python)"
                    : "No RIFE/DRBA .onnx models found yet in models/ or custom folder",
                AppConfig.aiFrameGenModel ? AiModels.labelForPath(AppConfig.aiFrameGenModel) : "Off")

            add("ai", "AI & Shaders", "aimulti",
                "AI Frame Gen Multiplier",
                "2x gives 48fps on 24fps; 3x/4x generates more intermediate frames",
                AppConfig.aiFrameGenMultiplier + "x")

            add("ai", "AI & Shaders", "aiupscale",
                "AI Anime Upscaler / Restorer (UAI)",
                AiModels.upscaleModels.length > 0
                    ? "DirectML single-frame .onnx restoration/upscaling (AnimeJaNai / Ani4Kv2 / etc.)"
                    : "No upscaler .onnx models found yet in models/ or custom folder",
                AppConfig.aiUpscaleModel ? AiModels.labelForPath(AppConfig.aiUpscaleModel) : "Off")
        }

        // --- Libraries ---
        for (var i = 0; i < Jellyfin.views.length; ++i) {
            var v = Jellyfin.views[i]
            var libDef = Presets.libraryDefault(v.id)
            add("libraries", "Libraries", "libpreset",
                "Library Preset: " + v.name,
                "Default audio, subtitle & Anime4K shader preset for this library",
                libDef ? Presets.presetName(libDef) : "Use Global Default",
                v.id)
        }

        // --- Account & System ---
        add("system", "Account & System", "clearcache",
            "Clear Image Cache",
            "Remove cached posters and backdrops from disk",
            "Clear")

        add("system", "Account & System", "logout",
            "Sign Out (" + AppConfig.username + ")",
            "Server: " + AppConfig.serverUrl,
            "Sign Out")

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
        for (var j = 0; j < rows.length; ++j) {
            var r = rows[j]
            var cur = settingsModel.get(j)
            if (cur.rowId !== r.rowId || cur.category !== r.category) {
                syncModel(true)
                return
            }
            if (cur.value !== r.value) settingsModel.setProperty(j, "value", r.value)
            if (cur.title !== r.title) settingsModel.setProperty(j, "title", r.title)
            if (cur.subtitle !== r.subtitle) settingsModel.setProperty(j, "subtitle", r.subtitle)
        }
    }

    function selectCategory(catId) {
        if (activeCategory === catId) return
        activeCategory = catId
        settingsModel.clear()
        var rows = buildRows()
        for (var i = 0; i < rows.length; ++i) {
            settingsModel.append(rows[i])
        }
        settingsList.currentIndex = rows.length > 0 ? 0 : -1
        settingsList.contentY = 0
    }

    function stepCategory(delta) {
        var idx = 0
        for (var i = 0; i < categories.length; ++i) {
            if (categories[i].id === activeCategory) { idx = i; break }
        }
        var nextIdx = (idx + delta + categories.length) % categories.length
        selectCategory(categories[nextIdx].id)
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
        } else if (row.rowId === "presetshader") {
            var plist = Presets.presets
            for (var pIdx = 0; pIdx < plist.length; ++pIdx) {
                var po = plist[pIdx]
                if (po.id === row.libId) {
                    var nxtSh = po.shaderProfile === "off"
                                    ? "anime4k-fast"
                                    : (po.shaderProfile === "anime4k-fast" ? "anime4k-hq" : "off")
                    Presets.savePreset(po.id, po.name, po.audioLangs, po.subtitleMode,
                                       po.subtitleLangs, po.preferAssOverSrt, po.avoidSignsSongs, nxtSh)
                    break
                }
            }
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
        } else if (row.rowId === "avoiddci4k") {
            AppConfig.displayAvoidDci4k = !AppConfig.displayAvoidDci4k
        } else if (row.rowId === "cinema4kmin") {
            var hSteps = [720, 1080, 1440, 2160]
            var curH = AppConfig.displayCinema4kMinHeight
            var nextH = hSteps[0]
            for (var hi = 0; hi < hSteps.length; ++hi) {
                if (hSteps[hi] > curH) { nextH = hSteps[hi]; break }
            }
            AppConfig.displayCinema4kMinHeight = nextH
        } else if (row.rowId === "cinemahd") {
            openTextEditor("displayCinemaHdMode",
                           "Cinema HD Target Resolution",
                           "Format: WIDTHxHEIGHT (used for ≤ Cinema 4K threshold when shaders are Off)",
                           AppConfig.displayCinemaHdMode,
                           ["1920x1080", "2560x1440", "1280x720"])
        } else if (row.rowId === "cinemauhd") {
            openTextEditor("displayCinemaUhdMode",
                           "Cinema 4K Target Resolution",
                           "Format: WIDTHxHEIGHT (used for > Cinema 4K threshold or when Anime4K shaders are On)",
                           AppConfig.displayCinemaUhdMode,
                           ["3840x2160", "2560x1440", "1920x1080"])
        } else if (row.rowId === "minhealthyhz") {
            var hzSteps = [0, 48, 49, 59, 75]
            var curMin = AppConfig.displayMinHealthyHz
            var nextMin = hzSteps[0]
            for (var zi = 0; zi < hzSteps.length; ++zi) {
                if (hzSteps[zi] > curMin) { nextMin = hzSteps[zi]; break }
            }
            AppConfig.displayMinHealthyHz = nextMin
        } else if (row.rowId === "maxdesktophz") {
            var maxSteps = [60, 120, 125, 144, 240, 360]
            var curMax = AppConfig.displayMaxDesktopHz
            var nextMax = maxSteps[0]
            for (var xi = 0; xi < maxSteps.length; ++xi) {
                if (maxSteps[xi] > curMax) { nextMax = maxSteps[xi]; break }
            }
            AppConfig.displayMaxDesktopHz = nextMax
        } else if (row.rowId === "defaultoutput") {
            var outPresets = ["DP-1", "HDMI-A-1", "eDP-1"]
            if (DisplayMode.outputName && outPresets.indexOf(DisplayMode.outputName) < 0) {
                outPresets.unshift(DisplayMode.outputName)
            }
            openTextEditor("displayDefaultOutput",
                           "Default Output Name",
                           "Sway/Wayland output identifier fallback before window tree detection",
                           AppConfig.displayDefaultOutput,
                           outPresets)
        } else if (row.rowId === "fallbackmode") {
            var modePresets = ["2560x1440@119.998Hz", "3840x2160@60Hz", "1920x1080@60Hz", "1280x800@60Hz"]
            if (DisplayMode.currentMode && modePresets.indexOf(DisplayMode.currentMode) < 0) {
                modePresets.unshift(DisplayMode.currentMode)
            }
            openTextEditor("displayFallbackMode",
                           "Fallback Desktop Mode",
                           "Format: WIDTHxHEIGHT@RATEHz (e.g. 2560x1440@119.998Hz)",
                           AppConfig.displayFallbackMode,
                           modePresets)
        } else if (row.rowId === "capturemode") {
            DisplayMode.captureCurrentDesktopMode()
        } else if (row.rowId === "ignoredoutputs") {
            openTextEditor("displayIgnoredOutputs",
                           "Ignored Sway Output Prefixes",
                           "Comma-separated output name prefixes skipped by DisplayModeController",
                           AppConfig.displayIgnoredOutputsText,
                           ["HEADLESS", "HEADLESS, WL-", ""])
        } else if (row.rowId === "splitstatefile") {
            openTextEditor("displaySplitStateFile",
                           "Sway Split / PiP Lock File",
                           "Filename under $XDG_RUNTIME_DIR (or absolute path); leave empty to disable",
                           AppConfig.displaySplitStateFile,
                           ["sway_split_state", ""])
        } else if (row.rowId === "restoredesktop") {
            DisplayMode.restoreDesktopMode()
        } else if (row.rowId === "resetdisplay") {
            AppConfig.resetDisplayDefaults()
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
        anchors.topMargin: Theme.px(112)
        anchors.leftMargin: Theme.px(80)
        anchors.rightMargin: Theme.px(80)
        anchors.bottomMargin: Theme.px(36)
        spacing: Theme.px(16)

        Text {
            text: "Settings & Presets"
            color: Theme.textPrimary
            font.pixelSize: Theme.px(36)
            font.bold: true
        }

        // Category filter pills
        FocusScope {
            id: categoryBar
            width: parent.width
            height: Theme.px(46)
            activeFocusOnTab: true

            Keys.onLeftPressed: root.stepCategory(-1)
            Keys.onRightPressed: root.stepCategory(1)
            Keys.onUpPressed: {
                root.categoryBarFocused = false
                root.focusTopBar()
            }
            Keys.onDownPressed: {
                root.categoryBarFocused = false
                settingsList.forceActiveFocus()
            }
            Keys.onReturnPressed: {
                root.categoryBarFocused = false
                settingsList.forceActiveFocus()
            }

            Row {
                spacing: Theme.px(10)
                Repeater {
                    model: root.categories
                    delegate: Rectangle {
                        readonly property bool selected: root.activeCategory === modelData.id
                        width: catLbl.implicitWidth + Theme.px(28)
                        height: Theme.px(42)
                        radius: Theme.px(21)
                        color: selected ? Theme.accentPrimary : (catMouse.containsMouse ? "#28ffffff" : "#18ffffff")
                        border.width: (selected && categoryBar.activeFocus) ? Theme.px(2) : 1
                        border.color: (selected && categoryBar.activeFocus) ? Theme.accentFocusBorder : "#26ffffff"

                        Text {
                            id: catLbl
                            anchors.centerIn: parent
                            text: modelData.label
                            color: selected ? Theme.textPrimary : Theme.textSecondary
                            font.pixelSize: Theme.px(16)
                            font.bold: selected
                        }

                        MouseArea {
                            id: catMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                root.selectCategory(modelData.id)
                                settingsList.forceActiveFocus()
                            }
                        }
                    }
                }
            }
        }

        ListView {
            id: settingsList
            focus: true
            width: parent.width
            height: parent.height - Theme.px(126)
            spacing: Theme.px(12)
            topMargin: Theme.px(4)
            bottomMargin: Theme.px(10)
            clip: true
            highlightMoveDuration: 65
            preferredHighlightBegin: Theme.px(12)
            preferredHighlightEnd: Math.max(Theme.px(120), height - Theme.px(110))
            highlightRangeMode: ListView.ApplyRange
            model: settingsModel

            section.property: root.activeCategory === "all" ? "categoryTitle" : ""
            section.criteria: ViewSection.FullString
            section.delegate: Item {
                width: settingsList.width
                height: Theme.px(40)
                Text {
                    anchors.left: parent.left
                    anchors.leftMargin: Theme.px(8)
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: Theme.px(6)
                    text: section.toUpperCase()
                    color: Theme.accentSecondary
                    font.pixelSize: Theme.px(15)
                    font.bold: true
                    font.letterSpacing: 1.2
                }
            }

            Keys.onPressed: function(e) {
                if (e.key === Qt.Key_Up) {
                    settingsList.highlightMoveDuration = e.isAutoRepeat ? 0 : 65
                    if (currentIndex > 0) currentIndex--
                    else if (!e.isAutoRepeat) {
                        root.categoryBarFocused = true
                        categoryBar.forceActiveFocus()
                    }
                    e.accepted = true
                } else if (e.key === Qt.Key_Down) {
                    settingsList.highlightMoveDuration = e.isAutoRepeat ? 0 : 65
                    if (currentIndex + 1 < count) currentIndex++
                    e.accepted = true
                } else if (e.key === Qt.Key_Left) {
                    root.stepCategory(-1)
                    e.accepted = true
                } else if (e.key === Qt.Key_Right) {
                    root.stepCategory(1)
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
                height: Theme.px(84)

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
                                font.pixelSize: Theme.px(21)
                                font.bold: sRow.activeFocus
                            }
                            Text {
                                text: model.subtitle
                                color: Theme.textSecondary
                                font.pixelSize: Theme.px(15)
                                elide: Text.ElideRight
                                width: parent.width
                            }
                        }

                        Rectangle {
                            width: Theme.px(320)
                            height: Theme.px(46)
                            radius: Theme.px(23)
                            anchors.verticalCenter: parent.verticalCenter
                            color: sRow.activeFocus ? Theme.accentPrimary : "#22ffffff"

                            Text {
                                anchors.centerIn: parent
                                width: parent.width - Theme.px(24)
                                horizontalAlignment: Text.AlignHCenter
                                elide: Text.ElideMiddle
                                text: model.value
                                color: Theme.textPrimary
                                font.pixelSize: Theme.px(18)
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

    // Inline editor overlay for text / preset display rules
    Rectangle {
        visible: root.editOpen
        anchors.fill: parent
        color: "#cc06080c"
        z: 50

        MouseArea {
            anchors.fill: parent
            onClicked: root.closeEditor()
        }

        Rectangle {
            width: Math.min(parent.width - Theme.px(120), Theme.px(780))
            height: editorCol.implicitHeight + Theme.px(56)
            anchors.centerIn: parent
            radius: Theme.radiusLg
            color: Theme.bgSurface
            border.color: Theme.accentPrimary
            border.width: 2

            MouseArea { anchors.fill: parent }

            Column {
                id: editorCol
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: Theme.px(28)
                spacing: Theme.px(16)

                Text {
                    text: root.editTitle
                    color: Theme.textPrimary
                    font.pixelSize: Theme.px(24)
                    font.bold: true
                }

                Text {
                    width: parent.width
                    text: root.editHint
                    color: Theme.textSecondary
                    font.pixelSize: Theme.px(15)
                    wrapMode: Text.WordWrap
                }

                Rectangle {
                    width: parent.width
                    height: Theme.px(54)
                    radius: Theme.radiusMd
                    color: Theme.bgCard
                    border.color: editInput.activeFocus ? Theme.accentFocusBorder : "#30ffffff"
                    border.width: editInput.activeFocus ? 2 : 1

                    TextInput {
                        id: editInput
                        anchors.fill: parent
                        anchors.leftMargin: Theme.px(18)
                        anchors.rightMargin: Theme.px(18)
                        verticalAlignment: TextInput.AlignVCenter
                        color: Theme.textPrimary
                        font.pixelSize: Theme.px(20)
                        selectByMouse: true
                        Keys.onReturnPressed: root.commitEditor()
                        Keys.onEnterPressed: root.commitEditor()
                        Keys.onEscapePressed: root.closeEditor()
                        Keys.onBackPressed: root.closeEditor()
                    }
                }

                Flow {
                    width: parent.width
                    spacing: Theme.px(10)
                    visible: root.editPresets.length > 0

                    Repeater {
                        model: root.editPresets
                        delegate: Rectangle {
                            width: presetTxt.implicitWidth + Theme.px(24)
                            height: Theme.px(38)
                            radius: Theme.px(19)
                            color: presetMa.containsMouse ? Theme.accentPrimary : "#24ffffff"
                            border.color: "#33ffffff"
                            border.width: 1

                            Text {
                                id: presetTxt
                                anchors.centerIn: parent
                                text: modelData === "" ? "(Clear / Empty)" : modelData
                                color: Theme.textPrimary
                                font.pixelSize: Theme.px(15)
                            }

                            MouseArea {
                                id: presetMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    editInput.text = modelData
                                    editInput.forceActiveFocus()
                                }
                            }
                        }
                    }
                }

                Row {
                    anchors.right: parent.right
                    spacing: Theme.px(12)

                    Rectangle {
                        width: Theme.px(130)
                        height: Theme.px(44)
                        radius: Theme.px(22)
                        color: cancelMa.containsMouse ? "#38ffffff" : "#22ffffff"
                        Text {
                            anchors.centerIn: parent
                            text: "Cancel"
                            color: Theme.textPrimary
                            font.pixelSize: Theme.px(17)
                        }
                        MouseArea {
                            id: cancelMa
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.closeEditor()
                        }
                    }

                    Rectangle {
                        width: Theme.px(130)
                        height: Theme.px(44)
                        radius: Theme.px(22)
                        color: applyMa.containsMouse ? Theme.accentSecondary : Theme.accentPrimary
                        Text {
                            anchors.centerIn: parent
                            text: "Save"
                            color: Theme.textPrimary
                            font.pixelSize: Theme.px(17)
                            font.bold: true
                        }
                        MouseArea {
                            id: applyMa
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.commitEditor()
                        }
                    }
                }
            }
        }
    }
}
