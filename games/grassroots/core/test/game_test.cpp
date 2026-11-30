// Grassroots rules + gamekit SDK tests (no Qt, no Logos SDK):
// (1) a bot plays games; each record replays to the live game's state; (2) the record survives
// JSON and binary; (3) tampering is refused; (4) a claim round-trips through the gifter's check
// (native verifier, a fake beacon), and a wrong price, game or signature is refused.
// usage: game_test [games] [--show]
#include "grassroots.h"
#include "check.h"
#include "claim.h"
#include "record.h"
#include <sodium.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <deque>
#include <fstream>

using namespace grassroots;
using nlohmann::json;

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static const int DX[4] = {0, 1, 0, -1}, DY[4] = {-1, 0, 1, 0};

// A bot: walks to the nearest work it reaches well before any hunter could; if nothing is safe it
// runs to the neighbour furthest from the hunters. Encrypts when a hunter is close and it can.
static std::vector<int> dist(const Game& g, const std::vector<std::pair<int, int>>& from) {
    std::vector<int> d(kW * kH, 1 << 20);
    std::deque<int> q;
    for (auto [x, y] : from) { d[y * kW + x] = 0; q.push_back(y * kW + x); }
    while (!q.empty()) {
        const int c = q.front(); q.pop_front();
        for (int k = 0; k < 4; k++) {
            const int nx = c % kW + DX[k], ny = c / kW + DY[k], n = ny * kW + nx;
            if (g.wall(nx, ny) || d[n] <= d[c] + 1) continue;
            d[n] = d[c] + 1;
            q.push_back(n);
        }
    }
    return d;
}

static int decide(const Game& g) {
    std::vector<std::pair<int, int>> hs;
    for (const auto& h : g.hunters) { hs.push_back({h.m.x, h.m.y}); if (h.m.dir < 4) hs.push_back({h.m.x + DX[h.m.dir], h.m.y + DY[h.m.dir]}); }
    const std::vector<int> hd = dist(g, hs);
    const int me = g.me.y * kW + g.me.x;
    const bool close = hd[me] <= 3;
    const int enc = close && g.encrypt == 0 && g.chunks() >= kEncryptLevel && g.pieces >= kEncryptCost ? kEncryptBit : 0;
    const bool full = (int64_t)g.queue().size() >= g.p.maxStomach;
    std::vector<int> md(kW * kH, -1), first(kW * kH, -1);
    std::deque<int> q;
    md[me] = 0;
    q.push_back(me);
    while (!q.empty()) {
        const int c = q.front(); q.pop_front();
        if (c != me && !full && g.work(c % kW, c / kW)) return first[c] | enc;
        for (int k = 0; k < 4; k++) {
            const int nx = c % kW + DX[k], ny = c / kW + DY[k], n = ny * kW + nx;
            if (g.wall(nx, ny) || md[n] >= 0) continue;
            md[n] = md[c] + 1;
            if (md[n] * 4 >= hd[n] * 5 - 6) continue;   // a hunter gets there first (it's slower: 5/4)
            first[n] = c == me ? k : first[c];
            q.push_back(n);
        }
    }
    int best = kStop, bestD = hd[me];
    for (int k = 0; k < 4; k++) {
        const int nx = g.me.x + DX[k], ny = g.me.y + DY[k];
        if (!g.wall(nx, ny) && hd[ny * kW + nx] > bestD) { bestD = hd[ny * kW + nx]; best = k; }
    }
    return (full && !close ? kStop : best) | enc;
}

static const gk::Pow kTestPow{3, 64};

static uint32_t findNonce(const unsigned char seed[32], int64_t chunk, const gk::Queued& qd) {
    for (uint32_t n = 0;; n++) if (gk::digestOk(kGameId, seed, (uint32_t)chunk, (uint32_t)qd.tick, qd.hash, n, kTestPow)) return n;
}

struct Played { std::string seed; gk::Record rec; uint32_t hash; bool won; int64_t ticks, deaths, chunks; int64_t byC = 0, byP = 0; };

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
        const int in = g.tick() % 3 == 0 ? decide(g) : -1;
        rec.add(g.tick(), in, dig);
        const std::string err = g.step(in, ds);
        if (!err.empty()) { printf("step error: %s\n", err.c_str()); break; }
    }
    rec.end = g.tick();
    return {seedHex, rec, g.stateHash32(), g.won(), g.tick(), g.deaths, g.chunks(), g.caughtBy[0], g.caughtBy[1]};
}

static std::string randSeed() { unsigned char s[32]; randombytes_buf(s, 32); return gk::toHex(s, 32); }

int main(int argc, char** argv) {
    if (sodium_init() < 0) return 2;
    const int games = argc > 1 ? atoi(argv[1]) : 10;
    const bool show = argc > 2 && !strcmp(argv[2], "--show");
    const gk::Spec sp = spec();
    // The bot is a much weaker player than a person (people win the default rules in a few
    // minutes; the bot mostly doesn't), so the win, tamper and claim checks run on easier rules,
    // and the default rules' bot win rate is only reported.
    const json params = {{"goal", 15}, {"minTicks", 1800}};
    {
        int dw = 0;
        const int n = std::max(2, games / 3);
        for (int i = 0; i < n; i++) dw += play(randSeed(), json::object(), 45).won ? 1 : 0;
        printf("default rules: the bot won %d/%d\n", dw, n);
    }
    int won = 0;
    int64_t sumTicks = 0, sumDeaths = 0;
    Played last{};
    for (int i = 0; i < games; i++) {
        Played pl = play(randSeed(), params, 45);   // 1.5 s per chunk
        if (pl.won) { won++; sumTicks += pl.ticks; }
        sumDeaths += pl.deaths;
        if (show) printf("game %d: %s ticks %lld (%.0f s) deaths %lld chunks %lld inputs %zu bin %zu B  crawler %lld patrol %lld\n", i, pl.won ? "WON " : "lost",
                         (long long)pl.ticks, pl.ticks / 30.0, (long long)pl.deaths, (long long)pl.chunks, pl.rec.inputs.size(), pl.rec.toBin().size(), (long long)pl.byC, (long long)pl.byP);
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
    printf("bot: %d/%d won, avg win %.0f s, avg deaths %.1f\n", won, games, won ? sumTicks / 30.0 / won : 0.0, (double)sumDeaths / std::max(1, games));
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
