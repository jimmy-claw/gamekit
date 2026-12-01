// The Arcade view against the real arcade engine in-process (the built-in directory, a loopback
// "Delivery" with one checked Skyway score), with logos.request answering ok. Screenshots.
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
#include "arcade.h"
#include "builtin_index.h"

class Bridge : public QObject {
    Q_OBJECT
public:
    std::unique_ptr<arcade::Arcade> a;
    QQmlEngine* eng = nullptr;
    Q_INVOKABLE void callModuleAsync(QString, QString method, QVariantList args, QJSValue cb, int) {
        nlohmann::json out;
        const std::string m = method.toStdString();
        if (m == "games") out = a->games();
        else if (m == "leaderboard") out = a->leaderboard(args.value(0).toString().toStdString(), 10);
        else out = a->refresh();
        const QString res = QString::fromStdString(out.dump());
        QTimer::singleShot(1, this, [cb, res]() mutable { if (cb.isCallable()) cb.call({QJSValue(res)}); });
    }
    Q_INVOKABLE void request(QString intent, QVariantMap params, QJSValue cb) {
        fprintf(stderr, "intent %s %s\n", qPrintable(intent), qPrintable(params.value("app").toString()));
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
    b.a = std::make_unique<arcade::Arcade>(c);
    QQuickView v;
    b.eng = v.engine();
    v.rootContext()->setContextProperty("logos", &b);
    v.setResizeMode(QQuickView::SizeRootObjectToView);
    v.resize(1200, 760);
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
