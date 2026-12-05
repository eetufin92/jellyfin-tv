import QtQuick
import QtQuick.Window
import JellyfinTV 1.0
import "components"
import "views"

Window {
    id: win
    width: 2560
    height: 1440
    visible: true
    flags: LosslessScaling.useBorderlessWindow ? (Qt.Window | Qt.FramelessWindowHint) : Qt.Window
    visibility: Qt.platform.os === "android" ? Window.FullScreen : (LosslessScaling.useBorderlessWindow ? Window.Maximized : Window.FullScreen)
    color: Theme.bgBase
    title: "jellyfin-tv"

    onClosing: function(close) {
        if (Qt.platform.os === "android"
                && (contextMenu.opened || (currentRoute !== "home" && currentRoute !== "login"))) {
            close.accepted = false
            goBack()
        }
    }

    function updateScale() {
        Theme.baseScale = Math.max(0.5, height / 1440.0)
        Theme.userScale = AppConfig.uiScaleMultiplier
    }

    // Keep UI cleanly scaled whether Sway switches DP-1 to 1080p, 1440p, or 4K
    onHeightChanged: updateScale()
    Component.onCompleted: {
        updateScale()
        Qt.callLater(focusCurrentView)
    }
    onActiveChanged: {
        if (active) Qt.callLater(focusCurrentView)
    }

    property string currentRoute: AppConfig.isAuthenticated ? "home" : "login"
    property var routeStack: []
    property var detailHistory: []

    function navigateTo(route) {
        if (currentRoute !== route && currentRoute !== "player" && currentRoute !== "login") {
            routeStack.push(currentRoute)
        }
        if (route !== "detail" && route !== "player") {
            detailHistory = []
        }
        currentRoute = route
        focusCurrentView()
    }

    function openDetail(item) {
        if (currentRoute === "detail" && detailView.item && detailView.item.id && detailView.item.id !== item.id) {
            detailHistory.push(detailView.item)
        }
        detailView.openItem(item)
        navigateTo("detail")
    }

    function goBack() {
        if (contextMenu.opened) {
            contextMenu.closeMenu()
            return
        }
        if (currentRoute === "player") {
            Playback.stop()
            return
        }
        if (currentRoute === "detail" && detailHistory.length > 0) {
            var prevItem = detailHistory.pop()
            detailView.openItem(prevItem)
            focusCurrentView()
            return
        }
        if (routeStack.length > 0) {
            currentRoute = routeStack.pop()
            focusCurrentView()
        } else if (currentRoute !== "home" && AppConfig.isAuthenticated) {
            currentRoute = "home"
            topNav.activeTab = "home"
            focusCurrentView()
        }
    }

    function focusCurrentView() {
        if (contextMenu.opened) { contextMenu.forceActiveFocus(); return }
        if (currentRoute === "login") loginView.forceActiveFocus()
        else if (currentRoute === "home") homeView.forceActiveFocus()
        else if (currentRoute === "library") libraryView.forceActiveFocus()
        else if (currentRoute === "search") searchView.forceActiveFocus()
        else if (currentRoute === "detail") detailView.forceActiveFocus()
        else if (currentRoute === "player") playerView.forceActiveFocus()
        else if (currentRoute === "settings") settingsView.forceActiveFocus()
    }

    Connections {
        target: AppConfig
        function onConfigChanged() {
            win.updateScale()
            if (!AppConfig.isAuthenticated && win.currentRoute !== "login") {
                win.routeStack = []
                win.currentRoute = "login"
                win.focusCurrentView()
            }
        }
    }

    Connections {
        target: Jellyfin
        function onLoginSucceeded() {
            win.routeStack = []
            topNav.activeTab = "home"
            win.currentRoute = "home"
            win.focusCurrentView()
        }
        function onToastRequested(msg) { toast.show(msg) }
    }

    Connections {
        target: Playback
        function onPlayerOpened() {
            if (win.currentRoute !== "player") {
                win.routeStack.push(win.currentRoute)
                win.currentRoute = "player"
                win.focusCurrentView()
            }
        }
        function onPlayerClosed() {
            if (win.currentRoute === "player") {
                win.currentRoute = win.routeStack.length > 0 ? win.routeStack.pop() : "home"
                win.focusCurrentView()
            }
        }
        function onToastMessage(msg) { toast.show(msg) }
    }

    FocusScope {
        id: rootScope
        anchors.fill: parent
        focus: true

        Keys.onPressed: function(e) {
            if (e.key === Qt.Key_Up || e.key === Qt.Key_Down || e.key === Qt.Key_Left || e.key === Qt.Key_Right
                || e.key === Qt.Key_Return || e.key === Qt.Key_Enter) {
                win.focusCurrentView()
                e.accepted = true
            } else if (e.key === Qt.Key_Back || e.key === Qt.Key_Escape) {
                win.goBack()
                e.accepted = true
            }
        }

        LoginView {
            id: loginView
            anchors.fill: parent
            visible: win.currentRoute === "login"
            focus: visible
        }

        HomeView {
            id: homeView
            anchors.fill: parent
            visible: win.currentRoute === "home"
            focus: visible
            onOpenDetail: function(it) { win.openDetail(it) }
            onOpenContextMenu: function(it, caller) { contextMenu.openFor(it, caller) }
            onFocusTopBar: topNav.forceActiveFocus()
            Keys.onBackPressed: win.goBack()
            Keys.onEscapePressed: win.goBack()
        }

        LibraryView {
            id: libraryView
            anchors.fill: parent
            visible: win.currentRoute === "library"
            focus: visible
            onOpenDetail: function(it) { win.openDetail(it) }
            onOpenContextMenu: function(it, caller) { contextMenu.openFor(it, caller) }
            onFocusTopBar: topNav.forceActiveFocus()
            Keys.onBackPressed: win.goBack()
            Keys.onEscapePressed: win.goBack()
        }

        SearchView {
            id: searchView
            anchors.fill: parent
            visible: win.currentRoute === "search"
            focus: visible
            onOpenDetail: function(it) { win.openDetail(it) }
            onOpenContextMenu: function(it, caller) { contextMenu.openFor(it, caller) }
            onFocusTopBar: topNav.forceActiveFocus()
            Keys.onBackPressed: win.goBack()
            Keys.onEscapePressed: win.goBack()
        }

        DetailView {
            id: detailView
            anchors.fill: parent
            visible: win.currentRoute === "detail"
            focus: visible
            onRequestBack: win.goBack()
            onOpenContextMenu: function(it, caller) { contextMenu.openFor(it, caller) }
        }

        SettingsView {
            id: settingsView
            anchors.fill: parent
            visible: win.currentRoute === "settings"
            focus: visible
            onFocusTopBar: topNav.forceActiveFocus()
            Keys.onBackPressed: win.goBack()
            Keys.onEscapePressed: win.goBack()
        }

        PlayerView {
            id: playerView
            anchors.fill: parent
            visible: win.currentRoute === "player"
            focus: visible
        }

        TopNavBar {
            id: topNav
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            visible: win.currentRoute !== "login" && win.currentRoute !== "player" && win.currentRoute !== "detail"
            libraries: Jellyfin.views
            busy: Jellyfin.busy
            wsConnected: Jellyfin.wsConnected

            onSelectHome: {
                activeTab = "home"
                win.routeStack = []
                win.currentRoute = "home"
                win.focusCurrentView()
            }
            onSelectLibrary: function(lib) {
                activeTab = "lib:" + lib.id
                libraryView.loadLibrary(lib)
                win.navigateTo("library")
            }
            onSelectSearch: {
                activeTab = "search"
                win.navigateTo("search")
            }
            onTriggerRefresh: Jellyfin.refreshLibrary()
            onSelectSettings: {
                activeTab = "settings"
                win.navigateTo("settings")
            }
            onNavigateDown: win.focusCurrentView()
        }

        ItemContextMenu {
            id: contextMenu
            onPlayItemRequested: function(it, startSec) { Playback.playItem(it.id, startSec, "") }
            onOpenDetailRequested: function(it) { win.openDetail(it) }
        }

        ToastBanner {
            id: toast
        }
    }
}
