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
    CHECK(gs["games"].size() == 3 && gs["games"][0]["board"].value("count", 0) == 1, "games(): %s", gs.dump().substr(0, 300).c_str());
    printf("board: %s\n", lb["entries"].dump().c_str());

    // (3) a score that only reaches the Store after the board is online (a game on the same machine
    // posted it) is still listed, and one failed Store query doesn't lose it.
    {
        struct LateStore : gk::ScoreTransport {
            std::string body; std::shared_ptr<int> calls;
            bool up(const std::string&, OnMessage, std::string&) override { return true; }
            bool send(const std::string&, const std::vector<unsigned char>&, std::string&) override { return true; }
            int64_t historyEveryMs() const override { return 50; }
            bool history(const std::string& topic, int64_t, OnMessage on) override {
                if (topic != gk::scoreTopic("skyway")) return true;
                const int n = ++*calls;
                if (n == 2) return false;
                if (n >= 3) on("late", std::vector<unsigned char>(body.begin(), body.end()));
                return true;
            }
        };
        auto calls = std::make_shared<int>(0);
        arcade::Config c3 = c;
        const fs::path d3 = fs::temp_directory_path() / ("gk-arcade-late-" + std::to_string(getpid()));
        fs::create_directories(d3 / "verifiers");
        fs::copy_file(dir / "verifiers" / (sha + ".wasm"), d3 / "verifiers" / (sha + ".wasm"));
        c3.dataDir = [d3] { return d3.string(); };
        c3.transport = [&] { auto t = std::make_unique<LateStore>(); t->body = msg.dump(); t->calls = calls; return t; };
        arcade::Arcade a3(c3);
        json l3;
        for (int i = 0; i < 600; i++) {
            l3 = a3.leaderboard("skyway", 10);
            if (l3.value("count", 0) == 1 && *calls > 6) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        CHECK(l3.value("count", 0) == 1 && l3.value("checked", 0) == 1, "the late score: %s", l3.dump().c_str());
        printf("late score: listed after %d Store queries, checked %d time\n", *calls, (int)l3.value("checked", 0));
        fs::remove_all(d3);
    }

    fs::remove_all(dir);

    // The lobby: a signed message reaches the other side; changed, oversized, late or re-signed ones
    // don't; one key can't fill the room; mute and the key survive a restart.
    {
        auto lb3 = std::make_shared<gk::LoopbackBus>();
        const fs::path ld = fs::temp_directory_path() / ("gk-arcade-lobby-" + std::to_string(getpid()));
        auto wait = [](arcade::Lobby& l, size_t n) { json j; for (int i = 0; i < 100; i++) { j = l.list(); if (j["messages"].size() == n) break; std::this_thread::sleep_for(std::chrono::milliseconds(50)); } return j; };
        std::string tag, spamKey;
        {
            arcade::Lobby x(gk::loopback(lb3), ld.string()), y(gk::loopback(lb3), "");
            x.setName("Ada\u202e"); tag = x.list()["tag"];
            CHECK(!x.send("  ").value("ok", true), "an empty message was sent");
            CHECK(x.send("hello\n\x01 <b>world</b>").value("ok", false), "send");
            json j = wait(y, 1);
            CHECK(j["messages"].size() == 1 && j["messages"][0]["text"] == "hello <b>world</b>" && j["messages"][0]["name"] == "Ada" && j["messages"][0]["tag"] == tag && !j["messages"][0].value("mine", true), "y: %s", j.dump().c_str());
            j = wait(x, 1);
            CHECK(j["messages"].size() == 1 && j["messages"][0].value("mine", false) && j["messages"][0].value("sent", false), "x: %s", j.dump().c_str());
            unsigned char p2[32], s2[64]; crypto_sign_keypair(p2, s2); spamKey = gk::toHex(p2, 32);
            const int64_t t = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
            const json good = arcade::makeLobbyMessage(p2, s2, "Bob", "hi", t);
            CHECK(arcade::checkLobbyMessage(good, t).empty(), "good message refused");
            json m = good; m["text"] = "ho"; CHECK(!arcade::checkLobbyMessage(m, t).empty(), "changed text passed");
            m = good; m["name"] = "Ada"; CHECK(!arcade::checkLobbyMessage(m, t).empty(), "changed name passed");
            m = good; m["pub"] = std::string(64, '0'); CHECK(!arcade::checkLobbyMessage(m, t).empty(), "other key passed");
            for (const json& junk : {json(), json(3), json{{"t", "gk-lobby"}}, json{{"t", 1}, {"v", "x"}}}) CHECK(!arcade::checkLobbyMessage(junk, t).empty(), "junk passed");
            CHECK(!arcade::checkLobbyMessage(arcade::makeLobbyMessage(p2, s2, "", std::string(281, 'x'), t), t).empty(), "281 characters passed");
            CHECK(!arcade::checkLobbyMessage(arcade::makeLobbyMessage(p2, s2, "", "x", t + 600000), t).empty(), "a message from the future passed");
            for (int i = 0; i < 100; i++) { const std::string b = arcade::makeLobbyMessage(p2, s2, "Bob", "spam " + std::to_string(i), t - 1000 + i).dump(); std::string w; gk::loopback(lb3)->send(arcade::kLobbyTopic, std::vector<unsigned char>(b.begin(), b.end()), w); }
            j = wait(x, 1 + arcade::kPerKey);
            CHECK(j["messages"].size() == 1 + arcade::kPerKey, "one key has %zu messages", j["messages"].size());
            CHECK(x.mute(spamKey).value("ok", false) && x.list()["messages"].size() == 1, "mute");
            int sent = 0; for (int i = 0; i < 20; i++) sent += x.send("again").value("ok", false);
            CHECK(sent <= 6, "%d sends in a row", sent);
        }
        arcade::Lobby again(gk::loopback(std::make_shared<gk::LoopbackBus>()), ld.string());
        CHECK(again.list()["tag"] == tag && again.list()["name"] == "Ada" && again.list()["muted"] == 1, "restart: %s", again.list().dump().c_str());
        CHECK((fs::status(ld / "lobby.json").permissions() & (fs::perms::group_all | fs::perms::others_all)) == fs::perms::none, "the lobby key is readable by others");
        CHECK(a.shot("skyway")["shot"].get<std::string>().rfind("data:image/png;base64,", 0) == 0 && a.shot("nope")["shot"] == "", "shot");
        fs::remove_all(ld);
        {   // Delivery accepts the first try and then fails it: the error shows, and retry sends the same message
            struct Flaky : gk::ScoreTransport {
                std::shared_ptr<std::vector<std::string>> bodies = std::make_shared<std::vector<std::string>>();
                bool up(const std::string&, OnMessage, std::string&) override { return true; }
                bool send(const std::string&, const std::vector<unsigned char>& b, std::string& why) override { bodies->push_back({b.begin(), b.end()}); why = "0x" + std::to_string(bodies->size()); return true; }
                std::string outcome(const std::string& id) override { return id == "0x1" ? "NotPropagated: no" : "sent"; }
            };
            auto f = std::make_unique<Flaky>(); auto bodies = f->bodies;
            arcade::Lobby l(std::move(f), "");
            const std::string id = l.send("hello again")["id"];
            auto mine = [&] { return l.list()["messages"][0]; };
            auto wait = [&](auto done) { for (int i = 0; i < 100 && !done(); i++) std::this_thread::sleep_for(std::chrono::milliseconds(100)); return done(); };
            CHECK(wait([&] { return mine()["error"] == "NotPropagated: no"; }), "a failed send shows no error");
            CHECK(l.retry(id)["ok"] == true, "no retry");
            CHECK(wait([&] { return mine()["sent"] == true; }) && mine()["error"] == "", "the retry didn't clear it");
            CHECK(bodies->size() == 2 && (*bodies)[0] == (*bodies)[1], "the retry isn't the same message");
            CHECK(l.retry(id)["ok"] == false && l.retry("nope")["ok"] == false, "retried what can't be");
        }
        printf("lobby: ok\n");
    }

    // (4) optional: real score messages from Delivery's Store (JSON lines {"msg": …}), checked with
    // the real beacon and every verifier fetched from the directory's URLs. EXPECT = "name score"
    // that must be listed (the network is needed).
    if (const char* real = getenv("ARCADE_REAL_MSGS")) {
        const fs::path d2 = fs::temp_directory_path() / ("gk-arcade-real-" + std::to_string(getpid()));
        auto bus2 = std::make_shared<gk::LoopbackBus>();
        arcade::Config c2 = c;
        c2.dataDir = [d2] { return d2.string(); };
        c2.transport = [bus2] { return gk::loopback(bus2); };
        c2.lookup = nullptr;
        c2.indexUrls = {};
        arcade::Arcade a2(c2);
        std::ifstream in(real);
        std::string line;
        int n = 0;
        std::this_thread::sleep_for(std::chrono::milliseconds(300));   // the boards start
        while (std::getline(in, line)) {
            json m = json::parse(line, nullptr, false);
            if (!m.is_object() || !m.contains("msg") || m["msg"].value("game", "") != "skyway") continue;
            const std::string body = m["msg"].dump();
            std::string why;
            gk::loopback(bus2)->send(gk::scoreTopic("skyway"), std::vector<unsigned char>(body.begin(), body.end()), why);
            n++;
        }
        json lb2;
        for (int i = 0; i < 1200; i++) {
            lb2 = a2.leaderboard("skyway", 10);
            if (lb2.value("checked", 0) + lb2.value("refused", 0) >= n) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        printf("real: %d messages -> %s\n", n, lb2.dump().c_str());
        if (const char* want = getenv("EXPECT")) {
            bool found = false;
            for (const auto& e : lb2["entries"]) if (e.value("name", "") + " " + std::to_string(e.value("score", (int64_t)0)) == want) found = true;
            CHECK(found, "%s isn't listed", want);
        }
        fs::remove_all(d2);
    }
    printf("%s (%d failures)\n", fails ? "FAILED" : "ok", fails);
    return fails ? 1 : 0;
}
