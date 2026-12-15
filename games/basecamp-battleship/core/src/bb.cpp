#include "bb.h"
#include <set>

namespace bb {

std::vector<int> shipCells(const Ship& s) {
    std::vector<int> out;
    if (s.type < 0 || s.type >= kShipCount) return out;
    if (s.row < 0 || s.row >= kSize || s.col < 0 || s.col >= kSize) return out;
    for (int k = 0; k < kLen[s.type]; k++) {
        const int r = s.horizontal ? s.row : s.row + k;
        const int c = s.horizontal ? s.col + k : s.col;
        if (r < 0 || r >= kSize || c < 0 || c >= kSize) return {};
        out.push_back(cellIndex(r, c));
    }
    return out;
}

bool validFleet(const std::vector<Ship>& ships, std::string& why) {
    why.clear();
    if ((int)ships.size() != kShipCount) { why = "a fleet has exactly five ships"; return false; }
    bool seen[kShipCount] = {false, false, false, false, false};
    bool used[kCells] = {false};
    for (const Ship& s : ships) {
        if (s.type < 0 || s.type >= kShipCount) { why = "unknown ship type"; return false; }
        if (seen[s.type]) { why = "two ships of the same type"; return false; }
        seen[s.type] = true;
        const std::vector<int> cells = shipCells(s);
        if (cells.empty()) { why = "a ship runs off the board"; return false; }
        if ((int)cells.size() != kLen[s.type]) { why = "a ship has the wrong length"; return false; }
        for (int c : cells) {
            if (used[c]) { why = "two ships overlap"; return false; }
            used[c] = true;
        }
    }
    for (int t = 0; t < kShipCount; t++)
        if (!seen[t]) { why = "a ship type is missing"; return false; }
    return true;
}

Bits bitsOf(const std::vector<Ship>& ships) {
    Bits b{};
    for (const Ship& s : ships)
        for (int c : shipCells(s)) b[c] = 1;
    return b;
}

}  // namespace bb
