#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QTimer>

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    QQmlApplicationEngine engine;
    QObject::connect(
        &engine, &QQmlApplicationEngine::objectCreationFailed, &app,
        []() { QCoreApplication::exit(-1); }, Qt::QueuedConnection);
    // qml/ 以下に置いても、型名は Main(URI + ファイル名)。qml/ は URI に含まれない
    engine.loadFromModule("layoutb2", "Main");

    // 動作確認用: --smoke を付けると 0.3 秒後に終了する
    if (app.arguments().contains(QStringLiteral("--smoke")))
        QTimer::singleShot(300, &app, &QCoreApplication::quit);
    return app.exec();
}
