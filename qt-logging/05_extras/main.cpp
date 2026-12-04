// 記事の「実行確認」のうち、他のサンプルに含まれない最小の確認。
// 使い方: extras MODE
//   fatal     : ルールで全種別を無効にしても、qFatal() は出力して abort する(終了コード 134 など)
//   warnings  : qWarning() を 3 回出す。QT_FATAL_WARNINGS=n で n 回目に abort する。
//               QT_LOGGING_RULES='*.warning=false' を足すと、無効にした warning も数えられる
//   backtrace : %{backtrace} を指定して出力する(対応しない構成では警告が出る)
//   reserved  : qt.myapp と qtfoo の debug が既定で出るか(qt.* の debug は既定で無効)
// abort する実験(fatal、warnings の QT_FATAL_WARNINGS 指定)は、run-checks.sh --with-crash が
// ulimit -c 0 を付けて、独立のプロセスで実行する。
#include <QCoreApplication>
#include <QDebug>
#include <QLoggingCategory>
#include <cstdio>

Q_LOGGING_CATEGORY(lcQtMyapp, "qt.myapp")
Q_LOGGING_CATEGORY(lcQtFoo, "qtfoo")

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QString mode = app.arguments().value(1);

    if (mode == QLatin1String("fatal")) {
        QLoggingCategory::setFilterRules(QStringLiteral("*=false"));
        qDebug() << "disabled debug (not printed)";
        qFatal("fatal message with all rules disabled");
    } else if (mode == QLatin1String("warnings")) {
        qWarning() << "w1";
        qWarning() << "w2";
        qWarning() << "w3";
        std::fprintf(stderr, "done (no abort)\n");
    } else if (mode == QLatin1String("backtrace")) {
        qSetMessagePattern(QStringLiteral("%{type}: %{message} @ %{backtrace depth=4}"));
        qWarning() << "with backtrace";
    } else if (mode == QLatin1String("reserved")) {
        qCDebug(lcQtMyapp) << "qt.myapp debug";
        qCInfo(lcQtMyapp) << "qt.myapp info";
        qCDebug(lcQtFoo) << "qtfoo debug";
    } else {
        std::fprintf(stderr, "usage: extras fatal|warnings|backtrace|reserved\n");
        return 2;
    }
    return 0;
}
