// Skyway's tests: gamekit's test kit (sdk/test/testkit.h: replay, tamper, claim) with a bot that
// drives, plus a smoke test of the module surface (skyway_host) in-process.
// usage: game_test [games] [--show]
#include "skyway.h"
#include "skyway_host.h"
#include "testkit.h"
#include "bot.h"
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace skyway;
using nlohmann::json;

// The module surface, as the view uses it: a practice race, the track, frames.
static int smokeHost() {
    int fails = 0;
    auto h = makeHost();
    json g = json::parse(h->newGame("{\"practice\":true}"));
    const std::string id = g.value("gameId", "");
    json t = json::parse(h->call("track", {id}));
    if (!g.value("ok", false) || !t.value("ok", false) || t["curve"].size() < 120) { printf("FAIL host: newGame/track: %s\n", t.dump().substr(0, 200).c_str()); fails++; }
    json f;
    for (int i = 0; i < 20; i++) f = json::parse(h->frame(id, "{\"gas\":true}"));
    if (!f.value("ok", false) || !f.contains("car") || !f.contains("claimBytes")) { printf("FAIL host: frame: %s\n", f.dump().substr(0, 200).c_str()); fails++; }
    if (json::parse(h->frame("nope", "{}")).value("ok", true)) { printf("FAIL host: unknown game answered\n"); fails++; }
    h->abandon(id);
    printf("host: %s\n", fails ? "FAILED" : "ok");
    return fails;
}

int main(int argc, char** argv) {
    gk::test::Options o;
    o.bot = skyway::bot;
    o.botEvery = kBotEvery;
    o.digestTicks = 45;
    o.games = argc > 1 ? atoi(argv[1]) : 6;
    o.show = argc > 2 && !strcmp(argv[2], "--show");
    if (const char* v = getenv("WRITE_VECTORS")) o.vectorsOut = v;
    const gk::Spec sp = spec();
    gk::test::Options defaults = o;
    defaults.digestTicks = 90;
    gk::test::report(sp, defaults, std::max(2, o.games / 3), "default rules");
    o.params = {{"goal", 16}, {"minTicks", 1800}};   // the checks run on 2-lap races
    int fails = gk::test::run(sp, o);
    fails += smokeHost();
    return fails ? 1 : 0;
}
