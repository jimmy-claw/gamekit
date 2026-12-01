#pragma once
// Grassroots' module surface on gk::Host: the shared methods plus maze(); frame() adds you, the
// hunters, the work on the ground and your numbers. Plain C++, shared by the Basecamp module,
// the tests and the harness.
#include <memory>
#include "host.h"

namespace grassroots {
std::unique_ptr<gk::Host> makeHost();
}
