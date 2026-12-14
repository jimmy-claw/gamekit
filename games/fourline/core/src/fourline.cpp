#include "fourline.h"

namespace fourline {

int State::dropRow(int col) const {
    if (col < 0 || col >= kCols) return -1;
    for (int row = 0; row < kRows; row++)
        if (at(row, col) == 0) return row;
    return -1;
}

namespace {

// Four in a row through (row, col) for the cell `who`, in any of the four directions.
bool fourFrom(const State& s, int row, int col, uint8_t who) {
    static const int dirs[4][2] = {{1, 0}, {0, 1}, {1, 1}, {1, -1}};
    for (const auto& d : dirs) {
        int n = 1;
        for (int sign : {-1, 1}) {
            for (int k = 1;; k++) {
                const int r = row + sign * k * d[0], c = col + sign * k * d[1];
                if (r < 0 || r >= kRows || c < 0 || c >= kCols || s.at(r, c) != who) break;
                n++;
            }
        }
        if (n >= 4) return true;
    }
    return false;
}

}  // namespace

int State::winner() const {
    // The winner is always the player who made the LAST move: check every cell of the last placed
    // disc's column to keep this O(1) for the normal path, but a general scan is equally correct and
    // independent of move bookkeeping.
    for (int col = 0; col < kCols; col++)
        for (int row = 0; row < kRows; row++) {
            const uint8_t who = at(row, col);
            if (who != 0 && fourFrom(*this, row, col, who)) return who - 1;
        }
    return -1;
}

bool canPlay(const State& s, int col) {
    if (col < 0 || col >= kCols) return false;
    if (s.over()) return false;
    return s.dropRow(col) >= 0;
}

bool play(State& s, int col) {
    if (!canPlay(s, col)) return false;
    const int row = s.dropRow(col);
    s.cells[(size_t)(row * kCols + col)] = (uint8_t)(1 + s.toMove());
    s.moves.push_back(col);
    return true;
}

int replay(const std::vector<int>& cols, State& out) {
    out = State{};
    int applied = 0;
    for (int col : cols) {
        if (!play(out, col)) break;
        applied++;
    }
    return applied;
}

std::string boardText(const State& s) {
    std::string t;
    for (int row = kRows - 1; row >= 0; row--) {
        for (int col = 0; col < kCols; col++) {
            const uint8_t c = s.at(row, col);
            t.push_back(c == 0 ? '.' : c == 1 ? 'o' : 'x');
        }
        t.push_back('\n');
    }
    return t;
}

}  // namespace fourline
