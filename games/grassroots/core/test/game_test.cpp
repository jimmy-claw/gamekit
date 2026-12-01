// Grassroots' tests: gamekit's test kit (sdk/test/testkit.h: replay, tamper, claim) with a bot,
// plus a smoke test of the module surface (grassroots_host) in-process.
// usage: game_test [games] [--show]
#include "grassroots.h"
#include "grassroots_host.h"
#include "testkit.h"
#include "bot.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>

using namespace grassroots;
using nlohmann::json;

// The module surface, as the view uses it: a practice game, the maze, frames.
static int smokeHost() {
    int fails = 0;
    auto h = makeHost();
    json g = json::parse(h->newGame("{\"practice\":true}"));
    const std::string id = g.value("gameId", "");
    json m = json::parse(h->call("maze", {id}));
    if (!g.value("ok", false) || !m.value("ok", false) || m.value("walls", "").size() != (size_t)(kW * kH)) { printf("FAIL host: newGame/maze\n"); fails++; }
    json f;
    for (int i = 0; i < 20; i++) f = json::parse(h->frame(id, "{\"dir\":1}"));
    if (!f.value("ok", false) || !f.contains("me") || !f.contains("claimBytes")) { printf("FAIL host: frame: %s\n", f.dump().substr(0, 200).c_str()); fails++; }
    h->abandon(id);
    printf("host: %s\n", fails ? "FAILED" : "ok");
    return fails;
}

int main(int argc, char** argv) {
    gk::test::Options o;
    o.bot = grassroots::bot;
    o.botEvery = kBotEvery;
    o.games = argc > 1 ? atoi(argv[1]) : 10;
    o.show = argc > 2 && !strcmp(argv[2], "--show");
    if (const char* v = getenv("WRITE_VECTORS")) o.vectorsOut = v;
    const gk::Spec sp = spec();
    // The bot is a much weaker player than a person (people win the default rules; the bot mostly
    // doesn't), so the checks run on easier rules and the defaults' bot results are only reported.
    gk::test::report(sp, o, std::max(2, o.games / 3), "default rules");
    o.params = {{"goal", 15}, {"minTicks", 1800}};
    int fails = gk::test::run(sp, o);
    fails += smokeHost();
    return fails ? 1 : 0;
}
