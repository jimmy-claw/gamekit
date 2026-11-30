#include "grassroots_core_impl.h"
#include "grassroots.h"
#include "check.h"
#include "claim.h"
#include "session.h"

#include <sodium.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <thread>

using nlohmann::json;
using namespace grassroots;

namespace {

// The sequencer the beacon is read from. GRASSROOTS_LEZ_URL overrides; "" plays practice games.
std::string defaultLezUrl() {
    if (const char* e = std::getenv("GRASSROOTS_LEZ_URL")) return e;
    return "https://testnet.lez.logos.co";
}

// The price the gifter asks (its allowlist entry): the digestion must match it to be claimable.
gk::Pow defaultPow() {
    gk::Pow p;
    if (const char* e = std::getenv("GRASSROOTS_POW_BITS")) p.bits = std::clamp(std::atoi(e), 0, 24);
    return p;
}

json defaultParams() {
    json p = Params().toJson();
    if (const char* e = std::getenv("GRASSROOTS_GOAL")) p["goal"] = std::clamp(std::atoi(e), 1, 255);
    if (const char* e = std::getenv("GRASSROOTS_MIN_TICKS")) p["minTicks"] = std::max(0, std::atoi(e));
    return p;
}

int64_t wallMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

std::string err(const std::string& e) { return json{{"ok", false}, {"error", e}}.dump(); }

}

struct GrassrootsCorePrivate {
    std::shared_ptr<gk::Session> live;
    std::mutex mu;
    unsigned threads = 1;
    std::mutex capMu;
    std::map<std::string, std::deque<int64_t>> accepted;   // per game: when claims were accepted (the hourly cap)
    std::map<std::string, int64_t> acceptedTotal;
};

GrassrootsCoreImpl::GrassrootsCoreImpl() : d(new GrassrootsCorePrivate) {
    if (sodium_init() < 0) std::abort();
    const unsigned hw = std::thread::hardware_concurrency();
    d->threads = hw > 2 ? hw - 2 : 1;   // leave room for Basecamp and the game loop
}

GrassrootsCoreImpl::~GrassrootsCoreImpl() {
    if (d->live) d->live->stop();
    delete d;
}

static std::shared_ptr<gk::Session> current(GrassrootsCorePrivate* d, const std::string& id) {
    std::lock_guard<std::mutex> l(d->mu);
    return d->live && d->live->id() == id ? d->live : nullptr;
}

std::string GrassrootsCoreImpl::snapshot() {
    std::lock_guard<std::mutex> l(d->mu);
    json j = {{"ok", true}, {"game", kGameId}, {"rulesVersion", kRulesVersion}, {"params", defaultParams()},
              {"pow", defaultPow().toJson()}, {"threads", d->threads}, {"lezUrl", defaultLezUrl()}};
    if (d->live) j["gameId"] = d->live->id();
    return j.dump();
}

std::string GrassrootsCoreImpl::newGame(const std::string& optionsJson) {
    json opts = json::parse(optionsJson, nullptr, false);
    if (!opts.is_object()) opts = json::object();
    {
        std::lock_guard<std::mutex> l(d->mu);
        if (d->live) { d->live->stop(); d->live.reset(); }
    }
    gk::SessionOptions o;
    o.spec = spec();
    o.params = defaultParams();
    o.pow = defaultPow();
    o.threads = d->threads;
    o.lezUrl = opts.value("practice", false) ? "" : (opts.contains("lezUrl") && opts["lezUrl"].is_string() ? opts["lezUrl"].get<std::string>() : defaultLezUrl());
    std::string why;
    auto s = gk::Session::start(o, why);
    if (!s) return err(why);
    {
        std::lock_guard<std::mutex> l(d->mu);
        d->live = s;
    }
    json beacon = s->claimable() ? json{{"id", s->beacon().id}, {"hash", gk::toHex(s->beacon().hash, 32)}, {"ts", s->beacon().tsMs}} : json();
    return json{{"ok", true}, {"gameId", s->id()}, {"params", o.params}, {"pow", o.pow.toJson()}, {"goal", s->limits().goalChunks},
                {"claimable", s->claimable()}, {"practice", s->practiceWhy()}, {"beacon", beacon}, {"threads", d->threads}}.dump();
}

std::string GrassrootsCoreImpl::maze(const std::string& gameId) {
    auto s = current(d, gameId);
    if (!s) return err("no such game");
    json out;
    s->read([&](const gk::Game& gg) {
        const Game& g = static_cast<const Game&>(gg);
        std::string walls;
        walls.reserve(kW * kH);
        for (int y = 0; y < kH; y++)
            for (int x = 0; x < kW; x++) walls += g.wall(x, y) ? '1' : '0';
        out = {{"ok", true}, {"w", kW}, {"h", kH}, {"walls", walls}, {"home", {g.homeX, g.homeY}}};
    });
    return out.dump();
}

static json moverPos(const Mover& m) {
    static const int DX[4] = {0, 1, 0, -1}, DY[4] = {-1, 0, 1, 0};
    double x = m.x, y = m.y;
    if (m.dir >= 0 && m.dir < 4) { x += DX[m.dir] * (double)m.sub / kSub; y += DY[m.dir] * (double)m.sub / kSub; }
    return {std::round(x * 1000) / 1000, std::round(y * 1000) / 1000, m.dir};
}

std::string GrassrootsCoreImpl::frame(const std::string& gameId, const std::string& inputJson) {
    auto s = current(d, gameId);
    if (!s) return err("no such game");
    json in = json::parse(inputJson, nullptr, false);
    int input = -1;
    if (in.is_object() && in.contains("dir") && in["dir"].is_number_integer()) {
        const int dir = std::clamp(in["dir"].get<int>(), 0, (int)kStop);
        input = dir + (in.value("encrypt", false) ? kEncryptBit : 0);
    }
    s->touch(input);
    json out = s->status();
    s->read([&](const gk::Game& gg) {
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
    });
    out["ok"] = true;
    return out.dump();
}

std::string GrassrootsCoreImpl::abandon(const std::string& gameId) {
    std::shared_ptr<gk::Session> s;
    {
        std::lock_guard<std::mutex> l(d->mu);
        if (d->live && d->live->id() == gameId) { s = d->live; d->live.reset(); }
    }
    if (s) s->stop();
    return json{{"ok", true}}.dump();
}

std::string GrassrootsCoreImpl::record(const std::string& gameId) {
    auto s = current(d, gameId);
    if (!s) return err("no such game");
    json r = s->recordJson();
    r["ok"] = true;
    return r.dump();
}

std::string GrassrootsCoreImpl::checkRecord(const std::string& seedHex, const std::string& recordJson) {
    json rj = json::parse(recordJson, nullptr, false);
    const gk::Spec sp = spec();
    gk::Record rec;
    std::string why;
    if (!gk::Record::fromJson(sp, rj, rec, why)) return json{{"ok", false}, {"reason", why}}.dump();
    try { return gk::checkGame(sp, seedHex, defaultParams(), defaultPow(), rec, false, true).dump(); }
    catch (const std::exception& e) { return json{{"ok", false}, {"reason", e.what()}}.dump(); }
}

std::string GrassrootsCoreImpl::produce_auth(const std::string& requestJson) {
    json req = json::parse(requestJson, nullptr, false);
    if (!req.is_object() || !req.contains("action_hex") || !req["action_hex"].is_string() || !req.contains("domain")
        || !req["domain"].is_string() || req.value("auth_type", std::string()) != gk::kAuthType)
        return json{{"error", std::string("produce_auth args: need auth_type \"") + gk::kAuthType + "\", domain, action_hex"}}.dump();
    json args = req.value("args", json::object());
    if (args.is_string()) args = json::parse(args.get<std::string>(), nullptr, false);
    if (!args.is_object()) args = json::object();
    std::vector<unsigned char> act;
    if (!gk::fromHex(req["action_hex"], act) || act.size() != 32) return json{{"error", "action_hex: expected 32 bytes of hex"}}.dump();
    std::shared_ptr<gk::Session> s;
    {
        std::lock_guard<std::mutex> l(d->mu);
        s = d->live;
    }
    if (!s || (args.contains("gameId") && args["gameId"] != s->id())) return json{{"error", "no such game"}}.dump();
    const std::string audience = args.contains("audience") && args["audience"].is_string() ? args["audience"].get<std::string>() : "";
    std::string why;
    const auto bytes = s->claimPayload(req["domain"], act.data(), audience, why);
    if (bytes.empty()) return json{{"error", why}}.dump();
    return json{{"payload_hex", gk::toHex(bytes.data(), bytes.size())}}.dump();
}

std::string GrassrootsCoreImpl::verify_auth(const std::string& requestJson) {
    json req = json::parse(requestJson, nullptr, false);
    json cfgJson = req.is_object() ? req.value("config", json()) : json();
    if (cfgJson.is_string()) cfgJson = json::parse(cfgJson.get<std::string>(), nullptr, false);
    gk::GifterConfig cfg;
    std::string why;
    if (!gk::GifterConfig::fromJson(cfgJson, cfg, why)) return json{{"error", why}}.dump();
    const std::string lezUrl = cfgJson.value("lezUrl", defaultLezUrl());
    const gk::Spec ours = spec();
    // This module verifies its own game natively. Other games need their WASM verifier (a later gifter).
    auto verifierFor = [&](const gk::Allowed& a) -> gk::Verifier { return a.game == ours.id ? gk::nativeVerifier(ours) : gk::Verifier(); };
    json verdict;
    try {
        verdict = gk::verifyClaim(req, cfg, verifierFor, [&](uint64_t id, gk::Beacon& out, std::string& w, bool& unreachable) {
            return gk::beaconById(lezUrl, id, out, w, unreachable);
        }, wallMs());
    } catch (const std::exception& e) {
        return json{{"error", std::string("verify_auth: ") + e.what()}}.dump();
    }
    // The allowlist's caps on accepted claims: the hard bound on what bots can take.
    if (verdict.value("ok", false)) {
        const std::string game = verdict.value("game", std::string());
        const gk::Allowed* a = nullptr;
        for (const auto& g : cfg.games) if (g.game == game) a = &g;
        std::lock_guard<std::mutex> l(d->capMu);
        auto& q = d->accepted[game];
        const int64_t now = wallMs();
        while (!q.empty() && now - q.front() > 3600 * 1000) q.pop_front();
        if (a && a->perHour > 0 && (int64_t)q.size() >= a->perHour)
            return json{{"ok", false}, {"reason", "this gifter has given its " + std::to_string(a->perHour) + " " + game + " memberships for this hour; try again later"}}.dump();
        if (a && a->total > 0 && d->acceptedTotal[game] >= a->total)
            return json{{"ok", false}, {"reason", "this gifter has given all its " + game + " memberships"}}.dump();
        q.push_back(now);
        d->acceptedTotal[game]++;
    }
    return verdict.dump();
}
