#include "grassroots_host.h"
#include "grassroots.h"
#include <algorithm>
#include <cmath>

using nlohmann::json;

namespace grassroots {

static json moverPos(const Mover& m) {
    static const int DX[4] = {0, 1, 0, -1}, DY[4] = {-1, 0, 1, 0};
    double x = m.x, y = m.y;
    if (m.dir >= 0 && m.dir < 4) { x += DX[m.dir] * (double)m.sub / kSub; y += DY[m.dir] * (double)m.sub / kSub; }
    return {std::round(x * 1000) / 1000, std::round(y * 1000) / 1000, m.dir};
}

std::unique_ptr<gk::Host> makeHost(std::function<std::string()> dataDir, std::function<std::unique_ptr<gk::ScoreTransport>()> transport,
                                   std::function<std::unique_ptr<gk::Claimer>()> claimer) {
    gk::HostConfig c;
    c.claimer = std::move(claimer);
    c.dataDir = std::move(dataDir);
    c.scoreTransport = std::move(transport);
    c.spec = spec();
    c.envPrefix = "GRASSROOTS";
    c.defaultParams = Params().toJson();
    // {"dir": 0 up, 1 right, 2 down, 3 left, 4 stop, "encrypt": bool}; anything else keeps the last input.
    c.input = [](const json& in) {
        if (!in.is_object() || !in.contains("dir") || !in["dir"].is_number_integer()) return -1;
        const int dir = std::clamp(in["dir"].get<int>(), 0, (int)kStop);
        return dir + (in.value("encrypt", false) ? kEncryptBit : 0);
    };
    c.picture = [](const gk::Game& gg, json& out) {
        const Game& g = static_cast<const Game&>(gg);
        json hunters = json::array();
        for (const auto& h : g.hunters) {
            json p = moverPos(h.m);
            p.push_back(h.kind == Kind::Crawler ? "crawler" : "patrol");
            p.push_back(h.chase > 0 ? "chasing" : h.chase < 0 ? "resting" : "");
            hunters.push_back(p);
        }
        std::string work;
        work.reserve(kW * kH);
        for (int y = 0; y < kH; y++)
            for (int x = 0; x < kW; x++) work += (char)('0' + g.work(x, y));
        const bool canEncrypt = g.chunks() >= kEncryptLevel;
        out["me"] = moverPos(g.me);
        out["hunters"] = hunters;
        out["work"] = work;
        out["stats"] = {{"pieces", g.pieces}, {"chunk", g.p.chunk}, {"stomach", (int64_t)g.queue().size()}, {"maxStomach", g.p.maxStomach},
                        {"digested", g.chunks()}, {"goal", g.p.goal}, {"deaths", g.deaths}, {"cover", g.cover > 0},
                        {"encrypt", g.encrypt > 0 ? "on" : g.encrypt < 0 ? "rest" : !canEncrypt ? "locked" : g.pieces >= kEncryptCost ? "ready" : "empty"},
                        {"encryptLevel", kEncryptLevel}, {"minSeconds", g.p.minTicks / kTickHz}};
    };
    auto host = std::make_unique<gk::Host>(std::move(c));
    gk::Host* h = host.get();
    // The city: {"w", "h", "walls": "0/1 per cell, row by row", "home": [x, y]}.
    h->on("maze", [h](const std::vector<std::string>& a) {
        return h->withGame(a.empty() ? "" : a[0], [](const gk::Game& gg) {
            const Game& g = static_cast<const Game&>(gg);
            std::string walls;
            walls.reserve(kW * kH);
            for (int y = 0; y < kH; y++)
                for (int x = 0; x < kW; x++) walls += g.wall(x, y) ? '1' : '0';
            return json{{"w", kW}, {"h", kH}, {"walls", walls}, {"home", {g.homeX, g.homeY}}};
        });
    });
    return host;
}

}
