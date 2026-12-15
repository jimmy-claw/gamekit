// Basecamp Battleship's view harness: renders ui/qml/Main.qml offscreen against the REAL Room
// layer, in-process, with two players over gk::loopback (no Logos SDK, no network). The view is
// "alice"; "bob" joins, deploys a fixed fleet, and fires misses at alice's fleet on his turn.
// "carol" waits as an open table so the lobby screenshot shows the open-tables list.
#include <QGuiApplication>
#include <QQuickView>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlExpression>
#include <QQuickItem>
#include <QJSValue>
#include <QTimer>
#include <QImage>
#include <QUrl>
#include <QVariant>
#include <memory>
#include <string>
#include "bb_room.h"
#include "bb_tables.h"
#include "board.h"

class Bridge : public QObject {
    Q_OBJECT
public:
    std::shared_ptr<gk::LoopbackBus> bus = std::make_shared<gk::LoopbackBus>();
    bb::Identity ida{""}, idb{""}, idc{""};
    std::unique_ptr<bb::Room> ra, rb, rc;
    std::unique_ptr<bb::Tables> tables;
    int calls = 0;

    static std::vector<bb::Ship> aliceFleet() {
        return {{bb::BlockchainNode, 0, 0, true}, {bb::MessagingNode, 2, 0, false}, {bb::StorageNode, 4, 3, true},
                {bb::Wallet, 6, 5, false}, {bb::Keycard, 9, 7, true}};
    }
    static std::vector<bb::Ship> bobFleet() {
        return {{bb::BlockchainNode, 9, 0, true}, {bb::MessagingNode, 0, 9, false}, {bb::StorageNode, 6, 0, true},
                {bb::Wallet, 2, 5, false}, {bb::Keycard, 4, 8, true}};
    }

    Bridge() {
        ida.setName("alice"); idb.setName("bob"); idc.setName("carol");
        auto factory = [this]() { return gk::loopback(bus); };
        ra = std::make_unique<bb::Room>(ida, factory);
        rb = std::make_unique<bb::Room>(idb, factory);
        rc = std::make_unique<bb::Room>(idc, factory);
        tables = std::make_unique<bb::Tables>(factory);
        // carol is waiting for an opponent, announced on the shared tables topic (the lobby shows her)
        std::string why;
        rc->create(why);
        tables->announce(rc->lastMessage());
        tables->pump(bb::wallMs());
        auto* t = new QTimer(this);
        connect(t, &QTimer::timeout, this, [this] { tick(); });
        t->start(200);
    }

    void tick() {
        tables->pump(bb::wallMs());
        ra->pump(bb::wallMs());
        rb->pump(bb::wallMs());
        auto sa = ra->state();
        if (!sa.value("open", false)) return;
        std::string why;
        if (!rb->open()) {
            rb->join(sa.value("room", std::string()), why);
            rb->pump(bb::wallMs());
        }
        auto sb = rb->state();
        if (!sb.value("started", false)) return;
        if (sb.value("phase", std::string()) == "place") {
            if (sb["myShips"].empty()) rb->placeFleet(bobFleet(), why);
        }
        sb = rb->state();
        if (sb.value("phase", std::string()) == "shoot") {
            // bob fires misses: the lowest cell that is not an alice ship cell and not already fired at
            const bb::Bits aBits = bb::bitsOf(aliceFleet());
            bool used[bb::kCells] = {false};
            for (const auto& o : sb["outgoing"]) {
                const int c = o.value("cell", -1);
                if (c >= 0 && c < bb::kCells) used[c] = true;
            }
            for (int c = 0; c < bb::kCells; c++) {
                if (aBits[c] || used[c]) continue;
                rb->shoot(c, why);
                break;
            }
        }
        ra->pump(bb::wallMs());
        rb->pump(bb::wallMs());
        tables->pump(bb::wallMs());
    }

    Q_INVOKABLE void callModuleAsync(QString, QString method, QVariantList args, QJSValue cb, int) {
        std::vector<std::string> a;
        for (const auto& v : args) a.push_back(v.toString().toStdString());
        calls++;
        using nlohmann::json;
        json out;
        std::string why;
        const std::string m = method.toStdString();
        if (m == "state" || m == "snapshot") {
            ra->pump(bb::wallMs()); rb->pump(bb::wallMs()); tables->pump(bb::wallMs());
            if (ra->open()) out = ra->state();
            else {
                json vis = json::array();
                for (const auto& e : tables->list()) if (e.value("pub", std::string()) != ida.pub()) vis.push_back(e);
                out = {{"ok", true}, {"open", false}, {"room", ""}, {"status", "idle"},
                       {"name", ida.name()}, {"pub", ida.pub()}, {"tables", vis}, {"net", tables->net()}};
            }
        } else if (m == "setName") {
            ida.setName(a.empty() ? "" : a[0]);
            out = {{"ok", true}, {"name", ida.name()}};
        } else if (m == "create") {
            if (ra->create(why)) out = ra->state(); else out = {{"ok", false}, {"error", why}};
        } else if (m == "join") {
            if (ra->join(a.empty() ? "" : a[0], why)) out = ra->state(); else out = {{"ok", false}, {"error", why}};
        } else if (m == "start") {
            if (ra->start(a.empty() ? "" : a[0], why)) out = ra->state(); else out = {{"ok", false}, {"error", why}};
        } else if (m == "place") {
            std::vector<bb::Ship> ships;
            const json sj = json::parse(a.empty() ? "" : a[0], nullptr, false);
            if (sj.is_array())
                for (const auto& x : sj)
                    if (x.is_object())
                        ships.push_back({x.value("type", -1), x.value("row", -1), x.value("col", -1), x.value("h", 0) == 1});
            if (ra->placeFleet(ships, why)) out = ra->state(); else out = {{"ok", false}, {"error", why}};
        } else if (m == "shoot") {
            int c = -1;
            try { c = a.empty() ? -1 : std::stoi(a[0]); } catch (...) { c = -1; }
            if (ra->shoot(c, why)) out = ra->state(); else out = {{"ok", false}, {"error", why}};
        } else if (m == "leave") {
            ra->leave();
            out = {{"ok", true}, {"open", false}, {"room", ""}, {"status", "idle"}};
        } else {
            out = {{"ok", false}, {"error", "unknown method " + m}};
        }
        ra->pump(bb::wallMs()); rb->pump(bb::wallMs()); tables->pump(bb::wallMs());
        QString res = QString::fromStdString(out.dump());
        QTimer::singleShot(1, this, [cb, res]() mutable { if (cb.isCallable()) cb.call({QJSValue(res)}); });
    }
};

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    if (argc < 4) { fprintf(stderr, "usage: harness Main.qml shots-dir \"step;;step;;...\"\n"); return 2; }
    Bridge b;
    QQuickView v;
    v.rootContext()->setContextProperty("logos", &b);
    v.setResizeMode(QQuickView::SizeRootObjectToView);
    v.resize(qEnvironmentVariableIntValue("WIN_W") ? qEnvironmentVariableIntValue("WIN_W") : 1120,
             qEnvironmentVariableIntValue("WIN_H") ? qEnvironmentVariableIntValue("WIN_H") : 760);
    QObject::connect(v.engine(), &QQmlEngine::warnings, [](const QList<QQmlError>& w) {
        for (auto& e : w) if (!e.toString().contains("QSettings") && !e.toString().contains("application identifiers"))
            fprintf(stderr, "QMLWARN %s\n", qPrintable(e.toString()));
    });
    v.setSource(QUrl::fromLocalFile(argv[1]));
    if (v.status() != QQuickView::Ready) {
        for (auto& e : v.errors()) fprintf(stderr, "ERR %s\n", qPrintable(e.toString()));
        return 1;
    }
    v.show();
    const QString out = argv[2];
    const QStringList steps = QString(argv[3]).split(";;");
    int i = 0;
    const int stepMs = qEnvironmentVariableIntValue("STEP_MS") ? qEnvironmentVariableIntValue("STEP_MS") : 1400;
    auto* t = new QTimer(&app);
    QObject::connect(t, &QTimer::timeout, [&]() {
        v.grabWindow().save(QString("%1/%2.png").arg(out).arg(i, 2, 10, QChar('0')));
        const auto st = b.ra->state();
        fprintf(stderr, "shot %d: phase %s started %d you %d over %d winner %d shots %d, %d calls\n", i,
                st.value("phase", std::string("-")).c_str(), (int)st.value("started", false), st.value("you", -9),
                (int)st.value("over", false), st.value("winner", -9), (int)st.value("shots", nlohmann::json::array()).size(), b.calls);
        if (i >= steps.size()) { app.quit(); return; }
        QQmlExpression ex(QQmlEngine::contextForObject(v.rootObject()), v.rootObject(), steps[i]);
        const QVariant got = ex.evaluate();
        if (ex.hasError()) fprintf(stderr, "STEPERR %s: %s\n", qPrintable(steps[i]), qPrintable(ex.error().toString()));
        else if (got.isValid() && !got.toString().isEmpty()) fprintf(stderr, "STEP %d -> %s\n", i, qPrintable(got.toString()));
        i++;
    });
    t->start(stepMs);
    return app.exec();
}
#include "harness.moc"
