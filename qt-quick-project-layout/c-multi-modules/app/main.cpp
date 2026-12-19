#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QTimer>
#include <QtQml/QQmlExtensionPlugin>

// 静的ライブラリのモジュールを実行ファイルに取り込む(公式の手引きの書き方)。
// このサンプル(共有ビルドの Qt)では、プラグインのターゲットをリンクすると同じ登録が自動で入るため、
// この 2 行を消しても動く(Qt 6.8.3・6.12.0 で確認)。静的ビルドの Qt での挙動は未確認。
// クラス名は、URI のドットを "_" にして "Plugin" を付けたもの(既定。CLASS_NAME で変えられる)。
// このサンプルの URI(Core、Ui)にはドットが無いので、URI + "Plugin" に見える。生成された qmldir の classname 行で確かめられる
Q_IMPORT_QML_PLUGIN(CorePlugin)
Q_IMPORT_QML_PLUGIN(UiPlugin)

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    QQmlApplicationEngine engine;
    QObject::connect(
        &engine, &QQmlApplicationEngine::objectCreationFailed, &app,
        []() { QCoreApplication::exit(-1); }, Qt::QueuedConnection);
    engine.loadFromModule("Ui", "Main");

    // 動作確認用: --smoke を付けると 0.3 秒後に終了する
    if (app.arguments().contains(QStringLiteral("--smoke")))
        QTimer::singleShot(300, &app, &QCoreApplication::quit);
    return app.exec();
}
