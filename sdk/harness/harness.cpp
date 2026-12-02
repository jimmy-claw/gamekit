// gamekit's view harness: renders a game's Basecamp view (ui/qml/Main.qml) offscreen against the
// game's REAL module surface, in-process (its gk::Host: rules, session loop, proofs of work,
// check), with screenshots at intervals. With BOT=1 the game's bot (core/test/bot.h) plays
// instead of the view's own input. Not Basecamp: no IPC, and the design system is the plain one.
//
// Built by render.sh with the game's sources; GK_HOST_INCLUDE / GK_MAKE_HOST / GK_BOT name them.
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
#include <memory>
#include GK_HOST_INCLUDE
#include "bot.h"

class Bridge : public QObject {
    Q_OBJECT
public:
    // The leaderboard on a loopback (no Delivery here), its data in a temp dir.
    std::unique_ptr<gk::Host> host = GK_MAKE_HOST([] { return std::string(qgetenv("TMPDIR").isEmpty() ? "/tmp" : qgetenv("TMPDIR").constData()) + "/gk-harness-data"; },
                                                  [] { static auto bus = std::make_shared<gk::LoopbackBus>(); return gk::loopback(bus); });
    bool bot = qgetenv("BOT") == "1";
    int calls = 0;
    Q_INVOKABLE void callModuleAsync(QString, QString method, QVariantList args, QJSValue cb, int) {
        std::vector<std::string> a;
        for (const auto& v : args) a.push_back(v.toString().toStdString());
        if (bot && method == "frame") {
            if (auto s = host->live()) {
                int in = -1;
                s->read([&](const gk::Game& g) { in = GK_BOT(g); });
                s->touch(in);
                if (a.size() > 1) a[1] = "{}";   // keep the bot's input
            }
        }
        calls++;
        QString res = QString::fromStdString(host->call(method.toStdString(), a));
        // NET='{"light":"red","text":"…","fix":"…"}': how the board looks with Delivery in trouble.
        if (method == "leaderboard" && !qgetenv("NET").isEmpty()) {
            nlohmann::json j = nlohmann::json::parse(res.toStdString(), nullptr, false);
            if (j.is_object()) { j["net"] = nlohmann::json::parse(qgetenv("NET").toStdString(), nullptr, false); res = QString::fromStdString(j.dump()); }
        }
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
    v.resize(qEnvironmentVariableIntValue("WIN_W") ? qEnvironmentVariableIntValue("WIN_W") : 1300,
             qEnvironmentVariableIntValue("WIN_H") ? qEnvironmentVariableIntValue("WIN_H") : 760);
    QObject::connect(v.engine(), &QQmlEngine::warnings, [](const QList<QQmlError>& w) {
        for (auto& e : w) if (!e.toString().contains("QSettings") && !e.toString().contains("application identifiers")) fprintf(stderr, "QMLWARN %s\n", qPrintable(e.toString()));
    });
    v.setSource(QUrl::fromLocalFile(argv[1]));
    if (v.status() != QQuickView::Ready) { for (auto& e : v.errors()) fprintf(stderr, "ERR %s\n", qPrintable(e.toString())); return 1; }
    v.show();
    const QString out = argv[2];
    const QStringList steps = QString(argv[3]).split(";;");
    int i = 0;
    const int stepMs = qEnvironmentVariableIntValue("STEP_MS") ? qEnvironmentVariableIntValue("STEP_MS") : 2500;
    auto* t = new QTimer(&app);
    QObject::connect(t, &QTimer::timeout, [&]() {
        v.grabWindow().save(QString("%1/%2.png").arg(out).arg(i, 2, 10, QChar('0')));
        if (auto s = b.host->live()) {
            const auto st = s->status();
            fprintf(stderr, "shot %d: tick %lld over %d won %d proofs %s, %d calls\n", i, (long long)st.value("tick", 0), (int)st.value("over", false),
                    (int)st.value("won", false), st["proofs"].dump().c_str(), b.calls);
        } else fprintf(stderr, "shot %d\n", i);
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
