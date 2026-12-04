// QML のログの確認(Qt 6、QCoreApplication のコンソールアプリ。画面もプラットフォームプラグインも不要)。
// QML の文字列を QQmlComponent で読み込み、console.* と LoggingCategory のログを出す。
//   ./qml_logging            既定のハンドラ(stderr)に出す
//   ./qml_logging handler    カスタムメッセージハンドラで、種別・カテゴリ・位置情報をそのまま表示する
#include <QCoreApplication>
#include <QDebug>
#include <QLoggingCategory>
#include <QQmlComponent>
#include <QQmlEngine>
#include <cstdio>

Q_LOGGING_CATEGORY(lcCpp, "app.qml.cpp")   // C++ 側のカテゴリ(QML 側の app.qml.net と並べて制御する)

static const char *typeName(QtMsgType t)
{
    switch (t) {
    case QtDebugMsg: return "debug";
    case QtInfoMsg: return "info";
    case QtWarningMsg: return "warning";
    case QtCriticalMsg: return "critical";
    case QtFatalMsg: return "fatal";
    }
    return "?";
}

static void handler(QtMsgType type, const QMessageLogContext &ctx, const QString &msg)
{
    // 整形せず、受け取ったコンテキストをそのまま表示する
    std::fprintf(stderr, "[handler] type=%s category=%s line=%d function=%s | %s\n", typeName(type),
                 ctx.category ? ctx.category : "(null)", ctx.line, ctx.function ? ctx.function : "(null)",
                 qPrintable(msg));
}

static const char qmlSource[] = R"QML(
import QtQml

QtObject {
    // カテゴリ名は設定時に決める。defaultLogLevel を Warning にすると debug/info は既定で無効
    property LoggingCategory net: LoggingCategory {
        name: "app.qml.net"
        defaultLogLevel: LoggingCategory.Warning
    }

    Component.onCompleted: {
        // カテゴリを渡さない呼び出し
        console.debug("plain console.debug")
        console.log("plain console.log")
        console.info("plain console.info")
        console.warn("plain console.warn")
        console.error("plain console.error")
        print("plain print()")
        // カテゴリを先頭引数に渡す呼び出し
        console.debug(net, "net console.debug")
        console.log(net, "net console.log")
        console.info(net, "net console.info")
        console.warn(net, "net console.warn")
        console.error(net, "net console.error")
    }
}
)QML";

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    if (app.arguments().contains(QLatin1String("handler")))
        qInstallMessageHandler(handler);

    qCDebug(lcCpp) << "C++ qCDebug (app.qml.cpp)";
    qCWarning(lcCpp) << "C++ qCWarning (app.qml.cpp)";

    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(qmlSource, QUrl(QStringLiteral("file:///logging_demo.qml")));
    if (component.status() != QQmlComponent::Ready) {
        qCritical().noquote() << component.errorString();
        return 1;
    }
    QObject *obj = component.create();
    if (!obj)
        return 1;
    delete obj;
    return 0;
}
