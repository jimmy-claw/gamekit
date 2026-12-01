#pragma once
// A game's WASM verifier (ABI v1, sdk/wasm) run in wasm3, an interpreter: no JIT, no imports, no
// host functions, a fresh instance per call (nothing carries over between claims). The gifter
// pins each verifier by its sha256 in the allowlist; this checks the bytes against it.
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>
#include "claim.h"

namespace gk {

class WasmVerifier {
public:
    // The verifier from its bytes, if they hash to sha256Hex (64 hex) and export the ABI.
    static std::shared_ptr<WasmVerifier> load(std::vector<unsigned char> bytes, const std::string& sha256Hex, std::string& why);
    // verify_json's in -> out (sdk/wasm/verify_json.h), or {"ok": false, "reason"} if the WASM traps.
    std::string run(const std::string& in);
    const std::string& sha256() const { return sha_; }

private:
    std::vector<unsigned char> bytes_;
    std::string sha_;
    std::mutex m_;
};

// A claim verifier (claim.h) backed by a WASM verifier: replays the record in the sandbox and
// hands back the digestions it saw, for the gifter's own proof-of-work check.
Verifier wasmVerifier(std::shared_ptr<WasmVerifier> w);

std::string sha256Hex(const std::vector<unsigned char>& b);

}
