// Skyway rules + gamekit SDK tests (no Qt, no Logos SDK):
// (1) a bot drives games; each record replays to the live game's state; (2) the record survives
// JSON and binary; (3) tampering is refused; (4) a claim round-trips through the gifter's check
// (native verifier, a fake beacon), and a wrong price, game or signature is refused.
// usage: game_test [games] [--show]
#include "skyway.h"
#include "check.h"
#include "claim.h"
#include "record.h"
#include <sodium.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <climits>
#include <fstream>

using namespace skyway;
using nlohmann::json;

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

// A bot: steers against the bend's pull, and picks its pedal by trying each (gas, coast, brake)
// a couple of seconds ahead on a copy of the game: no crash first, then little damage, then distance.
static int steerFor(const Game& g) {
    const Car& c = g.car;
    const Segment& s = g.seg(c.z);
    const int64_t pred = c.x - (int64_t)s.curve * c.v * c.v / 11944;
    const int64_t band = (s.flags & kNarrow) ? 500 : 1200;
    return pred > band ? kLeft : pred < -band ? kRight : 0;
}
static int pedalFor(const Game& g) {
    // A plain driver for the rollout: slows for bends ahead.
    const Car& c = g.car;
    int64_t want = g.vmax();
    for (int64_t k = 0; k < 14; k++) {
        const Segment& s = g.seg(c.z + k * kSeg);
        if (s.curve) want = std::min(want, 3300 / std::abs(s.curve) + k * 25);
    }
    return c.v < want ? kGas : (c.v > want + 60 ? kBrake : 0);
}
static int decide(const Game& g) {
    if (g.car.crane > 0 || g.car.air) return kGas;
    static const int pedals[3] = {kGas, 0, kBrake};
    int best = kGas;
    int64_t bestScore = INT64_MIN;
    for (int pi = 0; pi < 3; pi++) {
        Game sim = g;
        int64_t score = 0;
        const int64_t c0 = sim.crashes, d0 = sim.damage, z0 = sim.car.z;
        for (int t = 0; t < 70 && !sim.over(); t++) {
            const int pedal = t < 12 ? pedals[pi] : pedalFor(sim);
            sim.step(pedal | steerFor(sim), {});
            if (sim.crashes > c0) break;
        }
        score = (sim.crashes > c0 ? -1000000000 : 0) - (sim.damage - d0) * 400 + (sim.car.z - z0);
        if (score > bestScore) { bestScore = score; best = pedals[pi]; }
    }
    return best | steerFor(g);
}

static const gk::Pow kTestPow{3, 64};

static uint32_t findNonce(const unsigned char seed[32], int64_t chunk, const gk::Queued& qd) {
    for (uint32_t n = 0;; n++) if (gk::digestOk(kGameId, seed, (uint32_t)chunk, (uint32_t)qd.tick, qd.hash, n, kTestPow)) return n;
}

struct Played { std::string seed; gk::Record rec; uint32_t hash; bool won; int64_t ticks, deaths, chunks; int64_t damage = 0, lost = 0; std::string why; };

static Played play(const std::string& seedHex, const json& params, int digestDelay) {
    gk::Limits lim;
    std::string why;
    gk::Spec sp = spec();
    auto gp = sp.make(seedHex, params, lim, why);
    Game& g = static_cast<Game&>(*gp);
    unsigned char seed[32];
    gk::hex32(seedHex, seed);
    gk::Record rec;
    std::deque<std::pair<int64_t, uint32_t>> ready;   // (chunk, nonce) found
    int64_t readyAt = 0;
    while (!g.over()) {
        // Digestion takes digestDelay ticks per chunk (the workers' time).
        std::vector<std::pair<int64_t, uint32_t>> dig;
        std::vector<int64_t> ds;
        if (!g.queue().empty() && g.tick() >= readyAt) {
            const int64_t c = g.chunks();
            dig.push_back({c, findNonce(seed, c, g.queue()[0])});
            ds.push_back(c);
            readyAt = g.tick() + digestDelay;
        }
        const int in = g.tick() % 2 == 0 ? decide(g) : -1;
        rec.add(g.tick(), in, dig);
        const std::string err = g.step(in, ds);
        if (!err.empty()) { printf("step error: %s\n", err.c_str()); break; }
    }
    rec.end = g.tick();
    return {seedHex, rec, g.stateHash32(), g.won(), g.tick(), g.crashes, g.chunks(), g.damage, g.lost, g.why()};
}

static std::string randSeed() { unsigned char s[32]; randombytes_buf(s, 32); return gk::toHex(s, 32); }

int main(int argc, char** argv) {
    if (sodium_init() < 0) return 2;
    const int games = argc > 1 ? atoi(argv[1]) : 10;
    const bool show = argc > 2 && !strcmp(argv[2], "--show");
    const gk::Spec sp = spec();
    // The checks run on shorter races (2 laps); the default rules' bot results are reported.
    const json params = {{"goal", 16}, {"minTicks", 1800}};
    {
        int dw = 0;
        const int n = std::max(2, games / 2);
        for (int i = 0; i < n; i++) {
            Played pl = play(randSeed(), json::object(), 90);
            dw += pl.won ? 1 : 0;
            if (show) printf("default: %s %s %.0f s crashes %lld damage %lld lost %lld stamps %lld inputs %zu bin %zu B\n", pl.won ? "WON " : "lost", pl.why.c_str(), pl.ticks / 30.0,
                             (long long)pl.deaths, (long long)pl.damage, (long long)pl.lost, (long long)pl.chunks, pl.rec.inputs.size(), pl.rec.toBin().size());
        }
        printf("default rules: the bot won %d/%d\n", dw, n);
    }
    int won = 0;
    int64_t sumTicks = 0, sumDeaths = 0;
    Played last{};
    for (int i = 0; i < games; i++) {
        Played pl = play(randSeed(), params, 45);   // 1.5 s per chunk
        if (pl.won) { won++; sumTicks += pl.ticks; }
        sumDeaths += pl.deaths;
        if (show) printf("game %d: %s ticks %lld (%.0f s) crashes %lld stamps %lld inputs %zu bin %zu B\n", i, pl.won ? "WON " : "lost",
                         (long long)pl.ticks, pl.ticks / 30.0, (long long)pl.deaths, (long long)pl.chunks, pl.rec.inputs.size(), pl.rec.toBin().size());
        // (1) replay to the same state, (2) through JSON and binary
        std::vector<gk::Digest> dg;
        json r = gk::replay(sp, pl.seed, params, pl.rec, true, &dg);
        CHECK(r.value("ok", false) && r.value("hash", 0u) == pl.hash, "replay differs: %s", r.dump().c_str());
        gk::Record viaJson, viaBin;
        std::string why;
        CHECK(gk::Record::fromJson(sp, pl.rec.toJson(sp, pl.seed), viaJson, why), "json: %s", why.c_str());
        CHECK(gk::Record::fromBin(pl.rec.toBin(), viaBin, why), "bin: %s", why.c_str());
        CHECK(gk::replay(sp, pl.seed, params, viaBin, true, nullptr).value("hash", 0u) == pl.hash, "binary replay differs");
        if (pl.won) {
            json c = gk::checkGame(sp, pl.seed, params, kTestPow, pl.rec, false, true);
            CHECK(c.value("ok", false), "won game fails its check: %s", c.dump().c_str());
            last = pl;
        }
    }
    if (const char* vf = getenv("WRITE_VECTORS")) {
        // Records for the verifier's native-vs-wasm comparison (seed, params, record as Record::toBin hex).
        json out = json::array();
        for (int i = 0; i < 4; i++) {
            Played pl = play(randSeed(), params, 45);
            const auto bin = pl.rec.toBin();
            out.push_back({{"seed", pl.seed}, {"params", params}, {"record", gk::toHex(bin.data(), bin.size())}, {"won", pl.won}, {"hash", pl.hash}});
        }
        if (last.won) { const auto bin = last.rec.toBin(); out.push_back({{"seed", last.seed}, {"params", params}, {"record", gk::toHex(bin.data(), bin.size())}, {"won", true}, {"hash", last.hash}}); }
        std::ofstream(vf) << out.dump() << "\n";
    }
    printf("bot: %d/%d won, avg win %.0f s, avg crashes %.1f\n", won, games, won ? sumTicks / 30.0 / won : 0.0, (double)sumDeaths / std::max(1, games));
    CHECK(won > 0, "the bot never wins: rules too hard?");
    if (won == 0) { printf("%d failures\n", fails); return 1; }

    // (3) tampering
    {
        gk::Record t = last.rec;
        if (!t.inputs.empty()) t.inputs[t.inputs.size() / 2].second ^= 1;
        CHECK(!gk::checkGame(sp, last.seed, params, kTestPow, t, false, true).value("ok", false), "changed input accepted");
        t = last.rec;
        std::get<2>(t.digests[3]) += 1;
        CHECK(!gk::checkGame(sp, last.seed, params, kTestPow, t, false, true).value("ok", false), "changed nonce accepted");
        t = last.rec;
        t.digests.pop_back();
        CHECK(!gk::checkGame(sp, last.seed, params, kTestPow, t, false, true).value("ok", false), "missing digestion accepted");
        std::string other = last.seed; other[0] = other[0] == 'a' ? 'b' : 'a';
        CHECK(!gk::checkGame(sp, other, params, kTestPow, last.rec, false, true).value("ok", false), "other seed accepted");
    }

    // (4) a claim through the gifter's check: play a game seeded from a fake beacon + a game key.
    {
        gk::Beacon b; b.id = 4242; b.tsMs = 1000000;
        unsigned char pk[32], sk[64];
        std::string seedHex;
        Played pl;
        for (int tries = 0; tries < 30; tries++) {   // new beacon + key each try (the bot is deterministic)
            randombytes_buf(b.hash, 32);
            crypto_sign_keypair(pk, sk);
            seedHex = gk::gameSeed(kGameId, b, pk);
            pl = play(seedHex, params, 45);
            if (pl.won) break;
        }
        CHECK(pl.won, "no win on the beacon seed");
        gk::Claim c; c.game = kGameId; c.rulesVersion = kRulesVersion; c.beaconId = b.id; memcpy(c.pub, pk, 32); c.record = pl.rec.toBin();
        unsigned char action[32]; randombytes_buf(action, 32);
        const auto payload = gk::signClaim(c, sk, "logos-test", action, "");
        printf("claim payload: %zu bytes (%zu hex)\n", payload.size(), payload.size() * 2);
        CHECK(payload.size() <= gk::kMaxClaimBytes, "claim too big for the allocator (4096 B per request)");
        gk::GifterConfig cfg; std::string why;
        CHECK(gk::GifterConfig::fromJson({{"games", {{{"game", kGameId}, {"rulesVersion", kRulesVersion}, {"params", params}, {"pow", kTestPow.toJson()}, {"minChunks", 10}, {"minTicks", 1800}}}}}, cfg, why), "cfg: %s", why.c_str());
        auto lookup = [&](uint64_t id, gk::Beacon& out, std::string& w, bool& un) { un = false; if (id != b.id) { w = "unknown"; return false; } out = b; return true; };
        auto vf = [&](const gk::Allowed&) { return gk::nativeVerifier(sp); };
        const int64_t now = b.tsMs + (pl.ticks * 1000 / 30) + 5000;
        json req = {{"auth_type", gk::kAuthType}, {"domain", "logos-test"}, {"action_hex", gk::toHex(action, 32)}, {"payload_hex", gk::toHex(payload.data(), payload.size())}};
        json v = gk::verifyClaim(req, cfg, vf, lookup, now);
        CHECK(v.value("ok", false) && v.value("nullifier", "") == seedHex, "good claim refused: %s", v.dump().c_str());
        // other action (re-aimed), too early, a higher price, not allowlisted
        json r2 = req; unsigned char a2[32]; randombytes_buf(a2, 32); r2["action_hex"] = gk::toHex(a2, 32);
        CHECK(!gk::verifyClaim(r2, cfg, vf, lookup, now).value("ok", true), "re-aimed claim accepted");
        CHECK(!gk::verifyClaim(req, cfg, vf, lookup, b.tsMs + 1000).value("ok", true), "claim older than its beacon accepted");
        gk::GifterConfig dear = cfg; dear.games[0].pow.bits = 12;
        CHECK(!gk::verifyClaim(req, dear, vf, lookup, now).value("ok", true), "cheaper proofs accepted at a higher price");
        gk::GifterConfig none = cfg; none.games[0].game = "bubble";
        CHECK(!gk::verifyClaim(req, none, vf, lookup, now).value("ok", true), "game not on the allowlist accepted");
        if (show) printf("verdict: %s\n", v.dump().c_str());
    }
    printf("%s (%d failures)\n", fails ? "FAILED" : "ok", fails);
    return fails ? 1 : 0;
}
