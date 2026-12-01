#include "bubble_core_impl.h"
#include "bubble_host.h"
#include "delivery_scores.h"
#include "rln_claim.h"

// Every method is gk::Host's (shared by all gamekit games) or the game's own, registered in
// bubble_host.cpp; the module only forwards.
struct BubbleCorePrivate { std::unique_ptr<gk::Host> host; };

BubbleCoreImpl::BubbleCoreImpl() : d(new BubbleCorePrivate) {
    // The leaderboard: scores travel on this Basecamp's Logos Delivery node; the board and the
    // nickname live in this module's own data.
    d->host = bubble::makeHost([this] { return instancePersistencePath(); }, [] { return gk::deliveryTransport("bubble_core"); },
                               [] { return std::make_unique<gk::RlnClaim>("bubble_core", gk::ClaimTarget::fromEnv("BUBBLE")); });
}
BubbleCoreImpl::~BubbleCoreImpl() { delete d; }

std::string BubbleCoreImpl::snapshot() { return d->host->snapshot(); }
std::string BubbleCoreImpl::newGame(const std::string& optionsJson) { return d->host->newGame(optionsJson); }
std::string BubbleCoreImpl::frame(const std::string& gameId, const std::string& inputJson) { return d->host->frame(gameId, inputJson); }
std::string BubbleCoreImpl::abandon(const std::string& gameId) { return d->host->abandon(gameId); }
std::string BubbleCoreImpl::record(const std::string& gameId) { return d->host->record(gameId); }
std::string BubbleCoreImpl::checkRecord(const std::string& seedHex, const std::string& recordJson) { return d->host->checkRecord(seedHex, recordJson); }
std::string BubbleCoreImpl::produce_auth(const std::string& requestJson) { return d->host->produceAuth(requestJson); }
std::string BubbleCoreImpl::verify_auth(const std::string& requestJson) { return d->host->verifyAuth(requestJson); }
std::string BubbleCoreImpl::postScore(const std::string& gameId) { return d->host->postScore(gameId); }
std::string BubbleCoreImpl::leaderboard() { return d->host->leaderboard(10); }
std::string BubbleCoreImpl::nickname() { return d->host->nickname(); }
std::string BubbleCoreImpl::setNickname(const std::string& name) { return d->host->setNickname(name); }
std::string BubbleCoreImpl::claim(const std::string& gameId) { return d->host->claim(gameId); }
std::string BubbleCoreImpl::claimStatus(const std::string& gameId) { return d->host->claimStatus(gameId); }
