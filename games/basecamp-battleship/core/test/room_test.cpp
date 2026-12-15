// Basecamp Battleship room tests — two (and a spectator) players over a shared in-memory loopback
// transport. No network, no Logos SDK, no Qt: the same Room the Basecamp module uses.
#include "../src/bb_room.h"
#include "../src/bb_tables.h"
#include "board.h"
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>

using namespace bb;
using nlohmann::json;
using namespace std;

static int fails = 0;
static void check(const char* what, bool ok, const string& detail = "") {
    if (!ok) { printf("  FAIL %s%s%s\n", what, detail.empty() ? "" : " — ", detail.c_str()); fails++; }
    else printf("  ok   %s\n", what);
}

static void pumpAll(vector<Room*> rooms, int rounds = 3) {
    for (int r = 0; r < rounds; r++)
        for (Room* room : rooms) room->pump(wallMs());
}

int main() {
    auto bus = make_shared<gk::LoopbackBus>();
    auto factory = [bus]() { return gk::loopback(bus); };
    Identity ida(""), idb(""), idc("");
    ida.setName("alice"); idb.setName("bob"); idc.setName("carol");
    const vector<Ship> fleetA = {
        {Carrier, 0, 0, 0}, {Battleship, 2, 0, 0}, {Cruiser, 4, 3, 0},
        {Submarine, 6, 5, 0}, {Destroyer, 9, 7, 0},
    };
    const vector<Ship> fleetB = {
        {Carrier, 5, 0, 0}, {Battleship, 0, 7, 0}, {Cruiser, 6, 0, 0},
        {Submarine, 2, 5, 0}, {Destroyer, 4, 8, 0},
    };

    Room ra(ida, factory), rb(idb, factory);
    string why;
    check("create makes a room with a valid code", ra.create(why) && validRoomCode(ra.code()), why);
    const string code = ra.code();
    check("the room topic is a valid Delivery content topic", roomTopic(code) == "/basecamp-battleship/1/room-" + code + "/json");
    pumpAll({&ra});
    check("the transport came up", ra.state().value("status", "") == "online");
    check("join accepts the code", rb.join(code, why), why);
    pumpAll({&ra, &rb});
    check("the creator sees the joiner by name", ra.state()["joiners"].size() == 1 &&
          ra.state()["joiners"][0]["pub"] == idb.pub() && ra.state()["joiners"][0]["name"] == "bob");
    // the creator starts automatically as soon as the joiner is seen (no Start button)
    check("the creator did not need a start call", ra.state().value("started", true), "not started yet");
    check("both sides started; the creator is player 0", ra.state().value("started", false) && rb.state().value("started", false) &&
          ra.state().value("you", 9) == 0 && rb.state().value("you", 9) == 1);
    check("before placing, the phase is place", ra.state().value("phase", "") == "place" && rb.state().value("phase", "") == "place");

    // ---- placement
    check("a bad fleet is refused with a reason", !ra.placeFleet({{Carrier, 0, 0, 0}}, why) && !why.empty(), why);
    check("alice deploys her fleet", ra.placeFleet(fleetA, why), why);
    pumpAll({&ra, &rb});
    check("alice's fleet is committed and bob's is not",
          ra.state()["fleetCommitted"] == json::array({true, false}) && rb.state()["fleetCommitted"] == json::array({true, false}));
    check("alice's phase is waiting_fleet", ra.state().value("phase", "") == "waiting_fleet");
    check("a second deployment is refused", !ra.placeFleet(fleetA, why) && why.find("already") != string::npos, why);
    check("alice cannot shoot before bob's fleet is deployed", !ra.shoot(0, why) && why.find("fleets") != string::npos, why);
    check("bob deploys his fleet", rb.placeFleet(fleetB, why), why);
    pumpAll({&ra, &rb});
    check("alice's phase is now shoot and bob's is wait",
          ra.state().value("phase", "") == "shoot" && rb.state().value("phase", "") == "wait");
    check("myShips lists the five fleet entries", ra.state()["myShips"].size() == 5 &&
          ra.state()["myShips"][0]["type"] == 0 && ra.state()["myShips"][0]["row"] == 0 && ra.state()["myShips"][0]["rot"] == 0);
    check("no shots yet", ra.state()["shots"].empty() && ra.state()["outgoing"].empty() && ra.state()["incoming"].empty());

    // ---- a shot on a B ship cell: B auto-answers; hit
    const vector<int> bShip = [&] { vector<int> v; const Bits b = bitsOf(fleetB); for (int i = 0; i < kCells; i++) if (b[i]) v.push_back(i); return v; }();
    const Bits aBits = bitsOf(fleetA);
    vector<int> aMiss;
    for (int i = 0; i < kCells; i++) if (!aBits[i]) aMiss.push_back(i);
    check("bob has 17 ship cells", bShip.size() == 17);
    check("alice fires at a bob ship cell", ra.shoot(bShip[0], why), why);
    pumpAll({&ra, &rb});
    check("bob's client answered automatically, showing a hit",
          ra.state()["outgoing"].size() == 1 && ra.state()["outgoing"][0]["hit"] == 1 &&
          rb.state()["incoming"].size() == 1 && rb.state()["incoming"][0]["hit"] == 1);
    check("it is bob's turn to shoot now", rb.state().value("phase", "") == "shoot" && ra.state().value("phase", "") == "wait");

    // ---- bob fires at an alice miss cell: alice auto-answers; miss
    check("bob fires at an alice empty cell", rb.shoot(aMiss[0], why), why);
    pumpAll({&ra, &rb});
    check("alice's client answered automatically, showing a miss",
          rb.state()["outgoing"].size() == 1 && rb.state()["outgoing"][0]["hit"] == 0 &&
          ra.state()["incoming"].size() == 1 && ra.state()["incoming"][0]["hit"] == 0);
    check("bob cannot shoot out of turn now", !rb.shoot(aMiss[1], why) && why == "not your turn", why);

    // ---- keep firing until bob's fleet is destroyed; bob's client auto-reveals
    size_t missIdx = 1;
    bool ok = true;
    for (size_t k = 1; k < bShip.size() && ok; k++) {
        if (!ra.shoot(bShip[k], why)) { ok = false; printf("  [dbg] A shot %zu refused: %s\n", k, why.c_str()); break; }
        pumpAll({&ra, &rb});
        if (k + 1 == bShip.size()) break;   // the last hit: bob's client reveals and the game ends
        if (rb.state().value("over", false)) { ok = false; printf("  [dbg] over too early at %zu\n", k); break; }
        if (!rb.shoot(aMiss[missIdx++], why)) { ok = false; printf("  [dbg] B shot refused: %s\n", why.c_str()); break; }
        pumpAll({&ra, &rb});
    }
    check("all 17 bob ship cells were hit, alternating with misses", ok);
    check("bob's fleet destroyed: the game is over and alice won",
          ra.state().value("over", false) && ra.state().value("winner", -1) == 0 &&
          rb.state().value("over", false) && rb.state().value("winner", -1) == 0);
    check("phase is over on both sides", ra.state().value("phase", "") == "over" && rb.state().value("phase", "") == "over");
    check("alice sees bob's revealed fleet (five ships)", ra.state()["enemyShips"].size() == 5);
    check("bob's own ships stay visible to him", rb.state()["myShips"].size() == 5);

    // ---- a spectator
    {
        Room rc(idc, factory);
        check("spectator joins a room", rc.join(code, why), why);
        pumpAll({&ra, &rb, &rc});
        check("spectator sees the result and is not a player",
              rc.state().value("over", false) && rc.state().value("winner", -1) == 0 && rc.state().value("you", 9) == -1);
        check("spectator cannot shoot", !rc.shoot(0, why) && why.find("not a player") != string::npos, why);
    }

    // ---- turn timer: state carries turnStartMs, and an idle player's client forfeits after 2 min
    {
        auto bus4 = make_shared<gk::LoopbackBus>();
        auto f4 = [bus4]() { return gk::loopback(bus4); };
        Room ta(ida, f4), tb(idb, f4);
        string w;
        ta.create(w); pumpAll({&ta});
        tb.join(ta.code(), w); pumpAll({&ta, &tb});
        check("timer test: auto-started", ta.state().value("started", false) && tb.state().value("started", false));
        ta.placeFleet(fleetA, w); pumpAll({&ta, &tb});
        tb.placeFleet(fleetB, w); pumpAll({&ta, &tb});
        check("turnStartMs is in the state and positive", ta.state()["turnStartMs"].get<int64_t>() > 0);
        check("turnTimeoutMs is 120000", ta.state()["turnTimeoutMs"] == 120000);
        check("ta fires first", ta.shoot(40, w), w);   // any legal cell
        pumpAll({&ta, &tb});
        check("now it is tb's turn", tb.state().value("phase", "") == "shoot");
        const int64_t t0 = wallMs();
        tb.pump(t0 + 60000);
        check("tb does not forfeit after 60 s", !tb.state().value("over", false));
        tb.pump(t0 + 125000);
        pumpAll({&ta, &tb});
        check("tb's client forfeits after 2 minutes of not firing", tb.state().value("over", false) && tb.state().value("winner", -1) == 0);
        check("ta sees the forfeit win", ta.state().value("over", false) && ta.state().value("winner", -1) == 0);
    }

    // ---- identity persists the room and the secret fleet across a restart
    {
        const string dir = "/tmp/bb_identity_test";
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
        string pub, salt0;
        vector<Ship> ships;
        vector<string> salts;
        {
            Identity i(dir);
            i.setName("zoe");
            pub = i.pub();
            i.setRoom("ABCDAAAA", "creator");
            i.saveFleet("ABCDAAAA", fleetA, [&] { vector<string> s; s.push_back(newSalt()); for (int k = 1; k < kCells; k++) s.push_back(newSalt()); return s; }());
        }
        {
            Identity i(dir);
            check("identity survives a restart", i.pub() == pub && i.name() == "zoe" && i.roomCode() == "ABCDAAAA" && i.roomRole() == "creator");
            check("the fleet and its salts survive a restart", i.loadFleet("ABCDAAAA", ships, salts) &&
                  ships.size() == 5 && salts.size() == (size_t)kCells && ships[0].type == 0);
            check("a fleet from another room is not loaded", !i.loadFleet("ZZZZZZZZ", ships, salts));
            i.clearRoom();
        }
        {
            Identity i(dir);
            check("leaving clears the room and the fleet", i.roomCode().empty() && !i.loadFleet("ABCDAAAA", ships, salts));
        }
        std::filesystem::remove_all(dir, ec);
    }

    // ---- while waiting (not started), the open and the join are re-posted every 20 s
    {
        auto bus5 = make_shared<gk::LoopbackBus>();
        auto f5 = [bus5]() { return gk::loopback(bus5); };
        Room wa(ida, f5);
        string w;
        wa.create(w); wa.pump(wallMs());
        const size_t n0 = bus5->sent.size();
        wa.pump(wallMs() + 21000);
        check("the creator re-posts its open after 20 s while waiting", bus5->sent.size() == n0 + 1);
        Room wb(idb, f5);
        wb.join(wa.code(), w); wb.pump(wallMs());
        const size_t n1 = bus5->sent.size();
        wb.pump(wallMs() + 21000);
        check("the joiner re-posts its join after 20 s while waiting", bus5->sent.size() == n1 + 1);
    }

    // ---- the open-tables board (same as Fourline's, with this game's topic)
    {
        auto bus3 = make_shared<gk::LoopbackBus>();
        auto f3 = [bus3]() { return gk::loopback(bus3); };
        Room zc(idc, f3);
        string w;
        check("creator opens a room for the tables board", zc.create(w), w);
        Tables tables(f3);
        check("the tables topic is a valid Delivery content topic", kTablesTopic == string("/basecamp-battleship/1/tables/json"));
        tables.announce(zc.lastMessage());
        tables.pump(wallMs());
        check("the open message is listed as an open table", tables.list().size() == 1 &&
              tables.list()[0]["room"] == zc.code() && tables.list()[0]["name"] == "carol");
        json tampered = json::parse(zc.lastMessage());
        tampered["name"] = "mallory";
        auto raw = gk::loopback(bus3);
        string st;
        raw->up(kTablesTopic, [](const string&, vector<unsigned char>) {}, st);
        string why2;
        const string body = tampered.dump();
        raw->send(kTablesTopic, vector<unsigned char>(body.begin(), body.end()), why2);
        tables.pump(wallMs());
        check("a tampered table announcement is not listed", tables.list().size() == 1 && tables.list()[0]["name"] == "carol");
        tables.pump(wallMs() + 16LL * 60 * 1000);
        check("a 16-minute-old table is no longer listed", tables.list().empty());
    }

    printf(fails == 0 ? "  PASS — all basecamp battleship room checks\n" : "  %d FAILED\n", fails);
    return fails == 0 ? 0 : 1;
}
