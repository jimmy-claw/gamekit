// A real claim for the end-to-end test of the gifter module: plays a real Skyway game (drand
// beacon, real proofs of work) in-process with the bot, then produce_auth. Prints the
// verify_auth request (without "config"). Env: SKYWAY_PARAMS for a short race.
#include "skyway_host.h"
#include "bot.h"
#include <sodium.h>
#include <chrono>
#include <cstdio>
#include <thread>
using nlohmann::json;
int main() {
    auto h = skyway::makeHost();
    json g = json::parse(h->newGame("{}"));
    if (!g.value("claimable", false)) { fprintf(stderr, "not claimable: %s\n", g.dump().c_str()); return 1; }
    const std::string id = g["gameId"];
    fprintf(stderr, "game %s, drand round %llu\n", id.c_str(), (unsigned long long)g["beacon"]["id"].get<uint64_t>());
    for (int i = 0; i < 30 * 600; i++) {
        auto s = h->live();
        int in = -1;
        s->read([&](const gk::Game& gm) { in = skyway::bot(gm); });
        s->touch(in);
        json f = json::parse(h->frame(id, "{}"));
        if (f.value("over", false) && f["check"].value("state", "") == "done") { fprintf(stderr, "over: won %d, check %s\n", (int)f.value("won", false), f["check"]["result"].dump().c_str()); break; }
        std::this_thread::sleep_for(std::chrono::milliseconds(33));
    }
    unsigned char action[32]; randombytes_buf(action, 32);
    json req = {{"auth_type", "gk-play"}, {"domain", "rln-membership"}, {"action_hex", gk::toHex(action, 32)}};
    json p = json::parse(h->produceAuth(req.dump()));
    if (!p.contains("payload_hex")) { fprintf(stderr, "produce_auth: %s\n", p.dump().c_str()); return 1; }
    req["payload_hex"] = p["payload_hex"];
    printf("%s\n", req.dump().c_str());
}
