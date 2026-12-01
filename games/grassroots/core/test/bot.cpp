#include "bot.h"
#include "grassroots.h"
#include <algorithm>
#include <deque>

namespace grassroots {

static const int DX[4] = {0, 1, 0, -1}, DY[4] = {-1, 0, 1, 0};

// A bot: walks to the nearest work it reaches well before any hunter could; if nothing is safe it
// runs to the neighbour furthest from the hunters. Encrypts when a hunter is close and it can.
static std::vector<int> dist(const Game& g, const std::vector<std::pair<int, int>>& from) {
    std::vector<int> d(kW * kH, 1 << 20);
    std::deque<int> q;
    for (auto [x, y] : from) { d[y * kW + x] = 0; q.push_back(y * kW + x); }
    while (!q.empty()) {
        const int c = q.front(); q.pop_front();
        for (int k = 0; k < 4; k++) {
            const int nx = c % kW + DX[k], ny = c / kW + DY[k], n = ny * kW + nx;
            if (g.wall(nx, ny) || d[n] <= d[c] + 1) continue;
            d[n] = d[c] + 1;
            q.push_back(n);
        }
    }
    return d;
}

int bot(const gk::Game& gg) {
    const Game& g = static_cast<const Game&>(gg);
    std::vector<std::pair<int, int>> hs;
    for (const auto& h : g.hunters) { hs.push_back({h.m.x, h.m.y}); if (h.m.dir < 4) hs.push_back({h.m.x + DX[h.m.dir], h.m.y + DY[h.m.dir]}); }
    const std::vector<int> hd = dist(g, hs);
    const int me = g.me.y * kW + g.me.x;
    const bool close = hd[me] <= 3;
    const int enc = close && g.encrypt == 0 && g.chunks() >= kEncryptLevel && g.pieces >= kEncryptCost ? kEncryptBit : 0;
    const bool full = (int64_t)g.queue().size() >= g.p.maxStomach;
    std::vector<int> md(kW * kH, -1), first(kW * kH, -1);
    std::deque<int> q;
    md[me] = 0;
    q.push_back(me);
    while (!q.empty()) {
        const int c = q.front(); q.pop_front();
        if (c != me && !full && g.work(c % kW, c / kW)) return first[c] | enc;
        for (int k = 0; k < 4; k++) {
            const int nx = c % kW + DX[k], ny = c / kW + DY[k], n = ny * kW + nx;
            if (g.wall(nx, ny) || md[n] >= 0) continue;
            md[n] = md[c] + 1;
            if (md[n] * 4 >= hd[n] * 5 - 6) continue;   // a hunter gets there first (it's slower: 5/4)
            first[n] = c == me ? k : first[c];
            q.push_back(n);
        }
    }
    int best = kStop, bestD = hd[me];
    for (int k = 0; k < 4; k++) {
        const int nx = g.me.x + DX[k], ny = g.me.y + DY[k];
        if (!g.wall(nx, ny) && hd[ny * kW + nx] > bestD) { bestD = hd[ny * kW + nx]; best = k; }
    }
    return (full && !close ? kStop : best) | enc;
}

}
