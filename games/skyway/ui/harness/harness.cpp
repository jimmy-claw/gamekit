// Offscreen render of Main.qml with a `logos` bridge that runs the REAL Skyway rules in-process
// (no core module, no proof of work: a stamp is proven 2 s after it is queued), driven by the
// test bot unless HUMAN=1 (then the view's own input steers). Each frame() call is one tick, so
// the screenshots show what a race looks like. Steps: QML expressions run on the root item;
// a screenshot every STEP_MS (default 2500).
#include <QGuiApplication>
#include <QQuickView>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlExpression>
#include <QQuickItem>
#include <QJSValue>
#include <QTimer>
#include <QImage>
#include <QWindow>
#include <QUrl>
#include <climits>
#include <memory>
#include "skyway.h"

using namespace skyway;
using nlohmann::json;

static int steerFor(const Game& g) {
    const Car& c = g.car;
    const Segment& s = g.seg(c.z);
    const int64_t pred = c.x - (int64_t)s.curve * c.v * c.v / 11944;
    const int64_t band = (s.flags & kNarrow) ? 500 : 1200;
    return pred > band ? kLeft : pred < -band ? kRight : 0;
}
static int pedalFor(const Game& g) {
    const Car& c = g.car;
    int64_t want = g.vmax();
    for (int64_t k = 0; k < 14; k++) { const Segment& s = g.seg(c.z + k * kSeg); if (s.curve) want = std::min(want, 3300 / std::abs(s.curve) + k * 25); }
    return c.v < want ? kGas : (c.v > want + 60 ? kBrake : 0);
}
static int decide(const Game& g) {
    if (g.car.crane > 0 || g.car.air) return kGas;
    static const int pedals[3] = {kGas, 0, kBrake};
    int best = kGas; int64_t bestScore = INT64_MIN;
    for (int pi = 0; pi < 3; pi++) {
        Game sim = g; const int64_t c0 = sim.crashes, d0 = sim.damage, z0 = sim.car.z;
        for (int t = 0; t < 70 && !sim.over(); t++) { sim.step((t < 12 ? pedals[pi] : pedalFor(sim)) | steerFor(sim), {}); if (sim.crashes > c0) break; }
        const int64_t score = (sim.crashes > c0 ? -1000000000 : 0) - (sim.damage - d0) * 400 + (sim.car.z - z0);
        if (score > bestScore) { bestScore = score; best = pedals[pi]; }
    }
    return best | steerFor(g);
}

class Bridge : public QObject {
    Q_OBJECT
public:
    std::unique_ptr<Game> g;
    int64_t queuedAt = -1;
    bool human = qgetenv("HUMAN") == "1";
    int reckless = qEnvironmentVariableIntValue("RECKLESS");
    Q_INVOKABLE void callModuleAsync(QString, QString method, QVariantList args, QJSValue cb, int) {
        json out = answer(method.toStdString(), args);
        QString res = QString::fromStdString(out.dump());
        QTimer::singleShot(1, this, [cb, res]() mutable { if (cb.isCallable()) cb.call({QJSValue(res)}); });
    }
    json answer(const std::string& m, const QVariantList& args) {
        if (m == "newGame") {
            const std::string seed = qEnvironmentVariableIsSet("SEED") ? qgetenv("SEED").toStdString() : "5a1e7c0ffee0ddba11fa11c0ffee5eed5a1e7c0ffee0ddba11fa11c0ffee5eed";
            gk::Limits lim; std::string why;
            auto p = spec().make(seed, json::object(), lim, why);
            g.reset(static_cast<Game*>(p.release()));
            for (int k = qEnvironmentVariableIntValue("SKIP"); k > 0 && !g->over(); k--) {   // drive ahead (for screenshots)
                std::vector<int64_t> ds;
                if (!g->queue().empty()) ds.push_back(g->chunks());
                g->step(reckless ? (kGas | steerFor(*g)) : decide(*g), ds);
            }
            return {{"ok", true}, {"gameId", "harness"}, {"claimable", false}, {"practice", "harness"}};
        }
        if (!g) return {{"ok", false}, {"error", "no game"}};
        if (m == "track") {
            json curve = json::array(), h = json::array(), flags = json::array(), gates = json::array();
            for (const auto& sg : g->track()) { curve.push_back(sg.curve); h.push_back(sg.h); flags.push_back(sg.flags); }
            for (int k = 0; k < kGates; k++) gates.push_back(g->gateSeg(k));
            return {{"ok", true}, {"seg", kSeg}, {"half", kHalfWidth}, {"narrowHalf", kNarrowHalf}, {"carHalf", kCarHalf},
                    {"curve", curve}, {"h", h}, {"flags", flags}, {"gates", gates}};
        }
        if (m == "frame") {
            if (!g->over()) {
                int input = -1;
                if (human) {
                    json in = json::parse(args.value(1).toString().toStdString(), nullptr, false);
                    auto on = [&](const char* k) { return in.is_object() && in.value(k, false); };
                    input = (on("left") ? kLeft : 0) | (on("right") ? kRight : 0) | (on("gas") ? kGas : 0) | (on("brake") ? kBrake : 0);
                } else if (reckless) input = kGas | steerFor(*g);
                else input = decide(*g);
                std::vector<int64_t> ds;
                if (!g->queue().empty()) { if (queuedAt < 0) queuedAt = g->tick(); if (g->tick() - queuedAt > 60) { ds.push_back(g->chunks()); queuedAt = -1; } }
                g->step(input, ds);
            }
            const Car& c = g->car;
            const int64_t L = g->trackLength();
            json out = {{"ok", true}, {"tick", g->tick()}, {"seconds", g->tick() / kTickHz}, {"over", g->over()}, {"won", g->won()}, {"why", g->why()},
                        {"proofs", {{"hashRate", 0}}}, {"check", {{"state", g->over() ? "done" : ""}, {"result", {{"ok", true}}}}}};
            out["car"] = {{"z", c.z % L}, {"x", c.x}, {"y", c.y}, {"v", c.v}, {"vy", c.vy}, {"air", c.air}, {"crane", c.crane},
                          {"ground", g->ground(c.z)}, {"steer", ((g->lastInput & kRight) ? 1 : 0) - ((g->lastInput & kLeft) ? 1 : 0)}};
            out["stats"] = {{"stamps", g->chunks()}, {"queued", (int64_t)g->queue().size()}, {"goal", g->p.goal}, {"lost", g->lost},
                            {"damage", g->damage}, {"wreck", kWreck}, {"crashes", g->crashes}, {"lastCrash", g->lastCrash},
                            {"lap", g->lap() + 1}, {"laps", (g->p.goal + kGates - 1) / kGates}, {"nextGate", g->nextGate},
                            {"lapSeconds", (double)(g->tick() - g->lapStartTick) / kTickHz}, {"bestLap", (double)g->bestLapTicks / kTickHz},
                            {"impact", g->tick() - g->landTick < 20 ? g->lastImpact : 0}, {"scrape", g->scrape}, {"top", g->vmax()}};
            return out;
        }
        return {{"ok", true}};
    }
};

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    Bridge b;
    QQuickView v;
    v.rootContext()->setContextProperty("logos", &b);
    v.setResizeMode(QQuickView::SizeRootObjectToView);
    v.resize(qEnvironmentVariableIntValue("WIN_W") ? qEnvironmentVariableIntValue("WIN_W") : 1300, 760);
    QObject::connect(v.engine(), &QQmlEngine::warnings, [](const QList<QQmlError>& w) { for (auto& e : w) fprintf(stderr, "QMLWARN %s\n", qPrintable(e.toString())); });
    v.setSource(QUrl::fromLocalFile(argv[1]));
    if (v.status() != QQuickView::Ready) { for (auto& e : v.errors()) fprintf(stderr, "ERR %s\n", qPrintable(e.toString())); return 1; }
    v.show();
    QString out = argv[2];
    QStringList steps = QString(argv[3]).split(";;");
    int i = 0;
    const int stepMs = qEnvironmentVariableIntValue("STEP_MS") ? qEnvironmentVariableIntValue("STEP_MS") : 2500;
    auto* t = new QTimer(&app);
    QObject::connect(t, &QTimer::timeout, [&]() {
        QImage img = v.grabWindow();
        img.save(QString("%1/%2.png").arg(out).arg(i, 2, 10, QChar('0')));
        if (b.g) fprintf(stderr, "shot %d: tick %lld z %lld x %lld v %lld air %d crashes %lld\n", i, (long long)b.g->tick(), (long long)b.g->car.z, (long long)b.g->car.x, (long long)b.g->car.v, (int)b.g->car.air, (long long)b.g->crashes);
        if (i >= steps.size()) { app.quit(); return; }
        QQmlExpression ex(QQmlEngine::contextForObject(v.rootObject()), v.rootObject(), steps[i]);
        ex.evaluate();
        if (ex.hasError()) fprintf(stderr, "STEPERR %s: %s\n", qPrintable(steps[i]), qPrintable(ex.error().toString()));
        i++;
    });
    t->start(stepMs);
    return app.exec();
}
#include "harness.moc"
