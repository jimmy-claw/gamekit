#pragma once
// WASM verifiers by their sha256: in memory, then dir/<sha256>.wasm, then fetched from a URL
// (checked against the hash, then kept in dir). For anything that checks other games' records
// without their code: the gifter (claims), the Arcade (scores).
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include "wasm_verifier.h"

namespace gk {

class VerifierStore {
public:
    explicit VerifierStore(std::string dir) : dir_(std::move(dir)) {}
    // The verifier pinned by sha (64 lowercase hex), or nullptr + why. url may be "" (dir only).
    std::shared_ptr<WasmVerifier> get(const std::string& sha, const std::string& url, std::string& why);
    std::vector<std::string> loaded();
    const std::string& dir() const { return dir_; }
private:
    std::string dir_;
    std::mutex m_;
    std::map<std::string, std::shared_ptr<WasmVerifier>> loaded_;
};

bool isSha256Hex(const std::string& s);

}
