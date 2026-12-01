// Checks real score messages (JSON lines {"msg": …}) with a game's WASM verifier, the way the
// Arcade does: check_msgs GAME RULES VERIFIER.wasm SHA256 MSGS.jsonl
// env PARAMS = the rules' params, POW = "bits memKiB" (tests) (the directory's "params"); a line's "beacon" (tests) is used
// instead of the real one.
#include <fstream>
#include <iostream>
#include <iterator>
#include <sodium.h>
#include "beacon.h"
#include "score.h"
#include "wasm_verifier.h"
using nlohmann::json;
int main(int argc, char** argv) {
    if (argc != 6 || sodium_init() < 0) { std::cerr << "usage: check_msgs GAME RULES WASM SHA MSGS\n"; return 2; }
    std::ifstream wf(argv[3], std::ios::binary);
    std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(wf)), {});
    std::string why;
    auto w = gk::WasmVerifier::load(bytes, argv[4], why);
    if (!w) { std::cerr << "verifier: " << why << "\n"; return 1; }
    json fake;   // a test line's own beacon
    gk::BeaconLookup lookup = [&fake](uint64_t id, gk::Beacon& out, std::string& w, bool& un) {
        if (fake.is_object() && fake.value("id", (uint64_t)0) == id) {
            un = false; out.id = id; out.tsMs = fake.value("ts", (int64_t)0);
            return gk::hex32(fake.value("hash", std::string()), out.hash);
        }
        return gk::beaconById(gk::kDefaultBeacon, id, out, w, un);
    };
    gk::Pow pow;   // the directory's price; tests: POW="bits memKiB"
    if (const char* e = getenv("POW")) { unsigned long m = pow.memKiB; sscanf(e, "%d %lu", &pow.bits, &m); pow.memKiB = m; }
    const json params = getenv("PARAMS") ? json::parse(getenv("PARAMS"), nullptr, false) : json::object();
    std::ifstream in(argv[5]);
    std::string line;
    int ok = 0, bad = 0;
    while (std::getline(in, line)) {
        json l = json::parse(line, nullptr, false);
        json m = l["msg"];
        fake = l.contains("beacon") ? l["beacon"] : json();
        if (m.value("rules", 0) != std::stoi(argv[2])) continue;
        gk::Verifier base = gk::wasmVerifier(w);
        gk::Verifier logged = [&](const std::string& s, const json& pa, const std::vector<unsigned char>& b, std::vector<gk::Digest>& d) { json r = base(s, pa, b, d); if (getenv("SHOW")) std::cerr << "verifier: " << r.dump().substr(0, 300) << " digests " << d.size() << "\n"; return r; };
        json v = gk::verifyScoreWith(argv[1], std::stoi(argv[2]), logged, params, pow, m, lookup);
        (v.value("ok", false) ? ok : bad)++;
        std::cout << m.value("name", std::string()) << " " << m.value("score", 0) << ": " << v.dump().substr(0, 200) << "\n";
    }
    std::cout << ok << " ok, " << bad << " refused\n";
    return bad ? 1 : 0;
}
