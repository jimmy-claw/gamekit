#include "gifter.h"
#include <curl/curl.h>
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
size_t collect(char* p, size_t s, size_t n, void* ud) {
    auto* out = static_cast<std::vector<unsigned char>*>(ud);
    if (out->size() + s * n > (8u << 20)) return 0;   // a verifier is far smaller than 8 MiB
    out->insert(out->end(), p, p + s * n);
    return s * n;
}
bool fetch(const std::string& url, std::vector<unsigned char>& out, std::string& why) {
    if (url.rfind("https://", 0) != 0 && url.rfind("http://", 0) != 0) { why = "not an http(s) URL: " + url; return false; }
    CURL* c = curl_easy_init();
    if (!c) { why = "curl"; return false; }
    curl_easy_setopt(c, CURLOPT_URL, url.c_str());
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, collect);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &out);
    curl_easy_setopt(c, CURLOPT_TIMEOUT_MS, 30000L);
    curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
    const CURLcode rc = curl_easy_perform(c);
    long code = 0;
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code);
    curl_easy_cleanup(c);
    if (rc != CURLE_OK) { why = curl_easy_strerror(rc); return false; }
    if (code != 200) { why = "HTTP " + std::to_string(code); return false; }
    return true;
}
bool isSha(const std::string& s) { return s.size() == 64 && s.find_first_not_of("0123456789abcdef") == std::string::npos; }
}

Gifter::Gifter(std::string dir) : dir_(std::move(dir)) {}

std::shared_ptr<WasmVerifier> Gifter::verifier(const std::string& sha, const std::string& url, std::string& why) {
    if (!isSha(sha)) { why = "verifierSha256: expected 64 lowercase hex"; return nullptr; }
    {
        std::lock_guard<std::mutex> l(m_);
        auto it = loaded_.find(sha);
        if (it != loaded_.end()) return it->second;
    }
    namespace fs = std::filesystem;
    std::vector<unsigned char> bytes;
    const fs::path file = dir_.empty() ? fs::path() : fs::path(dir_) / (sha + ".wasm");
    bool fromFile = false;
    if (!dir_.empty()) {
        std::ifstream in(file, std::ios::binary);
        if (in) { bytes.assign(std::istreambuf_iterator<char>(in), {}); fromFile = true; }
    }
    if (!fromFile) {
        if (url.empty()) { why = "no verifier " + sha + (dir_.empty() ? "" : " in " + dir_) + " and no URL for it in the config's \"verifiers\""; return nullptr; }
        if (!fetch(url, bytes, why)) { why = "fetching the verifier: " + why; return nullptr; }
    }
    auto w = WasmVerifier::load(bytes, sha, why);
    if (!w) return nullptr;
    if (!fromFile && !dir_.empty()) {
        std::error_code ec;
        fs::create_directories(dir_, ec);
        std::ofstream(file, std::ios::binary).write((const char*)bytes.data(), (std::streamsize)bytes.size());
    }
    std::lock_guard<std::mutex> l(m_);
    loaded_[sha] = w;
    return w;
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
    json v = json::array(), acc = json::object();
    {
        std::lock_guard<std::mutex> l(m_);
        for (const auto& [sha, w] : loaded_) v.push_back(sha);
    }
    {
        std::lock_guard<std::mutex> l(caps_.m);
        for (const auto& [g, n] : caps_.total) acc[g] = n;
    }
    return json{{"ok", true}, {"verifiers", v}, {"accepted", acc}, {"dir", dir_}}.dump();
}

}
