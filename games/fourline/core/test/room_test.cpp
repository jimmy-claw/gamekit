// Fourline room tests — two (and a third) players over a shared in-memory loopback transport.
// No network, no Logos SDK, no Qt: the same Room the Basecamp module uses, on gk::loopback.
#include "../src/fourline_room.h"
#include "../src/fourline_tables.h"
#include "board.h"
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>

using namespace fourline;
using nlohmann::json;
using namespace std;

static int fails = 0;
static void check(const char* what, bool ok, const string& detail = "") {
    if (!ok) { printf("  FAIL %s%s%s\n", what, detail.empty() ? "" : " — ", detail.c_str()); fails++; }
    else printf("  ok   %s\n", what);
}

static void pumpAll(vector<Room*> rooms, int rounds = 2) {
    for (int r = 0; r < rounds; r++)
        for (Room* room : rooms) room->pump(wallMs());
}

int main() {
    auto bus = make_shared<gk::LoopbackBus>();
    auto factory = [bus]() { return gk::loopback(bus); };
    Identity ida(""), idb(""), idc("");
    ida.setName("alice"); idb.setName("bob"); idc.setName("carol");
    check("identities get distinct keys", ida.pub() != idb.pub() && idb.pub() != idc.pub() && ida.pub().size() == 64);

    Room ra(ida, factory), rb(idb, factory), rc(idc, factory);
    string why;

    // ---- create and join
    check("create makes a room with a valid code", ra.create(why) && validRoomCode(ra.code()), why);
    const string code = ra.code();
    check("state is open with the creator's name", ra.state().value("open", false) &&
          ra.state().value("creator", "") == ida.pub() && ra.state().value("creatorName", "") == "alice");
    pumpAll({&ra});
    check("the transport came up", ra.state().value("status", "") == "online");

    check("join validates the code", !rb.join("bad", why) && !why.empty(), why);
    check("join accepts the code", rb.join(code, why), why);
    pumpAll({&ra, &rb});
    check("the creator sees the joiner by name", ra.state()["joiners"].size() == 1 &&
          ra.state()["joiners"][0]["pub"] == idb.pub() && ra.state()["joiners"][0]["name"] == "bob");
    check("the joiner sees the creator", rb.state().value("creator", "") == ida.pub() && !rb.state().value("started", true));

    // ---- start
    check("start refuses a player who never joined", !ra.start(string(64, 'a'), why) && why.find("has not asked") != string::npos, why);
    check("start picks the joiner", ra.start(idb.pub(), why), why);
    pumpAll({&ra, &rb});
    check("both sides started with the right colours", ra.state().value("started", false) && rb.state().value("started", false) &&
          ra.state().value("you", 9) == 0 && rb.state().value("you", 9) == 1);
    check("it is the creator's turn", ra.state().value("myTurn", false) && !rb.state().value("myTurn", true));

    // ---- moves
    check("the joiner cannot move first", !rb.move(0, why) && why == "not your turn", why);
    check("the creator moves", ra.move(3, why), why);
    pumpAll({&ra, &rb});
    check("the joiner sees the disc", rb.state()["moves"] == json::array({3}) && rb.state().value("myTurn", false));
    check("the board shows the disc on the bottom row", rb.state().value("board", "").find("...o...") != string::npos);
    check("an out-of-range column is refused", !rb.move(9, why) && why == "illegal column", why);

    // ---- a full game: A 3, B 6, A 0, B 6, A 1, B 6, A 2 -> four on the bottom row
    bool ok = true;
    vector<pair<Room*, int>> plan = {{&rb, 6}, {&ra, 0}, {&rb, 6}, {&ra, 1}, {&rb, 6}, {&ra, 2}};
    for (auto& [room, col] : plan) {
        if (!room->move(col, why)) { ok = false; printf("  move failed: %s\n", why.c_str()); break; }
        pumpAll({&ra, &rb});
    }
    check("the winning sequence played", ok);
    check("both sides agree the creator won", ra.state().value("winner", -1) == 0 && rb.state().value("winner", -1) == 0 &&
          ra.state().value("over", false) && rb.state().value("over", false) && !ra.state().value("draw", true));
    check("no move after the win", !rb.move(0, why) && why == "the game is over", why);

    // ---- a spectator joining the same room after the start
    pumpAll({&rc});
    check("spectator joins the room topic", rc.join(code, why), why);
    pumpAll({&ra, &rb, &rc});
    check("the spectator sees the match and the result", rc.state().value("started", false) &&
          rc.state().value("winner", -1) == 0 && rc.state().value("you", 9) == -1);
    check("the spectator cannot move", !rc.move(0, why) && why.find("not a player") != string::npos, why);
    check("the spectator did not disturb the match", ra.state().value("winner", -1) == 0 && rb.state().value("winner", -1) == 0);

    // ---- leaving
    ra.leave();
    check("leave closes the room locally", !ra.open() && ra.state().value("open", true) == false);

    // ---- lastMove and the winning cells are part of the state the view draws
    {
        Room xa(ida, factory), xb(idb, factory);
        string w;
        xa.create(w);
        const string code2 = xa.code();
        xb.join(code2, w);
        pumpAll({&xa, &xb});
        xa.start(idb.pub(), w);
        pumpAll({&xa, &xb});
        check("no last move on a fresh board", xa.state()["lastMove"].is_null());
        check("no winning cells on a fresh board", xa.state()["winning"].empty());
        for (auto [room, col] : vector<pair<Room*, int>>{{&xa, 0}, {&xb, 6}, {&xa, 1}, {&xb, 6}, {&xa, 2}, {&xb, 6}, {&xa, 3}}) {
            if (!room->move(col, w)) { check("setup move", false, w); break; }
            pumpAll({&xa, &xb});
        }
        check("the last move is named (player, column, row)", xa.state()["lastMove"]["player"] == 0 &&
              xa.state()["lastMove"]["col"] == 3 && xa.state()["lastMove"]["row"] == 0);
        check("the winning line is four cells on the bottom row", xa.state()["winning"].size() == 4 &&
              xa.state()["winning"][0][0] == 0 && xa.state()["winning"][0][1] == 0 &&
              xa.state()["winning"][3][1] == 3);
        check("the opponent's state carries the same winning line", xb.state()["winning"] == xa.state()["winning"]);
    }

    // ---- the last message is re-posted while waiting for the other side (not on our own turn)
    {
        auto bus2 = make_shared<gk::LoopbackBus>();
        auto f2 = [bus2]() { return gk::loopback(bus2); };
        Room ya(ida, f2), yb(idb, f2);
        string w;
        ya.create(w);
        ya.pump(wallMs());
        const size_t afterCreate = bus2->sent.size();
        ya.pump(wallMs() + 21000);
        check("while waiting for a joiner, the open is re-posted after 20 s", bus2->sent.size() == afterCreate + 1);
        ya.pump(wallMs() + 22000);
        check("no repost before another 20 s pass", bus2->sent.size() == afterCreate + 1);
        yb.join(ya.code(), w);
        pumpAll({&ya, &yb});
        ya.start(idb.pub(), w);
        pumpAll({&ya, &yb});
        size_t before = bus2->sent.size();
        ya.pump(wallMs() + 60000);
        check("on our own turn nothing is re-posted", bus2->sent.size() == before);
        check("the creator moves", ya.move(3, w), w);
        pumpAll({&ya, &yb});
        before = bus2->sent.size();
        ya.pump(wallMs() + 60000);
        check("waiting for the opponent's reply re-posts our last move", bus2->sent.size() == before + 1);
        check("the re-post does not disturb the opponent", yb.state()["moves"] == json::array({3}));
    }

    // ---- identity persists across instances in a directory (key, name, active room)
    {
        const string dir = "/tmp/fourline_identity_test";
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
        string firstPub;
        {
            Identity i(dir);
            i.setName("zoe");
            i.setRoom("ABCDAAAA", "creator");
            firstPub = i.pub();
        }
        {
            Identity i(dir);
            check("identity survives a restart (same key and name)", i.pub() == firstPub && i.name() == "zoe");
            check("the active room survives a restart (code and role)", i.roomCode() == "ABCDAAAA" && i.roomRole() == "creator");
            i.clearRoom();
        }
        {
            Identity i(dir);
            check("leaving clears the saved room", i.roomCode().empty() && i.roomRole().empty());
        }
        std::filesystem::remove_all(dir, ec);
    }

    // ---- a message for another room is ignored by a room listening on its own topic
    {
        Room rd(ida, factory), re(idb, factory);
        string w;
        check("two rooms created with fixed codes", rd.createWithCode("ABCDAAAA", w) && re.createWithCode("ABCDBBBB", w), w);
        pumpAll({&rd, &re});
        check("two rooms on one bus stay separate", rd.state().value("creator", "") == ida.pub() &&
              re.state().value("creator", "") == idb.pub() && rd.state()["joiners"].empty() && re.state()["joiners"].empty());
    }

    // ---- the open-tables board: a creator's signed open is discoverable and validated
    {
        auto bus3 = make_shared<gk::LoopbackBus>();
        auto f3 = [bus3]() { return gk::loopback(bus3); };
        Room zc(idc, f3);
        string w;
        check("creator opens a room for the tables board", zc.create(w), w);
        Tables tables(f3);
        tables.announce(zc.lastMessage());
        tables.pump(wallMs());
        // the topic strings must match Delivery's content topic grammar (4 parts, or 5 with a numeric generation)
        auto contentTopicOk = [](const string& t) {
            if (t.empty() || t[0] != '/') return false;
            vector<string> parts; size_t i = 1;
            while (i <= t.size()) { size_t j = t.find('/', i); if (j == string::npos) j = t.size(); parts.push_back(t.substr(i, j - i)); i = j + 1; }
            if (parts.size() == 4) { for (auto& x : parts) if (x.empty()) return false; return true; }
            if (parts.size() == 5) { if (parts[0].empty()) return false; for (unsigned char c : parts[0]) if (c < '0' || c > '9') return false; for (int k = 1; k < 5; k++) if (parts[k].empty()) return false; return true; }
            return false;
        };
        check("the tables topic is a valid Delivery content topic", contentTopicOk(kTablesTopic));
        check("the room topic is a valid Delivery content topic", contentTopicOk(roomTopic(zc.code())));
        check("the open message is listed as an open table", tables.list().size() == 1 &&
              tables.list()[0]["room"] == zc.code() && tables.list()[0]["name"] == "carol");

        // a tampered announcement on the same topic is ignored
        json tampered = json::parse(zc.lastMessage());
        tampered["name"] = "mallory";
        auto raw = gk::loopback(bus3);
        string st;
        raw->up(kTablesTopic, [](const string&, vector<unsigned char>) {}, st);
        string why;
        string body = tampered.dump();
        raw->send(kTablesTopic, vector<unsigned char>(body.begin(), body.end()), why);
        tables.pump(wallMs());
        check("a tampered table announcement is not listed", tables.list().size() == 1 &&
              tables.list()[0]["name"] == "carol");

        // someone can join the listed room by its code
        Room zd(idb, f3);
        check("a player joins the listed room by its code", zd.join(tables.list()[0]["room"], w), w);
        zd.pump(wallMs()); zc.pump(wallMs());
        check("the creator sees the joiner", zc.state()["joiners"].size() == 1 && zc.state()["joiners"][0]["pub"] == idb.pub());

        // entries expire after 15 minutes
        tables.pump(wallMs() + 16LL * 60 * 1000);
        check("a 16-minute-old table is no longer listed", tables.list().empty());

        // only an open message is a table
        TableEntry te;
        json joinMsg = json::parse(zd.lastMessage());
        check("a join message is not a table announcement", !parseTableOpen(joinMsg, wallMs(), te).empty());
    }

    printf(fails == 0 ? "  PASS — all room checks\n" : "  %d FAILED\n", fails);
    return fails == 0 ? 0 : 1;
}
