#include "skyway_host.h"
#include "skyway.h"

using nlohmann::json;

namespace skyway {

std::unique_ptr<gk::Host> makeHost(std::function<std::string()> dataDir, std::function<std::unique_ptr<gk::ScoreTransport>()> transport) {
    gk::HostConfig c;
    c.dataDir = std::move(dataDir);
    c.scoreTransport = std::move(transport);
    c.spec = spec();
    c.envPrefix = "SKYWAY";
    c.defaultParams = Params().toJson();
    // {"left", "right", "gas", "brake": bool}; {} keeps the last input.
    c.input = [](const json& in) {
        if (!in.is_object() || in.empty()) return -1;
        auto on = [&](const char* k) { return in.contains(k) && in[k].is_boolean() && in[k].get<bool>(); };
        return (on("left") ? kLeft : 0) | (on("right") ? kRight : 0) | (on("gas") ? kGas : 0) | (on("brake") ? kBrake : 0);
    };
    c.picture = [](const gk::Game& gg, json& out) {
        const Game& g = static_cast<const Game&>(gg);
        const Car& car = g.car;
        const int64_t L = g.trackLength();
        out["car"] = {{"z", car.z % L}, {"x", car.x}, {"y", car.y}, {"v", car.v}, {"vy", car.vy}, {"air", car.air}, {"crane", car.crane},
                      {"ground", g.ground(car.z)}, {"steer", ((g.lastInput & kRight) ? 1 : 0) - ((g.lastInput & kLeft) ? 1 : 0)}};
        out["stats"] = {{"stamps", g.chunks()}, {"queued", (int64_t)g.queue().size()}, {"goal", g.p.goal}, {"lost", g.lost},
                        {"damage", g.damage}, {"wreck", kWreck}, {"crashes", g.crashes}, {"lastCrash", g.lastCrash},
                        {"lap", g.lap() + 1}, {"laps", (g.p.goal + kGates - 1) / kGates}, {"nextGate", g.nextGate},
                        {"lapSeconds", (double)(g.tick() - g.lapStartTick) / kTickHz}, {"bestLap", (double)g.bestLapTicks / kTickHz},
                        {"impact", g.tick() - g.landTick < 20 ? g.lastImpact : 0}, {"scrape", g.scrape}, {"top", g.vmax()},
                        {"minSeconds", g.p.minTicks / kTickHz}};
    };
    auto host = std::make_unique<gk::Host>(std::move(c));
    gk::Host* h = host.get();
    // The track: {"seg", "half", "narrowHalf", "carHalf", "curve": [...], "h": [...], "flags": [...], "gates": [...], "flagBits"}.
    h->on("track", [h](const std::vector<std::string>& a) {
        return h->withGame(a.empty() ? "" : a[0], [](const gk::Game& gg) {
            const Game& g = static_cast<const Game&>(gg);
            json curve = json::array(), hs = json::array(), flags = json::array(), gates = json::array();
            for (const auto& sg : g.track()) { curve.push_back(sg.curve); hs.push_back(sg.h); flags.push_back(sg.flags); }
            for (int k = 0; k < kGates; k++) gates.push_back(g.gateSeg(k));
            return json{{"seg", kSeg}, {"half", kHalfWidth}, {"narrowHalf", kNarrowHalf}, {"carHalf", kCarHalf},
                        {"curve", curve}, {"h", hs}, {"flags", flags}, {"gates", gates},
                        {"flagBits", {{"rail", kRail}, {"gap", kGap}, {"narrow", kNarrow}, {"gate", kGateF}, {"kicker", kKicker}}}};
        });
    });
    return host;
}

}
