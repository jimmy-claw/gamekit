#pragma once
// Skyway's module surface on gk::Host: the shared methods plus track(); frame() adds the car and
// the race's numbers. Plain C++, so the Basecamp module, the tests and the harness share it.
#include <functional>
#include <memory>
#include "host.h"

namespace skyway {
// dataDir: where the leaderboard and nickname live; transport: how scores travel (none: no leaderboard);
// claimer: how a win claims an RLN membership (none: no claiming).
std::unique_ptr<gk::Host> makeHost(std::function<std::string()> dataDir = nullptr,
                                   std::function<std::unique_ptr<gk::ScoreTransport>()> transport = nullptr,
                                   std::function<std::unique_ptr<gk::Claimer>()> claimer = nullptr);
}
