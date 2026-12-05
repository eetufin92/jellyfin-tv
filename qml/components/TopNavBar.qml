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
    signal toggleWindowMode()
    signal closeAppRequested()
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

    // Right side: Desktop window/exit controls + live WebSocket status dot
    Row {
        anchors.right: parent.right
        anchors.rightMargin: Theme.px(48)
        anchors.verticalCenter: parent.verticalCenter
        spacing: Theme.px(14)

        Rectangle {
            visible: Qt.platform.os !== "android" && !LosslessScaling.useBorderlessWindow
            anchors.verticalCenter: parent.verticalCenter
            width: winModeTxt.implicitWidth + Theme.px(26)
            height: Theme.px(42)
            radius: Theme.px(21)
            color: winModeArea.containsMouse ? "#33ffffff" : "#18ffffff"
            border.color: winModeArea.containsMouse ? Theme.accentSecondary : "#33ffffff"
            border.width: 1

            Text {
                id: winModeTxt
                anchors.centerIn: parent
                text: AppConfig.windowMode === "windowed" ? "⛶ Fullscreen" : "🗗 Windowed"
                color: Theme.textPrimary
                font.pixelSize: Theme.px(16)
                font.weight: Font.Medium
            }

            MouseArea {
                id: winModeArea
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: root.toggleWindowMode()
            }
        }

        Rectangle {
            visible: Qt.platform.os !== "android"
            anchors.verticalCenter: parent.verticalCenter
            width: closeTxt.implicitWidth + Theme.px(26)
            height: Theme.px(42)
            radius: Theme.px(21)
            color: closeArea.containsMouse ? Theme.accentDanger : "#18ffffff"
            border.color: closeArea.containsMouse ? Theme.accentFocusBorder : "#44f87171"
            border.width: 1

            Text {
                id: closeTxt
                anchors.centerIn: parent
                text: "✕ Close"
                color: Theme.textPrimary
                font.pixelSize: Theme.px(16)
                font.bold: true
            }

            MouseArea {
                id: closeArea
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: root.closeAppRequested()
            }
        }

        Row {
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
}
