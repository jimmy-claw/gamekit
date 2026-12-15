// Rules tests for Fourline: no world, no network, no keys — the pure board rules only.
#include "../src/fourline.h"
#include <algorithm>
#include <cstdio>
#include <string>

using namespace fourline;

static int fails = 0;
static void check(const char* what, bool ok) {
    if (!ok) { std::printf("  FAIL %s\n", what); fails++; }
    else std::printf("  ok   %s\n", what);
}

int main() {
    // Empty board
    State s;
    check("empty board is not over", !s.over() && s.winner() == -1);
    check("player 0 moves first", s.toMove() == 0);
    check("column -1 is illegal", !canPlay(s, -1));
    check("column 7 is illegal", !canPlay(s, 7));

    // Gravity: a disc drops to row 0, then row 1
    play(s, 3);
    check("gravity: first disc at row 0", s.at(0, 3) == 1 && s.at(1, 3) == 0);
    play(s, 3);
    check("gravity: second disc at row 1", s.at(1, 3) == 2 && s.at(0, 3) == 1);
    check("turn alternates", s.toMove() == 0);

    // Column fills after 6 discs and then cannot take another
    State col;
    for (int i = 0; i < kRows; i++) play(col, 0);
    check("column full after 6 discs", col.at(kRows - 1, 0) != 0);
    check("full column is illegal", !canPlay(col, 0));
    check("full column does not change the state", !play(col, 0) && col.played() == kRows);

    // Horizontal win for player 0: cols 0,1,2,3 (player 0 plays 0,1,2,3 at moves 0,2,4,6)
    {
        State w;
        // p0:0, p1:5, p0:1, p1:5, p0:2, p1:5, p0:3 -> p0 four in a row
        std::vector<int> seq = {0, 5, 1, 5, 2, 5, 3};
        for (int i = 0; i < (int)seq.size(); i++) { if (!play(w, seq[i])) { fails++; std::printf("  FAIL seq move %d\n", i); } }
        check("horizontal four wins for player 0", w.winner() == 0 && w.over());
        check("no move after a win", !play(w, 4));
    }

    // Vertical win for player 1: p1 plays col 6 at moves 1,3,5,7
    {
        State w;
        std::vector<int> seq = {0, 6, 1, 6, 2, 6, 5, 6};
        for (int c : seq) play(w, c);
        check("vertical four wins for player 1", w.winner() == 1 && w.over());
    }

    // Diagonal win for player 0: / shape built on the bottom-left diagonal
    {
        State w;
        // p0: 0(0,0), 1(1,1), 2(2,2), 3(3,3) — needs support in between
        // Classic sequence: p0 0, p1 1, p0 1, p1 2, p0 2, p1 3, p0 2, p1 3, p0 3, p1 4, p0 3
        std::vector<int> seq = {0, 1, 1, 2, 2, 3, 2, 3, 5, 3, 3};
        for (int c : seq) play(w, c);
        check("diagonal four wins for player 0", w.winner() == 0 && w.over());
    }

    // Anti-diagonal win for player 1: \ shape
    {
        State w;
        // p1: (3,6?) let's build p1 discs at (0,3),(1,2),(2,1),(3,0)
        // p0 plays 3, p1 0, p0 2, p1 1, p0 2, p1 1, p0 3, p1 0, p0 3, p1 0? Hmm: build carefully below.
        // Simpler: p0 plays cols 0,1,2,5; p1 plays 0,1,2,3? Check by replay below with a known sequence:
        // Use explicit board-set test instead:
        State b;
        // p1 at (0,3),(1,2),(2,1),(3,0) -> antidiagonal
        b.cells[0 * kCols + 3] = 2;
        b.cells[1 * kCols + 2] = 2;
        b.cells[2 * kCols + 1] = 2;
        b.cells[3 * kCols + 0] = 2;
        check("anti-diagonal four wins for player 1", b.winner() == 1);
    }

    // Draw: a full board with no four in a row (a legal 42-move sequence, found by search).
    {
        State d;
        std::vector<int> seq = {5, 4, 5, 0, 6, 2, 4, 5, 5, 0, 4, 1, 1, 0, 4, 5, 6, 5, 3, 1,
                                1, 2, 2, 6, 2, 6, 6, 3, 6, 2, 0, 3, 0, 3, 3, 4, 3, 1, 4, 2, 1, 0};
        int n = 0;
        for (int c : seq) if (play(d, c)) n++;
        check("draw sequence applies all 42 moves", n == 42 && d.played() == 42);
        check("full board with no four is a draw", d.full() && d.winner() == -1 && d.over());
        check("no move after a draw", !play(d, 0));
    }

    // replay stops at the first illegal move and counts what it applied
    {
        State r;
        std::vector<int> bad = {0, 1, 9, 2};
        int n = replay(bad, r);
        check("replay applies the valid prefix (0,1) and stops at 9", n == 2 && r.played() == 2);
        State r2;
        int n2 = replay({0, 0, 0, 0, 0, 0, 0, 0}, r2);   // 7th on a full column
        check("replay stops at the 7th disc in a full column", n2 == 6 && r2.played() == 6);
    }

    // boardText orientation: last row printed first
    {
        State b; play(b, 0);   // player 0 at bottom row, col 0
        std::string t = boardText(b);
        check("boardText prints 6 rows", std::count(t.begin(), t.end(), '\n') == kRows);
        check("bottom row is the last line", t.rfind("o......") != std::string::npos);
    }

    // winningCells and lastMove
    {
        State w;
        for (int c : std::vector<int>{0, 5, 1, 5, 2, 5, 3}) play(w, c);   // player 0: 0,1,2,3 on row 0
        auto wc = winningCells(w);
        check("winningCells returns the four cells of a horizontal win", wc.size() == 4 &&
              wc[0].first == 0 && wc[3].first == 0 && wc[0].second == 0 && wc[3].second == 3);
        LastMove lm = lastMove(w);
        check("lastMove names the winner, column and bottom row", lm.player == 0 && lm.col == 3 && lm.row == 0);
        State v;
        for (int c : std::vector<int>{0, 6, 5, 6, 4, 6, 3, 6}) play(v, c);   // player 1 vertical col 6
        auto vc = winningCells(v);
        check("winningCells returns a vertical line", vc.size() == 4 && vc[0].first == 0 && vc[3].first == 3 && vc[0].second == 6);
        LastMove vl = lastMove(v);
        check("lastMove names the vertical winner's top cell", vl.player == 1 && vl.col == 6 && vl.row == 3);
        State e;
        check("no winning cells and no last move on an empty board", winningCells(e).empty() && lastMove(e).player == -1);
        State d;
        std::vector<int> drawSeq = {5, 4, 5, 0, 6, 2, 4, 5, 5, 0, 4, 1, 1, 0, 4, 5, 6, 5, 3, 1,
                                    1, 2, 2, 6, 2, 6, 6, 3, 6, 2, 0, 3, 0, 3, 3, 4, 3, 1, 4, 2, 1, 0};
        for (int c : drawSeq) play(d, c);
        check("a draw has no winning cells", winningCells(d).empty());
    }

    // a diagonal line on a manually set board
    {
        State b;
        for (int k = 0; k < 4; k++) b.cells[(size_t)(k * kCols + k)] = 1;
        check("diagonal winningCells has four", winningCells(b).size() == 4);
    }

    std::printf(fails == 0 ? "  PASS — all rules checks\n" : "  %d FAILED\n", fails);
    return fails == 0 ? 0 : 1;
}
