#pragma once
// Skyway's module surface on gk::Host: the shared methods plus track(); frame() adds the car and
// the race's numbers. Plain C++, so the Basecamp module, the tests and the harness share it.
#include <memory>
#include "host.h"

namespace skyway {
std::unique_ptr<gk::Host> makeHost();
}
