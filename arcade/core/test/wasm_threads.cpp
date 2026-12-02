// Many score checks at once, as the Arcade's boards do: each must give the answer it gives alone.
// usage: wasm_threads VERIFIER.wasm VECTORS.json [seconds]   (VECTORS: verifier inputs, sdk/test's WRITE_VECTORS)
#include <atomic>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <thread>
#include <sodium.h>
#include "wasm_verifier.h"
using nlohmann::json;
int main(int argc, char** argv) {
    if (argc < 3 || sodium_init() < 0) return 2;
    std::ifstream wf(argv[1], std::ios::binary), vf(argv[2]);
    const std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(wf)), {});
    const json vec = json::parse(vf);
    std::vector<std::string> in, want;
    std::string why;
    auto alone = gk::WasmVerifier::load(bytes, gk::sha256Hex(bytes), why);
    if (!alone) { printf("load: %s\n", why.c_str()); return 1; }
    for (const auto& v : (vec.is_array() ? vec : vec["games"])) {
        json x = {{"seed", v["seed"]}, {"params", v.value("params", json::object())}, {"record", v.contains("record") ? v["record"] : v["recordHex"]}};
        in.push_back(x.dump()); want.push_back(alone->run(in.back()));
        if (in.size() == 6) break;
    }
    printf("%zu inputs, first answer: %s\n", in.size(), want.empty() ? "" : want[0].substr(0, 90).c_str());
    std::atomic<long> runs{0}, wrong{0};
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(argc > 3 ? atoi(argv[3]) : 10);
    std::vector<std::thread> ts;
    for (int t = 0; t < 6; t++) ts.emplace_back([&, t] {
        std::string w; auto mine = gk::WasmVerifier::load(bytes, gk::sha256Hex(bytes), w);
        for (size_t i = t; mine && std::chrono::steady_clock::now() < until; i++) { runs++; if (mine->run(in[i % in.size()]) != want[i % in.size()]) wrong++; }
    });
    for (auto& t : ts) t.join();
    printf("%ld runs in 6 threads, %ld wrong\n", runs.load(), wrong.load());
    return wrong ? 1 : 0;
}
