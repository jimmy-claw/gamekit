#include "verifier_store.h"
#include <curl/curl.h>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace gk {

namespace {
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
}

bool isSha256Hex(const std::string& s) { return s.size() == 64 && s.find_first_not_of("0123456789abcdef") == std::string::npos; }

std::shared_ptr<WasmVerifier> VerifierStore::get(const std::string& sha, const std::string& url, std::string& why) {
    if (!isSha256Hex(sha)) { why = "verifierSha256: expected 64 lowercase hex"; return nullptr; }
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
        if (url.empty()) { why = "no verifier " + sha + (dir_.empty() ? "" : " in " + dir_) + " and no URL for it"; return nullptr; }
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

std::vector<std::string> VerifierStore::loaded() {
    std::lock_guard<std::mutex> l(m_);
    std::vector<std::string> out;
    for (const auto& [sha, w] : loaded_) out.push_back(sha);
    return out;
}

}
