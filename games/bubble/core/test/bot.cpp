#include "bot.h"
#include "bubble.h"
#include <climits>
#include <cstdlib>

namespace bubble {

int bot(const gk::Game& gg) {
    const Game& g = static_cast<const Game&>(gg);
    const int64_t mm = g.mass(), r = radius(mm);
    int64_t fx = 0, fy = 0; bool threat = false;
    for (const auto& b : g.bots) {
        int64_t dx = b.x - g.me.x, dy = b.y - g.me.y, d = std::llabs(dx) + std::llabs(dy);
        if (b.mass * 10 >= mm * 11 && d < r * 6 + 300 * kU) {
            int64_t w = std::max<int64_t>(1, 1000000 - d) * (1 + b.mass / mm);
            fx -= ((dx > 0) - (dx < 0)) * w; fy -= ((dy > 0) - (dy < 0)) * w; threat = true;
        }
    }
    if (threat) {
        const int64_t m = 400 * kU;
        if (g.me.x < m) fx += (m - g.me.x) * 4000;
        if (kWorld - g.me.x < m) fx -= (m - (kWorld - g.me.x)) * 4000;
        if (g.me.y < m) fy += (m - g.me.y) * 4000;
        if (kWorld - g.me.y < m) fy -= (m - (kWorld - g.me.y)) * 4000;
        bool close = false;   // a hunter on its tail and close: boost away
        for (const auto& b : g.bots) if (b.hunt > 0 && std::llabs(b.x - g.me.x) + std::llabs(b.y - g.me.y) < radius(b.mass) + r + 150 * kU) close = true;
        return makeInput(dirOf(fx, fy), 0, close);
    }
    int64_t bx = 0, by = 0, best = INT64_MIN; bool any = false;
    for (const auto& b : g.bots) {
        if (mm * 10 < b.mass * 11) continue;
        int64_t s = b.mass * 4000 - (std::llabs(b.x - g.me.x) + std::llabs(b.y - g.me.y));
        if (s > best) { best = s; bx = b.x; by = b.y; any = true; }
    }
    for (const auto& p : g.pellets) {
        int64_t s = 4000 - (std::llabs(p.x - g.me.x) + std::llabs(p.y - g.me.y));
        if (s > best) { best = s; bx = p.x; by = p.y; any = true; }
    }
    return any ? makeInput(dirOf(bx - g.me.x, by - g.me.y), 0, false) : makeInput(kStop, 0, false);
}

}
