#pragma once

#include <string>
#include "logos_module_context.h"

struct BasecampBattleshipCorePrivate;

/**
 * BasecampBattleshipCoreImpl — Basecamp Battleship, turn-based two-player battleship over Logos Delivery; the core
 * behind the view.
 *
 * Five Basecamp apps sit on a 10x10 grid (Blockchain Node 5, Messaging Node 4, Storage Node 3,
 * Wallet 3, Keycard 2). Fleets are hidden behind per-cell hash commitments; a shot is answered
 * with a salt+bit that proves hit or miss without revealing the fleet, and a destroyed player
 * reveals the whole fleet to prove the loss (bb_proto.h has the wire).
 *
 * Module glue rules: every public method returns a JSON string, no default arguments, at most
 * 4 arguments, no trailing comments on declarations.
 */
class BasecampBattleshipCoreImpl : public LogosModuleContext
{
public:
    BasecampBattleshipCoreImpl();
    ~BasecampBattleshipCoreImpl() override;

    // The current state (same as state()).
    std::string snapshot();

    // The view's state snapshot: open/room/topic/status/pub/name/you/creator/opponent/started/
    // over/winner/phase/myTurn/fleetCommitted/myShips/shots/incoming/outgoing/enemyShips/
    // joiners/players/net; when no room is open also tables + net.
    std::string state();

    // Change this player's nickname. -> {"ok", "name"} or {"ok": false, "error"}
    std::string setName(const std::string& name);

    // Create a room with a fresh code and post open. -> state or error
    std::string create();

    // Join an existing room by its code. -> state or error
    std::string join(const std::string& code);

    // Creator: pick an opponent from the joiners and start the match. -> state or error
    std::string start(const std::string& opponentPub);

    // Place my fleet. shipsJson: [{"type":0..4,"row":0..9,"col":0..9,"h":0|1}, ...five ships].
    // -> state or error
    std::string place(const std::string& shipsJson);

    // Fire at a cell (0..99) of the opponent's grid. -> state or error
    std::string shoot(const std::string& cell);

    // Forget the room and stop listening. -> {"ok": true, ...}
    std::string leave();

    // Restart Logos Delivery's node. -> {"ok": true}
    std::string deliveryReconnect();

private:
    BasecampBattleshipCorePrivate* d;
};
