// Basecamp Battleship — turn-based two-player battleship over Logos Delivery.
//
// The view is thin: it asks basecamp_battleship_core for `state` on a timer and draws it; it sends
// create / join / start / place / shoot / leave / setName. Outgoing shots are answered by the
// opponent's client automatically (salt+bit), so the player's decisions are only: place your
// fleet, and pick cells to fire at.

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root
    width: 1120
    height: 760
    focus: true

    // ── colours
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
    readonly property color cCell: "#141a28"
    readonly property color cCellLine: "#2a3550"

    // ── the five Basecamp apps on a grid
    readonly property var shipNames: ["Blockchain Node", "Messaging Node", "Storage Node", "Wallet", "Keycard"]
    readonly property var shipAbbr: ["BC", "MS", "ST", "WL", "KC"]
    readonly property var shipLens: [5, 4, 3, 3, 2]
    readonly property var shipCols: ["#5fbf7f", "#5b8def", "#f7a84a", "#f2e14c", "#b06ff2"]

    // ── core bridge
    readonly property string coreName: "basecamp_battleship_core"
    function _deliver(cb, raw) {
        if (cb) { try { cb(raw === undefined || raw === null ? "" : raw) } catch (e) { console.log("bb view: " + e) } }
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
    property string note: ""
    property string joinCode: ""
    property string nameInput: ""
    property bool nameLoaded: false
    // placement (local until Deploy)
    property var placedShips: []
    property int selType: 0
    property bool horiz: true
    property int hoverCell: -1
    readonly property bool inRoom: !!(root.st && root.st.open)
    readonly property bool started: !!(root.st && root.st.started)
    readonly property string phase: root.st ? (root.st.phase || "") : ""

    function refresh() {
        callVia("state", [], function (raw) {
            var v = root.parse(raw)
            if (!v || v.ok === false) return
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
            if (!v) { root.note = "the core did not answer."; return }
            if (v.ok === false) { root.note = v.error || "that did not work"; return }
            if (v.open !== undefined && v.pub !== undefined) {
                root.st = v
                if (v.phase === "place" && root.placedShips.length === 0) { root.selType = 0; root.horiz = true }
            } else if (v.name !== undefined) { root.nameInput = v.name; root.nameLoaded = true; root.note = "Name saved." }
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
    // local placement helpers
    function shipCellsOf(type, row, col, h) {
        var n = root.shipLens[type], out = []
        for (var k = 0; k < n; k++) {
            var r = h ? row : row + k, c = h ? col + k : col
            if (r < 0 || r >= 10 || c < 0 || c >= 10) return null
            out.push(r * 10 + c)
        }
        return out
    }
    function cellsOfShipList(list) {
        var out = []
        for (var i = 0; i < list.length; i++) {
            var cs = root.shipCellsOf(list[i].type, list[i].row, list[i].col, list[i].h === 1)
            if (cs) out = out.concat(cs)
        }
        return out
    }
    function canPlace(type, row, col, h) {
        var cs = root.shipCellsOf(type, row, col, h)
        if (!cs) return false
        var used = root.cellsOfShipList(root.placedShips)
        for (var i = 0; i < cs.length; i++) if (used.indexOf(cs[i]) >= 0) return false
        for (var j = 0; j < root.placedShips.length; j++) if (root.placedShips[j].type === type) return false
        return true
    }
    function nextFreeType() {
        for (var t = 0; t < 5; t++) {
            var used = false
            for (var i = 0; i < root.placedShips.length; i++) if (root.placedShips[i].type === t) used = true
            if (!used) return t
        }
        return 0
    }
    function placeAt(row, col) {
        if (!root.canPlace(root.selType, row, col, root.horiz)) { root.note = "That does not fit there."; return }
        var list = root.placedShips.slice()
        list.push({ type: root.selType, row: row, col: col, h: root.horiz ? 1 : 0 })
        root.placedShips = list
        root.note = ""
        root.selType = root.nextFreeType()
        placeCanvas.requestPaint()
    }
    function randomise() {
        var list = []
        var rng = function (n) { return Math.floor(Math.random() * n) }
        for (var t = 0; t < 5; t++) {
            var placed = false
            for (var tries = 0; tries < 500 && !placed; tries++) {
                var h = rng(2) === 1
                var row = rng(10), col = rng(10)
                var cs = root.shipCellsOf(t, row, col, h)
                if (!cs) continue
                var used = root.cellsOfShipList(list)
                var clash = false
                for (var i = 0; i < cs.length; i++) if (used.indexOf(cs[i]) >= 0) clash = true
                if (!clash) { list.push({ type: t, row: row, col: col, h: h ? 1 : 0 }); placed = true }
            }
        }
        root.placedShips = list
        root.selType = root.nextFreeType()
        root.note = ""
        placeCanvas.requestPaint()
    }
    function clearPlacement() { root.placedShips = []; root.selType = 0; root.note = ""; placeCanvas.requestPaint() }
    function deploy() {
        if (root.placedShips.length !== 5) { root.note = "Place all five ships first."; return }
        root.act("place", [JSON.stringify(root.placedShips)])
    }

    Rectangle { anchors.fill: parent; color: root.cBg }

    // ── header
    Rectangle {
        id: header
        anchors { left: parent.left; right: parent.right; top: parent.top }
        height: 66
        color: root.cSurface
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: root.cLine }
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 24; anchors.rightMargin: 24
            spacing: 12
            Label { text: "Basecamp Battleship"; color: root.cText; font.pixelSize: 24; font.bold: true }
            Label { text: "five Basecamp apps on a 10×10 grid · turn-based over Logos Delivery"; color: root.cSub; font.pixelSize: 13 }
            Item { Layout.fillWidth: true }
            Rectangle {
                width: 10; height: 10; radius: 5
                color: root.st && root.st.status === "online" ? root.cOk : root.cAccent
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

    // ── lobby
    Item {
        anchors { left: parent.left; right: parent.right; top: header.bottom; bottom: parent.bottom }
        visible: !root.inRoom

        ColumnLayout {
            anchors.centerIn: parent
            width: 480
            spacing: 12

            Label { text: "Play a friend"; color: root.cText; font.pixelSize: 26; font.bold: true }
            Label {
                text: "Hide five Basecamp apps on your grid, then fire at theirs. One player creates a room and shares the code; the other joins. Moves are signed and travel over Logos Delivery — a game can take minutes or days."
                color: root.cSub; font.pixelSize: 13; wrapMode: Text.WordWrap; Layout.fillWidth: true
            }
            Rectangle { height: 1; Layout.fillWidth: true; color: root.cLine; Layout.topMargin: 4 }

            RowLayout {
                spacing: 10
                Label { text: "Your name"; color: root.cSub; font.pixelSize: 13; Layout.preferredWidth: 90 }
                TextField {
                    Layout.fillWidth: true; text: root.nameInput; maximumLength: 24
                    placeholderText: "a nickname"; onTextEdited: root.nameInput = text
                }
                Button {
                    text: "Save"; enabled: root.nameInput.trim() !== "" && !root.busy
                    onClicked: root.act("setName", [root.nameInput.trim()])
                }
            }
            Rectangle { height: 1; Layout.fillWidth: true; color: root.cLine; Layout.topMargin: 4 }
            Button {
                text: "Create a room"; enabled: !root.busy; Layout.preferredHeight: 44; Layout.fillWidth: true
                onClicked: root.act("create", [])
            }
            RowLayout {
                spacing: 10
                TextField {
                    id: codeField
                    Layout.fillWidth: true; text: root.joinCode; maximumLength: 12
                    placeholderText: "ROOM CODE"; font.pixelSize: 18; font.letterSpacing: 2
                    onTextEdited: { root.joinCode = text.toUpperCase().replace(/[^A-HJ-NP-Z2-9]/g, ""); text = root.joinCode }
                }
                Button {
                    text: "Join room"; enabled: root.joinCode.length >= 6 && !root.busy
                    Layout.preferredHeight: 44; onClicked: root.act("join", [root.joinCode])
                }
            }
            ColumnLayout {
                visible: ((root.st && root.st.tables) || []).length > 0
                Layout.fillWidth: true; spacing: 6
                Rectangle { height: 1; Layout.fillWidth: true; color: root.cLine; Layout.topMargin: 4 }
                Label { text: "OPEN TABLES"; color: root.cFaint; font.pixelSize: 11; font.letterSpacing: 1 }
                Repeater {
                    model: (root.st && root.st.tables) || []
                    delegate: Rectangle {
                        Layout.fillWidth: true; height: 40; radius: 8
                        color: root.cSurface; border.color: root.cLine; border.width: 1
                        RowLayout {
                            anchors.fill: parent; anchors.leftMargin: 12; anchors.rightMargin: 8; spacing: 8
                            Label { text: (modelData.name || "player") + "  ·  " + root.splitCode(modelData.room); color: root.cText; font.pixelSize: 13; Layout.fillWidth: true }
                            Button { text: "Join"; enabled: !root.busy; Layout.preferredHeight: 30; onClicked: root.act("join", [modelData.room]) }
                        }
                    }
                }
            }
            Label { visible: root.note !== ""; text: root.note; color: root.cAccent; font.pixelSize: 13; wrapMode: Text.WordWrap; Layout.fillWidth: true }
            Label { visible: !!(root.st && root.st.pub); text: root.st && root.st.pub ? ("your key: " + root.st.pub.substring(0, 16) + "…") : ""; color: root.cFaint; font.pixelSize: 11 }
        }
    }

    // ── room
    Item {
        anchors { left: parent.left; right: parent.right; top: header.bottom; bottom: parent.bottom }
        visible: root.inRoom

        // Waiting (not started yet)
        ColumnLayout {
            anchors.centerIn: parent
            visible: !root.started
            spacing: 12
            Label { text: root.st && root.st.you === 0 ? "Waiting for an opponent" : "Waiting for the creator"; color: root.cText; font.pixelSize: 22; font.bold: true }
            Label {
                text: root.st && root.st.you === 0 ? "Share this room code — they type it into Join room:"
                     : ("Waiting for " + (root.st ? (root.st.creatorName || "the creator") : "the creator") + " to start the game…")
                color: root.cSub; font.pixelSize: 13
            }
            Label { text: root.splitCode(root.st ? root.st.room : ""); color: root.cAccent; font.pixelSize: 44; font.bold: true; font.letterSpacing: 4 }
            ColumnLayout {
                visible: root.st && root.st.you === 0; spacing: 8
                Label { visible: (((root.st && root.st.joiners) || []).length === 0); text: "Nobody has joined yet."; color: root.cFaint; font.pixelSize: 13 }
                Repeater {
                    model: (root.st && root.st.joiners) || []
                    delegate: Button {
                        text: "Start vs " + (modelData.name || modelData.pub.substring(0, 8)); enabled: !root.busy
                        onClicked: root.act("start", [modelData.pub])
                    }
                }
            }
        }

        // Game area (started)
        RowLayout {
            anchors.fill: parent
            anchors.margins: 20
            visible: root.started
            spacing: 20

            // ── placement screen
            ColumnLayout {
                visible: root.phase === "place"
                Layout.fillWidth: true; Layout.fillHeight: true
                spacing: 10
                Label { text: "Place your fleet"; color: root.cText; font.pixelSize: 20; font.bold: true }
                Label { text: "Pick an app, click its starting cell on the grid. Rotate to place it vertically."; color: root.cSub; font.pixelSize: 12 }

                RowLayout {
                    spacing: 24
                    Item {
                        width: 460; height: 460
                        Canvas {
                            id: placeCanvas
                            anchors.fill: parent
                            property var ships: root.placedShips
                            property int hover: root.hoverCell
                            onShipsChanged: requestPaint()
                            onHoverChanged: requestPaint()
                            onPaint: {
                                var ctx = getContext("2d")
                                ctx.clearRect(0, 0, width, height)
                                var cell = width / 10
                                var occ = {}
                                var used = root.cellsOfShipList(root.placedShips)
                                var shipOf = {}
                                for (var i = 0; i < root.placedShips.length; i++) {
                                    var s = root.placedShips[i]
                                    var cs = root.shipCellsOf(s.type, s.row, s.col, s.h === 1) || []
                                    for (var k = 0; k < cs.length; k++) shipOf[cs[k]] = s.type
                                }
                                for (var r = 0; r < 10; r++) for (var c = 0; c < 10; c++) {
                                    var x = c * cell, y = r * cell, idx = r * 10 + c
                                    ctx.fillStyle = root.cCell
                                    ctx.fillRect(x + 2, y + 2, cell - 4, cell - 4)
                                    if (idx in shipOf) {
                                        ctx.fillStyle = root.shipCols[shipOf[idx]]
                                        ctx.fillRect(x + 4, y + 4, cell - 8, cell - 8)
                                        ctx.fillStyle = "rgba(10,14,22,0.85)"
                                        ctx.font = "bold " + Math.round(cell * 0.32) + "px sans-serif"
                                        ctx.textAlign = "center"; ctx.textBaseline = "middle"
                                        ctx.fillText(root.shipAbbr[shipOf[idx]], x + cell / 2, y + cell / 2)
                                    }
                                    ctx.strokeStyle = root.cCellLine; ctx.lineWidth = 1
                                    ctx.strokeRect(x + 2, y + 2, cell - 4, cell - 4)
                                }
                            }
                        }
                        MouseArea {
                            anchors.fill: parent
                            hoverEnabled: true
                            onPositionChanged: function (mouse) { root.hoverCell = Math.floor(mouse.y / (height / 10)) * 10 + Math.floor(mouse.x / (width / 10)) }
                            onExited: root.hoverCell = -1
                            onClicked: function (mouse) {
                                if (root.busy) return
                                var cell = width / 10
                                root.placeAt(Math.floor(mouse.y / cell), Math.floor(mouse.x / cell))
                            }
                        }
                    }

                    // ship list + controls
                    ColumnLayout {
                        Layout.preferredWidth: 260
                        spacing: 8
                        Label { text: "YOUR APPS"; color: root.cFaint; font.pixelSize: 11; font.letterSpacing: 1 }
                        Repeater {
                            model: 5
                            delegate: Rectangle {
                                Layout.fillWidth: true; height: 38; radius: 8
                                property bool used: {
                                    for (var i = 0; i < root.placedShips.length; i++) if (root.placedShips[i].type === index) return true
                                    return false
                                }
                                color: (!used && root.selType === index) ? root.cRaised : root.cSurface
                                border.color: (!used && root.selType === index) ? root.cAccent : root.cLine
                                border.width: 1
                                RowLayout {
                                    anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 10; spacing: 8
                                    Rectangle { width: 16; height: 16; radius: 4; color: root.shipCols[index] }
                                    Label { text: root.shipNames[index] + " (" + root.shipLens[index] + ")"; color: used ? root.cFaint : root.cText; font.pixelSize: 13; Layout.fillWidth: true }
                                    Label { visible: used; text: "placed"; color: root.cOk; font.pixelSize: 10 }
                                }
                                MouseArea { anchors.fill: parent; onClicked: if (!used) root.selType = index }
                            }
                        }
                        RowLayout {
                            spacing: 8
                            Button { text: root.horiz ? "Horizontal ⇄" : "Vertical ⇅"; onClicked: root.horiz = !root.horiz; Layout.fillWidth: true }
                            Button { text: "Rotate"; onClicked: root.horiz = !root.horiz }
                        }
                        RowLayout {
                            spacing: 8
                            Button { text: "Randomise"; onClicked: root.randomise(); Layout.fillWidth: true }
                            Button { text: "Clear"; onClicked: root.clearPlacement(); Layout.fillWidth: true }
                        }
                        Button {
                            text: "Deploy fleet"
                            enabled: root.placedShips.length === 5 && !root.busy
                            Layout.fillWidth: true; Layout.preferredHeight: 42
                            onClicked: root.deploy()
                        }
                        Label { visible: root.note !== ""; text: root.note; color: root.cAccent; font.pixelSize: 12; wrapMode: Text.WordWrap; Layout.fillWidth: true }
                    }
                }
            }

            // ── play screen: two boards
            RowLayout {
                visible: root.phase !== "place"
                Layout.fillWidth: true; Layout.fillHeight: true
                spacing: 16

                ColumnLayout {
                    spacing: 6
                    Label { text: "YOUR FLEET"; color: root.cFaint; font.pixelSize: 11; font.letterSpacing: 1 }
                    Canvas {
                        id: myCanvas
                        width: 340; height: 340
                        property string key: JSON.stringify([root.st && root.st.myShips, root.st && root.st.incoming]) || ""
                        onKeyChanged: requestPaint()
                        onPaint: {
                            var ctx = getContext("2d")
                            ctx.clearRect(0, 0, width, height)
                            var cell = width / 10
                            var ships = (root.st && root.st.myShips) || []
                            var shipOf = {}
                            for (var i = 0; i < ships.length; i++) {
                                var cs = root.shipCellsOf(ships[i].type, ships[i].row, ships[i].col, ships[i].h === 1) || []
                                for (var k = 0; k < cs.length; k++) shipOf[cs[k]] = ships[i].type
                            }
                            var inc = (root.st && root.st.incoming) || []
                            var hit = {}, miss = {}
                            for (var j = 0; j < inc.length; j++) {
                                if (inc[j].hit === 1 || inc[j].hit === true) hit[inc[j].cell] = true
                                else miss[inc[j].cell] = true
                            }
                            for (var r = 0; r < 10; r++) for (var c = 0; c < 10; c++) {
                                var x = c * cell, y = r * cell, idx = r * 10 + c
                                ctx.fillStyle = root.cCell
                                ctx.fillRect(x + 1, y + 1, cell - 2, cell - 2)
                                if (idx in shipOf) {
                                    ctx.fillStyle = root.shipCols[shipOf[idx]]
                                    ctx.fillRect(x + 3, y + 3, cell - 6, cell - 6)
                                }
                                if (idx in hit) {
                                    ctx.strokeStyle = root.cBad; ctx.lineWidth = 3
                                    ctx.beginPath(); ctx.moveTo(x + 8, y + 8); ctx.lineTo(x + cell - 8, y + cell - 8); ctx.stroke()
                                    ctx.beginPath(); ctx.moveTo(x + cell - 8, y + 8); ctx.lineTo(x + 8, y + cell - 8); ctx.stroke()
                                } else if (idx in miss) {
                                    ctx.fillStyle = "rgba(255,255,255,0.45)"
                                    ctx.beginPath(); ctx.arc(x + cell / 2, y + cell / 2, 3, 0, 2 * Math.PI); ctx.fill()
                                }
                                ctx.strokeStyle = root.cCellLine; ctx.lineWidth = 1
                                ctx.strokeRect(x + 1, y + 1, cell - 2, cell - 2)
                            }
                        }
                    }
                }

                ColumnLayout {
                    spacing: 6
                    Label { text: root.phase === "over" ? "ENEMY WATERS — REVEALED" : "ENEMY WATERS"; color: root.cFaint; font.pixelSize: 11; font.letterSpacing: 1 }
                    Item {
                        width: 340; height: 340
                        Canvas {
                            id: enemyCanvas
                            anchors.fill: parent
                            property string key: JSON.stringify([root.st && root.st.outgoing, root.st && root.st.enemyShips, root.st && root.st.over]) || ""
                            onKeyChanged: requestPaint()
                            onPaint: {
                                var ctx = getContext("2d")
                                ctx.clearRect(0, 0, width, height)
                                var cell = width / 10
                                var out = (root.st && root.st.outgoing) || []
                                var hit = {}, miss = {}
                                for (var j = 0; j < out.length; j++) {
                                    if (out[j].hit === 1 || out[j].hit === true) hit[out[j].cell] = true
                                    else if (out[j].hit === 0 || out[j].hit === false) miss[out[j].cell] = true
                                }
                                var es = (root.st && root.st.over && root.st.enemyShips) || []
                                var shipOf = {}
                                for (var i = 0; i < es.length; i++) {
                                    var cs = root.shipCellsOf(es[i].type, es[i].row, es[i].col, es[i].h === 1) || []
                                    for (var k = 0; k < cs.length; k++) shipOf[cs[k]] = es[i].type
                                }
                                for (var r = 0; r < 10; r++) for (var c = 0; c < 10; c++) {
                                    var x = c * cell, y = r * cell, idx = r * 10 + c
                                    ctx.fillStyle = root.cCell
                                    ctx.fillRect(x + 1, y + 1, cell - 2, cell - 2)
                                    if (idx in shipOf) {
                                        ctx.fillStyle = "rgba(176,111,242,0.45)"
                                        ctx.fillRect(x + 3, y + 3, cell - 6, cell - 6)
                                    }
                                    if (idx in hit) {
                                        ctx.strokeStyle = root.cBad; ctx.lineWidth = 3
                                        ctx.beginPath(); ctx.moveTo(x + 8, y + 8); ctx.lineTo(x + cell - 8, y + cell - 8); ctx.stroke()
                                        ctx.beginPath(); ctx.moveTo(x + cell - 8, y + 8); ctx.lineTo(x + 8, y + cell - 8); ctx.stroke()
                                    } else if (idx in miss) {
                                        ctx.fillStyle = "rgba(255,255,255,0.45)"
                                        ctx.beginPath(); ctx.arc(x + cell / 2, y + cell / 2, 3, 0, 2 * Math.PI); ctx.fill()
                                    }
                                    ctx.strokeStyle = root.cCellLine; ctx.lineWidth = 1
                                    ctx.strokeRect(x + 1, y + 1, cell - 2, cell - 2)
                                }
                            }
                        }
                        MouseArea {
                            anchors.fill: parent
                            enabled: root.phase === "shoot" && !root.busy
                            onClicked: function (mouse) {
                                if (root.phase !== "shoot" || root.busy) return
                                var cell = width / 10
                                var col = Math.floor(mouse.x / cell), row = Math.floor(mouse.y / cell)
                                if (col < 0 || col > 9 || row < 0 || row > 9) return
                                root.act("shoot", ["" + (row * 10 + col)])
                            }
                        }
                    }
                }

                // side panel
                ColumnLayout {
                    Layout.fillWidth: true; Layout.fillHeight: true
                    spacing: 10
                    Rectangle {
                        Layout.fillWidth: true; height: 74; radius: 10
                        color: root.cSurface; border.color: root.cLine; border.width: 1
                        ColumnLayout {
                            anchors.fill: parent; anchors.leftMargin: 14; anchors.rightMargin: 14; anchors.topMargin: 10
                            spacing: 2
                            Label { text: "ROOM"; color: root.cFaint; font.pixelSize: 11; font.letterSpacing: 1 }
                            Label { text: root.splitCode(root.st ? root.st.room : ""); color: root.cText; font.pixelSize: 22; font.bold: true; font.letterSpacing: 2 }
                        }
                    }
                    Rectangle {
                        Layout.fillWidth: true; height: 112; radius: 10
                        color: root.cSurface; border.color: root.cLine; border.width: 1
                        ColumnLayout {
                            anchors.fill: parent; anchors.margins: 12; spacing: 6
                            Repeater {
                                model: (root.st && root.st.players) || []
                                delegate: RowLayout {
                                    spacing: 8
                                    Rectangle { width: 14; height: 14; radius: 7; color: index === 0 ? "#5fbf7f" : "#5b8def" }
                                    Label { text: (modelData.name || ("player " + (index + 1))) + (modelData.you ? "  (you)" : ""); color: root.cText; font.pixelSize: 13; font.bold: !!modelData.you }
                                }
                            }
                            Label {
                                text: root.phase === "over" ? (root.st && root.st.winner === root.st.you ? "You win!" : (root.playerName(root.st ? root.st.winner : 0) + " wins"))
                                    : root.phase === "waiting_fleet" ? "Waiting for the opponent to deploy their fleet…"
                                    : root.phase === "shoot" ? "Your turn — pick a cell to fire at"
                                    : root.phase === "answer" ? "Incoming shot…"
                                    : "Waiting for " + root.playerName(root.st ? (1 - (root.st.you < 0 ? 0 : root.st.you)) : 1) + "…"
                                color: root.phase === "over" ? (root.st && root.st.winner === root.st.you ? root.cOk : root.cBad) : root.cSub
                                font.pixelSize: 13; wrapMode: Text.WordWrap; Layout.fillWidth: true
                            }
                        }
                    }
                    Label { visible: root.note !== ""; text: root.note; color: root.cAccent; font.pixelSize: 12; wrapMode: Text.WordWrap; Layout.fillWidth: true }
                    Item { Layout.fillHeight: true }
                    Button { Layout.fillWidth: true; text: "Leave room"; enabled: !root.busy; onClicked: root.act("leave", []) }
                }
            }
        }
    }
}
