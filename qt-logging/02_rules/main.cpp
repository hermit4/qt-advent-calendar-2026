// 実行時の設定: ルールがどのカテゴリのどの種別に効いたかを表で出す。
// 使い方: rules [--api RULES]... [--late RULES]
//   --api RULES  : 最初のカテゴリの使用より前に QLoggingCategory::setFilterRules(RULES) を呼ぶ(複数指定で複数回呼ぶ)
//   --late RULES : 一度カテゴリを使った後に setFilterRules(RULES) を呼ぶ
//   --filter     : QLoggingCategory::installFilter() でカスタムフィルタを入れる
//                  (app.net だけ debug 有効、info は全部無効。ルールは無視される)
#include <QCoreApplication>
#include <QLoggingCategory>
#include <QStringList>
#include <cstdio>

Q_LOGGING_CATEGORY(lcNet, "app.net")
Q_LOGGING_CATEGORY(lcHttp, "app.net.http")
Q_LOGGING_CATEGORY(lcDb, "app.db")

static void dump(const char *title)
{
    std::printf("[%s]\n", title);
    const QLoggingCategory *cats[] = {QLoggingCategory::defaultCategory(), &lcNet(), &lcHttp(), &lcDb()};
    for (const QLoggingCategory *c : cats) {
        std::printf("  %-13s debug=%d info=%d warning=%d critical=%d\n", c->categoryName(),
                    c->isDebugEnabled(), c->isInfoEnabled(), c->isWarningEnabled(), c->isCriticalEnabled());
    }
}

// カスタムフィルタ。既存のカテゴリにも、これから作るカテゴリにも適用される。
// フィルタの中では QLoggingCategory の static 関数を呼ばない(公式の制約)。
static void customFilter(QLoggingCategory *cat)
{
    cat->setEnabled(QtDebugMsg, qstrcmp(cat->categoryName(), "app.net") == 0);
    cat->setEnabled(QtInfoMsg, false);
    cat->setEnabled(QtWarningMsg, true);
    cat->setEnabled(QtCriticalMsg, true);
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QStringList args = app.arguments();
    for (int i = 1; i + 1 < args.size(); ++i)
        if (args[i] == QLatin1String("--api"))
            QLoggingCategory::setFilterRules(args[i + 1]);
    for (int i = 1; i < args.size(); ++i)
        if (args[i] == QLatin1String("--filter"))
            QLoggingCategory::installFilter(customFilter);
    dump("result");
    for (int i = 1; i + 1 < args.size(); ++i)
        if (args[i] == QLatin1String("--late")) {
            QLoggingCategory::setFilterRules(args[i + 1]);
            dump("after late setFilterRules");
        }
    return 0;
}
