#pragma once

#include <string>
#include "logos_module_context.h"

struct ArcadeCorePrivate;
namespace arcade { class Arcade; }

/**
 * ArcadeCoreImpl - the Logos Arcade's engine: a signed directory of gamekit games and a
 * leaderboard for each, every score checked by the game's own WASM verifier. The view launches
 * games through Basecamp's intents (basecamp.apps.launch); this module never installs anything.
 *
 * Module glue rules: every public method returns a JSON string, no default arguments, at most
 * 4 arguments, no trailing comments on declarations.
 */
class ArcadeCoreImpl : public LogosModuleContext
{
public:
    ArcadeCoreImpl();
    ~ArcadeCoreImpl() override;

    // The games and their top scores. -> {"ok", "seq", "source", "fetched", "games": [{"id", "name",
    // "app", "core", "tagline", "blurb", "controls", "icon", "repos", "score", "membership",
    // "board": {"status", "count", "top", "checked", "refused"}}], "proposeLink": the WhisperBox
    // form for proposing a game (whisperbox://form?id=..&by=..), "" if the directory has none,
    // "proposeForm": the same form as the file WhisperBox exports (JSON text), or ""}
    std::string games();

    // One game's leaderboard (top 10). -> {"ok", "game", "status", "entries": [{"rank", "score",
    // "ticks", "name", "when"}], "count", "checked", "refused", "lowerIsBetter", "unit"}
    std::string leaderboard(const std::string& gameId);

    // One game's picture. -> {"ok", "game", "shot": a data URL, "" if there is none}
    std::string shot(const std::string& gameId);

    // The lobby: a public chat. -> {"ok", "status", "rln", "name", "tag", "muted", "messages": [{"id",
    // "key", "tag", "name", "text", "when", "mine", "sent"}]}, oldest first
    std::string lobby();

    // Say something in the lobby (at most 280 characters). -> {"ok", "id"} or {"ok": false, "error"}
    std::string lobbySend(const std::string& text);

    std::string lobbyName(const std::string& name);

    // Hide a key's messages on this machine ("" shows everyone again).
    std::string lobbyMute(const std::string& key);

    // Send one of your own messages that wasn't delivered again. -> {"ok", "id"} or {"ok": false, "error"}
    std::string lobbyRetry(const std::string& id);

    // Stop and start Logos Delivery's node (for every app on it): when the light says so. -> {"ok"}
    std::string deliveryReconnect();

    // Look for a newer directory now. -> {"ok", "seq", "source"}
    std::string refresh();

private:
    arcade::Arcade& engine();
    ArcadeCorePrivate* d;
};
