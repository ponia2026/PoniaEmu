// Pegasus Frontend
// Copyright (C) 2017-2018  Mátyás Mustoha
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program. If not, see <http://www.gnu.org/licenses/>.


import "qrc:/qmlutils" as PegasusUtils
import QtQuick 2.8
import QtQuick.Window 2.2


Window {
    id: appWindow
    visible: true
    width: 1280
    height: 720
    title: "PoniaEmu"
    color: "#000"

    visibility: Internal.settings.fullscreen
                ? Window.FullScreen : Window.AutomaticVisibility

    onClosing: {
        theme.source = "";
        Internal.system.quit();
    }

    // A game that could not start, or the player stopped with a problem: api.launchError holds the words for the person playing.
    // A theme that sets `handlesLaunchError: true` shows it in its own style and calls api.clearLaunchError(); any other theme
    // gets this plain dialog.
    function presentLaunchError() {
        if (api.launchError === "")
            return;
        if (theme.item && theme.item.handlesLaunchError === true)
            return;
        if (!theme.item)
            return;   // the theme is not up yet: its onLoaded asks again
        genericMessage.setSource("dialogs/GenericOkDialog.qml",
            { "title": qsTr("Error"), "message": api.launchError });
        genericMessage.focus = true;
        api.clearLaunchError();
    }

    FontLoader { id: sansFont; source: "/fonts/Roboto-Regular.ttf" }
    FontLoader { id: sansBoldFont; source: "/fonts/Roboto-Bold.ttf" }
    FontLoader { id: monoFont; source: "/fonts/RobotoMono-Regular.ttf" }
    FontLoader { id: condensedFont; source: "/fonts/RobotoCondensed-Regular.ttf" }
    FontLoader { id: condensedBoldFont; source: "/fonts/RobotoCondensed-Bold.ttf" }


    // a globally avalable utility object
    QtObject {
        id: global

        readonly property real winScale: Math.min(width / 1280.0, height / 720.0)

        property QtObject fonts: QtObject {
            readonly property string sans: sansFont.name
            readonly property string sansBold: sansBoldFont.name
            readonly property string condensed: condensedFont.name
            readonly property string condensedBold: condensedBoldFont.name
            readonly property string mono: monoFont.name
        }
    }


    // legacy global objects
    QtObject {
        id: globalFonts
        readonly property string sans: global.fonts.sans
        readonly property string condensed: global.fonts.condensed
    }
    function vpx(value) {
        return global.winScale * value;
    }


    // the main content
    FocusScope {
        id: content
        anchors.fill: parent
        enabled: focus

        Loader {
            id: theme
            anchors.fill: parent

            focus: true
            enabled: focus

            readonly property url apiThemePath: Internal.settings.themes.currentQmlPath
            // The theme that is up, if any (not a message page). It stays loaded while the game list is reloaded: the
            // splash covers it and the new list replaces the old one when the scan is done. Unloading it would destroy
            // its media players, which hangs on Android (Qt 6.4), and would also close the menu the reload came from.
            property url shownTheme: ""

            function getThemeFile() {
                if (Internal.scanner.running)
                    return shownTheme;   // empty at the first scan: nothing to keep yet
                if (api.collections.count === 0)
                    return "messages/NoGamesError.qml";

                return apiThemePath;
            }
            onApiThemePathChanged: source = Qt.binding(getThemeFile)

            Keys.onPressed: (event) => {
                if (api.keys.isCancel(event) || api.keys.isMenu(event)
                        || (api.collections.count === 0 && api.keys.isRight(event))) {   // no games: Right opens the menu too
                    event.accepted = true;
                    mainMenu.focus = true;
                }

                if (event.key === Qt.Key_F5) {
                    event.accepted = true;

                    shownTheme = "";
                    theme.source = "";
                    Internal.meta.clearQMLCache();
                    theme.source = Qt.binding(getThemeFile);
                }
            }

            source: getThemeFile()
            asynchronous: true
            onStatusChanged: {
                if (status == Loader.Error)
                    source = "messages/ThemeError.qml";
            }
            onSourceChanged: shownTheme = (String(source) === String(apiThemePath)) ? source : ""
            onLoaded: { item.focus = focus; appWindow.presentLaunchError(); }
            onFocusChanged: if (item) item.focus = focus
        }

        Loader {
            id: mainMenu
            anchors.fill: parent

            source: "MenuLayer.qml"
            asynchronous: true

            onLoaded: item.focus = focus
            onFocusChanged: if (item) item.focus = focus
            enabled: focus
        }
        Connections {
            target: mainMenu.item

            function onClose() { theme.focus = true; }

            function onRequestShutdown() {
                powerDialog.source = "dialogs/ShutdownDialog.qml"
                powerDialog.focus = true;
            }
            function onRequestSuspend() {
                Internal.system.suspend()
            }                        
            function onRequestReboot() {
                powerDialog.source = "dialogs/RebootDialog.qml"
                powerDialog.focus = true;
            }
            function onRequestQuit() {
                theme.source = "";
                Internal.system.quit();
            }
        }
        PegasusUtils.HorizontalSwipeArea {
            id: menuSwipe

            width: vpx(40)
            height: parent.height
            anchors.right: parent.right

            onSwipeLeft: {
                if (!mainMenu.focus)
                    mainMenu.focus = true;
            }
        }
    }


    Loader {
        id: powerDialog
        anchors.fill: parent
    }
    Connections {
        target: powerDialog.item
        function onCancel() { content.focus = true; }
    }


    Loader {
        id: multifileSelector
        anchors.fill: parent
    }
    Connections {
        target: multifileSelector.item
        function onCancel() { content.focus = true; }
    }


    Loader {
        id: genericMessage
        anchors.fill: parent
    }
    Connections {
        target: genericMessage.item
        function onClose() { content.focus = true; }
    }


    Connections {
        target: api
        function onEventSelectGameFile(game) {
            multifileSelector.setSource("dialogs/MultifileSelector.qml", {"game": game})
            multifileSelector.focus = true;
        }
    }
    Connections {
        target: api
        function onLaunchErrorChanged() { appWindow.presentLaunchError(); }
    }
    Connections {
        target: Internal.scanner
        function onRunningChanged() {
            if (Internal.scanner.running)
                splashScreen.focus = true;
        }
    }


    SplashLayer {
        id: splashScreen
        focus: true
        enabled: false
        // no splash when the frontend comes back after a game (it was rebuilt, not started): the theme just appears
        visible: focus && !(typeof PoniaAfterGame !== "undefined" && PoniaAfterGame)

        readonly property bool dataLoading: Internal.scanner.running
        readonly property bool skinLoading: theme.status === Loader.Null || theme.status === Loader.Loading

        showDataProgressText: dataLoading
        progress: Internal.scanner.progress
        stage: Internal.scanner.stage

        function hideMaybe() {
            if (focus && !dataLoading && !skinLoading) {
                if (updateDialog.active)
                    updateDialog.focus = true;
                else
                    content.focus = true;
                Internal.scanner.reset();
            }
        }

        onSkinLoadingChanged: hideMaybe()
        onDataLoadingChanged: hideMaybe()
    }


    // Mandatory app update (found by the startup check): on top of everything, holds the focus until it is done
    Loader {
        id: updateDialog
        anchors.fill: parent
        z: 100

        active: api.update.required
        source: "dialogs/UpdateDialog.qml"

        onActiveChanged: {
            if (active)
                focus = true;
            else if (Internal.scanner.running)
                splashScreen.focus = true;
            else {
                content.focus = true;
                Internal.scanner.reset();
            }
        }
        onLoaded: item.focus = focus
        onFocusChanged: if (item) item.focus = focus
    }
    Connections {
        target: api.update
        function onRestartRequested() {
            theme.source = "";
            Internal.system.quit();
        }
    }
}
