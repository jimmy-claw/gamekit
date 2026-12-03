// The Arcade view against the real arcade engine in-process (the built-in directory, a loopback
// "Delivery"), with logos.request answering ok. Screenshots. ARCADE_REAL_MSGS=dump.jsonl (lines
// {"msg": score message}, e.g. from Delivery's Store) puts real scores on the loopback: each is
// checked like in Basecamp (the real beacon, verifiers fetched from the directory's URLs).
#include <QGuiApplication>
#include <QQuickView>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlExpression>
#include <QQuickItem>
#include <QJSValue>
#include <QTimer>
#include <QImage>
#include <QVariantMap>
#include <QUrl>
#include <memory>
#include <filesystem>
#include <fstream>
#include <thread>
#include <unistd.h>
#ifdef WITH_SANDBOX
#include "restricted/QmlSandbox.h"
#include <QFileInfo>
#include <QDir>
#endif
#include "arcade.h"
#include "builtin_index.h"
#include "score.h"

class Bridge : public QObject {
    Q_OBJECT
public:
    std::unique_ptr<arcade::Arcade> a;
    QQmlEngine* eng = nullptr;
    nlohmann::json mock;   // ARCADE_MOCK=file.json: made-up answers {games, lobby, shots} instead of the engine's
    Q_INVOKABLE QString sourceFor(QString url) { return url; }   // stands in for Basecamp 0.4's SandboxImages, with a mock
    Q_INVOKABLE void callModuleAsync(QString, QString method, QVariantList args, QJSValue cb, int) {
        nlohmann::json out;
        const std::string m = method.toStdString();
        if (mock.is_object()) {
            const std::string id = args.value(0).toString().toStdString();
            if (m == "games" || m == "lobby") out = mock[m];
            else if (m == "shot") out = {{"ok", true}, {"game", id}, {"shot", mock["shots"].value(id, std::string())}};
            else if (m == "leaderboard") { out = {{"ok", true}, {"game", id}, {"status", "online"}, {"entries", nlohmann::json::array()}}; for (auto& g : mock["games"]["games"]) if (g["id"] == id) out["entries"] = g["board"]["top"]; }
            else out = {{"ok", true}};
        } else
        if (m == "games") { out = a->games(); if (qEnvironmentVariableIsSet("PROPOSE")) out["proposeLink"] = "whisperbox://form?id=test"; }
        else if (m == "leaderboard") out = a->leaderboard(args.value(0).toString().toStdString(), 10);
        else if (m == "shot") out = a->shot(args.value(0).toString().toStdString());
        else if (m == "lobby") out = a->lobby().list();
        else if (m == "lobbySend") out = a->lobby().send(args.value(0).toString().toStdString());
        else if (m == "lobbyRetry") out = a->lobby().retry(args.value(0).toString().toStdString());
        else if (m == "deliveryReconnect") out = a->lobby().reconnect();
        else if (m == "lobbyName") out = a->lobby().setName(args.value(0).toString().toStdString());
        else if (m == "lobbyMute") out = a->lobby().mute(args.value(0).toString().toStdString());
        else out = a->refresh();
        const QString res = QString::fromStdString(out.dump());
        QTimer::singleShot(1, this, [cb, res]() mutable { if (cb.isCallable()) cb.call({QJSValue(res)}); });
    }
    Q_INVOKABLE void request(QString intent, QVariantMap params, QJSValue cb) {
        fprintf(stderr, "intent %s %s\n", qPrintable(intent), qPrintable(params.contains("link") ? params.value("link").toString() + QString(" form %1 bytes").arg(params.value("form").toString().size()) : params.value("app").toString()));
        QTimer::singleShot(1, this, [this, cb]() mutable {
            if (!cb.isCallable()) return;
            QJSValue r = eng->newObject(); r.setProperty("ok", true); r.setProperty("error", ""); cb.call({r});
        });
    }
};

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    Bridge b;
    arcade::Config c;
    auto bus = std::make_shared<gk::LoopbackBus>();
    c.transport = [bus] { return gk::loopback(bus); };
    c.indexKeyHex = "3d18e05f4d015443e39a23199280c0a8e9901fdbe75106284cdab78c137b2499";
    c.builtinIndex = kBuiltinIndex;
    const std::string dir = (std::filesystem::temp_directory_path() / ("gk-arcade-harness-" + std::to_string(getpid()))).string();
    c.dataDir = [dir] { return dir; };
    c.indexUrls = {};
    b.a = std::make_unique<arcade::Arcade>(c);
    if (const char* real = getenv("ARCADE_REAL_MSGS")) {
        std::thread([bus, path = std::string(real)] {
            std::this_thread::sleep_for(std::chrono::milliseconds(500));   // the boards start
            std::ifstream in(path);
            std::string line, why;
            while (std::getline(in, line)) {
                nlohmann::json m = nlohmann::json::parse(line, nullptr, false);
                if (!m.is_object() || !m.contains("msg")) continue;
                const std::string body = m["msg"].dump();
                gk::loopback(bus)->send(gk::scoreTopic(m["msg"].value("game", std::string())), std::vector<unsigned char>(body.begin(), body.end()), why);
            }
        }).detach();
    }
    if (const char* f = getenv("ARCADE_MOCK")) { std::ifstream in(f); b.mock = nlohmann::json::parse(in); }
    QQuickView v;
    b.eng = v.engine();
#ifdef WITH_SANDBOX
    {   // as Basecamp's PluginLoader does: no network, no files outside the package, no data: URLs
        const QString view = QFileInfo(argv[1]).canonicalFilePath();
        QmlSandbox::configure(v.engine(), QFileInfo(QFileInfo(view).absolutePath() + "/..").canonicalFilePath(), view, qEnvironmentVariable("APP_LIB"));
    }
#endif
    v.rootContext()->setContextProperty("logos", &b);
    if (b.mock.is_object()) v.rootContext()->setContextProperty("SandboxImages", &b);
    v.setResizeMode(QQuickView::SizeRootObjectToView);
    v.resize(qEnvironmentVariableIntValue("VIEW_W") ? qEnvironmentVariableIntValue("VIEW_W") : 1200, qEnvironmentVariableIntValue("VIEW_H") ? qEnvironmentVariableIntValue("VIEW_H") : 760);
    QObject::connect(v.engine(), &QQmlEngine::warnings, [](const QList<QQmlError>& w) { for (auto& e : w) if (!e.toString().contains("QSettings") && !e.toString().contains("identifiers")) fprintf(stderr, "QMLWARN %s\n", qPrintable(e.toString())); });
    v.setSource(QUrl::fromLocalFile(argv[1]));
    if (v.status() != QQuickView::Ready) { for (auto& e : v.errors()) fprintf(stderr, "ERR %s\n", qPrintable(e.toString())); return 1; }
    v.show();
    const QString out = argv[2];
    const QStringList steps = QString(argv[3]).split(";;");
    int i = 0;
    auto* t = new QTimer(&app);
    QObject::connect(t, &QTimer::timeout, [&]() {
        v.grabWindow().save(QString("%1/%2.png").arg(out).arg(i, 2, 10, QChar('0')));
        if (i >= steps.size()) { app.quit(); return; }
        QQmlExpression ex(QQmlEngine::contextForObject(v.rootObject()), v.rootObject(), steps[i]);
        ex.evaluate();
        if (ex.hasError()) fprintf(stderr, "STEPERR %s\n", qPrintable(ex.error().toString()));
        i++;
    });
    t->start(2500);
    return app.exec();
}
#include "harness.moc"
