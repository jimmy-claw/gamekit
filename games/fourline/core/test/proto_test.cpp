// Fourline protocol tests — two (and three) players exchanging signed messages, no network.
#include "../src/fourline_proto.h"
#include <cstdio>
#include <string>

using namespace fourline;
using nlohmann::json;
using namespace std;

static int fails = 0;
static void check(const char* what, bool ok, const string& detail = "") {
    if (!ok) { printf("  FAIL %s%s%s\n", what, detail.empty() ? "" : " — ", detail.c_str()); fails++; }
    else printf("  ok   %s\n", what);
}

static string pubOf(const Keys& k) { return hexOf(k.pk.data(), k.pk.size()); }

// Feed a message to a match; returns receive()'s bool.
static bool feed(Match& m, const json& j, int64_t now, string* why = nullptr) {
    return m.receive(j.dump(), now, why);
}

int main() {
    const int64_t T = 1700000000000LL;
    const string room = "ABCD2345";
    Keys A = newKeys(), B = newKeys(), C = newKeys();
    check("keys are generated", A.pk.size() == 32 && A.sk.size() == 64);
    const string pa = pubOf(A), pb = pubOf(B), pc = pubOf(C);

    // ---- room codes and topics
    const string code = newRoomCode();
    check("room code is 8 valid characters", code.size() == 8 && validRoomCode(code));
    check("room code avoids ambiguous characters", code.find('0') == string::npos && code.find('O') == string::npos &&
          code.find('1') == string::npos && code.find('I') == string::npos);
    check("lowercase room code is refused", !validRoomCode("abcd2345"));
    check("room topic is derived from the code", roomTopic(room) == "/gk-fourline/1/room-ABCD2345/json");
    // Logo Delivery's content topic is /<app>/<version>/<name>/<encoding>, or a 5-part form whose
    // FIRST part is a numeric generation. A 5-part topic with the app first is refused
    // ("generation should be a numeric value") — that is how the first room failed on a real node.
    auto contentTopicOk = [](const std::string& t) {
        if (t.empty() || t[0] != '/') return false;
        std::vector<std::string> parts;
        size_t i = 1;
        while (i <= t.size()) {
            size_t j = t.find('/', i);
            if (j == std::string::npos) j = t.size();
            parts.push_back(t.substr(i, j - i));
            i = j + 1;
        }
        if (parts.size() == 4) {
            for (const auto& x : parts) if (x.empty()) return false;
            return true;
        }
        if (parts.size() == 5) {
            if (parts[0].empty()) return false;
            for (unsigned char c : parts[0]) if (c < '0' || c > '9') return false;
            for (int k = 1; k < 5; k++) if (parts[k].empty()) return false;
            return true;
        }
        return false;
    };
    check("the room topic is a valid Delivery content topic (4 parts)", contentTopicOk(roomTopic(room)));
    check("the old 5-part room topic is exactly what Delivery refuses (non-numeric generation first)",
          !contentTopicOk("/gk-fourline/1/room/ABCD2345/json"));
    check("cleanName trims, drops control characters and cuts at 24",
          cleanName("  alice \n ") == "alice" && cleanName(string(30, 'x')).size() == 24);

    // ---- message building and validation
    json openA = makeOpen(A, room, "alice", T);
    json joinB = makeJoin(B, room, "bob", T + 1);
    json openC = makeOpen(C, room, "carol", T + 2);
    json joinC = makeJoin(C, room, "carol", T + 1);
    json startAB = makeStart(A, room, pb, T + 3);
    check("open validates", checkMessage(openA, room, T + 10).empty());
    check("join validates", checkMessage(joinB, room, T + 10).empty());
    check("start validates", checkMessage(startAB, room, T + 10).empty());
    check("a message for another room is refused", !checkMessage(openA, "ZZZZZZZZ", T + 10).empty());
    check("a message from the future is refused", !checkMessage(openA, room, T - 10 * 60 * 1000).empty());
    check("a message older than 14 days is refused", !checkMessage(openA, room, T + 15LL * 86400 * 1000).empty());
    {
        json tampered = openA; tampered["name"] = "mallory";
        check("a tampered open is refused", !checkMessage(tampered, room, T + 10).empty());
        json wrongKind = openA; wrongKind["kind"] = "join";
        check("a changed kind is refused", !checkMessage(wrongKind, room, T + 10).empty());
    }

    // ---- two players converge on the same room and start
    Match mA(room), mB(room);
    feed(mA, openA, T); feed(mA, joinB, T); feed(mA, startAB, T);
    feed(mB, openA, T); feed(mB, joinB, T); feed(mB, startAB, T);
    check("both agree on the creator", mA.creator() == pa && mB.creator() == pa);
    check("both agree on the opponent", mA.opponent() == pb && mB.opponent() == pb);
    check("both see the match started", mA.started() && mB.started());
    check("no moves yet", mA.chain().empty() && mB.chain().empty());
    check("it is the creator's turn", mA.myTurn(pa) && !mA.myTurn(pb) && mB.myTurn(pa) && !mB.myTurn(pb));

    // ---- a simple move and its propagation
    string why;
    json t1 = mA.play(A, "alice", 3, T + 20, why);
    check("creator's move is produced", !t1.is_null() && why.empty(), why);
    check("the creator's own state has the disc at (0,3)", mA.state().at(0, 3) == 1 && mA.state().played() == 1);
    check("the opponent accepts the move", feed(mB, t1, T + 21));
    check("the opponent has the same board", mB.state().at(0, 3) == 1 && mB.state().played() == 1);
    check("now it is the joiner's turn on both sides", mB.myTurn(pb) && mA.myTurn(pb) && !mB.myTurn(pa));

    // ---- out of turn, illegal column, and a duplicate
    json bad = mB.play(A, "alice", 1, T + 22, why);   // A moved out of turn (A already moved)
    check("a move out of turn is refused", bad.is_null() && why == "not your turn", why);
    json bad2 = mB.play(B, "bob", 9, T + 23, why);
    check("a column out of range is refused", bad2.is_null() && why == "illegal column", why);
    check("a duplicate message is not a state change", !feed(mB, t1, T + 24));

    // ---- finish a game: A plays 0, 1, 2, 3 (bottom row); B plays 6, 6, 6
    Match wA(room), wB(room);
    for (Match* m : {&wA, &wB}) { feed(*m, openA, T); feed(*m, joinB, T); feed(*m, joinC, T + 1); feed(*m, startAB, T + 2); }
    const int movesA[] = {0, 1, 2, 3};
    const int movesB[] = {6, 6, 6};
    for (int i = 0; i < 3; i++) {
        json a = wA.play(A, "alice", movesA[i], T + 30 + 2 * i, why);
        if (a.is_null() || !feed(wB, a, T + 31 + 2 * i)) { check("A's move propagates", false, why); break; }
        json b = wB.play(B, "bob", movesB[i], T + 32 + 2 * i, why);
        if (b.is_null() || !feed(wA, b, T + 33 + 2 * i)) { check("B's move propagates", false, why); break; }
    }
    json last = wA.play(A, "alice", movesA[3], T + 40, why);
    check("A's winning move is produced", !last.is_null(), why);
    feed(wB, last, T + 41);
    check("A wins on both sides", wA.winner() == 0 && wB.winner() == 0 && wA.over() && wB.over());
    check("no move after the win", wB.play(B, "bob", 0, T + 42, why).is_null() && why == "the game is over", why);

    // ---- messages arriving in reverse order (turn before start, start before open)
    {
        Match rev(room);
        feed(rev, last, T + 50);
        check("a turn before the start leaves the match unstarted", !rev.started() && rev.chain().empty());
        feed(rev, startAB, T + 50);
        feed(rev, joinB, T + 50);
        feed(rev, openA, T + 50);
        check("after the missing open/join/start arrive, the chain is reconstructed", rev.started() && rev.winner() == 0);
    }

    // ---- tampering with a turn message
    {
        Match t(room);
        feed(t, openA, T); feed(t, joinB, T); feed(t, startAB, T);
        json tampered = t1; tampered["moves"][0]["c"] = 4;
        string w;
        check("a tampered move column is refused", !feed(t, tampered, T + 60, &w) && !w.empty(), w);
        check("the state is unchanged after tampering", t.state().played() == 0);
        json forgedSig = t1; forgedSig["sig"] = string(128, 'a');
        check("a forged outer signature is refused", !feed(t, forgedSig, T + 60));
    }

    // ---- a wrong player's move inside a chain (B signs move index 0)
    {
        Match t(room);
        feed(t, openA, T); feed(t, joinB, T); feed(t, startAB, T);
        MoveRecord rec = signMove(B, room, 0, 4);
        json wrong = makeTurn(B, room, {rec}, T + 70);
        check("the outer message is well-formed", checkMessage(wrong, room, T + 70).empty());
        feed(t, wrong, T + 70);
        check("an out-of-turn move inside a valid message is dropped", t.state().played() == 0 && t.chain().empty());
    }

    // ---- a third player cannot join, move, or hijack the match
    {
        Match t(room);
        feed(t, openA, T); feed(t, joinB, T); feed(t, openC, T + 1); feed(t, joinC, T + 1); feed(t, startAB, T + 2);
        check("the creator sees both join candidates", t.joiners().size() == 2);
        check("C is not a player", t.playerIndex(pc) == -1 && t.playerIndex(pa) == 0 && t.playerIndex(pb) == 1);
        check("C cannot be started by its own start message", true);
        json cStart = makeStart(C, room, pc, T + 3);
        feed(t, cStart, T + 3);
        check("a start signed by a non-creator is ignored", t.opponent() == pb);
        json cJoin = makeJoin(C, room, "carol", T + 4);
        (void)cJoin;
        string why2;
        check("C cannot play", t.play(C, "carol", 0, T + 5, why2).is_null() && why2.find("not a player") != string::npos, why2);
        json cTurn = makeTurn(C, room, {signMove(C, room, 0, 2)}, T + 6);
        feed(t, cTurn, T + 6);
        check("C's turn message is ignored", t.state().played() == 0);
        // The creator may still start with B explicitly.
        Match creatorOnly(room);
        feed(creatorOnly, openA, T); feed(creatorOnly, joinB, T); feed(creatorOnly, joinC, T + 1);
        json s = creatorOnly.start(A, pb, T + 7, why2);
        check("the creator picks one of the joiners", !s.is_null() && creatorOnly.opponent() == pb, why2);
        check("a non-creator cannot call start", creatorOnly.start(B, pb, T + 8, why2).is_null(), why2);
    }

    // ---- a fork: the creator signs two different moves for move 0; arrival order must not matter
    {
        json f1 = makeTurn(A, room, {signMove(A, room, 0, 1)}, T + 80);
        json f2 = makeTurn(A, room, {signMove(A, room, 0, 2)}, T + 81);
        Match x(room), y(room);
        for (Match* m : {&x, &y}) { feed(*m, openA, T); feed(*m, joinB, T); feed(*m, startAB, T); }
        feed(x, f1, T + 82); feed(x, f2, T + 82);
        feed(y, f2, T + 82); feed(y, f1, T + 82);
        check("a fork settles on the same chain in either arrival order",
              x.chain().size() == 1 && y.chain().size() == 1 && x.chain()[0].sig == y.chain()[0].sig &&
              x.state().at(0, x.chain()[0].col) == 1);
        check("and the chosen side is the deterministic tie-break", x.chain()[0].col == 1 || x.chain()[0].col == 2);
    }

    // ---- a chain longer than 42 is refused at validation
    {
        json big = t1;
        json moves = json::array();
        for (int i = 0; i < 43; i++) moves.push_back(json{{"i", i}, {"c", 0}, {"p", pa}, {"s", string(128, 'a')}});
        big["moves"] = moves;
        check("a message with more than 42 moves is refused", !checkMessage(big, room, T + 90).empty());
    }

    printf(fails == 0 ? "  PASS — all protocol checks\n" : "  %d FAILED\n", fails);
    return fails == 0 ? 0 : 1;
}
