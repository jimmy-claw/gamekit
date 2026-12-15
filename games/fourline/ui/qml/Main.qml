// Fourline — turn-based Connect Four for two players over Logos Delivery.
//
// The view is thin: it asks fourline_core for `state` on a timer and draws it, and sends create /
// join / start / move / leave / setName. Everything that decides anything (rooms, signatures,
// turn order, the board) lives in the core. Every call is async; no blocking calls in QML.

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root
    width: 1120
    height: 760
    focus: true

    // ── colours (no design-system dependency: this view also renders under the plain harness)
    readonly property color cBg: "#141416"
    readonly property color cSurface: "#1c1c20"
    readonly property color cRaised: "#26262c"
    readonly property color cText: "#ececf1"
    readonly property color cSub: "#a8a8b3"
    readonly property color cFaint: "#74747f"
    readonly property color cLine: "#2e2e36"
    readonly property color cAccent: "#ff7a3d"
    readonly property color cOk: "#5fbf7f"
    readonly property color cBad: "#ef6f6c"
    readonly property color cBoard: "#1d2b4a"
    readonly property color cHole: "#0d1118"
    readonly property color cP0: "#e8504a"   // creator: 'o'
    readonly property color cP1: "#f2c94c"   // joiner: 'x'

    // ── core bridge
    readonly property string coreName: "fourline_core"
    function _deliver(cb, raw) {
        if (cb) { try { cb(raw === undefined || raw === null ? "" : raw) } catch (e) { console.log("fourline view: " + e) } }
    }
    function callVia(method, args, cb) {
        if (typeof logos === "undefined" || logos === null || typeof logos.callModuleAsync !== "function") {
            Qt.callLater(function () { root._deliver(cb, "") }); return
        }
        try {
            logos.callModuleAsync(root.coreName, method, args || [], function (res) { root._deliver(cb, res) }, 30000)
        } catch (e) { Qt.callLater(function () { root._deliver(cb, "") }) }
    }
    function parse(raw) {
        var v = raw
        for (var i = 0; i < 3 && typeof v === "string"; i++) {
            var s = v.trim(); if (s === "") return null
            try { v = JSON.parse(s) } catch (e) { return null }
        }
        return (v && typeof v === "object") ? v : null
    }

    // ── state
    property var st: ({ open: false })
    property bool busy: false
    property string note: ""            // local error / confirmation line
    property string joinCode: ""
    property string nameInput: ""
    property bool nameLoaded: false
    property int hoverCol: -1
    readonly property bool inRoom: !!(root.st && root.st.open)
    readonly property bool started: !!(root.st && root.st.started)

    function refresh() {
        callVia("state", [], function (raw) {
            var v = root.parse(raw)
            if (!v) return
            if (v.ok === false) return
            if (root.started !== !!v.started) root.hoverCol = -1
            root.st = v
            if (!root.nameLoaded && v.name) { root.nameInput = v.name; root.nameLoaded = true }
        })
    }
    Timer { interval: 450; repeat: true; running: true; triggeredOnStart: true; onTriggered: root.refresh() }

    function act(method, args) {
        if (root.busy) return
        root.busy = true; root.note = ""
        callVia(method, args, function (raw) {
            root.busy = false
            var v = root.parse(raw)
            if (!v) { root.note = "fourline_core did not answer."; return }
            if (v.ok === false) { root.note = v.error || "that did not work"; return }
            if (v.open !== undefined && v.pub !== undefined) root.st = v
            else if (v.name !== undefined) { root.nameInput = v.name; root.nameLoaded = true; root.note = "Name saved." }
            root.refresh()
        })
    }

    function splitCode(code) {
        if (!code) return ""
        if (code.length === 8) return code.substring(0, 4) + "-" + code.substring(4)
        return code
    }
    function playerName(i) {
        var ps = (root.st && root.st.players) || []
        for (var k = 0; k < ps.length; k++) if (k === i) return ps[k].name || ("player " + (k + 1))
        return i === 0 ? "creator" : "opponent"
    }

    Rectangle { anchors.fill: parent; color: root.cBg }

    // ── header
    Rectangle {
        id: header
        anchors { left: parent.left; right: parent.right; top: parent.top; topMargin: 0 }
        height: 66
        color: root.cSurface
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: root.cLine }
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 24; anchors.rightMargin: 24
            spacing: 12
            Label { text: "Fourline"; color: root.cText; font.pixelSize: 24; font.bold: true }
            Label { text: "turn-based Connect Four · two players over Logos Delivery"; color: root.cSub; font.pixelSize: 13 }
            Item { Layout.fillWidth: true }
            // delivery light
            Rectangle {
                width: 10; height: 10; radius: 5
                color: {
                    var n = root.st && root.st.net ? root.st.net : null
                    if (root.st && root.st.status === "online") return root.cOk
                    if (n && n.light === "red") return root.cBad
                    return root.cAccent
                }
            }
            Label {
                text: {
                    var s = root.st ? root.st.status || "" : ""
                    if (s === "online") return "Delivery online"
                    if (s === "idle" || s === "") return "no room"
                    return s
                }
                color: root.cSub; font.pixelSize: 12
            }
        }
    }

    // ── lobby (no room yet)
    Item {
        anchors { left: parent.left; right: parent.right; top: header.bottom; bottom: parent.bottom }
        visible: !root.inRoom

        ColumnLayout {
            anchors.centerIn: parent
            width: 480
            spacing: 14

            Label { text: "Play a friend"; color: root.cText; font.pixelSize: 26; font.bold: true }
            Label {
                text: "One player creates a room and shares the code; the other joins with it. Moves are signed and travel over Logos Delivery — a game can take minutes or days."
                color: root.cSub; font.pixelSize: 13; wrapMode: Text.WordWrap; Layout.fillWidth: true
            }

            Rectangle { height: 1; Layout.fillWidth: true; color: root.cLine; Layout.topMargin: 6 }

            RowLayout {
                spacing: 10
                Label { text: "Your name"; color: root.cSub; font.pixelSize: 13; Layout.preferredWidth: 90 }
                TextField {
                    id: nameField
                    Layout.fillWidth: true
                    text: root.nameInput
                    maximumLength: 24
                    placeholderText: "a nickname"
                    onTextEdited: root.nameInput = text
                }
                Button {
                    text: "Save"
                    enabled: root.nameInput.trim() !== "" && !root.busy
                    onClicked: root.act("setName", [root.nameInput.trim()])
                }
            }

            Rectangle { height: 1; Layout.fillWidth: true; color: root.cLine; Layout.topMargin: 6 }

            Button {
                text: "Create a room"
                enabled: !root.busy
                Layout.preferredHeight: 44; Layout.fillWidth: true
                onClicked: root.act("create", [])
            }

            RowLayout {
                spacing: 10
                TextField {
                    id: codeField
                    Layout.fillWidth: true
                    text: root.joinCode
                    maximumLength: 12
                    placeholderText: "ROOM CODE"
                    font.pixelSize: 18; font.letterSpacing: 2
                    onTextEdited: { root.joinCode = text.toUpperCase().replace(/[^A-HJ-NP-Z2-9]/g, ""); text = root.joinCode }
                }
                Button {
                    text: "Join room"
                    enabled: root.joinCode.length >= 6 && !root.busy
                    Layout.preferredHeight: 44
                    onClicked: root.act("join", [root.joinCode])
                }
            }

            // Open tables: creators waiting who announced their room on the shared tables topic
            ColumnLayout {
                visible: ((root.st && root.st.tables) || []).length > 0
                Layout.fillWidth: true
                spacing: 6
                Rectangle { height: 1; Layout.fillWidth: true; color: root.cLine; Layout.topMargin: 4 }
                Label { text: "OPEN TABLES"; color: root.cFaint; font.pixelSize: 11; font.letterSpacing: 1 }
                Repeater {
                    model: (root.st && root.st.tables) || []
                    delegate: Rectangle {
                        Layout.fillWidth: true
                        height: 40; radius: 8
                        color: root.cSurface; border.color: root.cLine; border.width: 1
                        RowLayout {
                            anchors.fill: parent; anchors.leftMargin: 12; anchors.rightMargin: 8
                            spacing: 8
                            Label {
                                text: (modelData.name || "player") + "  ·  " + root.splitCode(modelData.room)
                                color: root.cText; font.pixelSize: 13; Layout.fillWidth: true
                            }
                            Button {
                                text: "Join"
                                enabled: !root.busy
                                Layout.preferredHeight: 30
                                onClicked: root.act("join", [modelData.room])
                            }
                        }
                    }
                }
            }

            Label {
                visible: root.note !== ""
                text: root.note; color: root.cAccent; font.pixelSize: 13; wrapMode: Text.WordWrap; Layout.fillWidth: true
            }
            Label {
                visible: !!(root.st && root.st.pub)
                text: root.st && root.st.pub ? ("your key: " + root.st.pub.substring(0, 16) + "…") : ""
                color: root.cFaint; font.pixelSize: 11
            }
        }
    }

    // ── room
    Item {
        anchors { left: parent.left; right: parent.right; top: header.bottom; bottom: parent.bottom }
        visible: root.inRoom

        RowLayout {
            anchors.fill: parent
            anchors.margins: 24
            spacing: 24

            // Board / waiting area
            Item {
                Layout.fillWidth: true; Layout.fillHeight: true
                Layout.minimumWidth: 400

                // Waiting (not started yet)
                ColumnLayout {
                    anchors.centerIn: parent
                    visible: !root.started
                    spacing: 12
                    Label {
                        text: root.st && root.st.you === 0 ? "Waiting for an opponent" : "Waiting for the creator"
                        color: root.cText; font.pixelSize: 22; font.bold: true
                    }
                    Label {
                        text: root.st && root.st.you === 0
                            ? "Share this room code — they type it into Join room:"
                            : ("Waiting for " + (root.st ? (root.st.creatorName || "the creator") : "the creator") + " to start the game…")
                        color: root.cSub; font.pixelSize: 13
                    }
                    Label {
                        text: root.splitCode(root.st ? root.st.room : "")
                        color: root.cAccent; font.pixelSize: 44; font.bold: true; font.letterSpacing: 4
                    }
                    // creator picks an opponent from the joiners
                    ColumnLayout {
                        visible: root.st && root.st.you === 0
                        spacing: 8
                        Label {
                            visible: {
                                var js = (root.st && root.st.joiners) || []
                                return js.length === 0
                            }
                            text: "Nobody has joined yet."
                            color: root.cFaint; font.pixelSize: 13
                        }
                        Repeater {
                            model: (root.st && root.st.joiners) || []
                            delegate: Button {
                                text: "Start vs " + (modelData.name || modelData.pub.substring(0, 8))
                                enabled: !root.busy
                                onClicked: root.act("start", [modelData.pub])
                            }
                        }
                    }
                }

                // The board
                Item {
                    anchors.centerIn: parent
                    visible: root.started
                    width: board.width; height: board.height

                    Canvas {
                        id: board
                        width: 7 * 74
                        height: 6 * 74
                        property string boardText: root.st ? (root.st.board || "") : ""
                        property int hoverCol: root.hoverCol
                        // these change on every new move / win, and the canvas redraws on change
                        property string winKey: JSON.stringify((root.st && root.st.winning) || [])
                        property string lastKey: JSON.stringify((root.st && root.st.lastMove) || null)
                        onBoardTextChanged: requestPaint()
                        onHoverColChanged: requestPaint()
                        onWinKeyChanged: requestPaint()
                        onLastKeyChanged: requestPaint()
                        onPaint: {
                            var ctx = getContext("2d")
                            ctx.clearRect(0, 0, width, height)
                            // board slab
                            ctx.fillStyle = root.cBoard
                            ctx.beginPath()
                            var r = 16
                            ctx.moveTo(r, 0); ctx.lineTo(width - r, 0); ctx.quadraticCurveTo(width, 0, width, r)
                            ctx.lineTo(width, height - r); ctx.quadraticCurveTo(width, height, width - r, height)
                            ctx.lineTo(r, height); ctx.quadraticCurveTo(0, height, 0, height - r)
                            ctx.lineTo(0, r); ctx.quadraticCurveTo(0, 0, r, 0); ctx.closePath(); ctx.fill()
                            var cell = width / 7
                            var rows = (board.boardText || "").split("\n")
                            // hover highlight for the column the mouse is over
                            if (board.hoverCol >= 0 && board.hoverCol < 7) {
                                ctx.fillStyle = "rgba(255,255,255,0.06)"
                                ctx.fillRect(board.hoverCol * cell, 0, cell, height)
                            }
                            for (var rr = 0; rr < 6; rr++) {
                                var line = rows[rr] || "......."
                                for (var c = 0; c < 7; c++) {
                                    var ch = line.charAt(c)
                                    var cx = c * cell + cell / 2
                                    var cy = rr * cell + cell / 2
                                    var rad = cell / 2 - 5
                                    ctx.beginPath(); ctx.arc(cx, cy, rad, 0, 2 * Math.PI)
                                    ctx.fillStyle = ch === "o" ? root.cP0 : (ch === "x" ? root.cP1 : root.cHole)
                                    ctx.fill()
                                    // rim
                                    ctx.lineWidth = 2
                                    ctx.strokeStyle = "rgba(255,255,255,0.10)"
                                    ctx.stroke()
                                }
                            }
                            // the last move: a thin white ring on the disc that just landed
                            var lm = root.st ? root.st.lastMove : null
                            if (lm && lm.row >= 0 && lm.col >= 0) {
                                var lr = 5 - lm.row
                                var lx = lm.col * cell + cell / 2
                                var ly = lr * cell + cell / 2
                                ctx.beginPath(); ctx.arc(lx, ly, cell / 2 - 9, 0, 2 * Math.PI)
                                ctx.lineWidth = 3; ctx.strokeStyle = "rgba(255,255,255,0.75)"; ctx.stroke()
                            }
                            // the winning line: a bright green ring around the four (or more) discs
                            var win = (root.st && root.st.winning) || []
                            for (var wi = 0; wi < win.length; wi++) {
                                var wr = 5 - win[wi][0]
                                var wc = win[wi][1]
                                var wx = wc * cell + cell / 2
                                var wy = wr * cell + cell / 2
                                ctx.beginPath(); ctx.arc(wx, wy, cell / 2 - 7, 0, 2 * Math.PI)
                                ctx.lineWidth = 4; ctx.strokeStyle = root.cOk; ctx.stroke()
                            }
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        hoverEnabled: true
                        enabled: root.started && root.st && root.st.myTurn && !root.st.over && !root.busy
                        onPositionChanged: function (mouse) { root.hoverCol = Math.floor(mouse.x / (width / 7)) }
                        onExited: root.hoverCol = -1
                        onClicked: function (mouse) {
                            if (!root.st || !root.st.myTurn || root.st.over || root.busy) return
                            var col = Math.floor(mouse.x / (width / 7))
                            if (col >= 0 && col < 7) root.act("move", ["" + col])
                        }
                    }
                }
            }

            // Side panel
            ColumnLayout {
                id: sideCol
                // A Layout inside a Layout fills by default — say no explicitly or it takes the row.
                Layout.fillWidth: false
                Layout.preferredWidth: 300
                Layout.minimumWidth: 300
                Layout.maximumWidth: 300
                Layout.fillHeight: true
                spacing: 12

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: roomCol.height + 28
                    radius: 10; color: root.cSurface; border.color: root.cLine; border.width: 1
                    ColumnLayout {
                        id: roomCol
                        anchors { left: parent.left; right: parent.right; top: parent.top; leftMargin: 16; rightMargin: 16; topMargin: 14 }
                        spacing: 4
                        Label { text: "ROOM"; color: root.cFaint; font.pixelSize: 11; font.letterSpacing: 1 }
                        Label {
                            text: root.splitCode(root.st ? root.st.room : "")
                            color: root.cText; font.pixelSize: 26; font.bold: true; font.letterSpacing: 2
                        }
                        Label {
                            text: root.st && root.st.started ? "" : "share this code with your opponent"
                            visible: root.st && !root.st.started
                            color: root.cSub; font.pixelSize: 11
                        }
                    }
                }

                // players / turn
                Rectangle {
                    id: playersCard
                    Layout.fillWidth: true
                    visible: root.started
                    Layout.preferredHeight: playersCol.height + 28
                    radius: 10; color: root.cSurface; border.color: root.cLine; border.width: 1
                    ColumnLayout {
                        id: playersCol
                        anchors { left: parent.left; right: parent.right; top: parent.top; leftMargin: 16; rightMargin: 16; topMargin: 14 }
                        spacing: 10
                        Repeater {
                            model: (root.st && root.st.players) || []
                            delegate: Rectangle {
                                Layout.fillWidth: true
                                height: 42
                                radius: 8
                                color: (root.st && !root.st.over && root.st.turn === index) ? root.cRaised : "transparent"
                                border.color: (root.st && !root.st.over && root.st.turn === index) ? root.cAccent : "transparent"
                                border.width: 1
                                RowLayout {
                                    anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 10
                                    spacing: 10
                                    Rectangle {
                                        width: 22; height: 22; radius: 11
                                        color: index === 0 ? root.cP0 : root.cP1
                                    }
                                    Label {
                                        text: (modelData.name || ("player " + (index + 1))) + (modelData.you ? "  (you)" : "")
                                        color: root.cText; font.pixelSize: 14; font.bold: !!modelData.you
                                        Layout.fillWidth: true
                                    }
                                    Label {
                                        visible: root.st && !root.st.over && root.st.turn === index
                                        text: "to move"; color: root.cAccent; font.pixelSize: 11
                                    }
                                }
                            }
                        }
                        Label {
                            visible: root.started && !(root.st && root.st.over)
                            text: {
                                if (!root.st) return ""
                                if (root.st.you === -1) return "Spectating"
                                if (root.st.myTurn) return "Your turn — click a column"
                                return "Waiting for " + root.playerName(root.st.turn) + "…"
                            }
                            color: root.cSub; font.pixelSize: 12
                        }
                    }
                }

                // outcome
                Rectangle {
                    id: outcomeCard
                    Layout.fillWidth: true
                    visible: root.started && !!(root.st && root.st.over)
                    Layout.preferredHeight: 62
                    radius: 10
                    color: root.cSurface
                    border.color: {
                        if (!root.st || !root.st.over) return root.cLine
                        if (root.st.winner === -1) return root.cLine
                        return root.st.winner === root.st.you ? root.cOk : root.cBad
                    }
                    border.width: 1
                    Label {
                        anchors.centerIn: parent
                        text: {
                            if (!root.st || !root.st.over) return ""
                            if (root.st.winner === -1) return "Draw"
                            if (root.st.you === root.st.winner) return "You win!"
                            return root.playerName(root.st.winner) + " wins"
                        }
                        color: root.cText; font.pixelSize: 20; font.bold: true
                    }
                }

                Label {
                    visible: root.note !== ""
                    text: root.note; color: root.cAccent; font.pixelSize: 12; wrapMode: Text.WordWrap; Layout.fillWidth: true
                }

                Item { Layout.fillHeight: true }

                Button {
                    Layout.fillWidth: true
                    text: "Leave room"
                    enabled: !root.busy
                    onClicked: { root.hoverCol = -1; root.act("leave", []) }
                }
            }
        }
    }
}
