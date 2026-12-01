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
    // "board": {"status", "count", "top", "checked", "refused"}}]}
    std::string games();

    // One game's leaderboard (top 10). -> {"ok", "game", "status", "entries": [{"rank", "score",
    // "ticks", "name", "when"}], "count", "checked", "refused", "lowerIsBetter", "unit"}
    std::string leaderboard(const std::string& gameId);

    // Look for a newer directory now. -> {"ok", "seq", "source"}
    std::string refresh();

private:
    arcade::Arcade& engine();
    ArcadeCorePrivate* d;
};
