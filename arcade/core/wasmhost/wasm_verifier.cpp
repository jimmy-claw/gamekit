#include "wasm_verifier.h"
#include "wasm3.h"
#include <sodium.h>
#include <cstring>
#include <mutex>

using nlohmann::json;

namespace gk {

std::string sha256Hex(const std::vector<unsigned char>& b) {
    unsigned char h[32];
    crypto_hash_sha256(h, b.data(), b.size());
    return toHex(h, 32);
}

std::shared_ptr<WasmVerifier> WasmVerifier::load(std::vector<unsigned char> bytes, const std::string& want, std::string& why) {
    const std::string got = sha256Hex(bytes);
    if (got != want) { why = "the verifier's sha256 is " + got + ", the allowlist pins " + want; return nullptr; }
    auto w = std::shared_ptr<WasmVerifier>(new WasmVerifier());
    w->bytes_ = std::move(bytes);
    w->sha_ = got;
    // A trial run: it must parse, load, export the ABI and answer.
    const json r = json::parse(w->run("{}"), nullptr, false);
    if (!r.is_object() || !r.contains("ok")) { why = "the verifier doesn't answer"; return nullptr; }
    if (r.value("reason", std::string()).rfind("wasm:", 0) == 0) { why = r["reason"]; return nullptr; }
    return w;
}

std::string WasmVerifier::run(const std::string& in) {
    // One run at a time in the whole process, whichever verifier: wasm3's guarded-memory arena is
    // process-global and not locked (m3_config.h), so two boards checking scores at once crashed it.
    static std::mutex wasm3;
    std::lock_guard<std::mutex> l(wasm3);
    auto fail = [](const std::string& w) { return json{{"ok", false}, {"reason", "wasm: " + w}}.dump(); };
    IM3Environment env = m3_NewEnvironment();
    if (!env) return fail("no environment");
    IM3Runtime rt = m3_NewRuntime(env, 256 * 1024, nullptr);   // the interpreter's stack
    std::string out;
    do {
        if (!rt) { out = fail("no runtime"); break; }
        IM3Module mod = nullptr;
        M3Result r = m3_ParseModule(env, &mod, bytes_.data(), (uint32_t)bytes_.size());
        if (r) { out = fail(std::string("parse: ") + r); break; }
        if ((r = m3_LoadModule(rt, mod))) { m3_FreeModule(mod); out = fail(std::string("load: ") + r); break; }
        IM3Function fi = nullptr, fa = nullptr, fv = nullptr, fabi = nullptr;
        if (!m3_FindFunction(&fi, rt, "_initialize") && (r = m3_CallV(fi))) { out = fail(std::string("init: ") + r); break; }
        if ((r = m3_FindFunction(&fabi, rt, "abi_version"))) { out = fail("no abi_version"); break; }
        uint32_t abi = 0;
        if ((r = m3_CallV(fabi)) || m3_GetResultsV(fabi, &abi) || abi != 1) { out = fail("ABI version " + std::to_string(abi) + " (want 1)"); break; }
        if ((r = m3_FindFunction(&fa, rt, "alloc")) || (r = m3_FindFunction(&fv, rt, "verify"))) { out = fail(std::string("exports: ") + r); break; }
        if ((r = m3_CallV(fa, (uint32_t)in.size()))) { out = fail(std::string("alloc: ") + r); break; }
        uint32_t p = 0;
        m3_GetResultsV(fa, &p);
        size_t size = 0;
        uint8_t* mem = m3_GetMemory(mod, &size, 0);
        if (!mem || (uint64_t)p + in.size() > size) { out = fail("alloc out of bounds"); break; }
        std::memcpy(mem + p, in.data(), in.size());
        if ((r = m3_CallV(fv, p, (uint32_t)in.size()))) { out = fail(std::string("trap: ") + r); break; }
        uint64_t res = 0;
        m3_GetResultsV(fv, &res);
        mem = m3_GetMemory(mod, &size, 0);   // it may have grown
        const uint64_t at = res >> 32, len = res & 0xffffffffu;
        if (!mem || at + len > size) { out = fail("result out of bounds"); break; }
        out.assign((const char*)mem + at, (size_t)len);
    } while (false);
    if (rt) m3_FreeRuntime(rt);
    m3_FreeEnvironment(env);
    return out;
}

Verifier wasmVerifier(std::shared_ptr<WasmVerifier> w) {
    return [w](const std::string& seedHex, const json& params, const std::vector<unsigned char>& recordBin, std::vector<Digest>& digests) -> json {
        const json in = {{"seed", seedHex}, {"params", params}, {"record", toHex(recordBin.data(), recordBin.size())}};
        json out = json::parse(w->run(in.dump()), nullptr, false);
        if (!out.is_object()) return {{"ok", false}, {"reason", "the verifier's answer isn't JSON"}};
        digests.clear();
        if (out.contains("digest") && out["digest"].is_array())
            for (const auto& d : out["digest"]) {
                if (!d.is_array() || d.size() != 4) return {{"ok", false}, {"reason", "the verifier's digest list is malformed"}};
                digests.push_back({d[0].get<int64_t>(), d[1].get<int64_t>(), d[2].get<uint32_t>(), d[3].get<uint32_t>()});
            }
        out.erase("digest");
        return out;
    };
}

}
