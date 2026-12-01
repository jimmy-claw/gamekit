#include "gifter.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>

using nlohmann::json;

namespace gk {

namespace {
int64_t wallMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}
bool isSha(const std::string& s) { return isSha256Hex(s); }
}

Gifter::Gifter(std::string dir) : store_(std::move(dir)) {}

std::shared_ptr<WasmVerifier> Gifter::verifier(const std::string& sha, const std::string& url, std::string& why) {
    return store_.get(sha, url, why);
}

std::string Gifter::verifyAuth(const std::string& requestJson, const BeaconLookup& lookupOverride, int64_t nowMs) {
    json req = json::parse(requestJson, nullptr, false);
    json cfgJson = req.is_object() ? req.value("config", json()) : json();
    if (cfgJson.is_string()) cfgJson = json::parse(cfgJson.get<std::string>(), nullptr, false);
    GifterConfig cfg;
    std::string why;
    if (!GifterConfig::fromJson(cfgJson, cfg, why)) return json{{"error", why}}.dump();
    for (const auto& a : cfg.games)
        if (!isSha(a.verifierSha256)) return json{{"error", "allowlist entry " + a.game + ": a verifierSha256 is required (this gifter runs no native game code)"}}.dump();
    const std::string source = cfgJson.value("beacon", std::string(kDefaultBeacon));
    const json urls = cfgJson.value("verifiers", json::object());
    std::string loadWhy;
    auto verifierFor = [&](const Allowed& a) -> Verifier {
        const std::string url = urls.is_object() && urls.contains(a.verifierSha256) && urls[a.verifierSha256].is_string() ? urls[a.verifierSha256].get<std::string>() : "";
        auto w = verifier(a.verifierSha256, url, loadWhy);
        return w ? wasmVerifier(w) : Verifier();
    };
    BeaconLookup lookup = lookupOverride ? lookupOverride : BeaconLookup([source](uint64_t id, Beacon& out, std::string& w, bool& un) {
        return beaconById(source, id, out, w, un);
    });
    const int64_t now = nowMs ? nowMs : wallMs();
    json verdict;
    try { verdict = verifyClaim(req, cfg, verifierFor, lookup, now); }
    catch (const std::exception& e) { return json{{"error", std::string("verify_auth: ") + e.what()}}.dump(); }
    if (verdict.contains("error") && !loadWhy.empty()) verdict["error"] = verdict["error"].get<std::string>() + " (" + loadWhy + ")";
    return caps_.apply(verdict, cfg, now).dump();
}

std::string Gifter::status() {
    json v = store_.loaded(), acc = json::object();
    {
        std::lock_guard<std::mutex> l(caps_.m);
        for (const auto& [g, n] : caps_.total) acc[g] = n;
    }
    return json{{"ok", true}, {"verifiers", v}, {"accepted", acc}, {"dir", store_.dir()}}.dump();
}

}
