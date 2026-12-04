#include "tetris_host.h"
#include "tetris.h"
#include <string>

using nlohmann::json;

namespace tetris {

namespace {

// The view sends the button it is holding (or pressed) by name; the host turns it into the game's
// one-integer input. Anything unknown is "no input", so a view bug cannot move a piece.
int actionCode(const std::string& a) {
    if (a == "left") return kLeft;
    if (a == "right") return kRight;
    if (a == "rotcw") return kRotCw;
    if (a == "rotccw") return kRotCcw;
    if (a == "soft") return kSoft;
    if (a == "hard") return kHard;
    if (a == "hold") return kHold;
    if (a == "giveup") return kGiveUp;
    return kNone;
}

}  // namespace

std::unique_ptr<gk::Host> makeHost(std::function<std::string()> dataDir,
                                   std::function<std::unique_ptr<gk::ScoreTransport>()> transport,
                                   std::function<std::unique_ptr<gk::Claimer>()> claimer) {
    gk::HostConfig c;
    c.claimer = std::move(claimer);
    c.dataDir = std::move(dataDir);
    c.scoreTransport = std::move(transport);
    c.spec = spec();
    c.envPrefix = "TETRIS";
    c.defaultParams = Params().toJson();
    // {"act": "left"|"right"|"rotcw"|"rotccw"|"soft"|"hard"|"hold"|"giveup"|"none"}. {} keeps the last input.
    c.input = [](const json& in) {
        if (!in.is_object() || in.empty()) return -1;
        if (!in.contains("act") || !in["act"].is_string()) return -1;
        return actionCode(in["act"].get<std::string>());
    };
    // The picture: the well as 200 characters ("0" empty, "1".."7" the piece that settled there), the
    // falling piece's four cells in board coordinates, the next three, the hold, and the numbers the
    // view shows. Coordinates are the game's own; the view scales them to its own size, so nothing here
    // depends on pixels and nothing here can drift between two machines.
    c.picture = [](const gk::Game& gg, json& out) {
        const Game& g = static_cast<const Game&>(gg);
        std::string well;
        well.reserve((size_t)(kCols * kRows));
        for (int row = 0; row < kRows; row++)
            for (int col = 0; col < kCols; col++) well.push_back((char)('0' + g.at(row, col)));
        json piece = json::array();
        const Shape* cellsNow = cells(g.pieceType(), g.pieceRot());
        for (int i = 0; i < 4; i++) {
            const int col = g.pieceX() + cellsNow[i].x, row = g.pieceY() + cellsNow[i].y;
            if (row >= 0) piece.push_back({col, row});   // above the well is not drawn
        }
        out["well"] = well;
        out["piece"] = {{"type", g.pieceType()}, {"cells", piece}};
        out["next"] = json::array({g.nextType(0), g.nextType(1), g.nextType(2)});
        out["hold"] = g.holdType();
        out["canHold"] = g.canHold();
        out["lines"] = g.lines();
        out["goal"] = g.goalLines();
        out["chunk"] = g.chunkLines();
        out["chunks"] = g.chunks();
        out["pending"] = g.pending();
        out["level"] = g.level();
        out["score"] = g.score();
        out["cols"] = kCols;
        out["rows"] = kRows;
        out["seconds"] = g.tick() / kTickHz;
    };
    return std::make_unique<gk::Host>(std::move(c));
}

}
