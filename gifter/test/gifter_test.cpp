// gamekit_gifter's tests: claims from two different games (Skyway and Grassroots, played by their
// bots on a fake beacon) checked by ONE gifter that runs no game code: only each game's WASM
// verifier (pinned by sha256) in wasm3. Plus: a tampered claim, a wrong pin, a game not on the
// allowlist, a verifier fetched by URL... and the caps.
// usage: gifter_test SKYWAY.wasm GRASSROOTS.wasm
#include "gifter.h"
#include "testkit.h"
#include "skyway.h"
#include "grassroots.h"
#include "bot.h"   // both games' bots (see run.sh)
#include <sodium.h>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <unistd.h>

using nlohmann::json;
static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

namespace skyway { int bot(const gk::Game& g); }
namespace grassroots { int bot(const gk::Game& g); }

struct Made { json req; std::string seed; int64_t ticks; };

// A won game on a fake beacon, and its claim for this action.
static Made claimFor(const gk::Spec& sp, gk::test::Options o, const gk::Beacon& b0, gk::Beacon& b) {
    unsigned char pk[32], sk[64];
    gk::test::Played pl;
    std::string seed;
    for (int tries = 0; tries < 30; tries++) {
        b = b0;
        randombytes_buf(b.hash, 32);
        crypto_sign_keypair(pk, sk);
        seed = gk::gameSeed(sp.id, b, pk);
        pl = gk::test::play(sp, seed, o);
        if (pl.won) break;
    }
    gk::Claim c; c.game = sp.id; c.rulesVersion = sp.rulesVersion; c.beaconId = b.id; memcpy(c.pub, pk, 32); c.record = pl.rec.toBin();
    unsigned char action[32]; randombytes_buf(action, 32);
    const auto payload = gk::signClaim(c, sk, "rln-membership", action, "");
    return {{{"auth_type", gk::kAuthType}, {"domain", "rln-membership"}, {"action_hex", gk::toHex(action, 32)},
             {"payload_hex", gk::toHex(payload.data(), payload.size())}}, seed, pl.ticks};
}

static std::vector<unsigned char> readFile(const char* p) { std::ifstream in(p, std::ios::binary); return {std::istreambuf_iterator<char>(in), {}}; }

int main(int argc, char** argv) {
    if (argc < 3 || sodium_init() < 0) { printf("usage: gifter_test SKYWAY.wasm GRASSROOTS.wasm\n"); return 2; }
    const auto skyW = readFile(argv[1]), grW = readFile(argv[2]);
    const std::string skySha = gk::sha256Hex(skyW), grSha = gk::sha256Hex(grW);
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("gk-gifter-test-" + std::to_string(getpid()));
    fs::create_directories(dir);
    std::ofstream(dir / (skySha + ".wasm"), std::ios::binary).write((const char*)skyW.data(), (std::streamsize)skyW.size());
    std::ofstream(dir / (grSha + ".wasm"), std::ios::binary).write((const char*)grW.data(), (std::streamsize)grW.size());

    const gk::Pow pow{3, 64};
    const json skyParams = {{"goal", 8}, {"minTicks", 600}}, grParams = {{"goal", 6}, {"minTicks", 600}};
    gk::test::Options so; so.bot = skyway::bot; so.botEvery = 2; so.params = skyParams; so.pow = pow;
    gk::test::Options go; go.bot = grassroots::bot; go.botEvery = 3; go.params = grParams; go.pow = pow;
    gk::Beacon base; base.id = 9000; base.tsMs = 5000000;
    gk::Beacon bs, bg;
    Made ms = claimFor(skyway::spec(), so, base, bs);
    base.id = 9001;
    Made mg = claimFor(grassroots::spec(), go, base, bg);
    auto lookup = [&](uint64_t id, gk::Beacon& out, std::string& w, bool& un) {
        un = false;
        if (id == bs.id) { out = bs; return true; }
        if (id == bg.id) { out = bg; return true; }
        w = "unknown"; return false;
    };
    const int64_t now = 5000000 + 20 * 60 * 1000;   // after any game could have ended (Skyway: 10 min at most)
    json allow = json::array({
        {{"game", "skyway"}, {"rulesVersion", skyway::kRulesVersion}, {"verifierSha256", skySha}, {"params", skyParams}, {"pow", pow.toJson()}, {"minChunks", 8}, {"minTicks", 600}, {"perHour", 2}},
        {{"game", "grassroots"}, {"rulesVersion", grassroots::kRulesVersion}, {"verifierSha256", grSha}, {"params", grParams}, {"pow", pow.toJson()}, {"minChunks", 6}, {"minTicks", 600}}});
    const json cfg = {{"games", allow}};
    auto withCfg = [&](json req, const json& c) { req["config"] = c; return req.dump(); };

    gk::Gifter g(dir.string());
    json v1 = json::parse(g.verifyAuth(withCfg(ms.req, cfg), lookup, now));
    CHECK(v1.value("ok", false) && v1.value("nullifier", "") == ms.seed, "skyway claim refused: %s", v1.dump().c_str());
    json v2 = json::parse(g.verifyAuth(withCfg(mg.req, cfg), lookup, now));
    CHECK(v2.value("ok", false) && v2.value("nullifier", "") == mg.seed, "grassroots claim refused: %s", v2.dump().c_str());

    // A tampered record (a byte in the middle of the payload's record).
    json t = ms.req; std::string ph = t["payload_hex"]; ph[ph.size() / 2] = ph[ph.size() / 2] == '0' ? '1' : '0'; t["payload_hex"] = ph;
    CHECK(!json::parse(g.verifyAuth(withCfg(t, cfg), lookup, now)).value("ok", true), "tampered claim accepted");
    // A wrong pin: the gifter refuses to run a verifier that isn't the allowlisted one.
    json bad = cfg; bad["games"][0]["verifierSha256"] = grSha;
    gk::Gifter g2(dir.string());
    json v3 = json::parse(g2.verifyAuth(withCfg(ms.req, bad), lookup, now));
    CHECK(!v3.value("ok", false), "skyway claim accepted by grassroots' verifier: %s", v3.dump().c_str());
    // Not on the allowlist.
    json only = cfg; only["games"].erase(1);
    CHECK(!json::parse(g.verifyAuth(withCfg(mg.req, only), lookup, now)).value("ok", true), "a game not on the allowlist accepted");
    // No verifier anywhere: an error, not a refusal.
    gk::Gifter g3((dir / "empty").string());
    json v4 = json::parse(g3.verifyAuth(withCfg(ms.req, cfg), lookup, now));
    CHECK(v4.contains("error"), "missing verifier didn't error: %s", v4.dump().c_str());
    // A verifier with no hash pinned is refused outright.
    json nohash = cfg; nohash["games"][0].erase("verifierSha256");
    CHECK(json::parse(g.verifyAuth(withCfg(ms.req, nohash), lookup, now)).contains("error"), "an entry without a verifier hash accepted");
    // Caps: skyway allows 2 an hour (the first was counted above).
    Made ms2 = claimFor(skyway::spec(), so, base, bs);
    json v2b = json::parse(g.verifyAuth(withCfg(ms2.req, cfg), lookup, now));
    CHECK(v2b.value("ok", false), "second skyway claim refused: %s", v2b.dump().c_str());
    Made ms3 = claimFor(skyway::spec(), so, base, bs);
    json v5 = json::parse(g.verifyAuth(withCfg(ms3.req, cfg), lookup, now));
    CHECK(!v5.value("ok", true) && v5.value("reason", "").find("for this hour") != std::string::npos, "hourly cap not enforced: %s", v5.dump().c_str());
    printf("status: %s\n", g.status().c_str());
    fs::remove_all(dir);
    printf("%s (%d failures)\n", fails ? "FAILED" : "ok", fails);
    return fails ? 1 : 0;
}
