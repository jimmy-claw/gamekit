// Fourline's view harness: renders ui/qml/Main.qml offscreen against the REAL Room layer, in-process,
// with two players over gk::loopback (no Logos SDK, no network). The view is player "alice"; a
// background opponent "bob" joins her room and plays column 6 on his turn, so the whole flow can
// be driven from a short list of steps and photographed.
//
// Mirrors sdk/harness/harness.cpp's calling convention: logos.callModuleAsync(name, method, args, cb).
#include <QGuiApplication>
#include <QQuickView>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlExpression>
#include <QQuickItem>
#include <QJSValue>
#include <QTimer>
#include <QVariant>
#include <QImage>
#include <QUrl>
#include <memory>
#include <string>
#include "fourline_room.h"
#include "fourline_tables.h"
#include "board.h"

class Bridge : public QObject {
    Q_OBJECT
public:
    std::shared_ptr<gk::LoopbackBus> bus = std::make_shared<gk::LoopbackBus>();
    fourline::Identity ida{""}, idb{""}, idc{""};
    std::unique_ptr<fourline::Room> ra, rb, rc;
    std::unique_ptr<fourline::Tables> tables;
    int calls = 0;

    Bridge() {
        ida.setName("alice");
        idb.setName("bob");
        idc.setName("carol");
        auto factory = [this]() { return gk::loopback(bus); };
        ra = std::make_unique<fourline::Room>(ida, factory);
        rb = std::make_unique<fourline::Room>(idb, factory);
        rc = std::make_unique<fourline::Room>(idc, factory);
        tables = std::make_unique<fourline::Tables>(factory);
        // carol is waiting for an opponent, announced on the shared tables topic (the lobby shows her)
        std::string why;
        rc->create(why);
        tables->announce(rc->lastMessage());
        tables->pump(fourline::wallMs());
        auto* t = new QTimer(this);
        connect(t, &QTimer::timeout, this, [this] { tick(); });
        t->start(200);
    }

    // The opponent: joins alice's open room, then plays column 6 (or the next free column).
    void tick() {
        tables->pump(fourline::wallMs());
        auto sa = ra->state();
        if (!sa.value("open", false)) return;
        const std::string code = sa.value("room", "");
        if (!rb->open()) {
            std::string why;
            rb->join(code, why);
        }
        ra->pump(fourline::wallMs());
        rb->pump(fourline::wallMs());
        sa = ra->state();
        if (sa.value("started", false) && !sa.value("over", false) && sa.value("turn", -1) == 1) {
            int counts[7] = {0};
            for (auto& m : sa["moves"]) { int c = m.get<int>(); if (c >= 0 && c < 7) counts[c]++; }
            int col = 6;
            for (int c = 6; c >= 0; c--) if (counts[c] < 6) { col = c; break; }
            std::string why;
            rb->move(col, why);
        }
        ra->pump(fourline::wallMs());
        rb->pump(fourline::wallMs());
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
            ra->pump(fourline::wallMs()); rb->pump(fourline::wallMs());
            tables->pump(fourline::wallMs());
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
        } else if (m == "move") {
            int c = -1;
            try { c = a.empty() ? -1 : std::stoi(a[0]); } catch (...) { c = -1; }
            if (ra->move(c, why)) out = ra->state(); else out = {{"ok", false}, {"error", why}};
        } else if (m == "leave") {
            ra->leave(); rb->leave();
            out = {{"ok", true}, {"open", false}, {"room", ""}, {"status", "idle"}};
        } else {
            out = {{"ok", false}, {"error", "unknown method " + m}};
        }
        ra->pump(fourline::wallMs());
        rb->pump(fourline::wallMs());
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
    const int stepMs = qEnvironmentVariableIntValue("STEP_MS") ? qEnvironmentVariableIntValue("STEP_MS") : 2000;
    auto* t = new QTimer(&app);
    QObject::connect(t, &QTimer::timeout, [&]() {
        v.grabWindow().save(QString("%1/%2.png").arg(out).arg(i, 2, 10, QChar('0')));
        const auto st = b.ra->state();
        fprintf(stderr, "shot %d: room %s started %d you %d turn %d myTurn %d over %d winner %d moves %s, %d calls\n",
                i, st.value("room", std::string("-")).c_str(), (int)st.value("started", false), st.value("you", -9),
                st.value("turn", -9), (int)st.value("myTurn", false), (int)st.value("over", false), st.value("winner", -9),
                st.value("moves", nlohmann::json::array()).dump().c_str(), b.calls);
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
