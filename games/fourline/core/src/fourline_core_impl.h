#pragma once

#include <string>
#include "logos_module_context.h"

struct FourlineCorePrivate;

/**
 * FourlineCoreImpl — the turn-based multiplayer Connect Four on Logos Delivery; the core behind
 * the Fourline Basecamp view.
 *
 * The view draws the board and asks for state; every call returns a JSON string. The identity
 * (Ed25519 key + nickname) lives in this module's data directory. A room is a Delivery content
 * topic derived from a short code; the match is a signed message chain in which every move is
 * signed by the player who made it (fourline_proto.h), so either side can reconstruct and prove
 * the position from the message pool regardless of delivery order.
 *
 * Module glue rules: every public method returns a JSON string, no default arguments, at most
 * 4 arguments, no trailing comments on declarations.
 */
class FourlineCoreImpl : public LogosModuleContext
{
public:
    FourlineCoreImpl();
    ~FourlineCoreImpl() override;

    // The current state (same as state()). -> {"ok", "open", "room", "topic", "status", "pub",
    // "name", "you", "creator", "creatorName", "opponent", "opponentName", "started", "turn",
    // "myTurn", "over", "winner", "draw", "moves", "board", "joiners", "players", "net"}
    std::string snapshot();

    // The same state snapshot; called by the view on a timer.
    std::string state();

    // Change this player's nickname (cleaned: up to 24 characters). -> {"ok", "name"} or {"ok": false, "error"}
    std::string setName(const std::string& name);

    // Create a room with a fresh code and post the open message. -> state, or {"ok": false, "error"}
    std::string create();

    // Join an existing room by its code. -> state, or {"ok": false, "error"}
    std::string join(const std::string& code);

    // Creator: pick an opponent from the joiners and start the match. -> state or error
    std::string start(const std::string& opponentPub);

    // Play a column (0..6) when it is your turn. -> state or error
    std::string move(const std::string& col);

    // Forget the room and stop listening. -> {"ok": true}
    std::string leave();

    // Restart Logos Delivery's node (for every app on it). -> {"ok": true}
    std::string deliveryReconnect();

private:
    FourlineCorePrivate* d;
};
