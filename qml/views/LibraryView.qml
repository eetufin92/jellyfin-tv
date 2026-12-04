import QtQuick
import JellyfinTV 1.0
import "../components"

FocusScope {
    id: root
    property string libraryId: ""
    property string libraryName: ""
    property string collectionType: ""
    property string sortBy: "DateCreated,SortName"
    property string sortOrder: "Descending"
    property bool unwatchedOnly: false
    property var items: []
    property int totalCount: 0

    signal openDetail(var item)
    signal openContextMenu(var item, var caller)
    signal focusTopBar()

    function loadLibrary(lib) {
        libraryId = lib.id || ""
        libraryName = lib.name || "Library"
        collectionType = (lib.collectionType || "").toLowerCase()
        items = []
        reload()
    }

    function reload() {
        var types = collectionType === "movies" ? "Movie" : (collectionType === "tvshows" ? "Series" : "Movie,Series,BoxSet")
        Jellyfin.fetchLibraryItems(libraryId, types, sortBy, sortOrder, unwatchedOnly, 0, 120)
    }

    onActiveFocusChanged: {
        if (activeFocus) {
            if (grid.count > 0) {
                if (grid.currentIndex < 0) grid.currentIndex = 0
                grid.forceActiveFocus()
            } else {
                filterRowFocus.forceActiveFocus()
            }
        }
    }

    Connections {
        target: Jellyfin
        function onLibraryItemsLoaded(parentId, loadedItems, total, startIndex) {
            if (parentId !== root.libraryId) return
            root.totalCount = total
            if (startIndex === 0) {
                var refreshing = (root.items.length > 0)
                var prevIdx = refreshing ? grid.currentIndex : 0
                var prevY = refreshing ? grid.contentY : 0
                root.items = loadedItems
                if (loadedItems.length > 0) {
                    Qt.callLater(function() {
                        grid.highlightMoveDuration = 0
                        var targetIdx = Math.max(0, Math.min(prevIdx, grid.count - 1))
                        grid.currentIndex = targetIdx
                        if (refreshing) {
                            grid.contentY = Math.max(0, Math.min(prevY, Math.max(0, grid.contentHeight - grid.height)))
                            grid.positionViewAtIndex(targetIdx, GridView.Contain)
                        }
                        grid.highlightMoveDuration = 65
                        if (root.visible && (root.activeFocus || filterRowFocus.activeFocus)) {
                            grid.forceActiveFocus()
                        }
                    })
                }
            } else {
                root.items = root.items.concat(loadedItems)
            }
        }
        function onLibraryChangedRemotely() {
            if (root.visible && root.libraryId !== "") root.reload()
        }
    }

    Column {
        anchors.fill: parent
        anchors.topMargin: Theme.px(108)
        anchors.leftMargin: Theme.px(48)
        anchors.rightMargin: Theme.px(48)
        spacing: Theme.px(20)

        FocusScope {
            id: filterRowFocus
            width: parent.width
            height: Theme.px(52)

            onActiveFocusChanged: {
                if (activeFocus) {
                    var btn = filterRep.itemAt(0)
                    if (btn) btn.forceActiveFocus()
                }
            }

            Row {
                anchors.fill: parent
                spacing: Theme.px(14)

                Text {
                    text: root.libraryName + " (" + root.totalCount + ")"
                    color: Theme.textPrimary
                    font.pixelSize: Theme.px(32)
                    font.bold: true
                    anchors.verticalCenter: parent.verticalCenter
                    rightPadding: Theme.px(20)
                }

                Repeater {
                    id: filterRep
                    model: [
                        { id: "unwatched", label: root.unwatchedOnly ? "Filter: Unwatched" : "Filter: All" },
                        { id: "sort", label: root.sortBy.indexOf("DateCreated") === 0 ? "Sort: Recently Added" : (root.sortBy.indexOf("SortName") === 0 ? "Sort: A–Z" : "Sort: Rating") },
                        { id: "refresh", label: "Scan / Refresh" }
                    ]

                    FocusScope {
                        id: fBtn
                        width: fText.implicitWidth + Theme.px(34)
                        height: Theme.px(46)
                        anchors.verticalCenter: parent.verticalCenter

                        function trigger() {
                            var keepIdx = index
                            if (modelData.id === "unwatched") {
                                root.unwatchedOnly = !root.unwatchedOnly
                                root.reload()
                                Qt.callLater(function() {
                                    var b = filterRep.itemAt(keepIdx)
                                    if (b) b.forceActiveFocus()
                                })
                            } else if (modelData.id === "sort") {
                                if (root.sortBy.indexOf("DateCreated") === 0) {
                                    root.sortBy = "SortName"; root.sortOrder = "Ascending"
                                } else if (root.sortBy === "SortName") {
                                    root.sortBy = "CommunityRating,SortName"; root.sortOrder = "Descending"
                                } else {
                                    root.sortBy = "DateCreated,SortName"; root.sortOrder = "Descending"
                                }
                                root.reload()
                                Qt.callLater(function() {
                                    var b = filterRep.itemAt(keepIdx)
                                    if (b) b.forceActiveFocus()
                                })
                            } else if (modelData.id === "refresh") {
                                Jellyfin.refreshLibrary()
                                root.reload()
                            }
                        }

                        Keys.onUpPressed: root.focusTopBar()
                        Keys.onDownPressed: {
                            if (grid.count > 0) {
                                if (grid.currentIndex < 0) grid.currentIndex = 0
                                grid.forceActiveFocus()
                            }
                        }
                        Keys.onLeftPressed: if (index > 0) filterRep.itemAt(index - 1).forceActiveFocus()
                        Keys.onRightPressed: if (index + 1 < filterRep.count) filterRep.itemAt(index + 1).forceActiveFocus()
                        Keys.onReturnPressed: trigger()
                        Keys.onEnterPressed: trigger()

                        Rectangle {
                            anchors.fill: parent
                            radius: Theme.px(23)
                            color: fBtn.activeFocus ? Theme.accentPrimary : Theme.bgElevated
                            border.color: fBtn.activeFocus ? Theme.accentFocusBorder : "transparent"
                            border.width: Theme.px(3)
                            Text {
                                id: fText
                                anchors.centerIn: parent
                                text: modelData.label
                                color: Theme.textPrimary
                                font.pixelSize: Theme.px(18)
                            }
                        }

                        MouseArea {
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onPositionChanged: if (!fBtn.activeFocus) fBtn.forceActiveFocus()
                            onClicked: { fBtn.forceActiveFocus(); fBtn.trigger() }
                        }
                    }
                }
            }
        }

        Item {
            width: parent.width
            height: root.height - Theme.px(188)

            GridView {
                id: grid
                focus: true
                readonly property int cellW: Theme.px(246)
                readonly property int columns: Math.max(1, Math.floor(parent.width / cellW))
                width: columns * cellW
                height: parent.height
                anchors.horizontalCenter: parent.horizontalCenter
                cellWidth: cellW
                cellHeight: Theme.px(410)
                clip: true
                cacheBuffer: Theme.px(1200)
                model: root.items
                highlightMoveDuration: 65
                preferredHighlightBegin: Theme.px(16)
                preferredHighlightEnd: Math.max(Theme.px(420), height - Theme.px(420))
                highlightRangeMode: GridView.ApplyRange

                Keys.onPressed: function(e) {
                    if (e.key === Qt.Key_Left || e.key === Qt.Key_Right || e.key === Qt.Key_Up || e.key === Qt.Key_Down) {
                        grid.highlightMoveDuration = e.isAutoRepeat ? 0 : 65
                    }
                    if (e.key === Qt.Key_Left) {
                        if (currentIndex > 0) currentIndex--
                        e.accepted = true
                    } else if (e.key === Qt.Key_Right) {
                        if (currentIndex + 1 < count) currentIndex++
                        e.accepted = true
                    } else if (e.key === Qt.Key_Up) {
                        if (currentIndex - columns >= 0) currentIndex -= columns
                        else if (!e.isAutoRepeat) filterRep.itemAt(0).forceActiveFocus()
                        e.accepted = true
                    } else if (e.key === Qt.Key_Down) {
                        if (currentIndex + columns < count) currentIndex += columns
                        e.accepted = true
                    }
                }
                Keys.onReleased: function(e) {
                    if (e.key === Qt.Key_Left || e.key === Qt.Key_Right || e.key === Qt.Key_Up || e.key === Qt.Key_Down) {
                        grid.highlightMoveDuration = 65
                    }
                }

                delegate: MediaCard {
                    itemData: modelData
                    onActivated: function(it) { root.openDetail(it) }
                    onContextRequested: function(it, caller) { root.openContextMenu(it, caller) }
                    onFocusedItem: function() { grid.currentIndex = index }
                }
            }
        }
    }
}
