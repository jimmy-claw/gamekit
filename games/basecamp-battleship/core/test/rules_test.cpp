// Basecamp Battleship rules tests: the fleet and bits, no network, no keys.
#include "../src/bb.h"
#include <cstdio>
#include <string>

using namespace bb;
using namespace std;

static int fails = 0;
static void check(const char* what, bool ok) {
    if (!ok) { printf("  FAIL %s\n", what); fails++; }
    else printf("  ok   %s\n", what);
}

int main() {
    check("board is 10x10 with 100 cells", kSize == 10 && kCells == 100);
    check("five ship types with lengths 5,4,3,3,2",
          kShipCount == 5 && kLen[0] == 5 && kLen[1] == 4 && kLen[2] == 3 && kLen[3] == 3 && kLen[4] == 2);
    check("the fleet has 17 ship cells", kShipCells == 17);

    // shipCells
    Ship h{0, 2, 3, true};
    auto hc = shipCells(h);
    check("horizontal ship cells are row 2, cols 3..7", hc.size() == 5 && hc[0] == cellIndex(2, 3) && hc[4] == cellIndex(2, 7));
    Ship v{3, 7, 8, false};   // Wallet is length 3
    auto vc = shipCells(v);
    check("vertical ship cells are col 8, rows 7..9", vc.size() == 3 && vc[0] == cellIndex(7, 8) && vc[2] == cellIndex(9, 8));
    check("a ship off the board has no cells", shipCells({0, 0, 8, true}).empty());
    check("a vertical ship off the bottom has no cells", shipCells({3, 8, 0, false}).empty());

    // legal fleet
    vector<Ship> fleet = {
        {BlockchainNode, 0, 0, true},    // row 0, cols 0..4
        {MessagingNode, 2, 0, false},    // col 0, rows 2..5
        {StorageNode, 4, 3, true},       // row 4, cols 3..5
        {Wallet, 6, 5, false},           // col 5, rows 6..8
        {Keycard, 9, 7, true},           // row 9, cols 7..8
    };
    string why;
    check("a legal fleet validates", validFleet(fleet, why));
    Bits bits = bitsOf(fleet);
    int n = 0; for (int i = 0; i < kCells; i++) n += bits[i] ? 1 : 0;
    check("the legal fleet bits have 17 ship cells", n == 17);

    // invalid fleets
    {
        auto f = fleet; f[0].col = 6;   // runs off the right
        check("a ship running off the board is refused", !validFleet(f, why));
        auto g = fleet; g[1].row = 0;   // overlaps Blockchain at (0,0)
        check("overlapping ships are refused", !validFleet(g, why));
        auto d = fleet; d[1].type = 0;  // duplicate type
        check("a duplicate ship type is refused", !validFleet(d, why));
        auto m = fleet; m.pop_back();
        check("a fleet with four ships is refused", !validFleet(m, why));
        auto l = fleet; l[4].type = 9;
        check("an unknown ship type is refused", !validFleet(l, why));
    }

    // cell helpers round-trip
    bool roundTrip = true;
    for (int i = 0; i < kCells; i++)
        if (cellIndex(cellRow(i), cellCol(i)) != i) roundTrip = false;
    check("cellIndex round-trips with row/col", roundTrip);

    printf(fails == 0 ? "  PASS — all battleship rules checks\n" : "  %d FAILED\n", fails);
    return fails == 0 ? 0 : 1;
}
