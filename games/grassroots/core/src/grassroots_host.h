#pragma once
// Grassroots' module surface on gk::Host: the shared methods plus maze(); frame() adds you, the
// hunters, the work on the ground and your numbers. Plain C++, shared by the Basecamp module,
// the tests and the harness.
#include <functional>
#include <memory>
#include "host.h"

namespace grassroots {
// dataDir: where the leaderboard and nickname live; transport: how scores travel (none: no leaderboard).
std::unique_ptr<gk::Host> makeHost(std::function<std::string()> dataDir = nullptr,
                                   std::function<std::unique_ptr<gk::ScoreTransport>()> transport = nullptr);
}
