# Basecamp Battleship

A turn-based two-player battleship for the Logos Arcade, over **Logos Delivery** — themed on
Basecamp: the five ships are five apps sitting on a 10×10 grid.

| ship | cells | app |
|------|-------|-----|
| carrier | 5 | **Blockchain Node** |
| battleship | 4 | **Messaging Node** |
| cruiser | 3 | **Storage Node** |
| submarine | 3 | **Wallet** |
| destroyer | 2 | **Keycard** |

One player creates a room and shares a short code (or announces an open table on the shared
tables topic); the other joins or starts from the lobby list.

## Why commit–reveal

Battleship needs hidden information, and Delivery is a public topic where every message is kept.
The solution is commit–reveal, no server or referee:

* **Fleet commitment:** for every cell, `H("basecamp-battleship/v1/cell\n" room pub index salt bit)` —
  100 hashes in one signed message. The fleet stays secret.
* **A turn is two signed messages:** the shooter posts `shot {seq, cell}`; the defender posts
  `answer {seq, cell, salt, bit}` revealing only that cell. Anyone checks the hash against the
  commitment — hit or miss is *proven* without revealing the rest.
* **Destroyed fleet reveals itself:** when all 17 of a player's ship cells have been hit, that
  player's client sends `reveal {ships, salts[100]}`; the other side checks the commitments, the
  fleet rules (one of each type, straight, in bounds, no overlap) and that every ship cell was
  hit. The game is over and the shooter wins.
* **Order-independent match:** the valid history is a chain of alternating shots/answers (the
  creator fires first); a deterministic tie-break settles forks. Delivery's Store replays history
  for catch-up; the active room and the secret fleet survive a restart.

## Layout

* `core/src/bb.{h,cpp}` — fleet rules (ships, cells, validity, bits).
* `core/src/bb_proto.{h,cpp}` — signed messages, cell hashes, `Match` (chain, reveal validation).
* `core/src/bb_room.{h,cpp}` — `Room` + `Identity` (persistence of room + secret fleet),
  automatic answering and auto-reveal, re-post while waiting.
* `core/src/bb_tables.{h,cpp}` — open tables on `/basecamp-battleship/1/tables/json`.
* `core/src/bb_core_impl.{h,cpp}` — Basecamp module (`snapshot/state/setName/create/join/start/place/shoot/leave/deliveryReconnect`).
* `ui/qml/Main.qml` — lobby, waiting room, placement screen (five apps, rotate, randomise, clear),
  two grids (your fleet, enemy waters with hits/misses), win/loss.
* `harness/` — offscreen view renderer over two real `Room`s on `gk::loopback`.

## Test and build

```
core/test/run.sh                     # rules + protocol + room tests (no network, no Qt)
nix build .#lgx-portable             # in core/ and ui/
```
