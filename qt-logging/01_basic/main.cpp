// 基本: 種別、カテゴリ、無効なログの引数の評価、Release でのファイル名・行番号。
#include <QCoreApplication>
#include <QLoggingCategory>
#include <cstdio>

#include "logging_setup.h"

Q_LOGGING_CATEGORY(lcNet, "app.net")                  // 全種別が有効
Q_LOGGING_CATEGORY(lcDb, "app.db", QtWarningMsg)      // warning 以上だけ有効

static int g_calls = 0;
static int expensive() { ++g_calls; return 42; }

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    // 引数 "api" のときだけ qSetMessagePattern を呼ぶ(QT_MESSAGE_PATTERN との優先関係の確認用)
    if (app.arguments().contains(QStringLiteral("api")))
        qSetMessagePattern(QStringLiteral("[API] %{message}"));
    else if (app.arguments().contains(QStringLiteral("std")))
        AppLog::init();

    qDebug() << "plain debug" << expensive();     // 既定カテゴリ(カテゴリ名なし)
    qInfo() << "plain info";
    qWarning() << "plain warning";
    qCritical() << "plain critical";
    qCDebug(lcNet) << "net debug" << expensive();
    qCInfo(lcNet) << "net info";
    qCDebug(lcDb) << "db debug" << expensive();   // lcDb は debug が無効
    qCWarning(lcDb) << "db warning";

    // 無効なら高価な準備を飛ばす書き方
    if (lcDb().isDebugEnabled())
        qCDebug(lcDb) << "db debug (guarded)";

    std::fprintf(stderr, "expensive() calls=%d\n", g_calls);
    return 0;
}
