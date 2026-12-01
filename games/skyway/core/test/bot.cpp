#include "bot.h"
#include "skyway.h"
#include <algorithm>
#include <climits>
#include <cstdlib>

namespace skyway {

// The bot steers against the bend's pull and picks its pedal by trying gas, coast and brake a
// couple of seconds ahead on a copy of the game: no crash first, then little damage, then distance.
static int steerFor(const Game& g) {
    const Car& c = g.car;
    const Segment& s = g.seg(c.z);
    const int64_t pred = c.x - (int64_t)s.curve * c.v * c.v / 11944;
    const int64_t band = (s.flags & kNarrow) ? 500 : 1200;
    return pred > band ? kLeft : pred < -band ? kRight : 0;
}
static int pedalFor(const Game& g) {
    const Car& c = g.car;
    int64_t want = g.vmax();
    for (int64_t k = 0; k < 14; k++) {
        const Segment& s = g.seg(c.z + k * kSeg);
        if (s.curve) want = std::min(want, 3300 / std::abs(s.curve) + k * 25);
    }
    return c.v < want ? kGas : (c.v > want + 60 ? kBrake : 0);
}
int bot(const gk::Game& gg) {
    const Game& g = static_cast<const Game&>(gg);
    if (g.car.crane > 0 || g.car.air) return kGas;
    static const int pedals[3] = {kGas, 0, kBrake};
    int best = kGas;
    int64_t bestScore = INT64_MIN;
    for (int pi = 0; pi < 3; pi++) {
        Game sim = g;
        const int64_t c0 = sim.crashes, d0 = sim.damage, z0 = sim.car.z;
        for (int t = 0; t < 70 && !sim.over(); t++) {
            sim.step((t < 12 ? pedals[pi] : pedalFor(sim)) | steerFor(sim), {});
            if (sim.crashes > c0) break;
        }
        const int64_t score = (sim.crashes > c0 ? -1000000000 : 0) - (sim.damage - d0) * 400 + (sim.car.z - z0);
        if (score > bestScore) { bestScore = score; best = pedals[pi]; }
    }
    return best | steerFor(g);
}

}
