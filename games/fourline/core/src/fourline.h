#pragma once
// Fourline — turn-based multiplayer Connect Four on Logos Delivery (see docs in README).
//
// The rules are a pure, deterministic function of the move list: integers only, no clocks, no
// randomness, no hidden state. Both players replay the same signed move list, so the board needs
// no authority: the two players are the only ones who can sign a move for their colour, and the
// position is whatever the valid prefixes say it is.
//
// Board: 7 columns x 6 rows, row 0 is the bottom. Player 0 (the room's creator) plays the even
// moves, player 1 (the joiner) the odd ones. Four in a row — horizontal, vertical or diagonal —
// wins; a full board with no four is a draw.

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace fourline {

constexpr int kCols = 7;
constexpr int kRows = 6;
constexpr int kCells = kCols * kRows;
constexpr int kRulesVersion = 1;

struct State {
    std::array<uint8_t, kCells> cells{};   // 0 empty, 1 = player 0, 2 = player 1; row 0 is the bottom
    std::vector<int> moves;                // the columns played, in order

    uint8_t at(int row, int col) const { return cells[(size_t)(row * kCols + col)]; }
    int played() const { return (int)moves.size(); }
    int toMove() const { return played() & 1; }   // 0 or 1
    int winner() const;                           // -1 = none, 0 / 1 = that player
    bool full() const { return played() == kCells; }
    bool over() const { return winner() >= 0 || full(); }
    // The lowest empty row in a column, or -1 when the column is full.
    int dropRow(int col) const;
};

// Can `col` be played in this position? (in range, not full, game not over)
bool canPlay(const State& s, int col);

// Apply a move. Returns false and leaves the state untouched when !canPlay.
bool play(State& s, int col);

// Replay a list of columns until the first illegal move or the first move after the game ended.
// Returns how many moves were applied (so 0 = nothing was legal). `out` is reset first.
int replay(const std::vector<int>& cols, State& out);

// One line per row (top to bottom) of '.', 'o' (player 0) and 'x' (player 1), for tests and logs.
std::string boardText(const State& s);

}  // namespace fourline
