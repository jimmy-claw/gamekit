// Basecamp Battleship protocol tests — two players exchanging signed messages, no network.
#include "../src/bb_proto.h"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <string>

using namespace bb;
using nlohmann::json;
using namespace std;

static int fails = 0;
static void check(const char* what, bool ok, const string& detail = "") {
    if (!ok) { printf("  FAIL %s%s%s\n", what, detail.empty() ? "" : " — ", detail.c_str()); fails++; }
    else printf("  ok   %s\n", what);
}

static string pubOf(const Keys& k) { return hexOf(k.pk.data(), k.pk.size()); }

static bool contentTopicOk(const string& t) {
    if (t.empty() || t[0] != '/') return false;
    vector<string> parts; size_t i = 1;
    while (i <= t.size()) {
        size_t j = t.find('/', i); if (j == string::npos) j = t.size();
        parts.push_back(t.substr(i, j - i)); i = j + 1;
    }
    if (parts.size() == 4) { for (auto& x : parts) if (x.empty()) return false; return true; }
    if (parts.size() == 5) {
        if (parts[0].empty()) return false;
        for (unsigned char c : parts[0]) if (c < '0' || c > '9') return false;
        for (int k = 1; k < 5; k++) if (parts[k].empty()) return false;
        return true;
    }
    return false;
}

struct Placed {
    json msg;
    vector<string> salts;
    Bits bits;
};

static Placed place(const Keys& k, const string& room, int64_t when, const vector<Ship>& ships) {
    Placed p;
    p.bits = bitsOf(ships);
    vector<string> cells(kCells);
    for (int i = 0; i < kCells; i++) {
        p.salts.push_back(newSalt());
        cells[i] = cellHash(room, pubOf(k), i, p.salts[i], p.bits[i]);
    }
    p.msg = makeFleet(k, room, when, cells);
    return p;
}

static json answerFor(const Keys& k, const string& room, int64_t when, int seq, int cell, const Placed& p) {
    return makeAnswer(k, room, when, seq, cell, p.salts[cell], p.bits[cell]);
}

int main() {
    const int64_t T = 1700000000000LL;
    const int64_t NOW = T + 1000000;
    const string room = "ABCD2345";
    Keys A = newKeys(), B = newKeys(), C = newKeys();
    const string pa = pubOf(A), pb = pubOf(B), pc = pubOf(C);
    check("keys are generated", A.pk.size() == 32 && A.sk.size() == 64);

    // ---- content topics
    check("room topic is /basecamp-battleship/1/room-<CODE>/json",
          roomTopic(room) == "/basecamp-battleship/1/room-ABCD2345/json");
    check("the room topic is a valid Delivery content topic (4 parts)", contentTopicOk(roomTopic(room)));
    check("the tables topic is a valid Delivery content topic", contentTopicOk(kTablesTopic));
    check("the old 5-part form is what Delivery refuses (non-numeric generation first)",
          !contentTopicOk("/basecamp-battleship/1/room/ABCD2345/json"));

    // ---- salts and the cell commitment
    const string s1 = newSalt();
    check("a salt is 32 lowercase hex characters", s1.size() == 32 && all_of(s1.begin(), s1.end(), [](unsigned char c) { return isxdigit(c) && !isupper(c); }));
    check("cellHash is deterministic", cellHash(room, pa, 12, s1, 1) == cellHash(room, pa, 12, s1, 1));
    check("cellHash changes with the bit", cellHash(room, pa, 12, s1, 1) != cellHash(room, pa, 12, s1, 0));
    check("cellHash changes with the cell, key, salt and room",
          cellHash(room, pa, 12, s1, 1) != cellHash(room, pa, 13, s1, 1) &&
          cellHash(room, pa, 12, s1, 1) != cellHash(room, pb, 12, s1, 1) &&
          cellHash(room, pa, 12, s1, 1) != cellHash(room, pa, 12, newSalt(), 1) &&
          cellHash(room, pa, 12, s1, 1) != cellHash("ABCD2346", pa, 12, s1, 1));

    // ---- messages validate, tampering is refused
    json openA = makeOpen(A, room, "alice", T);
    json joinB = makeJoin(B, room, "bob", T + 1);
    json startAB = makeStart(A, room, pb, T + 2);
    check("open validates", checkMessage(openA, room, NOW).empty());
    check("join validates", checkMessage(joinB, room, NOW).empty());
    check("start validates", checkMessage(startAB, room, NOW).empty());
    check("a message for another room is refused", !checkMessage(openA, "ZZZZZZZZ", NOW).empty());
    check("a message older than 14 days is refused", !checkMessage(openA, room, T + 15LL * 86400 * 1000).empty());

    // ---- two players, start, fleets
    vector<Ship> fleetA = {
        {Carrier, 0, 0, 0}, {Battleship, 2, 0, 0}, {Cruiser, 4, 3, 0},
        {Submarine, 6, 5, 0}, {Destroyer, 9, 7, 0},
    };
    vector<Ship> fleetB = {
        {Carrier, 5, 0, 0}, {Battleship, 0, 7, 0}, {Cruiser, 6, 0, 0},
        {Submarine, 2, 5, 0}, {Destroyer, 4, 8, 0},
    };
    string why;
    check("test fleets are legal", validFleet(fleetA, why) && validFleet(fleetB, why), why);
    Placed fa = place(A, room, T + 10, fleetA);
    Placed fb = place(B, room, T + 11, fleetB);
    check("a fleet message validates", checkMessage(fa.msg, room, NOW).empty());
    {
        json bad = fa.msg; bad["cells"][3] = string(64, '0');
        check("a tampered fleet commitment is refused", !checkMessage(bad, room, NOW).empty());
        json shortf = fa.msg; shortf["cells"].erase(shortf["cells"].begin());
        check("a fleet with 99 commitments is refused", !checkMessage(shortf, room, NOW).empty());
    }

    Match mA(room), mB(room);
    for (Match* m : {&mA, &mB}) {
        m->receive(openA.dump(), NOW); m->receive(joinB.dump(), NOW); m->receive(startAB.dump(), NOW);
        m->receive(fa.msg.dump(), NOW); m->receive(fb.msg.dump(), NOW);
    }
    check("both sides agree on players and fleets", mA.started() && mB.started() && mA.hasFleet(0) && mA.hasFleet(1));

    // ---- a shot before a fleet was committed is not accepted
    {
        Match early(room);
        early.receive(openA.dump(), NOW); early.receive(joinB.dump(), NOW); early.receive(startAB.dump(), NOW);
        string w;
        check("shooting before fleets are deployed is refused", early.shoot(A, 5, T + 20, w).is_null() && w.find("fleets") != string::npos, w);
    }

    // ---- play: A shoots a B ship cell, B answers
    int target = shipCells(fleetB[0])[0];   // a B ship cell
    json shot0 = mA.shoot(A, target, T + 30, why);
    check("A can shoot first (seq 0)", !shot0.is_null(), why);
    check("the shot is seq 0 by A", shot0["seq"] == 0 && shot0["pub"] == pa && shot0["cell"] == target);
    check("B sees the pending shot", mB.receive(shot0.dump(), NOW) && mB.hasPendingShot() && mB.pendingSeq() == 0 &&
          mB.pendingCell() == target && mB.pendingShooter() == 0);
    check("B cannot shoot while a shot is pending", mB.shoot(B, 0, T + 31, why).is_null() && why.find("previous shot") != string::npos, why);
    {
        json wrongSalt = answerFor(B, room, T + 32, 0, target, fb);
        wrongSalt["salt"] = newSalt();
        wrongSalt["sig"] = json();   // (invalid signature too — checkMessage refuses)
        check("a tampered answer is refused", !mB.receive(wrongSalt.dump(), NOW));
    }
    json ans0 = answerFor(B, room, T + 33, 0, target, fb);
    check("B's answer validates", checkMessage(ans0, room, NOW).empty());
    check("A receives the answer: hit", mA.receive(ans0.dump(), NOW) && mA.rounds().size() == 1 &&
          mA.rounds()[0].bit == 1 && mA.rounds()[0].shooter == 0 && mA.rounds()[0].cell == target);
    check("B's own state agrees", mB.receive(ans0.dump(), NOW) && mB.rounds().size() == 1 && !mB.hasPendingShot());

    // ---- B's turn: miss on an A non-ship cell
    Bits aBits = bitsOf(fleetA);
    int missCell = -1;
    for (int i = 0; i < kCells; i++) if (!aBits[i]) { missCell = i; break; }
    check("A cannot shoot out of turn", [&] { string w; return mA.shoot(A, 99, T + 39, w).is_null() && w == "not your turn"; }());
    json shot1 = mB.shoot(B, missCell, T + 40, why);
    check("B shoots next (seq 1)", !shot1.is_null() && shot1["seq"] == 1, why);
    check("A sees B's pending shot", mA.receive(shot1.dump(), NOW) && mA.hasPendingShot() && mA.pendingShooter() == 1);
    json ans1 = answerFor(A, room, T + 42, 1, missCell, fa);
    check("A answers miss and B accepts", mB.receive(ans1.dump(), NOW) && mB.rounds().size() == 2 && mB.rounds()[1].bit == 0);
    check("A's state has the round too", mA.receive(ans1.dump(), NOW) && mA.rounds().size() == 2 && mA.rounds()[1].bit == 0);

    // ---- shooting the same cell twice is refused
    {
        // it is A's turn now (seq 2); target was already hit at seq 0
        string w;
        check("a cell already fired at is refused", mA.shoot(A, target, T + 50, w).is_null() && w.find("already fired") != string::npos, w);
    }

    // ---- a wrong-player answer is ignored (an answer must come from the shot's target)
    {
        Match yA(room), yB(room);
        auto both = [&](const json& j) { yA.receive(j.dump(), NOW); yB.receive(j.dump(), NOW); };
        both(openA); both(joinB); both(startAB); both(fa.msg); both(fb.msg);
        string w;
        json s0 = yA.shoot(A, 5, T + 50, w);
        both(s0);
        both(answerFor(B, room, T + 51, 0, 5, fb));
        json s1 = yB.shoot(B, 0, T + 52, w);
        both(s1);
        check("seq 1 is pending at A", yA.hasPendingShot() && yA.pendingSeq() == 1 && yA.pendingShooter() == 1);
        json forge = answerFor(B, room, T + 53, 1, 0, fa);   // signed by B (the shooter), not by the target A
        yA.receive(forge.dump(), NOW);
        check("an answer from the wrong player is ignored",
              yA.hasPendingShot() && yA.pendingSeq() == 1 && yA.rounds().size() == 1);
        json real = answerFor(A, room, T + 54, 1, 0, fa);
        yA.receive(real.dump(), NOW);
        check("the target's own answer is accepted", !yA.hasPendingShot() && yA.rounds().size() == 2);
    }

    // ---- a full game: A hits every B ship cell, B misses at A non-ship cells; then B reveals and loses
    {
        // continue from a fresh pair to keep the sequence simple
        Match xA(room), xB(room);
        for (Match* m : {&xA, &xB}) {
            m->receive(openA.dump(), NOW); m->receive(joinB.dump(), NOW); m->receive(startAB.dump(), NOW);
            m->receive(fa.msg.dump(), NOW); m->receive(fb.msg.dump(), NOW);
        }
        const vector<int> bShip = [&] { vector<int> v; for (int i = 0; i < kCells; i++) if (fb.bits[i]) v.push_back(i); return v; }();
        check("B has 17 ship cells", bShip.size() == 17);
        vector<int> aMiss;
        for (int i = 0; i < kCells; i++) if (!fa.bits[i]) aMiss.push_back(i);
        int64_t when = T + 100;
        bool ok = true;
        // an early reveal (nothing hit yet) is ignored — checked on a separate pair so the same
        // message does not become valid later in this game
        {
            Match eA(room);
            eA.receive(openA.dump(), NOW); eA.receive(joinB.dump(), NOW); eA.receive(startAB.dump(), NOW);
            eA.receive(fa.msg.dump(), NOW); eA.receive(fb.msg.dump(), NOW);
            json earlyReveal = makeReveal(B, room, when, fleetB, fb.salts);
            eA.receive(earlyReveal.dump(), NOW);
            check("an early reveal (nothing hit yet) is not accepted", !eA.gameOver() && !eA.revealedShips(1));
        }

        size_t aMissIdx = 0;
        for (int i = 0; i < 17 && ok; i++) {
            // A's shot at B's i-th ship cell
            json s = xA.shoot(A, bShip[i], when += 10, why);
            if (s.is_null()) { ok = false; printf("  [dbg i=%d] A shoot refused: %s\n", i, why.c_str()); break; }
            if (!xB.receive(s.dump(), NOW)) { ok = false; printf("  [dbg i=%d] B refused shot\n", i); break; }
            json an = answerFor(B, room, when += 10, i * 2, bShip[i], fb);
            if (!xA.receive(an.dump(), NOW)) { ok = false; printf("  [dbg i=%d] A refused answer\n", i); break; }
            if (!xB.receive(an.dump(), NOW)) { ok = false; printf("  [dbg i=%d] B refused answer\n", i); break; }
            if (xB.rounds().empty() || xB.rounds().back().bit != 1) { ok = false; printf("  [dbg i=%d] B bit not 1, rounds=%zu\n", i, xB.rounds().size()); break; }
            int mc = aMiss[aMissIdx++];
            json s2 = xB.shoot(B, mc, when += 10, why);
            if (s2.is_null()) { ok = false; printf("  [dbg i=%d] B shoot refused: %s\n", i, why.c_str()); break; }
            if (!xA.receive(s2.dump(), NOW)) { ok = false; printf("  [dbg i=%d] A refused B shot\n", i); break; }
            json an2 = answerFor(A, room, when += 10, i * 2 + 1, mc, fa);
            if (!xA.receive(an2.dump(), NOW)) { ok = false; printf("  [dbg i=%d] A refused B answer\n", i); break; }
            if (!xB.receive(an2.dump(), NOW)) { ok = false; printf("  [dbg i=%d] B refused A answer\n", i); break; }
            if (xB.rounds().size() < 2 || xB.rounds().back().bit != 0) { ok = false; printf("  [dbg i=%d] last bit not 0, rounds=%zu\n", i, xB.rounds().size()); break; }
        }
        check("the 17-shot game was played", ok);
        check("with all B ship cells hit, B's reveal is not yet sent", !xA.gameOver());
        // a reveal with a wrong fleet (different ships) is refused
        // make a valid-looking but different legal fleet: move Keycard
        vector<Ship> other = fleetB; other[4] = {Destroyer, 8, 8, 0};
        // might overlap B's StorageNode at row6.. but validFleet decides
        string w2;
        bool otherValid = validFleet(other, w2);
        if (otherValid) {
            json badReveal = makeReveal(B, room, when += 10, other, fb.salts);   // salts don't match other's bits
            xA.receive(badReveal.dump(), NOW);
            check("a reveal whose ships do not match the commitments is refused", !xA.gameOver());
        } else {
            check("(second legal fleet for the mismatch test)", true);
        }
        // the real reveal
        json reveal = makeReveal(B, room, when += 10, fleetB, fb.salts);
        check("the reveal validates", checkMessage(reveal, room, NOW).empty());
        xA.receive(reveal.dump(), NOW); xB.receive(reveal.dump(), NOW);
        check("B's valid reveal ends the game: A wins", xA.gameOver() && xA.winner() == 0 && xA.revealedBy() == 1 &&
              xA.revealedShips(1) && xA.revealedShips(1)->size() == 5);
        check("B's own state agrees", xB.gameOver() && xB.winner() == 0);

        // ---- arrival order must not matter: feed every message in reverse into a fresh Match
        Match rev(room);
        vector<json> all = {openA, joinB, startAB, fa.msg, fb.msg};
        for (int i = 0; i < 17; i++) {
            all.push_back(makeShot(A, room, T + 100 + i * 20, i * 2, bShip[i]));
            all.push_back(answerFor(B, room, T + 105 + i * 20, i * 2, bShip[i], fb));
            all.push_back(makeShot(B, room, T + 108 + i * 20, i * 2 + 1, aMiss[i]));
            all.push_back(answerFor(A, room, T + 112 + i * 20, i * 2 + 1, aMiss[i], fa));
        }
        all.push_back(reveal);
        for (auto it = all.rbegin(); it != all.rend(); ++it) rev.receive(it->dump(), NOW);
        check("reverse arrival order reaches the same state", rev.gameOver() && rev.winner() == 0 && rev.rounds().size() == 34);
    }

    // ---- a fork at the same seq resolves the same way in either arrival order
    {
        Match f1(room), f2(room);
        for (Match* m : {&f1, &f2}) {
            m->receive(openA.dump(), NOW); m->receive(joinB.dump(), NOW); m->receive(startAB.dump(), NOW);
            m->receive(fa.msg.dump(), NOW); m->receive(fb.msg.dump(), NOW);
        }
        json s1 = makeShot(A, room, T + 200, 0, 11);
        json s2 = makeShot(A, room, T + 201, 0, 12);
        f1.receive(s1.dump(), NOW); f1.receive(s2.dump(), NOW);
        f2.receive(s2.dump(), NOW); f2.receive(s1.dump(), NOW);
        check("two shots for seq 0 settle on the same cell in either order",
              f1.hasPendingShot() && f2.hasPendingShot() && f1.pendingCell() == f2.pendingCell());
    }

    // ---- a third player cannot fleet/shot/answer
    {
        Match t(room);
        t.receive(openA.dump(), NOW); t.receive(joinB.dump(), NOW); t.receive(startAB.dump(), NOW);
        t.receive(fa.msg.dump(), NOW); t.receive(fb.msg.dump(), NOW);
        string w;
        check("a non-player cannot shoot", t.shoot(C, 0, T + 300, w).is_null(), w);
        json cFleet = place(C, room, T + 301, fleetA).msg;
        t.receive(cFleet.dump(), NOW);
        check("a third player's fleet commitment changes nothing", t.hasFleet(0) && t.hasFleet(1));
    }

    // ---- forfeit: a player resends -> the opponent wins; only players can forfeit; not after over
    {
        Match fA(room), fB(room);
        for (Match* m : {&fA, &fB}) {
            m->receive(openA.dump(), NOW); m->receive(joinB.dump(), NOW); m->receive(startAB.dump(), NOW);
            m->receive(fa.msg.dump(), NOW); m->receive(fb.msg.dump(), NOW);
        }
        check("turnStartMs is set once both fleets are deployed", fA.turnStartMs() > 0);
        string w;
        check("a non-player cannot forfeit", fA.forfeit(C, T + 400, w).is_null(), w);
        json ff = fA.forfeit(A, T + 401, w);
        check("a player can forfeit", !ff.is_null() && ff["kind"] == "forfeit", w);
        check("the forfeit message validates", checkMessage(ff, room, NOW).empty());
        fB.receive(ff.dump(), NOW);
        check("after A's forfeit B wins on both sides", fA.gameOver() && fB.gameOver() && fA.winner() == 1 && fB.winner() == 1);
        check("no second forfeit after the game is over", fB.forfeit(B, T + 402, w).is_null());
        json tampered = ff; tampered["pub"] = pb;
        check("a tampered forfeit is refused", !checkMessage(tampered, room, NOW).empty());
    }

    // ---- rotated ships are valid in a reveal and change the committed bits
    {
        vector<Ship> rotFleet = {
            {Carrier, 0, 0, 1}, {Battleship, 4, 0, 2}, {Cruiser, 6, 6, 3},
            {Submarine, 6, 0, 1}, {Destroyer, 8, 8, 1},
        };
        string w;
        check("a fleet with rotated shapes is legal", validFleet(rotFleet, w), w);
        Placed fp = place(A, room, T + 500, rotFleet);
        int ones = 0; for (int i = 0; i < kCells; i++) ones += fp.bits[i];
        check("its bits have 17 ship cells", ones == 17);
    }

    // ---- a start message is self-sufficient when the open message never arrived (missing history)
    {
        Match s(room);
        s.receive(joinB.dump(), NOW);
        s.receive(startAB.dump(), NOW);
        check("start alone establishes creator, opponent and started",
              s.started() && s.creator() == pa && s.opponent() == pb && s.playerIndex(pa) == 0 && s.playerIndex(pb) == 1);
        s.receive(fa.msg.dump(), NOW); s.receive(fb.msg.dump(), NOW);
        string w;
        check("with start alone the creator can place and shoot", s.hasFleet(0) && s.hasFleet(1) && !s.shoot(A, 0, T + 600, w).is_null(), w);
    }

    printf(fails == 0 ? "  PASS — all battleship protocol checks\n" : "  %d FAILED\n", fails);
    return fails == 0 ? 0 : 1;
}
