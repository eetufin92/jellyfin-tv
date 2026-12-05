import QtQuick
import JellyfinTV 1.0

FocusScope {
    id: root
    property var item: ({})
    property var seasons: []
    property var episodes: []
    property string selectedSeasonId: ""
    property int selectedSourceIdx: 0
    property int focusedActionIdx: 0
    property string focusArea: "actions" // "actions" | "seasons" | "episodes" | "chapters"
    property string loadedSeasonId: ""

    signal requestBack()
    signal openContextMenu(var item, var caller)

    function openItem(initialItem) {
        item = initialItem || ({})
        seasons = []
        episodes = []
        loadedSeasonId = ""
        selectedSeasonId = ""
        selectedSourceIdx = 0
        focusedActionIdx = 0
        focusArea = "actions"
        if (item.id) {
            Jellyfin.fetchItemDetail(item.id)
            if (item.type === "Series") {
                Jellyfin.fetchSeasons(item.id)
            }
        }
    }

    onActiveFocusChanged: {
        if (activeFocus) {
            restoreFocusArea()
        }
    }

    function focusFirstButton() {
        focusArea = "actions"
        focusActionAt(0)
    }

    function indexOfSeasonId(list, id) {
        if (!id || !list) return -1
        for (var i = 0; i < list.length; ++i) {
            if (list[i].id === id) return i
        }
        return -1
    }

    function syncSeasonListSelection() {
        if (seasonList.count <= 0) return
        seasonList.currentIndex = Math.max(0, Math.min(selectedVisibleSeasonIdx, seasonList.count - 1))
        Qt.callLater(function() {
            if (seasonList.count > 0) {
                seasonList.positionViewAtIndex(seasonList.currentIndex, ListView.Contain)
            }
        })
    }

    function selectSeasonById(seasonId) {
        if (!seasonId) return
        selectedSeasonId = seasonId
        syncSeasonListSelection()
        if (seriesKey !== "") {
            Jellyfin.fetchEpisodes(seriesKey, seasonId)
        }
    }

    function restoreFocusArea() {
        if (focusArea === "episodes" && episodeList.count > 0) {
            if (episodeList.currentIndex < 0) episodeList.currentIndex = 0
            episodeList.forceActiveFocus()
        } else if (focusArea === "seasons" && seasonList.count > 0) {
            syncSeasonListSelection()
            seasonList.forceActiveFocus()
        } else if (focusArea === "chapters" && chapterList.count > 0) {
            chapterList.forceActiveFocus()
        } else {
            focusArea = "actions"
            focusActionAt(focusedActionIdx)
        }
    }

    readonly property string seriesKey: item.type === "Series" ? (item.id || "") : (item.seriesId || "")

    Connections {
        target: Jellyfin
        function onItemDetailLoaded(loaded) {
            if (loaded.id === root.item.id) {
                root.item = loaded
            }
        }
        function onSeasonsLoaded(sId, loadedSeasons) {
            if (sId !== root.seriesKey) return
            root.seasons = loadedSeasons
            var pool = root.visibleSeasons.length > 0 ? root.visibleSeasons : loadedSeasons
            if (pool.length > 0) {
                var targetSeasonId = ""
                if (root.indexOfSeasonId(pool, root.selectedSeasonId) >= 0) {
                    targetSeasonId = root.selectedSeasonId
                } else if (root.item.seasonId && root.indexOfSeasonId(pool, root.item.seasonId) >= 0) {
                    targetSeasonId = root.item.seasonId
                } else {
                    targetSeasonId = pool[0].id
                }
                root.selectSeasonById(targetSeasonId)
            } else {
                root.selectedSeasonId = ""
                root.episodes = []
            }
        }
        function onEpisodesLoaded(sId, seasonId, loadedEps) {
            if (sId === root.seriesKey) {
                var sameSeason = (root.loadedSeasonId === seasonId && root.episodes.length > 0)
                var prevIdx = sameSeason ? episodeList.currentIndex : 0
                var prevY = sameSeason ? episodeList.contentY : 0
                root.loadedSeasonId = seasonId
                root.episodes = loadedEps
                if (sameSeason || (root.visible && root.focusArea === "episodes")) {
                    Qt.callLater(function() {
                        if (episodeList.count > 0) {
                            var targetIdx = Math.max(0, Math.min(prevIdx, episodeList.count - 1))
                            episodeList.highlightMoveDuration = 0
                            episodeList.currentIndex = targetIdx
                            if (sameSeason) {
                                episodeList.contentY = Math.max(0, Math.min(prevY, Math.max(0, episodeList.contentHeight - episodeList.height)))
                                episodeList.positionViewAtIndex(targetIdx, ListView.Contain)
                            }
                            episodeList.highlightMoveDuration = 65
                            if (root.visible && root.focusArea === "episodes") {
                                episodeList.forceActiveFocus()
                            }
                        } else if (root.visible && root.focusArea === "episodes") {
                            root.focusFirstButton()
                        }
                    })
                }
            }
        }
        function onPlayedStateChanged(changedId, played) {
            if (changedId === root.item.id) {
                Jellyfin.fetchItemDetail(changedId)
            }
            if (root.seasons.length > 0 && root.seriesKey !== "") {
                Jellyfin.fetchSeasons(root.seriesKey)
            } else if (root.selectedSeasonId !== "" && root.seriesKey !== "") {
                Jellyfin.fetchEpisodes(root.seriesKey, root.selectedSeasonId)
            }
        }
    }

    readonly property string chosenSourceId: {
        if (item.mediaSources && item.mediaSources.length > selectedSourceIdx) {
            return item.mediaSources[selectedSourceIdx].id || ""
        }
        return ""
    }

    readonly property var visibleSeasons: {
        if (!AppConfig.hideWatchedEpisodes) return seasons
        var out = []
        for (var i = 0; i < seasons.length; ++i) {
            if (!seasons[i].played || seasons[i].unplayedItemCount > 0) out.push(seasons[i])
        }
        return out
    }

    readonly property int selectedVisibleSeasonIdx: {
        var idx = indexOfSeasonId(visibleSeasons, selectedSeasonId)
        return idx >= 0 ? idx : 0
    }

    readonly property var visibleEpisodes: {
        if (!AppConfig.hideWatchedEpisodes) return episodes
        var out = []
        for (var i = 0; i < episodes.length; ++i) {
            if (!episodes[i].played) out.push(episodes[i])
        }
        return out
    }

    readonly property var detailActions: {
        var list = []
        var resumeSec = (item.playbackPositionTicks || 0) / 10000000.0
        if (item.type === "Series") {
            if (episodes.length > 0) {
                // Pick first unwatched or first episode
                var target = episodes[0]
                for (var i = 0; i < episodes.length; ++i) {
                    if (!episodes[i].played) { target = episodes[i]; break }
                }
                list.push({ id: "play_ep", epId: target.id, label: "▶ Play " + (target.indexNumber >= 0 ? ("E" + target.indexNumber) : "Next") })
            }
        } else {
            if (resumeSec > 5.0) {
                list.push({ id: "resume", label: "▶ Resume (" + Theme.formatTime(resumeSec) + ")" })
                list.push({ id: "restart", label: "↺ Play from Start" })
            } else {
                list.push({ id: "restart", label: "▶ Play" })
            }
        }
        if (item.type === "Series") {
            list.push({ id: "unwatched_eps", label: "Unwatched Only: " + (AppConfig.hideWatchedEpisodes ? "ON" : "OFF") })
        } else if (item.type === "Episode" && item.seriesId) {
            list.push({ id: "open_series", label: "Go to Series" })
        }
        list.push({ id: "watched", label: item.played ? "Mark Unwatched" : "Mark Watched" })
        if (seriesKey !== "" || item.type === "Movie") {
            var ov = Presets.seriesOverride(seriesKey !== "" ? seriesKey : item.id)
            var pLabel = ov ? Presets.presetName(ov) : ("Auto (" + Presets.presetName(Presets.effectivePresetId(seriesKey, item.libraryId || item.parentId || "")) + ")")
            list.push({ id: "preset", label: "Preset: " + pLabel })
        }
        if (item.mediaSources && item.mediaSources.length > 1) {
            list.push({ id: "version", label: "Version: " + (item.mediaSources[selectedSourceIdx].name || "Default") })
        }
        list.push({ id: "refresh", label: "Refresh" })
        list.push({ id: "back", label: "Back" })
        return list
    }

    function focusActionAt(idx) {
        var c = actionRep.count
        if (c <= 0) return
        focusedActionIdx = Math.max(0, Math.min(c - 1, idx))
        var b = actionRep.itemAt(focusedActionIdx)
        if (b) b.forceActiveFocus()
    }

    function triggerAction(act) {
        var keepIdx = focusedActionIdx
        if (act.id === "play_ep") {
            Playback.playItem(act.epId, -1, "")
        } else if (act.id === "resume") {
            Playback.playItem(item.id, -1, chosenSourceId)
        } else if (act.id === "restart") {
            Playback.playItem(item.id, 0.0, chosenSourceId)
        } else if (act.id === "watched") {
            Jellyfin.setItemPlayed(item.id, !item.played)
            Qt.callLater(function() { focusActionAt(keepIdx) })
        } else if (act.id === "unwatched_eps") {
            AppConfig.hideWatchedEpisodes = !AppConfig.hideWatchedEpisodes
            episodeList.currentIndex = 0
            var pool = visibleSeasons.length > 0 ? visibleSeasons : seasons
            if (pool.length > 0) {
                if (indexOfSeasonId(pool, selectedSeasonId) >= 0) {
                    syncSeasonListSelection()
                } else {
                    selectSeasonById(pool[0].id)
                }
            }
            Qt.callLater(function() { focusActionAt(keepIdx) })
        } else if (act.id === "preset") {
            var key = seriesKey !== "" ? seriesKey : item.id
            var all = Presets.presets
            var cur = Presets.seriesOverride(key)
            if (cur === "") {
                if (all.length > 0) Presets.setSeriesOverride(key, all[0].id)
            } else {
                var nextIdx = -1
                for (var i = 0; i < all.length; ++i) {
                    if (all[i].id === cur) { nextIdx = i + 1; break }
                }
                if (nextIdx >= 0 && nextIdx < all.length) Presets.setSeriesOverride(key, all[nextIdx].id)
                else Presets.setSeriesOverride(key, "")
            }
            Qt.callLater(function() { focusActionAt(keepIdx) })
        } else if (act.id === "version") {
            selectedSourceIdx = (selectedSourceIdx + 1) % item.mediaSources.length
            Qt.callLater(function() { focusActionAt(keepIdx) })
        } else if (act.id === "refresh") {
            Jellyfin.refreshItem(item.id)
        } else if (act.id === "open_series") {
            root.openItem({ id: item.seriesId, name: item.seriesName, type: "Series" })
        } else if (act.id === "back") {
            root.requestBack()
        }
    }

    Keys.onBackPressed: root.requestBack()
    Keys.onEscapePressed: root.requestBack()
    Keys.onPressed: function(e) {
        if (e.key === Qt.Key_Up || e.key === Qt.Key_Down || e.key === Qt.Key_Left || e.key === Qt.Key_Right
            || e.key === Qt.Key_Return || e.key === Qt.Key_Enter) {
            root.restoreFocusArea()
            e.accepted = true
        }
    }

    // Full-screen backdrop
    Image {
        anchors.fill: parent
        fillMode: Image.PreserveAspectCrop
        opacity: 0.28
        source: item.backdropUrl || item.thumbUrl || ""
    }
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#cc0b0d13" }
            GradientStop { position: 0.55; color: "#ee0b0d13" }
            GradientStop { position: 1.0; color: Theme.bgBase }
        }
    }

    Column {
        id: detailRootCol
        anchors.fill: parent
        anchors.margins: Theme.px(44)
        spacing: Theme.px(22)

        // Header info row
        Row {
            id: headerRow
            width: parent.width
            spacing: Theme.px(28)

            Rectangle {
                width: Theme.px(190)
                height: Theme.px(278)
                radius: Theme.radiusMd
                color: Theme.bgCard
                clip: true

                Image {
                    anchors.fill: parent
                    fillMode: Image.PreserveAspectCrop
                    source: item.posterUrl || item.thumbUrl || ""
                }
            }

            Column {
                width: parent.width - Theme.px(228)
                spacing: Theme.px(10)

                Text {
                    text: item.seriesName && item.type === "Episode" ? item.seriesName : (item.name || "")
                    color: Theme.textPrimary
                    font.pixelSize: Theme.px(36)
                    font.bold: true
                    width: parent.width
                    elide: Text.ElideRight
                }

                Text {
                    text: {
                        var parts = []
                        if (item.type === "Episode") parts.push(Theme.formatItemSubtitle(item))
                        else if (item.productionYear > 0) parts.push("" + item.productionYear)
                        if (item.genres) parts.push(item.genres)
                        if (item.runTimeTicks > 0) parts.push(Math.round(item.runTimeTicks / 600000000.0) + " min")
                        if (item.communityRating > 0) parts.push("★ " + item.communityRating.toFixed(1))
                        return parts.join("   •   ")
                    }
                    color: Theme.accentSecondary
                    font.pixelSize: Theme.px(20)
                }

                Text {
                    text: item.overview || ""
                    color: Theme.textSecondary
                    font.pixelSize: Theme.px(20)
                    wrapMode: Text.WordWrap
                    maximumLineCount: 4
                    elide: Text.ElideRight
                    width: parent.width
                }

                // Action buttons
                Flow {
                    width: parent.width
                    spacing: Theme.px(14)
                    topPadding: Theme.px(10)

                    Repeater {
                        id: actionRep
                        model: root.detailActions
                        onModelChanged: {
                            if (root.visible && root.focusArea === "actions") {
                                Qt.callLater(function() {
                                    if (root.visible && root.focusArea === "actions") {
                                        root.focusActionAt(root.focusedActionIdx)
                                    }
                                })
                            }
                        }

                        FocusScope {
                            id: actBtn
                            width: actTxt.implicitWidth + Theme.px(36)
                            height: Theme.px(54)

                            onActiveFocusChanged: {
                                if (activeFocus) {
                                    root.focusArea = "actions"
                                    root.focusedActionIdx = index
                                }
                            }

                            Keys.onLeftPressed: if (index > 0) actionRep.itemAt(index - 1).forceActiveFocus()
                            Keys.onRightPressed: if (index + 1 < actionRep.count) actionRep.itemAt(index + 1).forceActiveFocus()
                            Keys.onDownPressed: {
                                if (seasonList.count > 0) {
                                    root.syncSeasonListSelection()
                                    seasonList.forceActiveFocus()
                                } else if (episodeList.count > 0) {
                                    episodeList.forceActiveFocus()
                                } else if (chapterList.count > 0) {
                                    chapterList.forceActiveFocus()
                                }
                            }
                            Keys.onReturnPressed: root.triggerAction(modelData)
                            Keys.onEnterPressed: root.triggerAction(modelData)

                            Rectangle {
                                anchors.fill: parent
                                radius: Theme.px(27)
                                color: actBtn.activeFocus ? Theme.accentPrimary : (index === 0 ? "#447c5cff" : Theme.bgElevated)
                                border.color: actBtn.activeFocus ? Theme.accentFocusBorder : "transparent"
                                border.width: Theme.px(3)

                                Text {
                                    id: actTxt
                                    anchors.centerIn: parent
                                    text: modelData.label
                                    color: Theme.textPrimary
                                    font.pixelSize: Theme.px(19)
                                    font.weight: actBtn.activeFocus || index === 0 ? Font.Bold : Font.Medium
                                }
                            }

                            MouseArea {
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onPositionChanged: if (!actBtn.activeFocus) actBtn.forceActiveFocus()
                                onClicked: { actBtn.forceActiveFocus(); root.triggerAction(modelData) }
                            }
                        }
                    }
                }
            }
        }

        // Seasons + Episodes (for Series / Episode)
        Column {
            visible: root.seasons.length > 0 || root.episodes.length > 0
            width: parent.width
            height: Math.max(Theme.px(200), detailRootCol.height - headerRow.height - Theme.px(24))
            spacing: Theme.px(16)

            Item {
                visible: root.visibleSeasons.length > 0
                width: parent.width
                height: Theme.px(44)

                ListView {
                    id: seasonList
                    anchors.fill: parent
                    orientation: ListView.Horizontal
                    spacing: Theme.px(12)
                    clip: true
                    cacheBuffer: Theme.px(800)
                    highlightMoveDuration: 65
                    preferredHighlightBegin: Theme.px(16)
                    preferredHighlightEnd: Math.max(Theme.px(200), width - Theme.px(48))
                    highlightRangeMode: ListView.ApplyRange
                    model: root.visibleSeasons

                    onActiveFocusChanged: if (activeFocus) root.focusArea = "seasons"
                    onCountChanged: {
                        if (root.visible && root.focusArea === "seasons" && count > 0) {
                            Qt.callLater(function() {
                                if (root.visible && root.focusArea === "seasons" && seasonList.count > 0) {
                                    root.syncSeasonListSelection()
                                    seasonList.forceActiveFocus()
                                }
                            })
                        }
                    }

                    Keys.onUpPressed: root.focusActionAt(root.focusedActionIdx)
                    Keys.onDownPressed: if (episodeList.count > 0) { root.focusArea = "episodes"; if (episodeList.currentIndex < 0) episodeList.currentIndex = 0; episodeList.forceActiveFocus() }
                    Keys.onPressed: function(e) {
                        if (e.key === Qt.Key_Left) {
                            seasonList.highlightMoveDuration = e.isAutoRepeat ? 0 : 65
                            if (currentIndex > 0) currentIndex--
                            e.accepted = true
                        } else if (e.key === Qt.Key_Right) {
                            seasonList.highlightMoveDuration = e.isAutoRepeat ? 0 : 65
                            if (currentIndex + 1 < count) currentIndex++
                            e.accepted = true
                        }
                    }
                    Keys.onReleased: function(e) {
                        if (e.key === Qt.Key_Left || e.key === Qt.Key_Right) {
                            seasonList.highlightMoveDuration = 65
                        }
                    }

                    delegate: FocusScope {
                        id: sBtn
                        TextMetrics {
                            id: sMetrics
                            font.pixelSize: Theme.px(18)
                            text: modelData.name || ("Season " + (index + 1))
                        }
                        width: Math.min(Math.ceil(Math.max(sMetrics.advanceWidth, sMetrics.boundingRect.width)) + Theme.px(36), Math.max(Theme.px(180), seasonList.width - Theme.px(24)))
                        height: Theme.px(44)

                        Keys.onReturnPressed: root.selectSeasonById(modelData.id)
                        Keys.onEnterPressed: root.selectSeasonById(modelData.id)

                        Rectangle {
                            anchors.fill: parent
                            radius: Theme.px(22)
                            color: sBtn.activeFocus ? Theme.accentPrimary : (modelData.id === root.selectedSeasonId ? "#33ffffff" : Theme.bgElevated)
                            border.color: sBtn.activeFocus ? Theme.accentFocusBorder : "transparent"
                            border.width: Theme.px(3)
                            Text {
                                id: sTxt
                                anchors.centerIn: parent
                                width: Math.min(Math.ceil(Math.max(sMetrics.advanceWidth, sMetrics.boundingRect.width)), parent.width - Theme.px(28))
                                text: sMetrics.text
                                color: Theme.textPrimary
                                font.pixelSize: Theme.px(18)
                                elide: Text.ElideRight
                                horizontalAlignment: Text.AlignHCenter
                            }
                        }

                        MouseArea {
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onPositionChanged: {
                                if (seasonList.currentIndex !== index || !sBtn.activeFocus) {
                                    seasonList.highlightMoveDuration = 0
                                    seasonList.currentIndex = index
                                    sBtn.forceActiveFocus()
                                    seasonList.highlightMoveDuration = 65
                                }
                            }
                            onClicked: {
                                seasonList.currentIndex = index
                                seasonList.forceActiveFocus()
                                root.selectSeasonById(modelData.id)
                            }
                        }
                    }
                }

                Rectangle {
                    anchors.left: parent.left
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    width: Theme.px(40)
                    visible: seasonList.contentWidth > seasonList.width && !seasonList.atXBeginning
                    gradient: Gradient {
                        orientation: Gradient.Horizontal
                        GradientStop { position: 0.0; color: "#ee0b0d13" }
                        GradientStop { position: 1.0; color: "transparent" }
                    }
                    Text {
                        anchors.left: parent.left
                        anchors.leftMargin: Theme.px(4)
                        anchors.verticalCenter: parent.verticalCenter
                        text: "‹"
                        color: Theme.textPrimary
                        font.pixelSize: Theme.px(24)
                        font.bold: true
                    }
                }

                Rectangle {
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    width: Theme.px(40)
                    visible: seasonList.contentWidth > seasonList.width && !seasonList.atXEnd
                    gradient: Gradient {
                        orientation: Gradient.Horizontal
                        GradientStop { position: 0.0; color: "transparent" }
                        GradientStop { position: 1.0; color: "#ee0b0d13" }
                    }
                    Text {
                        anchors.right: parent.right
                        anchors.rightMargin: Theme.px(4)
                        anchors.verticalCenter: parent.verticalCenter
                        text: "›"
                        color: Theme.textPrimary
                        font.pixelSize: Theme.px(24)
                        font.bold: true
                    }
                }
            }

            ListView {
                id: episodeList
                width: parent.width
                height: root.visibleSeasons.length > 0 ? parent.height - Theme.px(60) : parent.height
                onActiveFocusChanged: if (activeFocus) root.focusArea = "episodes"
                spacing: Theme.px(12)
                topMargin: Theme.px(6)
                bottomMargin: Theme.px(6)
                clip: true
                cacheBuffer: Theme.px(1000)
                highlightMoveDuration: 65
                preferredHighlightBegin: Theme.px(16)
                preferredHighlightEnd: Math.max(Theme.px(140), height - Theme.px(130))
                highlightRangeMode: ListView.ApplyRange
                model: root.visibleEpisodes

                Text {
                    anchors.centerIn: parent
                    visible: (root.seasons.length > 0 && root.visibleSeasons.length === 0)
                             || (root.episodes.length > 0 && root.visibleEpisodes.length === 0)
                    text: (root.seasons.length > 0 && root.visibleSeasons.length === 0)
                          ? "All seasons are watched (Unwatched Only is ON)."
                          : "All episodes in this season are watched (Unwatched Only is ON)."
                    color: Theme.textSecondary
                    font.pixelSize: Theme.px(22)
                }

                Keys.onPressed: function(e) {
                    if (e.key === Qt.Key_Up) {
                        episodeList.highlightMoveDuration = e.isAutoRepeat ? 0 : 65
                        if (currentIndex > 0) currentIndex--
                        else if (!e.isAutoRepeat) {
                            if (seasonList.count > 0) {
                                root.syncSeasonListSelection()
                                seasonList.forceActiveFocus()
                            } else {
                                root.focusFirstButton()
                            }
                        }
                        e.accepted = true
                    } else if (e.key === Qt.Key_Down) {
                        episodeList.highlightMoveDuration = e.isAutoRepeat ? 0 : 65
                        if (currentIndex + 1 < count) currentIndex++
                        e.accepted = true
                    }
                }
                Keys.onReleased: function(e) {
                    if (e.key === Qt.Key_Up || e.key === Qt.Key_Down) {
                        episodeList.highlightMoveDuration = 65
                    }
                }

                delegate: FocusScope {
                    id: epRow
                    width: episodeList.width
                    height: Theme.px(116)
                    property bool longPressFired: false
                    property bool pressStarted: false

                    onActiveFocusChanged: {
                        if (!activeFocus) {
                            epHoldTimer.stop()
                            longPressFired = false
                            pressStarted = false
                        }
                    }

                    Timer {
                        id: epHoldTimer
                        interval: 480
                        repeat: false
                        onTriggered: {
                            epRow.longPressFired = true
                            epRow.pressStarted = false
                            root.openContextMenu(modelData, epRow)
                        }
                    }

                    Keys.onPressed: function(e) {
                        if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter || e.key === Qt.Key_Space) {
                            if (e.isAutoRepeat) { e.accepted = true; return }
                            longPressFired = false
                            pressStarted = true
                            epHoldTimer.restart()
                            e.accepted = true
                        } else if (e.key === Qt.Key_Menu) {
                            root.openContextMenu(modelData, epRow)
                            e.accepted = true
                        }
                    }

                    Keys.onReleased: function(e) {
                        if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter || e.key === Qt.Key_Space) {
                            if (e.isAutoRepeat) { e.accepted = true; return }
                            epHoldTimer.stop()
                            if (pressStarted && !longPressFired) {
                                Playback.playItem(modelData.id, -1, "")
                            }
                            pressStarted = false
                            longPressFired = false
                            e.accepted = true
                        }
                    }

                    Rectangle {
                        anchors.fill: parent
                        anchors.leftMargin: Theme.px(4)
                        anchors.rightMargin: Theme.px(4)
                        radius: Theme.radiusMd
                        color: epRow.activeFocus ? Theme.bgElevated : Theme.bgCard
                        border.color: epRow.activeFocus ? Theme.accentFocusBorder : "#18ffffff"
                        border.width: epRow.activeFocus ? Theme.px(3) : 1

                        Row {
                            anchors.fill: parent
                            anchors.margins: Theme.px(12)
                            spacing: Theme.px(20)

                            Rectangle {
                                width: Theme.px(164)
                                height: Theme.px(92)
                                radius: Theme.radiusSm
                                color: Theme.bgBase
                                clip: true
                                Image {
                                    anchors.fill: parent
                                    fillMode: Image.PreserveAspectCrop
                                    asynchronous: true
                                    cache: true
                                    source: modelData.thumbUrl || modelData.posterUrl || ""
                                }
                                Rectangle {
                                    anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                                    height: Theme.px(5); color: "#88000000"
                                    visible: modelData.playedPercentage > 0 && !modelData.played
                                    Rectangle {
                                        anchors.left: parent.left; anchors.top: parent.top; anchors.bottom: parent.bottom
                                        width: parent.width * (modelData.playedPercentage / 100.0)
                                        color: Theme.accentSecondary
                                    }
                                }
                            }

                            Column {
                                width: parent.width - Theme.px(260)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: Theme.px(4)
                                Text {
                                    text: (modelData.indexNumber >= 0 ? (modelData.indexNumber + ". ") : "") + (modelData.name || "")
                                    color: Theme.textPrimary
                                    font.pixelSize: Theme.px(22)
                                    font.bold: epRow.activeFocus
                                    elide: Text.ElideRight
                                    width: parent.width
                                }
                                Text {
                                    text: modelData.overview || ""
                                    color: Theme.textSecondary
                                    font.pixelSize: Theme.px(16)
                                    maximumLineCount: 2
                                    elide: Text.ElideRight
                                    wrapMode: Text.WordWrap
                                    width: parent.width
                                }
                            }

                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: modelData.played ? "✓" : ""
                                color: Theme.accentSuccess
                                font.pixelSize: Theme.px(24)
                                font.bold: true
                            }
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        property bool pressHeld: false
                        hoverEnabled: true
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        cursorShape: Qt.PointingHandCursor
                        onPressed: pressHeld = false
                        onPressAndHold: {
                            pressHeld = true
                            episodeList.currentIndex = index
                            epRow.forceActiveFocus()
                            root.openContextMenu(modelData, epRow)
                        }
                        onPositionChanged: {
                            if (episodeList.currentIndex !== index || !epRow.activeFocus) {
                                episodeList.highlightMoveDuration = 0
                                episodeList.currentIndex = index
                                epRow.forceActiveFocus()
                                episodeList.highlightMoveDuration = 65
                            }
                        }
                        onClicked: function(mouse) {
                            if (pressHeld) {
                                pressHeld = false
                                return
                            }
                            episodeList.currentIndex = index
                            epRow.forceActiveFocus()
                            if (mouse.button === Qt.RightButton) {
                                root.openContextMenu(modelData, epRow)
                            } else {
                                Playback.playItem(modelData.id, -1, "")
                            }
                        }
                    }
                }
            }
        }

        // Chapters strip (.chapters.txt + embedded) for Movies & Single Episodes
        Column {
            visible: root.seasons.length === 0 && !!(root.item && root.item.chapters && root.item.chapters.length > 0)
            width: parent.width
            height: Theme.px(260)
            spacing: Theme.px(12)

            Text {
                text: "Chapters"
                color: Theme.textSecondary
                font.pixelSize: Theme.px(24)
                font.bold: true
            }

            ListView {
                id: chapterList
                width: parent.width
                height: Theme.px(130)
                onActiveFocusChanged: if (activeFocus) root.focusArea = "chapters"
                orientation: ListView.Horizontal
                spacing: Theme.px(16)
                clip: true
                model: root.item.chapters || []

                Keys.onUpPressed: root.focusFirstButton()
                Keys.onLeftPressed: if (currentIndex > 0) currentIndex--
                Keys.onRightPressed: if (currentIndex + 1 < count) currentIndex++

                delegate: FocusScope {
                    id: chCard
                    width: Theme.px(250)
                    height: Theme.px(96)

                    Keys.onReturnPressed: Playback.playItem(root.item.id, modelData.startSeconds, root.chosenSourceId)
                    Keys.onEnterPressed: Playback.playItem(root.item.id, modelData.startSeconds, root.chosenSourceId)

                    Rectangle {
                        anchors.fill: parent
                        anchors.leftMargin: Theme.px(4)
                        anchors.rightMargin: Theme.px(4)
                        radius: Theme.radiusMd
                        color: chCard.activeFocus ? Theme.accentPrimary : Theme.bgElevated
                        border.color: chCard.activeFocus ? Theme.accentFocusBorder : "#22ffffff"
                        border.width: chCard.activeFocus ? Theme.px(3) : 1

                        Column {
                            anchors.centerIn: parent
                            width: parent.width - Theme.px(24)
                            spacing: Theme.px(4)
                            Text {
                                text: Theme.formatTime(modelData.startSeconds)
                                color: Theme.accentSecondary
                                font.pixelSize: Theme.px(17)
                                font.bold: true
                            }
                            Text {
                                text: modelData.name || ("Chapter " + (index + 1))
                                color: Theme.textPrimary
                                font.pixelSize: Theme.px(19)
                                elide: Text.ElideRight
                                width: parent.width
                            }
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onPositionChanged: {
                            if (chapterList.currentIndex !== index || !chCard.activeFocus) {
                                chapterList.currentIndex = index
                                chCard.forceActiveFocus()
                            }
                        }
                        onClicked: {
                            chapterList.currentIndex = index
                            chCard.forceActiveFocus()
                            Playback.playItem(root.item.id, modelData.startSeconds, root.chosenSourceId)
                        }
                    }
                }
            }
        }
    }
}
