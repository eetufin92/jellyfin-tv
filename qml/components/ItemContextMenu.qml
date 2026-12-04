import QtQuick
import JellyfinTV 1.0

FocusScope {
    id: root
    property var targetItem: null
    property var returnFocusItem: null
    property bool opened: false
    property bool mediaInfoMode: false

    signal playItemRequested(var item, double startSec)
    signal openDetailRequested(var item)

    visible: opened
    anchors.fill: parent
    z: 400

    function openFor(item, callerItem) {
        if (!item || !item.id) return
        targetItem = item
        returnFocusItem = callerItem || null
        mediaInfoMode = false
        opened = true
        menuList.currentIndex = 0
        Qt.callLater(function() { menuList.forceActiveFocus() })
    }

    function closeMenu(restoreFocus) {
        if (restoreFocus === undefined) restoreFocus = true
        opened = false
        mediaInfoMode = false
        var target = returnFocusItem
        returnFocusItem = null
        if (restoreFocus && target) {
            Qt.callLater(function() { target.forceActiveFocus() })
        }
    }

    Connections {
        target: Jellyfin
        function onItemDetailLoaded(loaded) {
            if (root.opened && root.targetItem && loaded.id === root.targetItem.id) {
                root.targetItem = loaded
            }
        }
    }

    readonly property var menuActions: {
        if (!targetItem) return []
        var list = []
        var t = targetItem.type || ""
        var resumeSec = (targetItem.playbackPositionTicks || 0) / 10000000.0

        if (t === "Movie" || t === "Episode") {
            if (resumeSec > 5.0) {
                list.push({ id: "resume", label: "▶ Resume (" + Theme.formatTime(resumeSec) + ")" })
                list.push({ id: "restart", label: "↺ Play from Start" })
            } else {
                list.push({ id: "play", label: "▶ Play" })
            }
            list.push({ id: "mediainfo", label: "ℹ Media Info" })
        }
        list.push({ id: "watched", label: targetItem.played ? "Mark as Unwatched" : "Mark as Watched" })
        if (t !== "Episode" || targetItem.seriesId) {
            list.push({ id: "details", label: "View Details" })
        }
        if (Jellyfin.isAdmin) {
            list.push({ id: "refresh", label: "Refresh Metadata" })
        }
        list.push({ id: "cancel", label: "Cancel" })
        return list
    }

    function trigger(act) {
        var it = targetItem
        if (!it || !act) {
            closeMenu(true)
            return
        }
        if (act.id === "mediainfo") {
            mediaInfoMode = true
            if (!it.mediaSources || it.mediaSources.length === 0) {
                Jellyfin.fetchItemDetail(it.id)
            }
            Qt.callLater(function() { mediaInfoCloseBtn.forceActiveFocus() })
            return
        }
        if (act.id === "resume" || act.id === "play") {
            closeMenu(false)
            playItemRequested(it, -1.0)
        } else if (act.id === "restart") {
            closeMenu(false)
            playItemRequested(it, 0.0)
        } else if (act.id === "details") {
            closeMenu(false)
            openDetailRequested(it)
        } else if (act.id === "watched") {
            closeMenu(true)
            Jellyfin.setItemPlayed(it.id, !it.played)
        } else if (act.id === "refresh") {
            closeMenu(true)
            Jellyfin.refreshItem(it.id)
        } else {
            closeMenu(true)
        }
    }

    function formatSize(bytes) {
        if (!bytes || bytes <= 0) return ""
        var gib = bytes / (1024 * 1024 * 1024)
        if (gib >= 1.0) return gib.toFixed(2) + " GiB"
        return (bytes / (1024 * 1024)).toFixed(0) + " MiB"
    }

    function streamsOfType(streamType) {
        if (!targetItem || !targetItem.mediaSources || targetItem.mediaSources.length === 0) return []
        var streams = targetItem.mediaSources[0].streams || []
        var out = []
        for (var i = 0; i < streams.length; ++i) {
            if (streams[i].type === streamType) out.push(streams[i])
        }
        return out
    }

    Keys.onBackPressed: {
        if (mediaInfoMode) {
            mediaInfoMode = false
            Qt.callLater(function() { menuList.forceActiveFocus() })
        } else {
            closeMenu(true)
        }
    }
    Keys.onEscapePressed: {
        if (mediaInfoMode) {
            mediaInfoMode = false
            Qt.callLater(function() { menuList.forceActiveFocus() })
        } else {
            closeMenu(true)
        }
    }

    Rectangle {
        anchors.fill: parent
        color: "#aa05070b"
        MouseArea {
            anchors.fill: parent
            onClicked: root.closeMenu(true)
        }
    }

    // Standard Action Menu
    Rectangle {
        visible: !root.mediaInfoMode
        anchors.centerIn: parent
        width: Theme.px(520)
        height: Math.min(parent.height - Theme.px(100), Theme.px(120) + menuList.count * Theme.px(72))
        radius: Theme.radiusLg
        color: Theme.bgSurface
        border.color: Theme.accentPrimary
        border.width: 2

        Column {
            anchors.fill: parent
            anchors.margins: Theme.px(28)
            spacing: Theme.px(18)

            Column {
                width: parent.width
                spacing: Theme.px(4)
                Text {
                    width: parent.width
                    text: root.targetItem ? (root.targetItem.seriesName && root.targetItem.type === "Episode"
                                             ? root.targetItem.seriesName
                                             : (root.targetItem.name || "")) : ""
                    color: Theme.textPrimary
                    font.pixelSize: Theme.px(26)
                    font.bold: true
                    elide: Text.ElideRight
                }
                Text {
                    width: parent.width
                    text: Theme.formatItemSubtitle(root.targetItem)
                    color: Theme.accentSecondary
                    font.pixelSize: Theme.px(18)
                    elide: Text.ElideRight
                    visible: text.length > 0
                }
            }

            ListView {
                id: menuList
                width: parent.width
                height: parent.height - Theme.px(80)
                spacing: Theme.px(10)
                clip: true
                highlightMoveDuration: 55
                model: root.menuActions

                Keys.onUpPressed: if (currentIndex > 0) currentIndex--
                Keys.onDownPressed: if (currentIndex + 1 < count) currentIndex++
                Keys.onBackPressed: root.closeMenu(true)
                Keys.onEscapePressed: root.closeMenu(true)

                delegate: FocusScope {
                    id: mBtn
                    width: menuList.width
                    height: Theme.px(60)
                    property bool pressStarted: false

                    onActiveFocusChanged: if (!activeFocus) pressStarted = false

                    Keys.onPressed: function(e) {
                        if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter || e.key === Qt.Key_Space) {
                            if (!e.isAutoRepeat) pressStarted = true
                            e.accepted = true
                        }
                    }
                    Keys.onReleased: function(e) {
                        if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter || e.key === Qt.Key_Space) {
                            if (!e.isAutoRepeat && pressStarted) {
                                pressStarted = false
                                root.trigger(modelData)
                            }
                            e.accepted = true
                        }
                    }

                    Rectangle {
                        anchors.fill: parent
                        radius: Theme.radiusSm
                        color: mBtn.activeFocus ? Theme.accentPrimary : Theme.bgElevated
                        border.color: mBtn.activeFocus ? Theme.accentFocusBorder : "transparent"
                        border.width: Theme.px(3)

                        Text {
                            anchors.centerIn: parent
                            text: modelData.label
                            color: Theme.textPrimary
                            font.pixelSize: Theme.px(21)
                            font.bold: mBtn.activeFocus
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onPositionChanged: {
                            if (menuList.currentIndex !== index || !mBtn.activeFocus) {
                                menuList.currentIndex = index
                                mBtn.forceActiveFocus()
                            }
                        }
                        onClicked: {
                            menuList.currentIndex = index
                            root.trigger(modelData)
                        }
                    }
                }
            }
        }
    }

    // Media Info Modal (Video / Audio / Subtitles)
    Rectangle {
        visible: root.mediaInfoMode
        anchors.centerIn: parent
        width: Math.min(parent.width - Theme.px(120), Theme.px(1260))
        height: Math.min(parent.height - Theme.px(120), Theme.px(740))
        radius: Theme.radiusLg
        color: Theme.bgSurface
        border.color: Theme.accentSecondary
        border.width: 2

        Column {
            anchors.fill: parent
            anchors.margins: Theme.px(32)
            spacing: Theme.px(18)

            Row {
                width: parent.width
                Column {
                    width: parent.width - Theme.px(170)
                    spacing: Theme.px(4)
                    Text {
                        text: "Media Info"
                        color: Theme.textPrimary
                        font.pixelSize: Theme.px(28)
                        font.bold: true
                    }
                    Text {
                        width: parent.width
                        color: Theme.textSecondary
                        font.pixelSize: Theme.px(17)
                        elide: Text.ElideRight
                        text: {
                            if (!root.targetItem || !root.targetItem.mediaSources || root.targetItem.mediaSources.length === 0)
                                return "Loading stream details…"
                            var ms = root.targetItem.mediaSources[0]
                            var parts = []
                            if (ms.container) parts.push("Container: " + ms.container.toUpperCase())
                            if (ms.size > 0) parts.push("Size: " + root.formatSize(ms.size))
                            if (ms.bitrate > 0) parts.push("Bitrate: " + Math.round(ms.bitrate / 1000) + " kbps")
                            return parts.join("   •   ")
                        }
                    }
                }

                FocusScope {
                    id: mediaInfoCloseBtn
                    width: Theme.px(150)
                    height: Theme.px(48)
                    Keys.onPressed: function(e) {
                        if ((e.key === Qt.Key_Return || e.key === Qt.Key_Enter || e.key === Qt.Key_Space) && !e.isAutoRepeat) {
                            root.mediaInfoMode = false
                            Qt.callLater(function() { menuList.forceActiveFocus() })
                            e.accepted = true
                        }
                    }
                    Keys.onBackPressed: { root.mediaInfoMode = false; Qt.callLater(function() { menuList.forceActiveFocus() }) }
                    Keys.onEscapePressed: { root.mediaInfoMode = false; Qt.callLater(function() { menuList.forceActiveFocus() }) }

                    Rectangle {
                        anchors.fill: parent
                        radius: Theme.px(24)
                        color: mediaInfoCloseBtn.activeFocus ? Theme.accentPrimary : Theme.bgElevated
                        border.color: mediaInfoCloseBtn.activeFocus ? Theme.accentFocusBorder : "transparent"
                        border.width: Theme.px(3)
                        Text { anchors.centerIn: parent; text: "Back"; color: Theme.textPrimary; font.pixelSize: Theme.px(18); font.bold: true }
                    }
                    MouseArea {
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onPositionChanged: if (!mediaInfoCloseBtn.activeFocus) mediaInfoCloseBtn.forceActiveFocus()
                        onClicked: { root.mediaInfoMode = false; Qt.callLater(function() { menuList.forceActiveFocus() }) }
                    }
                }
            }

            Flickable {
                width: parent.width
                height: parent.height - Theme.px(90)
                contentWidth: width
                contentHeight: infoRow.height
                clip: true

                Row {
                    id: infoRow
                    width: parent.width
                    spacing: Theme.px(24)

                    // Video Column
                    Column {
                        width: (parent.width - Theme.px(48)) / 3
                        spacing: Theme.px(12)
                        Text { text: "Video"; color: Theme.accentSecondary; font.pixelSize: Theme.px(22); font.bold: true }
                        Repeater {
                            model: root.streamsOfType("Video")
                            Column {
                                width: parent.width
                                spacing: Theme.px(4)
                                Text { width: parent.width; wrapMode: Text.WordWrap; color: Theme.textPrimary; font.pixelSize: Theme.px(16); font.bold: true; text: modelData.displayTitle || modelData.title || "Video" }
                                Text { color: Theme.textSecondary; font.pixelSize: Theme.px(15); text: "Codec: " + (modelData.codec || "").toUpperCase() + (modelData.profile ? (" (" + modelData.profile + ")") : "") }
                                Text { color: Theme.textSecondary; font.pixelSize: Theme.px(15); text: "Resolution: " + modelData.width + "x" + modelData.height + (modelData.aspectRatio ? (" (" + modelData.aspectRatio + ")") : "") }
                                Text { color: Theme.textSecondary; font.pixelSize: Theme.px(15); text: "Framerate: " + (modelData.fps > 0 ? modelData.fps.toFixed(3) : "-") }
                                Text { color: Theme.textSecondary; font.pixelSize: Theme.px(15); text: "Bitrate: " + (modelData.bitRate > 0 ? (Math.round(modelData.bitRate / 1000) + " kbps") : "-") }
                                Text { color: Theme.textSecondary; font.pixelSize: Theme.px(15); text: "Depth / Range: " + (modelData.bitDepth > 0 ? (modelData.bitDepth + "-bit ") : "") + (modelData.videoRange || "") }
                                Text { color: Theme.textSecondary; font.pixelSize: Theme.px(15); text: "Format: " + (modelData.pixelFormat || "-") + (modelData.colorSpace ? (" • " + modelData.colorSpace) : "") }
                            }
                        }
                    }

                    // Audio Column
                    Column {
                        width: (parent.width - Theme.px(48)) / 3
                        spacing: Theme.px(14)
                        Text { text: "Audio"; color: Theme.accentSecondary; font.pixelSize: Theme.px(22); font.bold: true }
                        Repeater {
                            model: root.streamsOfType("Audio")
                            Column {
                                width: parent.width
                                spacing: Theme.px(3)
                                Text { width: parent.width; wrapMode: Text.WordWrap; color: Theme.textPrimary; font.pixelSize: Theme.px(16); font.bold: true; text: modelData.displayTitle || modelData.title || "Audio" }
                                Text { color: Theme.textSecondary; font.pixelSize: Theme.px(15); text: "Lang: " + (modelData.language || "-") + " • Codec: " + (modelData.codec || "").toUpperCase() }
                                Text { color: Theme.textSecondary; font.pixelSize: Theme.px(15); text: "Channels: " + (modelData.channelLayout || modelData.channels) + (modelData.sampleRate > 0 ? (" • " + modelData.sampleRate + " Hz") : "") }
                                Text { color: Theme.textSecondary; font.pixelSize: Theme.px(15); text: "Default: " + (modelData.isDefault ? "Yes" : "No") + " • Forced: " + (modelData.isForced ? "Yes" : "No") }
                            }
                        }
                    }

                    // Subtitle Column
                    Column {
                        width: (parent.width - Theme.px(48)) / 3
                        spacing: Theme.px(14)
                        Text { text: "Subtitles"; color: Theme.accentSecondary; font.pixelSize: Theme.px(22); font.bold: true }
                        Repeater {
                            model: root.streamsOfType("Subtitle")
                            Column {
                                width: parent.width
                                spacing: Theme.px(3)
                                Text { width: parent.width; wrapMode: Text.WordWrap; color: Theme.textPrimary; font.pixelSize: Theme.px(16); font.bold: true; text: modelData.displayTitle || modelData.title || "Subtitle" }
                                Text { color: Theme.textSecondary; font.pixelSize: Theme.px(15); text: "Lang: " + (modelData.language || "-") + " • Codec: " + (modelData.codec || "").toUpperCase() }
                                Text { color: Theme.textSecondary; font.pixelSize: Theme.px(15); text: "Default: " + (modelData.isDefault ? "Yes" : "No") + " • Forced: " + (modelData.isForced ? "Yes" : "No") + " • Ext: " + (modelData.isExternal ? "Yes" : "No") }
                            }
                        }
                    }
                }
            }
        }
    }
}
