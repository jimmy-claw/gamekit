#pragma once
// Basecamp Battleship — turn-based two-player battleship over Logos Delivery.
//
// A fleet is five Basecamp apps sitting on a 10x10 grid: Blockchain Node (5 cells),
// Messaging Node (4), Storage Node (3), Wallet (3), Keycard (2). Ships are straight lines,
// horizontal or vertical, and may not overlap. The fleet bit board has 17 cells.
//
// The rules here are pure integers and deterministic: placement validity, ship cells, bits.
// Hidden information is handled by the protocol (commit-reveal), not by the rules.

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace bb {

constexpr int kSize = 10;
constexpr int kCells = kSize * kSize;
constexpr int kShipCount = 5;
constexpr int kRulesVersion = 1;

// The five ships, in type order. Lengths in the same order.
enum ShipType { BlockchainNode = 0, MessagingNode = 1, StorageNode = 2, Wallet = 3, Keycard = 4 };
constexpr int kLen[kShipCount] = {5, 4, 3, 3, 2};

inline int cellIndex(int row, int col) { return row * kSize + col; }
inline int cellRow(int idx) { return idx / kSize; }
inline int cellCol(int idx) { return idx % kSize; }

struct Ship {
    int type = 0;          // 0..4
    int row = 0;           // 0..9
    int col = 0;           // 0..9
    bool horizontal = true;
};

using Bits = std::array<uint8_t, kCells>;   // 1 = a ship cell

// Cells a ship occupies; empty when it runs off the board or the type is unknown.
std::vector<int> shipCells(const Ship& s);

// Total ship cells in a legal fleet (5+4+3+3+2 = 17).
constexpr int kShipCells = 17;

// Is this a legal fleet? Exactly one of each type, in bounds, straight, no overlapping cells.
bool validFleet(const std::vector<Ship>& ships, std::string& why);

// The bit board of a fleet (1 where a ship sits). Invalid ships are ignored.
Bits bitsOf(const std::vector<Ship>& ships);

}  // namespace bb
