// Bubble's tests: gamekit's test kit (sdk/test/testkit.h: replay, tamper, claim) with a bot,
// endless mode (scores however the game ends, giving up included), the claim's size, and a smoke
// test of the module surface (bubble_host) in-process.
// usage: game_test [games] [--show]
#include "bubble.h"
#include "bubble_host.h"
#include "bot.h"
#include "check.h"
#include "claim.h"
#include "score.h"
#include "testkit.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sodium.h>

using namespace bubble;
using nlohmann::json;
static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

// Endless: the bot plays until eaten (or gives up at a tick), the record checks unfinished, and
// the score is the size at the end; a score message for it passes verifyScore under the endless
// params and fails under the claim params.
static void endless(int games) {
    const gk::Spec sp = spec();
    const json ep = Params::endlessDefaults().toJson();
    gk::test::Options o;
    o.bot = bot; o.botEvery = kBotEvery; o.params = ep; o.pow = gk::Pow{3, 64};
    for (int i = 0; i < games; i++) {
        gk::Beacon b; b.id = 4242 + i; b.tsMs = 1000000; randombytes_buf(b.hash, 32);
        unsigned char pk[32], sk[64];
        crypto_sign_keypair(pk, sk);
        const std::string seed = gk::gameSeed("bubble", b, pk);
        // Give up at a tick on odd games (a recorded input), else play to the end.
        const int64_t giveUpAt = i % 2 ? 900 + 300 * i : -1;
        gk::test::Options oi = o;
        oi.bot = [giveUpAt](const gk::Game& g) { return giveUpAt >= 0 && g.tick() == giveUpAt ? kGiveUp : bot(g); };
        oi.botEvery = 1;
        gk::test::Played pl = gk::test::play(sp, seed, oi);
        json c = gk::checkGame(sp, seed, ep, oi.pow, pl.rec, true, true);
        CHECK(c.value("ok", false) && c.value("over", false), "endless %d: %s", i, c.dump().substr(0, 200).c_str());
        CHECK(giveUpAt < 0 || pl.ticks < giveUpAt || c.value("why", "") == "gave up", "endless %d: didn't give up: %s", i, c.dump().substr(0, 200).c_str());
        const int64_t size = c["summary"].value("body", (int64_t)0);
        json msg = gk::makeScore(sp, b, pk, sk, pl.rec, size, pl.ticks, 7, "bot");
        auto lookup = [&](uint64_t id, gk::Beacon& out, std::string& why, bool& un) { un = false; if (id != b.id) { why = "?"; return false; } out = b; return true; };
        json v = gk::verifyScore(sp, ep, oi.pow, msg, lookup);
        CHECK(v.value("ok", false) && v.value("score", (int64_t)0) == size, "endless %d score refused: %s", i, v.dump().c_str());
        json v2 = gk::verifyScore(sp, Params().toJson(), oi.pow, msg, lookup);
        CHECK(!v2.value("ok", false), "endless %d score accepted under the claim rules", i);
        json forged = msg; forged["score"] = size + 5;
        CHECK(!gk::verifyScore(sp, ep, oi.pow, forged, lookup).value("ok", false), "endless %d: a forged size passed", i);
        // For the Arcade's check (arcade/core/test/check_msgs): the messages, with their beacon.
        if (const char* f = getenv("SCORES_OUT")) {
            FILE* o = fopen(f, "a");
            if (o) { fprintf(o, "%s\n", json{{"msg", msg}, {"beacon", {{"id", b.id}, {"hash", gk::toHex(b.hash, 32)}, {"ts", b.tsMs}}}}.dump().c_str()); fclose(o); }
        }
        printf("endless %d: %s at %lld s, size %lld\n", i, c.value("why", "").c_str(), (long long)(pl.ticks / kTickHz), (long long)size);
    }
    // Giving up in a claim game is refused by the rules.
    Game g(gk::test::randomSeed(), Params());
    CHECK(!g.step(kGiveUp, {}).empty(), "a claim game took a give-up");
}

// How big a won claim game's claim is (the gifter takes at most kMaxClaimBytes, record included):
// the bot changes heading every 6 ticks (the host records a change at most every 200 ms).
static void claimSize(int games) {
    const gk::Spec sp = spec();
    gk::test::Options o; o.bot = bot; o.botEvery = 6; o.pow = gk::Pow{3, 64};
    int won = 0;
    size_t worst = 0;
    for (int i = 0; i < games; i++) {
        gk::test::Played pl = gk::test::play(sp, gk::test::randomSeed(), o);
        if (!pl.won) continue;
        won++;
        const size_t n = pl.rec.toBin().size();
        worst = std::max(worst, n);
        printf("claim size: won at %lld s, record %zu bytes (limit for the record ~%zu)\n", (long long)(pl.ticks / kTickHz), n, gk::kMaxClaimBytes - 120);
    }
    CHECK(won > 0, "the bot won no claim game");
    printf("claim size: largest record %zu bytes; a claim fits up to ~%zu\n", worst, gk::kMaxClaimBytes - 160);
}

static void smokeHost() {
    auto h = makeHost();
    json g = json::parse(h->newGame("{\"practice\":true,\"scored\":true}"));
    const std::string id = g.value("gameId", "");
    CHECK(g.value("ok", false) && g["params"].value("endless", false), "host: an endless game: %s", g.dump().substr(0, 200).c_str());
    json f;
    for (int i = 0; i < 20; i++) f = json::parse(h->frame(id, "{\"dx\":100,\"dy\":0,\"w\":800,\"h\":600}"));
    CHECK(f.value("ok", false) && f.contains("me") && f.contains("bots") && f["me"].value("endless", false), "host: frame: %s", f.dump().substr(0, 200).c_str());
    h->abandon(id);
    json c = json::parse(h->newGame("{\"practice\":true}"));
    CHECK(c.value("ok", false) && !c["params"].value("endless", false), "host: a claim game: %s", c.dump().substr(0, 200).c_str());
    printf("host: ok\n");
}

int main(int argc, char** argv) {
    if (sodium_init() < 0) return 2;
    gk::test::Options o;
    o.bot = bot;
    o.botEvery = kBotEvery;
    o.digestTicks = 45;
    o.games = argc > 1 ? atoi(argv[1]) : 6;
    o.scoreParams = Params::endlessDefaults().toJson();
    o.show = argc > 2 && !strcmp(argv[2], "--show");
    if (const char* v = getenv("WRITE_VECTORS")) o.vectorsOut = v;
    const gk::Spec sp = spec();
    gk::test::report(sp, o, std::max(2, o.games / 3), "default rules");
    fails += gk::test::run(sp, o);
    endless(4);
    claimSize(6);
    smokeHost();
    printf("%s (%d failures)\n", fails ? "FAILED" : "ok", fails);
    return fails ? 1 : 0;
}
