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


std::vector<std::pair<int, int>> winningCells(const State& s) {
    static const int dirs[4][2] = {{1, 0}, {0, 1}, {1, 1}, {1, -1}};
    for (int col = 0; col < kCols; col++)
        for (int row = 0; row < kRows; row++) {
            const uint8_t who = s.at(row, col);
            if (who == 0) continue;
            for (const auto& d : dirs) {
                // walk to one end of the run through (row, col), then collect it forwards
                int r = row, c = col;
                while (true) {
                    const int pr = r - d[0], pc = c - d[1];
                    if (pr < 0 || pr >= kRows || pc < 0 || pc >= kCols || s.at(pr, pc) != who) break;
                    r = pr; c = pc;
                }
                std::vector<std::pair<int, int>> cells;
                for (int k = 0; k < 64; k++) {
                    const int rr = r + k * d[0], cc = c + k * d[1];
                    if (rr < 0 || rr >= kRows || cc < 0 || cc >= kCols || s.at(rr, cc) != who) break;
                    cells.push_back({rr, cc});
                }
                if ((int)cells.size() >= 4) return cells;
            }
        }
    return {};
}

LastMove lastMove(const State& s) {
    LastMove m;
    if (s.moves.empty()) return m;
    m.player = (int)((s.moves.size() - 1) & 1);
    m.col = s.moves.back();
    for (int row = kRows - 1; row >= 0; row--)
        if (s.at(row, m.col) != 0) { m.row = row; break; }
    return m;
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
