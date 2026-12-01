#include "skyway_core_impl.h"
#include "skyway_host.h"
#include "delivery_scores.h"
#include "rln_claim.h"

// Every method is gk::Host's (shared by all gamekit games) or the game's own, registered in
// skyway_host.cpp; the module only forwards.
struct SkywayCorePrivate { std::unique_ptr<gk::Host> host; };

SkywayCoreImpl::SkywayCoreImpl() : d(new SkywayCorePrivate) {
    // The leaderboard: scores travel on this Basecamp's Logos Delivery node; the board and the
    // nickname live in this module's own data.
    d->host = skyway::makeHost([this] { return instancePersistencePath(); }, [] { return gk::deliveryTransport("skyway_core"); },
                               [] { return std::make_unique<gk::RlnClaim>("skyway_core", gk::ClaimTarget::fromEnv("SKYWAY")); });
}
SkywayCoreImpl::~SkywayCoreImpl() { delete d; }

std::string SkywayCoreImpl::snapshot() { return d->host->snapshot(); }
std::string SkywayCoreImpl::newGame(const std::string& optionsJson) { return d->host->newGame(optionsJson); }
std::string SkywayCoreImpl::track(const std::string& gameId) { return d->host->call("track", {gameId}); }
std::string SkywayCoreImpl::frame(const std::string& gameId, const std::string& inputJson) { return d->host->frame(gameId, inputJson); }
std::string SkywayCoreImpl::abandon(const std::string& gameId) { return d->host->abandon(gameId); }
std::string SkywayCoreImpl::record(const std::string& gameId) { return d->host->record(gameId); }
std::string SkywayCoreImpl::checkRecord(const std::string& seedHex, const std::string& recordJson) { return d->host->checkRecord(seedHex, recordJson); }
std::string SkywayCoreImpl::produce_auth(const std::string& requestJson) { return d->host->produceAuth(requestJson); }
std::string SkywayCoreImpl::verify_auth(const std::string& requestJson) { return d->host->verifyAuth(requestJson); }
std::string SkywayCoreImpl::postScore(const std::string& gameId) { return d->host->postScore(gameId); }
std::string SkywayCoreImpl::leaderboard() { return d->host->leaderboard(10); }
std::string SkywayCoreImpl::nickname() { return d->host->nickname(); }
std::string SkywayCoreImpl::setNickname(const std::string& name) { return d->host->setNickname(name); }
std::string SkywayCoreImpl::claim(const std::string& gameId) { return d->host->claim(gameId); }
std::string SkywayCoreImpl::claimStatus(const std::string& gameId) { return d->host->claimStatus(gameId); }
