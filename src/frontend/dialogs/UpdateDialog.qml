// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Equuleus Works

// Mandatory app update: shown when a newer release was found at startup. It only offers to update;
// after a failure the user may retry or go on with the old version until the next start.
import QtQuick 2.0


FocusScope {
    id: root

    readonly property var upd: api.update
    readonly property string st: upd.state

    property int textSize: vpx(18)
    property int titleTextSize: vpx(20)

    anchors.fill: parent
    focus: true

    function primary() {
        if (st === "available" || st === "error" || st === "installing")
            upd.start();
    }

    Keys.onPressed: (event) => {
        if (event.isAutoRepeat && !api.keys.isUp(event) && !api.keys.isDown(event))
            return;
        // every key is taken here, so nothing behind the dialog reacts
        event.accepted = true;
        if (api.keys.isAccept(event))
            primary();
        else if (api.keys.isCancel(event) && st === "error")
            upd.postpone();
        else if (api.keys.isUp(event))
            notesView.flick(0, vpx(800));
        else if (api.keys.isDown(event))
            notesView.flick(0, -vpx(800));
    }

    Rectangle {
        anchors.fill: parent
        color: "#000"
        opacity: 0.8
    }
    MouseArea { anchors.fill: parent }   // swallow clicks

    Column {
        id: dialogBox

        width: Math.min(parent.width * 0.9, parent.height * 1.1)
        anchors.centerIn: parent

        // title bar
        Rectangle {
            width: parent.width
            height: root.titleTextSize * 2.25
            color: "#333"

            Text {
                anchors {
                    verticalCenter: parent.verticalCenter
                    left: parent.left
                    leftMargin: root.titleTextSize * 0.75
                }
                text: (st === "downloading" ? qsTr("Downloading the update…")
                     : st === "installing" ? qsTr("Installing the update…")
                     : st === "restarting" ? qsTr("Restarting…")
                     : st === "error" ? qsTr("Update failed")
                     : qsTr("A new version is available")) + api.tr
                color: "#eee"
                font { bold: true; pixelSize: root.titleTextSize; family: globalFonts.sans }
            }
        }

        // text area
        Rectangle {
            width: parent.width
            height: contentColumn.height + 2 * root.textSize
            color: "#555"

            Column {
                id: contentColumn
                width: parent.width - 2 * root.textSize
                anchors.centerIn: parent
                spacing: root.textSize * 0.75

                Text {
                    width: parent.width
                    text: (qsTr("PoniaEmu %1 will be updated to %2.") + api.tr).arg(upd.currentVersion).arg(upd.latestVersion)
                    wrapMode: Text.WordWrap
                    color: "#eee"
                    font { pixelSize: root.textSize; family: globalFonts.sans }
                }

                // release notes ("What's new")
                Rectangle {
                    width: parent.width
                    height: Math.min(notesText.implicitHeight + root.textSize, root.height * 0.45)
                    visible: upd.notes.length > 0
                    color: "#444"
                    clip: true

                    Flickable {
                        id: notesView
                        anchors.fill: parent
                        anchors.margins: root.textSize * 0.5
                        contentHeight: notesText.implicitHeight
                        boundsBehavior: Flickable.StopAtBounds

                        Text {
                            id: notesText
                            width: notesView.width
                            text: upd.notes + api.tr   // in the language of the app; api.tr re-reads it when that changes
                            textFormat: Text.MarkdownText
                            wrapMode: Text.WordWrap
                            color: "#ddd"
                            font { pixelSize: root.textSize * 0.85; family: globalFonts.sans }
                        }
                    }
                }

                // download progress
                Rectangle {
                    width: parent.width
                    height: root.textSize * 0.6
                    visible: st === "downloading"
                    color: "#333"

                    Rectangle {
                        width: parent.width * Math.max(0, Math.min(1, upd.progress))
                        height: parent.height
                        color: "#4ae"
                    }
                }

                Text {
                    width: parent.width
                    visible: text.length > 0
                    text: st === "error" ? upd.errorText
                        : st === "installing" ? (qsTr("Confirm the installation on the screen that opened. If you closed it, press the button below to open it again.") + api.tr)
                        : ""
                    wrapMode: Text.WordWrap
                    color: st === "error" ? "#fbb" : "#eee"
                    font { pixelSize: root.textSize * 0.9; family: globalFonts.sans }
                }
            }
        }

        // buttons
        Row {
            width: parent.width
            visible: st === "available" || st === "error" || st === "installing"

            Rectangle {
                width: st === "error" ? parent.width / 2 : parent.width
                height: root.textSize * 2.25
                color: "#4ae"

                Text {
                    anchors.centerIn: parent
                    text: (st === "error" ? qsTr("Retry")
                         : st === "installing" ? qsTr("Open the installer again")
                         : qsTr("Update now")) + api.tr
                    color: "#fff"
                    font { pixelSize: root.textSize; family: globalFonts.sans; bold: true }
                }
                MouseArea { anchors.fill: parent; onClicked: root.primary() }
            }
            Rectangle {
                visible: st === "error"
                width: parent.width / 2
                height: root.textSize * 2.25
                color: "#666"

                Text {
                    anchors.centerIn: parent
                    text: qsTr("Later") + api.tr
                    color: "#eee"
                    font { pixelSize: root.textSize; family: globalFonts.sans }
                }
                MouseArea { anchors.fill: parent; onClicked: upd.postpone() }
            }
        }
    }
}
