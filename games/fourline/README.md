# Fourline

A turn-based multiplayer game for the Logos Arcade: **Connect Four, two players, over Logos
Delivery**. One player creates a room and shares a short code; the other joins by typing it. Moves
travel as signed messages on the room's Delivery topic — no server, no accounts, and a match can
span days because Delivery's Store keeps the history.

## Why turn-based fits Delivery

Delivery is a store-and-forward pubsub network, not a low-latency socket. A turn-based game is the
natural shape for it: nothing is lost by a few seconds or an hour between moves, and messages that
are missed, duplicated or arrive out of order are harmless because the whole state is derived from
the message pool, not from arrival order.

## How a match works

* **Identity.** Each install has an Ed25519 key pair (in the module's data directory); the public
  key is the player's identity and the tag. The nickname is a label, not an identity.
* **A room is a topic.** `/gk-fourline/1/room/<CODE>/json`, where the code is 8 characters from an
  unambiguous alphabet (no `0/O/1/I`). No matchmaking server.
* **Messages** (all signed with the sender's key):

  | kind | who | what it does |
  |------|-----|--------------|
  | `open` | creator | announces the room |
  | `join` | a second player | asks to join |
  | `start` | creator | names the opponent (`opponent` pubkey) — players are now fixed |
  | `turn` | either player | carries the **full move chain** so far |

* **Every move is signed by the player who made it** (`i`, `c`, `p`, `s` inside the chain), not just
  by the outer message. A single `turn` message is enough to reconstruct and prove the position:
  the chain must start with the creator, alternate strictly, use legal columns, and stop at the
  first win or draw.
* **Order does not matter.** `Match` re-derives everything from the pool of valid messages: the
  creator is the earliest valid `open`; the opponent is the creator's earliest `start`; the chain
  is the longest valid prefix. Equal-length forks break ties deterministically (smaller sha256 of
  the canonical chain), so two copies fed messages in opposite orders agree.
* **Catch-up.** On opening a room, the client asks Delivery's Store for the topic's history and
  replays it; each `turn` message is self-contained, so a late joiner needs only the newest one.

## Rules

7 columns x 6 rows. Player 0 (creator) moves first; discs drop to the lowest free cell. Four in a
row horizontally, vertically or diagonally wins; a full board with no four is a draw. The rules are
pure integers, deterministic, and independently tested (`core/src/fourline.{h,cpp}`).

## Status

* [x] rules (`fourline.h/.cpp`), 22 tests
* [x] wire protocol + `Match` reducer (`fourline_proto.h/.cpp`), 48 tests — signatures, turn order,
      tamper rejection, wrong-player rejection, third-party rejection, reorder/duplicate, forks
* [x] `Room` + `Identity` (`fourline_room.h/.cpp`), 28 tests over `gk::loopback` — create/join/start/
      move, the win on both sides, a spectator, leaving, identity persisted in a directory
* [x] Basecamp core module (`fourline_core_impl.{h,cpp}`, `metadata.json`, `flake.nix`, `CMakeLists.txt`,
      `icon.png`) — builds with `nix build .#lgx-portable` (linux-arm64 artifact built on pi5:
      10 121 743 B `.lgx`, exports `create/join/start/move/leave/setName/snapshot/state/deliveryReconnect`;
      linux-amd64 and darwin-arm64 are built by CI)
* [ ] QML view (7x6 board, room code, create/join)
* [ ] Arcade submission (icon, repository, packages)

**Not a gamekit claim game (v1).** gamekit's RLN-membership claims and leaderboard are built around
a single player's deterministic, proof-of-work record; a two-player match has no single owner of
such a record. Fourline therefore ships without a membership claim or score board for now. The
signed match chain is still completely deterministic and replayable, so a verifiable "wins" board
can be added later without changing the protocol.

## Test

```
core/test/run.sh
```
