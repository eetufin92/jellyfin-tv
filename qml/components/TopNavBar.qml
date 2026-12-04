import QtQuick
import JellyfinTV 1.0

FocusScope {
    id: root
    property string activeTab: "home"
    property var libraries: []
    property bool busy: false
    property bool wsConnected: false

    signal selectHome()
    signal selectLibrary(var lib)
    signal selectSearch()
    signal triggerRefresh()
    signal selectSettings()
    signal navigateDown()

    width: parent ? parent.width : Theme.px(1920)
    height: Theme.px(92)

    onActiveFocusChanged: {
        if (activeFocus) {
            navRow.currentIndex = Math.max(0, navRow.currentIndex)
            var item = navRepeater.itemAt(navRow.currentIndex)
            if (item) item.forceActiveFocus()
        }
    }

    property var navItems: {
        var list = [{ key: "home", label: "Home", kind: "home" }]
        if (libraries) {
            for (var i = 0; i < libraries.length; ++i) {
                var l = libraries[i]
                var ct = (l.collectionType || "").toLowerCase()
                if (ct === "movies" || ct === "tvshows" || ct === "boxsets" || ct === "") {
                    list.push({ key: "lib:" + l.id, label: l.name, kind: "lib", lib: l })
                }
            }
        }
        list.push({ key: "search", label: "Search", kind: "search" })
        list.push({ key: "refresh", label: busy ? "Syncing…" : "Refresh", kind: "refresh" })
        list.push({ key: "settings", label: "Settings", kind: "settings" })
        return list
    }

    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#ee0b0d13" }
            GradientStop { position: 1.0; color: "#000b0d13" }
        }
    }

    Row {
        id: navRow
        anchors.left: parent.left
        anchors.leftMargin: Theme.px(48)
        anchors.verticalCenter: parent.verticalCenter
        spacing: Theme.px(16)
        property int currentIndex: 0

        Text {
            text: "JELLYFIN"
            color: Theme.accentSecondary
            font.pixelSize: Theme.px(26)
            font.bold: true
            font.letterSpacing: Theme.px(2)
            anchors.verticalCenter: parent.verticalCenter
            rightPadding: Theme.px(20)
        }

        Repeater {
            id: navRepeater
            model: root.navItems

            FocusScope {
                id: btn
                width: btnText.implicitWidth + Theme.px(38)
                height: Theme.px(52)
                anchors.verticalCenter: parent.verticalCenter

                readonly property bool selected: root.activeTab === modelData.key

                onActiveFocusChanged: {
                    if (activeFocus) navRow.currentIndex = index
                }

                function trigger() {
                    if (modelData.kind === "home") root.selectHome()
                    else if (modelData.kind === "lib") root.selectLibrary(modelData.lib)
                    else if (modelData.kind === "search") root.selectSearch()
                    else if (modelData.kind === "refresh") root.triggerRefresh()
                    else if (modelData.kind === "settings") root.selectSettings()
                }

                Keys.onReturnPressed: trigger()
                Keys.onEnterPressed: trigger()
                Keys.onSpacePressed: trigger()
                Keys.onDownPressed: root.navigateDown()
                Keys.onLeftPressed: {
                    if (index > 0) {
                        var prev = navRepeater.itemAt(index - 1)
                        if (prev) prev.forceActiveFocus()
                    }
                }
                Keys.onRightPressed: {
                    if (index + 1 < navRepeater.count) {
                        var nxt = navRepeater.itemAt(index + 1)
                        if (nxt) nxt.forceActiveFocus()
                    }
                }

                Rectangle {
                    anchors.fill: parent
                    radius: Theme.px(26)
                    color: btn.activeFocus ? Theme.accentPrimary : (btn.selected ? "#33ffffff" : "#14ffffff")
                    border.color: btn.activeFocus ? Theme.accentFocusBorder : "transparent"
                    border.width: Theme.px(3)

                    Text {
                        id: btnText
                        anchors.centerIn: parent
                        text: modelData.label
                        color: btn.activeFocus || btn.selected ? Theme.textPrimary : Theme.textSecondary
                        font.pixelSize: Theme.px(20)
                        font.weight: (btn.activeFocus || btn.selected) ? Font.DemiBold : Font.Normal
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onPositionChanged: if (!btn.activeFocus) btn.forceActiveFocus()
                    onClicked: {
                        btn.forceActiveFocus()
                        btn.trigger()
                    }
                }
            }
        }
    }

    // Subtle live WebSocket status dot on far right
    Row {
        anchors.right: parent.right
        anchors.rightMargin: Theme.px(48)
        anchors.verticalCenter: parent.verticalCenter
        spacing: Theme.px(10)

        Rectangle {
            width: Theme.px(10)
            height: Theme.px(10)
            radius: Theme.px(5)
            anchors.verticalCenter: parent.verticalCenter
            color: root.wsConnected ? Theme.accentSuccess : Theme.accentWarning
        }
        Text {
            text: root.wsConnected ? "Live" : "Offline"
            color: Theme.textMuted
            font.pixelSize: Theme.px(16)
            anchors.verticalCenter: parent.verticalCenter
        }
    }
}
