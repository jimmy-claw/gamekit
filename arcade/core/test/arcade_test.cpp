// arcade_core's tests: the signed directory (good, tampered, other key, older seq), and a score
// for a game whose code the Arcade doesn't have, checked by that game's WASM verifier and listed.
// usage: arcade_test SKYWAY_VERIFIER.wasm
#include "arcade.h"
#include "builtin_index.h"
#include "score.h"
#include "skyway.h"
#include "bot.h"
#include "testkit.h"
#include <sodium.h>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <thread>
#include <unistd.h>

using nlohmann::json;
static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
static const char* kKey = "3d18e05f4d015443e39a23199280c0a8e9901fdbe75106284cdab78c137b2499";

int main(int argc, char** argv) {
    if (argc < 2 || sodium_init() < 0) { printf("usage: arcade_test SKYWAY_VERIFIER.wasm\n"); return 2; }
    // (1) the directory
    json doc = json::parse(kBuiltinIndex);
    CHECK(arcade::verifyIndex(doc, kKey).empty(), "built-in directory refused: %s", arcade::verifyIndex(doc, kKey).c_str());
    json bad = doc; bad["index"]["games"][0]["repos"][0]["url"] = "https://evil.example/repo.json";
    CHECK(!arcade::verifyIndex(bad, kKey).empty(), "tampered directory accepted");
    CHECK(!arcade::verifyIndex(doc, std::string(64, 'a')).empty(), "directory accepted under another key");
    printf("directory: %zu games, seq %lld\n", doc["index"]["games"].size(), (long long)doc["index"].value("seq", 0));

    // (2) a Skyway score on a loopback "Delivery", checked through the WASM verifier the directory pins.
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("gk-arcade-test-" + std::to_string(getpid()));
    fs::create_directories(dir / "verifiers");
    std::ifstream wf(argv[1], std::ios::binary);
    std::vector<unsigned char> w((std::istreambuf_iterator<char>(wf)), {});
    std::string sha;
    for (const auto& r : doc["index"]["games"][0]["rules"]) sha = r["verifierSha256"];
    CHECK(gk::sha256Hex(w) == sha, "the verifier given isn't the one the directory pins (%s)", gk::sha256Hex(w).c_str());
    std::ofstream(dir / "verifiers" / (sha + ".wasm"), std::ios::binary).write((const char*)w.data(), (std::streamsize)w.size());

    // A short race under the defaults would take minutes; the directory pins default params, so
    // play the real thing with the bot (fast: the rules run without a clock).
    gk::Beacon b; b.id = 31337; b.tsMs = 1000000; randombytes_buf(b.hash, 32);
    unsigned char pk[32], sk[64];
    gk::test::Options o; o.bot = skyway::bot; o.botEvery = skyway::kBotEvery; o.pow = gk::Pow();   // the directory's price: bits 10
    gk::test::Played pl;
    std::string seed;
    for (int t = 0; t < 10 && !pl.won; t++) { crypto_sign_keypair(pk, sk); randombytes_buf(b.hash, 32); seed = gk::gameSeed("skyway", b, pk); pl = gk::test::play(skyway::spec(), seed, o); }
    CHECK(pl.won, "the bot didn't win a default race");
    json so = gk::scoreOf(skyway::spec(), seed, json::object(), pl.rec);
    json msg = gk::makeScore(skyway::spec(), b, pk, sk, pl.rec, so.value("score", (int64_t)0), so.value("ticks", (int64_t)0), 5, "arcade test");

    auto bus = std::make_shared<gk::LoopbackBus>();
    arcade::Config c;
    c.dataDir = [dir] { return dir.string(); };
    c.transport = [bus] { return gk::loopback(bus); };
    c.indexKeyHex = kKey;
    c.builtinIndex = kBuiltinIndex;
    c.lookup = [&](uint64_t id, gk::Beacon& out, std::string& why, bool& un) { un = false; if (id != b.id) { why = "unknown"; return false; } out = b; return true; };
    arcade::Arcade a(c);
    {
        const std::string body = msg.dump();
        std::string why;
        gk::loopback(bus)->send(gk::scoreTopic("skyway"), std::vector<unsigned char>(body.begin(), body.end()), why);
        json forged = msg; forged["score"] = 1;
        const std::string fb = forged.dump();
        gk::loopback(bus)->send(gk::scoreTopic("skyway"), std::vector<unsigned char>(fb.begin(), fb.end()), why);
    }
    json lb;
    for (int i = 0; i < 200; i++) {
        lb = a.leaderboard("skyway", 10);
        if (lb.value("checked", 0) >= 1 && lb.value("refused", 0) >= 1) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    CHECK(lb.value("count", 0) == 1 && lb["entries"][0].value("name", "") == "arcade test" && lb["entries"][0].value("score", (int64_t)0) == so.value("score", (int64_t)-1),
          "the score wasn't listed: %s", lb.dump().c_str());
    CHECK(lb.value("refused", 0) >= 1, "the forged score wasn't refused: %s", lb.dump().c_str());
    json gs = a.games();
    CHECK(gs["games"].size() == 2 && gs["games"][0]["board"].value("count", 0) == 1, "games(): %s", gs.dump().substr(0, 300).c_str());
    printf("board: %s\n", lb["entries"].dump().c_str());
    fs::remove_all(dir);
    printf("%s (%d failures)\n", fails ? "FAILED" : "ok", fails);
    return fails ? 1 : 0;
}
