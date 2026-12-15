// gk::mp: games played to the end over the loopback, and the attacks the layer must refuse.
#include <cstdio>
#include <filesystem>
#include <map>
#include <random>
#include <set>
#include <unistd.h>
#include "mp.h"
#include "mp_games.h"

using namespace gk::mp;
using nlohmann::json;

static int fails = 0, passes = 0;
#define CHECK(c) do { if (c) passes++; else { fails++; printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

static const int64_t kT0 = 1765800000000;

// N players on one loopback, the creator at seat 0, roster signed.
struct Table {
    Spec spec;
    std::shared_ptr<LoopbackHub> hub = std::make_shared<LoopbackHub>();
    int64_t now = kT0;
    std::vector<std::unique_ptr<Player>> ps;
    std::string room;
    Table(Spec s, int n, OpenRules rules = {}, const std::string& dir = "") : spec(s) {
        rules.rules = spec.rulesVersion;
        rules.minSeats = 2;
        rules.maxSeats = std::max(n, 2);
        for (int i = 0; i < n; i++)
            ps.push_back(std::make_unique<Player>(spec, Key::make(), loopback(hub), dir.empty() ? "" : dir + "/p" + std::to_string(i),
                                                  [this] { return now; }));
        room = ps[0]->create(rules);
        for (int i = 1; i < n; i++) ps[(size_t)i]->join(room);
        settle();
        std::vector<std::string> pubs;
        for (auto& p : ps) pubs.push_back(p->key().pub());
        std::string why;
        ps[0]->roster(pubs, why);
        settle();
    }
    void settle() { while (hub->deliver()) {} }
    void tick(int64_t ms = 1000) { now += ms; }
    Room& r(int i) { return ps[(size_t)i]->room(); }
    void send(const json& m) { hub->queue.emplace_back(roomTopic(spec.id, room), m.dump()); hub->sent.emplace_back(roomTopic(spec.id, room), m.dump()); }
    bool agree() {   // every player (and a spectator fed everything) rebuilt the same game
        Room spectator(spec, room);
        for (auto& [t, b] : hub->sent) spectator.add(b, now);
        bool ok = true;
        for (auto& p : ps) {
            Room& x = p->room();
            ok = ok && x.stateHash() == spectator.stateHash() && x.phase() == spectator.phase() && x.winners() == spectator.winners() &&
                 x.round() == spectator.round();
        }
        return ok;
    }
    // Each step every player acts in its due slots through bot(i, due); then everything is delivered.
    template <class Bot> int play(Bot bot, int steps = 10000) {
        int i = 0;
        for (; i < steps && !r(0).over(); i++) {
            tick();
            for (size_t k = 0; k < ps.size(); k++)
                for (auto& d : ps[k]->room().due())
                    if (d.seat == ps[k]->seat()) bot((int)k, d);
            settle();
        }
        return i;
    }
};

// ---- Bots ----

struct NimBot {
    explicit NimBot(Table* table) : t(table) {}
    Table* t;
    std::mt19937 rng{7};
    std::set<int> silent;   // seats that never act
    void operator()(int i, const Due& d) {
        if (silent.count(i)) return;
        const int left = static_cast<const mpt::Nim*>(t->r(i).game())->left();
        const int n = 1 + (int)(rng() % (uint32_t)std::min(3, left));
        std::string why;
        if (!t->ps[(size_t)i]->act(d.slot, {{"n", n}}, why)) printf("  nim act refused: %s\n", why.c_str());
    }
};

struct HighbidBot {
    struct Mine { json hand; std::string handSalt, bidSalt; std::vector<int> left; int bid = 0; };
    explicit HighbidBot(Table* table) : t(table) {}
    Table* t;
    std::mt19937 rng{11};
    std::map<int, Mine> mine;
    std::set<int> silent, noShow, badShow;
    std::map<int, json> fixedHand;
    void operator()(int i, const Due& d) {
        if (silent.count(i)) return;
        Player& p = *t->ps[(size_t)i];
        Mine& m = mine[i];
        json body;
        if (d.slot == "hand") {
            if (fixedHand.count(i)) m.hand = fixedHand[i];
            else {
                m.hand = json::array();
                int sum = 0;
                for (int k = 0; k < 3; k++) { int v = 1 + (int)(rng() % 5); sum += v; m.hand.push_back(v); }
            }
            for (auto& v : m.hand) m.left.push_back(v);
            m.handSalt = newSalt();
            body = {{"c", commit(mpt::Highbid::handData(m.hand), m.handSalt, t->room, 0, d.seat)}};
        } else if (d.slot == "seal") {
            const size_t k = rng() % m.left.size();
            m.bid = m.left[k];
            m.left.erase(m.left.begin() + (long)k);
            m.bidSalt = newSalt();
            body = {{"c", commit(std::to_string(m.bid), m.bidSalt, t->room, p.room().round(), d.seat)}};
        } else if (d.slot == "bid") {
            body = {{"bid", m.bid}, {"salt", m.bidSalt}};
        } else {
            if (noShow.count(i)) return;
            body = {{"hand", m.hand}, {"salt", badShow.count(i) ? newSalt() : m.handSalt}};
        }
        std::string why;
        if (!p.act(d.slot, body, why)) printf("  highbid act refused: %s\n", why.c_str());
    }
};

// The message a seat signed in a slot, from the hub (what everyone saw).
static json find(Table& t, const std::string& kind, int64_t round, int seat) {
    for (auto& [tp, b] : t.hub->sent) {
        json m = json::parse(b);
        if (m["kind"] == kind && m["round"] == round && m["seat"] == seat) return m;
    }
    return nullptr;
}

static bool hasProblem(const Room& r, const std::string& what) {
    for (auto& p : r.problems()) if (p.find(what) != std::string::npos) return true;
    return false;
}

// ---- Games to the end ----

static void testNim(int seats) {
    printf("nim, %d seats\n", seats);
    OpenRules rules;
    rules.params = {{"stones", seats * 4}};
    Table t(mpt::nimSpec(), seats, rules);
    NimBot bot{&t};
    t.play(std::ref(bot));
    CHECK(t.r(0).phase() == "over");
    CHECK(t.r(0).winners().size() == 1);
    CHECK(t.agree());
    CHECK(t.r(0).equivocations().empty());
}

static void testHighbid(int seats) {
    printf("highbid, %d seats\n", seats);
    Table t(mpt::highbidSpec(), seats);
    HighbidBot bot{&t};
    t.play(std::ref(bot));
    CHECK(t.r(0).phase() == "over");
    CHECK(!t.r(0).winners().empty());
    CHECK(t.r(0).round() == 8);   // hand, 3 x (seal, bid), show
    CHECK(t.agree());
    const json v = t.r(0).view(-1);   // a spectator: no hand, no salt
    CHECK(v.dump().find("salt") == std::string::npos && !v.contains("hand"));
    for (int s = 0; s < seats; s++) CHECK(!v["cheated"][(size_t)s].get<bool>());
}

// ---- The five Battleship attacks ----

// 1: a third party's back-dated open can't take the room over.
static void attackBackdatedOpen() {
    printf("attack 1: a back-dated open from a third party\n");
    Table t(mpt::nimSpec(), 2);
    const std::string creator = t.r(1).open()["pub"];
    Key mallory = Key::make();
    OpenRules rules;
    rules.maxSeats = 2;
    json open2 = makeOpen(mallory, "nim", rules, kT0 - 3600 * 1000);
    CHECK(msgId(open2) != t.room);
    CHECK(t.r(1).add(open2.dump(), t.now) == "not this room's open");
    json fake = open2;   // the same open, aimed at this room
    fake["room"] = t.room;
    sign(fake, mallory);
    CHECK(!t.r(1).add(fake.dump(), t.now).empty());
    json ros = {{"v", 1}, {"game", "nim"}, {"room", t.room}, {"kind", "roster"}, {"round", 0}, {"slot", ""}, {"seat", 0},
                {"prev", t.room}, {"state", ""}, {"when", t.now}, {"body", {{"seats", {mallory.pub(), t.ps[1]->key().pub()}}}}};
    sign(ros, mallory);
    CHECK(t.r(1).add(ros.dump(), t.now) == "a roster not signed by the creator");
    json act = {{"v", 1}, {"game", "nim"}, {"room", t.room}, {"kind", "act"}, {"round", 0}, {"slot", "take"}, {"seat", 0},
                {"prev", ""}, {"state", t.r(1).stateHash()}, {"when", t.now}, {"body", {{"n", 3}}}};
    sign(act, mallory);
    CHECK(t.r(1).add(act.dump(), t.now) == "not seated there");
    CHECK(t.r(1).open()["pub"] == creator && t.r(1).roster()[0] == creator && t.r(1).phase() == "playing");
    NimBot bot{&t};
    t.play(std::ref(bot));
    CHECK(t.r(1).phase() == "over" && t.agree());
}

// 2: re-posting a different act for a filled slot is equivocation: that seat is out, the move isn't swapped.
static void attackReshoot() {
    printf("attack 2: a second, different act for a filled slot\n");
    Table t(mpt::nimSpec(), 2);
    std::string why;
    t.tick(); t.ps[0]->act("take", {{"n", 1}}, why); t.settle();
    t.tick(); t.ps[1]->act("take", {{"n", 1}}, why); t.settle();
    CHECK(t.r(1).round() == 2);
    json first = find(t, "act", 0, 0);
    json again = first;   // same round, slot and state: a better move, signed again
    again["body"]["n"] = 3;
    again["when"] = t.now;
    sign(again, t.ps[0]->key());
    t.send(again);
    t.settle();
    for (int i = 0; i < 2; i++) {
        CHECK(t.r(i).phase() == "over");
        CHECK(t.r(i).winners() == std::vector<int>{1});
        CHECK(static_cast<const mpt::Nim*>(t.r(i).game())->left() == 21);   // seat 0 out from round 0: no move of it counts
        CHECK(t.r(i).equivocations().size() == 1 && t.r(i).equivocations()[0].seat == 0);
    }
    CHECK(t.agree());

    printf("attack 2b: three seats, the cheat is out and the others play on\n");
    Table u(mpt::nimSpec(), 3);
    u.tick(); u.ps[0]->act("take", {{"n", 1}}, why); u.settle();
    u.tick(); u.ps[1]->act("take", {{"n", 2}}, why); u.settle();
    json f = find(u, "act", 1, 1);
    f["body"]["n"] = 1;
    sign(f, u.ps[1]->key());
    u.send(f);
    u.settle();
    CHECK(!u.r(0).live()[1] && u.r(0).round() == 1);   // round 1 replayed without seat 1
    NimBot bot{&u};
    u.play(std::ref(bot));
    CHECK(u.r(2).phase() == "over" && u.r(2).winners().size() == 1 && u.r(2).winners()[0] != 1);
    CHECK(u.agree());
}

// 3: re-sending a different setup commitment (a moved fleet) is equivocation too.
static void attackMovedFleet() {
    printf("attack 3: a second, different setup commitment\n");
    for (int seats : {2, 3}) {
        Table t(mpt::highbidSpec(), seats);
        HighbidBot bot{&t};
        t.tick();
        for (int i = 0; i < seats; i++) bot(i, {i, "hand"});
        t.settle();
        CHECK(t.r(0).round() == 1);
        json h = find(t, "act", 0, 1);
        h["body"]["c"] = commit("[9,9,9]", newSalt(), t.room, 0, 1);
        sign(h, t.ps[1]->key());
        t.send(h);
        t.settle();
        CHECK(!t.r(0).live()[1]);
        CHECK(!t.r(0).equivocations().empty());
        t.play(std::ref(bot));
        CHECK(t.r(0).phase() == "over");
        for (int w : t.r(0).winners()) CHECK(w != 1);
        if (seats == 2) CHECK(t.r(0).winners() == std::vector<int>{0});
        CHECK(t.agree());
    }
}

// 4: every seat reveals at the end, the winner too; a missing or wrong reveal loses.
static void attackNoReveal() {
    printf("attack 4: the end-of-game reveal\n");
    auto rig = [](Table& t, HighbidBot& b) {   // seat 0 holds the big numbers and wins every round
        b.fixedHand[0] = {5, 5, 5};
        for (size_t i = 1; i < t.ps.size(); i++) b.fixedHand[(int)i] = {1, 2, 3};
    };
    {   // a wrong reveal from the would-be winner
        Table t(mpt::highbidSpec(), 2);
        HighbidBot bot{&t};
        rig(t, bot);
        bot.badShow = {0};
        t.play(std::ref(bot));
        CHECK(t.r(1).phase() == "over");
        CHECK(t.r(1).view(-1)["points"][0] == 3);
        CHECK(t.r(1).view(-1)["cheated"][0] == true);
        CHECK(t.r(1).winners() == std::vector<int>{1});
        CHECK(t.agree());
    }
    {   // no reveal: the honest seat shows, the game waits for the winner, then times it out
        Table t(mpt::highbidSpec(), 2);
        HighbidBot bot{&t};
        rig(t, bot);
        bot.noShow = {0};
        t.play(std::ref(bot), 50);
        CHECK(t.r(1).phase() == "playing");
        CHECK(t.r(1).due().size() == 1 && t.r(1).due()[0].seat == 0 && t.r(1).due()[0].slot == "show");
        std::string why;
        CHECK(!t.ps[1]->skip(0, why));   // too early
        t.tick(kDefaultDeadlineMs);
        CHECK(t.ps[1]->skip(0, why));
        t.settle();
        CHECK(t.r(0).phase() == "over" && t.r(0).winners() == std::vector<int>{1});
        CHECK(t.agree());
    }
    {   // a cheat's hand: bids it never committed to
        Table t(mpt::highbidSpec(), 3);
        HighbidBot bot{&t};
        rig(t, bot);
        t.tick();
        for (int i = 0; i < 3; i++) bot(i, {i, "hand"});
        t.settle();
        bot.mine[0].left = {9, 9, 9};   // seat 0 bids 9s against a hand of 5s
        t.play(std::ref(bot));
        CHECK(t.r(2).view(-1)["cheated"][0] == true);
        for (int w : t.r(2).winners()) CHECK(w != 0);
        CHECK(t.agree());
    }
    {   // three seats: the leader withholds its reveal; the others skip it, and it loses
        Table t(mpt::highbidSpec(), 3);
        HighbidBot bot{&t};
        rig(t, bot);
        bot.noShow = {0};
        t.play(std::ref(bot), 50);
        t.tick(kDefaultDeadlineMs);
        std::string why;
        CHECK(t.ps[1]->skip(0, why));
        t.settle();
        CHECK(t.r(1).phase() == "playing");   // one of two others isn't a majority
        CHECK(t.ps[2]->skip(0, why));
        t.settle();
        CHECK(t.r(1).phase() == "over");
        CHECK(t.r(1).view(-1)["cheated"][0] == true);
        for (int w : t.r(1).winners()) CHECK(w != 0);
        CHECK(t.agree());
    }
}

// 5: a second roster from the creator voids the room; it can't eject a seat.
static void attackSecondRoster() {
    printf("attack 5: a second roster\n");
    Table t(mpt::nimSpec(), 3);
    std::string why;
    t.tick(); t.ps[0]->act("take", {{"n", 1}}, why); t.settle();
    json ros = t.r(0).composeRoster(t.ps[0]->key(), {t.ps[0]->key().pub(), t.ps[1]->key().pub()}, t.now, why);
    t.send(ros);
    t.settle();
    for (int i = 0; i < 3; i++) {
        CHECK(t.r(i).phase() == "void");
        CHECK(t.r(i).winners().empty());
        CHECK(t.r(i).equivocations().size() == 1);
    }
    CHECK(!t.ps[1]->act("take", {{"n", 1}}, why));
    CHECK(t.agree());
}

// ---- Rules of the layer ----

static void testStateMismatch() {
    printf("a message made in another state\n");
    Table t(mpt::nimSpec(), 2);
    std::string why;
    json m = t.r(0).compose(t.ps[0]->key(), "act", "take", {{"n", 2}}, -1, t.now, why);
    m["state"] = std::string(64, 'a');
    sign(m, t.ps[0]->key());
    t.send(m);
    t.settle();
    CHECK(hasProblem(t.r(1), "state mismatch"));
    CHECK(t.r(1).round() == 0 && t.r(1).due().size() == 1);
    CHECK(t.ps[0]->act("take", {{"n", 2}}, why));   // the right state: accepted, and not equivocation
    t.settle();
    CHECK(t.r(1).round() == 1 && t.r(1).equivocations().empty());
}

static void testEarlySkip() {
    printf("a skip before the deadline\n");
    Table t(mpt::nimSpec(), 2);
    t.tick(30 * 1000);
    std::string why;
    CHECK(!t.ps[1]->skip(0, why));
    json m = t.r(1).compose(t.ps[1]->key(), "skip", "take", json::object(), 0, t.now, why);
    t.send(m);
    t.settle();
    CHECK(hasProblem(t.r(0), "skip too early"));
    CHECK(t.r(0).phase() == "playing");
    t.tick(kDefaultDeadlineMs);   // once the deadline has passed, a skip counts (the early one did no harm)
    CHECK(t.ps[1]->skip(0, why));
    t.settle();
    CHECK(t.r(0).phase() == "over" && t.r(0).winners() == std::vector<int>{1} && t.r(0).equivocations().empty());
}

static void testFutureDated() {
    printf("a message from the future\n");
    Table t(mpt::nimSpec(), 2);
    std::string why;
    json m = t.r(0).compose(t.ps[0]->key(), "act", "take", {{"n", 1}}, -1, t.now + 2 * kSkewMs, why);
    CHECK(t.r(1).add(m.dump(), t.now) == "dated in the future");
    CHECK(t.r(1).round() == 0);
    json skip = t.r(1).compose(t.ps[1]->key(), "skip", "take", json::object(), 0, t.now + kDefaultDeadlineMs, why);
    CHECK(t.r(0).add(skip.dump(), t.now) == "dated in the future");
    CHECK(t.r(0).phase() == "playing");
}

static void testBackdated() {
    printf("a back-dated message in a seat's chain\n");
    Table t(mpt::nimSpec(), 2);
    std::string why;
    t.tick(10 * 60 * 1000);
    t.ps[0]->act("take", {{"n", 1}}, why); t.settle();
    t.tick(); t.ps[1]->act("take", {{"n", 1}}, why); t.settle();
    json m = t.r(0).compose(t.ps[0]->key(), "act", "take", {{"n", 1}}, -1, t.now - 2 * kSkewMs, why);
    t.send(m);
    t.settle();
    CHECK(hasProblem(t.r(1), "back-dated"));
    CHECK(t.r(1).round() == 2);
    json bad = t.r(0).compose(t.ps[0]->key(), "act", "take", {{"n", 1}}, -1, kT0 - 1000, why);   // before the open
    CHECK(t.r(1).add(bad.dump(), t.now) == "dated before the open");
}

static void testTimeout2p() {
    printf("two seats: a timeout ends the game for the claimant\n");
    Table t(mpt::nimSpec(), 2);
    std::string why;
    t.tick(); t.ps[0]->act("take", {{"n", 2}}, why); t.settle();
    t.tick(kDefaultDeadlineMs - 2000);
    CHECK(!t.ps[0]->skip(1, why));
    t.tick(2000);
    CHECK(t.ps[0]->skip(1, why));
    t.settle();
    for (int i = 0; i < 2; i++) CHECK(t.r(i).phase() == "over" && t.r(i).winners() == std::vector<int>{0});
    CHECK(t.agree());
}

// Every time seat `who` is due, the deadline passes and `by` skip it.
static void skipWhenDue(Table& t, int who, std::vector<int> by, int times) {
    for (int k = 0; k < times; k++) {
        NimBot bot{&t};
        for (int g = 0; g < 20 && !(t.r(0).due().size() && t.r(0).due()[0].seat == who); g++) {
            t.tick();
            for (size_t i = 0; i < t.ps.size(); i++)
                for (auto& d : t.r((int)i).due()) if (d.seat == (int)i && (int)i != who) bot((int)i, d);
            t.settle();
        }
        t.tick(kDefaultDeadlineMs);
        std::string why;
        for (int s : by) if (!t.ps[(size_t)s]->skip(who, why)) printf("  skip refused: %s\n", why.c_str());
        t.settle();
    }
}

static void testSkipRemove() {
    printf("three seats: a skip is a pass; the host removes after 3 skips\n");
    OpenRules rules;
    rules.params = {{"stones", 60}};
    Table t(mpt::nimSpec(), 3, rules);
    skipWhenDue(t, 2, {0, 1}, 1);
    CHECK(t.r(0).live()[2] && t.r(0).skipStreak(2) == 1 && t.r(0).phase() == "playing");
    std::string why;
    CHECK(!t.ps[0]->remove(2, why));
    json early = t.r(0).compose(t.ps[0]->key(), "remove", "", json::object(), 2, t.now, why);
    t.send(early);
    t.settle();
    CHECK(t.r(1).live()[2] && hasProblem(t.r(1), "remove refused"));
    skipWhenDue(t, 2, {0, 1}, 2);
    CHECK(t.r(0).skipStreak(2) == 3);
    CHECK(!t.ps[1]->remove(2, why) || t.r(0).live()[2]);   // seat 1 alone: not the host, not a majority
    t.settle();
    CHECK(t.r(2).live()[2]);
    CHECK(t.ps[0]->remove(2, why));
    t.settle();
    for (int i = 0; i < 3; i++) CHECK(!t.r(i).live()[2]);
    NimBot bot{&t};
    bot.silent = {2};
    t.play(std::ref(bot));
    CHECK(t.r(0).phase() == "over" && t.r(0).winners().size() == 1 && t.r(0).winners()[0] != 2);
    CHECK(t.agree());

    printf("four seats: the host is gone; a majority skips and removes it\n");
    Table u(mpt::nimSpec(), 4, rules);
    skipWhenDue(u, 0, {1, 2}, 3);
    CHECK(u.r(1).skipStreak(0) == 3 && u.r(1).live()[0]);
    CHECK(u.ps[1]->remove(0, why));
    u.settle();
    CHECK(u.r(1).live()[0]);   // one of three: not yet
    CHECK(u.ps[2]->remove(0, why));
    u.settle();
    CHECK(!u.r(1).live()[0] && !u.r(3).live()[0]);
    CHECK(u.agree());
}

static void testLateAct() {
    printf("a late act after a skip quorum\n");
    Table t(mpt::nimSpec(), 3);
    std::string why;
    t.tick(); t.ps[0]->act("take", {{"n", 1}}, why); t.settle();
    t.tick(); t.ps[1]->act("take", {{"n", 1}}, why); t.settle();
    t.tick(kDefaultDeadlineMs);
    json late = t.r(2).compose(t.ps[2]->key(), "act", "take", {{"n", 3}}, -1, t.now, why);
    CHECK(t.ps[0]->skip(2, why) && t.ps[1]->skip(2, why));
    t.settle();
    const std::string before = t.r(0).stateHash();
    CHECK(t.r(0).round() == 3 && static_cast<const mpt::Nim*>(t.r(0).game())->left() == 19);
    t.send(late);
    t.settle();
    for (int i = 0; i < 3; i++) CHECK(t.r(i).stateHash() == before && static_cast<const mpt::Nim*>(t.r(i).game())->left() == 19);
    CHECK(t.agree());
}

static void testLog() {
    printf("rebuild from the local log\n");
    const std::string dir = (std::filesystem::temp_directory_path() / ("gk-mp-test-" + std::to_string(::getpid()))).string();
    std::filesystem::remove_all(dir);
    {
        Table t(mpt::highbidSpec(), 3, {}, dir);
        HighbidBot bot{&t};
        t.play(std::ref(bot), 4);   // half way
        for (int i = 0; i < 3; i++) {
            Room again(mpt::highbidSpec(), t.room, dir + "/p" + std::to_string(i) + "/mp/" + t.room + ".log");
            CHECK(again.stateHash() == t.r(i).stateHash() && again.round() == t.r(i).round() && again.phase() == "playing");
        }
        t.play(std::ref(bot));
        Room again(mpt::highbidSpec(), t.room, dir + "/p1/mp/" + t.room + ".log");
        CHECK(again.stateHash() == t.r(1).stateHash() && again.winners() == t.r(1).winners() && again.phase() == "over");
        // A player that restarts joins from its log and plays on.
        Player p(mpt::highbidSpec(), t.ps[2]->key(), loopback(std::make_shared<LoopbackHub>()), dir + "/p2", [] { return kT0; });
        p.join(t.room);
        CHECK(p.room().stateHash() == t.r(2).stateHash() && p.seat() == 2);
    }
    std::filesystem::remove_all(dir);
}

static void shuffled(const char* what, Table& t, int perms) {
    printf("arrival order: %s\n", what);
    std::vector<std::string> all;
    for (auto& [tp, b] : t.hub->sent) all.push_back(b);
    std::mt19937 rng(5);
    for (int k = 0; k < perms; k++) {
        std::vector<std::string> v = all;
        std::shuffle(v.begin(), v.end(), rng);
        if (k % 2) v.insert(v.end(), all.begin(), all.begin() + (long)(all.size() / 3));   // with repeats
        Room x(t.spec, t.room);
        for (auto& b : v) x.add(b, t.now);
        CHECK(x.stateHash() == t.r(0).stateHash() && x.winners() == t.r(0).winners() && x.phase() == t.r(0).phase() &&
              x.round() == t.r(0).round() && x.equivocations().size() == t.r(0).equivocations().size());
    }
}

static void testShuffle() {
    Table a(mpt::highbidSpec(), 4);
    HighbidBot ba{&a};
    ba.noShow = {3};
    a.play(std::ref(ba), 60);
    a.tick(kDefaultDeadlineMs);
    std::string why;
    for (int i = 0; i < 3; i++) a.ps[(size_t)i]->skip(3, why);
    a.settle();
    CHECK(a.r(0).phase() == "over");
    shuffled("highbid, 4 seats, a skip", a, 30);

    Table b(mpt::nimSpec(), 3);
    NimBot bb{&b};
    b.play(std::ref(bb), 3);
    json f = find(b, "act", 1, 1);
    f["body"]["n"] = f["body"]["n"] == 1 ? 2 : 1;
    sign(f, b.ps[1]->key());
    b.send(f);
    b.settle();
    b.play(std::ref(bb));
    CHECK(b.r(0).phase() == "over" && b.r(0).equivocations().size() == 1);
    shuffled("nim, 3 seats, an equivocation", b, 30);
}

static void testEnvelope() {
    printf("the envelope\n");
    Key k = Key::make();
    json m = makeOpen(k, "nim", {}, kT0);
    CHECK(checkEnvelope(m).empty());
    json t = m; t["body"]["name"] = "x"; CHECK(checkEnvelope(t) == "bad signature");
    t = m; t["extra"] = 1; CHECK(!checkEnvelope(t).empty());
    t = m; t["body"]["f"] = 1.5; sign(t, k); CHECK(!checkEnvelope(t).empty());
    // Whitespace and key order don't change the id.
    json re = json::parse(m.dump(2));
    CHECK(msgId(re) == msgId(m));
    Room r(mpt::nimSpec(), msgId(m));
    std::string big(kMaxBytes + 1, 'x');
    CHECK(r.add(big, kT0) == "too big");
    CHECK(r.add(m.dump(), kT0).empty() && r.phase() == "waiting for the roster");
    CHECK(r.add(m.dump(4), kT0) == "duplicate");
    const std::string salt = newSalt(), room = msgId(m);
    const std::string c = commit("7", salt, room, 3, 1);
    CHECK(openCommit(c, "7", salt, room, 3, 1));
    CHECK(!openCommit(c, "8", salt, room, 3, 1) && !openCommit(c, "7", salt, room, 4, 1) && !openCommit(c, "7", salt, room, 3, 2));
}

int main() {
    testEnvelope();
    for (int n : {2, 3, 12}) testNim(n);
    for (int n : {2, 3, 12}) testHighbid(n);
    attackBackdatedOpen();
    attackReshoot();
    attackMovedFleet();
    attackNoReveal();
    attackSecondRoster();
    testStateMismatch();
    testEarlySkip();
    testFutureDated();
    testBackdated();
    testTimeout2p();
    testSkipRemove();
    testLateAct();
    testLog();
    testShuffle();
    printf("\n%d checks passed, %d failed\n", passes, fails);
    return fails ? 1 : 0;
}
