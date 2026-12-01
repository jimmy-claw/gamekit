#pragma once
// The verifier's one function (ABI v1, docs/game-sdk-plan.md), shared by the WASM build and a
// native build of the same source:
//   in:  {"seed": 64 hex, "params": {...}, "record": hex of Record::toBin}
//   out: replay()'s JSON + "digest": [[chunk, tick, state, nonce], ...] (every digestion, in
//        record order) + "score" (the finished game's score, for games that keep scores). Proofs of work are NOT checked: the gifter does that, at its own price.
//   in "trace": N (optional) adds "trace": [[tick, state hash], ...] every N ticks: for debugging
//   a native/wasm difference (sdk/wasm/compare.js does it on its own).
#include <string>
#include "game.h"

namespace gk {
std::string verifyJson(const Spec& spec, const std::string& in);
}
// Each game's verifier defines this (its rules).
gk::Spec gkGameSpec();
