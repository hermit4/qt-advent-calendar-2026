// ハンドラ: スレッドからの並行呼び出し、排他、再帰、qFormatLogMessage、元のハンドラの連鎖。
// 使い方: handler MODE [引数...]
//   concurrency   : ハンドラ内に同時に入ったスレッド数の最大値を数える(排他なし)
//   file LOCK PATH [--allow-crash]: 4 スレッド x 2000 行をファイルに書く。LOCK=1 で QMutex あり、0 でなし
//                   (LOCK=0 は意図的にクラッシュさせる実験で、--allow-crash がないと実行しない。
//                   実行時はコアダンプを作らないよう RLIMIT_CORE を 0 にする。下の注意を読むこと)
//   applog PATH   : 共有ヘッダの AppLog::FileLogger で 4 スレッド x 2000 行を書く(排他あり)。
//                   失敗カウンタが 0 でなければ非 0 で終了する
//   verify PATH [N M] : PATH の各行が「T<スレッド番号> line <通し番号> xxxx...」の書式で、
//                   N スレッド(既定 4)の各 M 行(既定 2000)の連番に重複・欠落がないかを検査する。
//                   不合格なら非 0 で終了する
//   shared PATH   : AppLog::FileLogger の最小の使用例(ファイルと元のハンドラの両方に出る)
//   lifecycle PATH: FileLogger の利用条件の確認(多重 install の拒否、開けないパス、解除後の再 install、
//                   元のハンドラへの復帰)。期待と違えば非 0 で終了する
//   conflict PATH : 後から別のハンドラ X が入った状態で uninstall し(restoreConflict)、再 install が
//                   拒否されることと、X 経由のログが止まらないことを確認する。止まる場合は外側の
//                   timeout で検出する(check.sh)。期待と違えば非 0 で終了する
//   prevwait PATH : 元のハンドラが、別スレッドのログが届くまで待つ状況(スレッド A のログを処理中の元のハンドラが、
//                   スレッド B のログの到着を待つ)でも、FileLogger がデッドロックしないことを確認する
//                   (元のハンドラをロックの外で呼ぶことの回帰テスト)。待ちは最大 5 秒。期待と違えば非 0 で終了する
//   threadpattern : スレッド ID と名前の両方を出すパターン(AppLog::threadIdAndNamePattern)
//   recurse       : ハンドラ内で qDebug() を呼ぶ
//   format        : qFormatLogMessage が使うパターンの確認
//   threadname    : %{threadname}(6.10 以降。6.9 以前は警告が出て空)と QThread の名前
//
// 注意(file 0 について): 排他なしで 1 つの QFile に複数スレッドから書くのは、QFile の
// スレッド安全性の保証の外にある使い方である(QFile は再入可能だが、同じオブジェクトへの
// 同時アクセスは保証されない)。この実験は、排他が必要なことを示すために意図的に壊れる
// コードを動かす。このリポジトリの検証環境(Qt 6.8.3 / 6.12.0、Linux、3 構成)で 18 回中 18 回、
// 繰り返しの 30 回中 30 回クラッシュしたのは観察結果であり、クラッシュすることの保証ではない(クラッシュせずに
// 行が壊れる、見かけ上うまく動く、といった結果も起こりうる。別の日の再実行で、クラッシュせず行が壊れる
// だけの回が 1 回あった。ログは保存していない)。通常の検証では実行しない。
#include <QCoreApplication>
#include <QDebug>
#include <QElapsedTimer>
#include <QFile>
#include <QLoggingCategory>
#include <QMutex>
#include <QRegularExpression>
#include <QSet>
#include <QThread>
#include <atomic>
#include <cstdio>
#include <memory>
#include <vector>
#ifdef Q_OS_UNIX
#include <sys/resource.h>
#endif

#include "logging_setup.h"

Q_LOGGING_CATEGORY(lcWork, "app.work")

// ---- concurrency ----
static std::atomic<int> g_inside{0};
static std::atomic<int> g_maxInside{0};
static void concurrencyHandler(QtMsgType, const QMessageLogContext &, const QString &)
{
    const int now = ++g_inside;
    int prev = g_maxInside.load();
    while (now > prev && !g_maxInside.compare_exchange_weak(prev, now)) {}
    QThread::usleep(200);   // ハンドラの処理に時間がかかる状況を作る
    --g_inside;
}

// ---- file ----
static QFile g_file;
static QMutex g_mutex;
static bool g_lock = true;
static void fileHandler(QtMsgType type, const QMessageLogContext &ctx, const QString &msg)
{
    const QByteArray line = qFormatLogMessage(type, ctx, msg).toUtf8() + '\n';
    if (g_lock) {
        QMutexLocker l(&g_mutex);
        g_file.write(line);
    } else {
        g_file.write(line);   // 排他なし。QFile は同時に書き込める保証がない
    }
}

// ---- recurse ----
static void recurseHandler(QtMsgType type, const QMessageLogContext &ctx, const QString &msg)
{
    std::fprintf(stderr, "[handler] %s\n", qPrintable(msg));
    qDebug() << "message from inside the handler";   // ハンドラの中でログを出す
    Q_UNUSED(type) Q_UNUSED(ctx)
}

// ---- conflict ----
static QtMessageHandler g_prevX = nullptr;
static void handlerX(QtMsgType t, const QMessageLogContext &c, const QString &m)
{
    std::fprintf(stderr, "[X] %s\n", qPrintable(m));
    if (g_prevX)
        g_prevX(t, c, m);
}

// ---- prevwait ----
static std::atomic<bool> g_aEntered{false}, g_bSeen{false}, g_aTimedOut{false};
static void waitingPrevious(QtMsgType, const QMessageLogContext &, const QString &m)
{
    if (m == QLatin1String("A")) {
        g_aEntered = true;
        QElapsedTimer t;
        t.start();
        while (!g_bSeen.load() && t.elapsed() < 5000)
            QThread::msleep(1);
        if (!g_bSeen.load())
            g_aTimedOut = true;
    } else if (m == QLatin1String("B")) {
        g_bSeen = true;
    }
}

static void runThreads(int nThreads, int nLines)
{
    std::vector<std::unique_ptr<QThread>> ts;
    for (int t = 0; t < nThreads; ++t) {
        ts.emplace_back(QThread::create([t, nLines] {
            for (int i = 0; i < nLines; ++i)
                qCInfo(lcWork, "T%d line %05d xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx", t, i);
        }));
        ts.back()->start();
    }
    for (auto &t : ts) t->wait();
}

// 排他ありの出力の検証: 書式、行数、各スレッドの連番の重複・欠落を調べる。
// 各スレッドは自分の連番を昇順に出すので、排他が正しければ、スレッドごとの行は昇順になる。
static int verifyFile(const QString &path, int nThreads, int nLines)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        std::fprintf(stderr, "verify: cannot open %s\n", qPrintable(path));
        return 2;
    }
    const QRegularExpression re(QStringLiteral("^T(\\d+) line (\\d{5}) x{40}$"));
    std::vector<QSet<int>> seen(nThreads);
    std::vector<int> last(nThreads, -1);
    long total = 0, bad = 0, dup = 0, outOfOrder = 0;
    while (!f.atEnd()) {
        const QString line = QString::fromUtf8(f.readLine()).trimmed();
        ++total;
        const auto m = re.match(line);
        const int t = m.hasMatch() ? m.captured(1).toInt() : -1;
        const int i = m.hasMatch() ? m.captured(2).toInt() : -1;
        if (!m.hasMatch() || t >= nThreads || i >= nLines) { ++bad; continue; }
        if (seen[t].contains(i)) ++dup;
        seen[t].insert(i);
        if (i <= last[t]) ++outOfOrder;
        last[t] = i;
    }
    long missing = 0;
    for (int t = 0; t < nThreads; ++t)
        missing += nLines - seen[t].size();
    const long expected = long(nThreads) * nLines;
    const bool ok = total == expected && bad == 0 && dup == 0 && missing == 0 && outOfOrder == 0;
    std::printf("verify: lines=%ld expected=%ld bad=%ld duplicate=%ld missing=%ld out_of_order=%ld -> %s\n",
                total, expected, bad, dup, missing, outOfOrder, ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QStringList a = app.arguments();
    const QString mode = a.value(1);

    if (mode == QLatin1String("concurrency")) {
        qInstallMessageHandler(concurrencyHandler);
        runThreads(4, 500);
        qInstallMessageHandler(nullptr);
        std::fprintf(stderr, "max threads inside handler = %d\n", g_maxInside.load());
    } else if (mode == QLatin1String("file")) {
        g_lock = a.value(2) != QLatin1String("0");
        if (!g_lock) {
            if (!a.contains(QStringLiteral("--allow-crash"))) {
                std::fprintf(stderr, "refused: LOCK=0 may crash (outside Qt's thread-safety guarantee). "
                                     "Add --allow-crash to run it (core dumps are disabled).\n");
                return 2;
            }
#ifdef Q_OS_UNIX
            const rlimit noCore = {0, 0};
            if (setrlimit(RLIMIT_CORE, &noCore) != 0) {
                std::fprintf(stderr, "refused: cannot disable core dumps\n");
                return 2;
            }
#endif
            std::fprintf(stderr, "WARNING: lock disabled. This experiment may crash (outside Qt's thread-safety guarantee)\n");
        }
        g_file.setFileName(a.value(3, QStringLiteral("out.log")));
        if (!g_file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return 1;
        qSetMessagePattern(QStringLiteral("%{message}"));
        qInstallMessageHandler(fileHandler);
        runThreads(4, 2000);
        qInstallMessageHandler(nullptr);
        g_file.close();
    } else if (mode == QLatin1String("applog")) {
        // 検証用: パターンは本文のみ(verify が書式を厳密に検査するため)。
        AppLog::init(QStringLiteral("%{message}"));
        AppLog::FileLogger logger;
        if (!logger.install(a.value(2, QStringLiteral("applog.log")))) {   // 1 開く 2 登録
            std::fprintf(stderr, "install failed: %s\n", qPrintable(logger.errorString()));
            return 1;
        }
        runThreads(4, 2000);                                               // 3 実行 4 スレッド終了
        logger.uninstall();                                                // 5 元に戻す 6 閉じる
        std::fprintf(stderr, "writeErrors=%d flushErrors=%d restoreConflict=%d\n",
                     logger.writeErrors(), logger.flushErrors(), int(logger.restoreConflict()));
        if (logger.writeErrors() || logger.flushErrors() || logger.restoreConflict())
            return 1;
    } else if (mode == QLatin1String("lifecycle")) {
        const QString path = a.value(2, QStringLiteral("lifecycle.log"));
        int bad = 0;
        auto expect = [&bad](bool cond, const char *what) {
            std::printf("%s: %s\n", cond ? "ok" : "NG", what);
            if (!cond) ++bad;
        };
        const QtMessageHandler before = qInstallMessageHandler(nullptr);   // 現在のハンドラを取得
        qInstallMessageHandler(before);
        {
            AppLog::FileLogger first, second;
            expect(first.install(path), "first install succeeds");
            expect(!second.install(path), "second install is rejected while the first is active");
            expect(!first.install(path), "install on the same object twice is rejected");
            first.uninstall();
            first.uninstall();   // 2 回目は何もしない
            expect(qInstallMessageHandler(before) == before, "handler restored to the original after uninstall");
            expect(second.install(path), "install succeeds again after uninstall");
            // second は破棄時に uninstall される
        }
        expect(qInstallMessageHandler(before) == before, "handler restored by the destructor");
        AppLog::FileLogger bad1;
        expect(!bad1.install(QStringLiteral("/nonexistent-dir/x.log")), "install on an unopenable path fails");
        std::printf("errorString: %s\n", qPrintable(bad1.errorString()));
        expect(qInstallMessageHandler(before) == before, "failed install leaves the handler unchanged");
        // 書き込み失敗の記録(Linux の /dev/full は、書き込みが常に ENOSPC で失敗する)
        if (QFile::exists(QStringLiteral("/dev/full"))) {
            AppLog::FileLogger full;
            expect(full.install(QStringLiteral("/dev/full")), "install on /dev/full succeeds (open only)");
            qInfo() << "write to a full device";
            full.uninstall();
            std::printf("writeErrors=%d flushErrors=%d\n", full.writeErrors(), full.flushErrors());
            expect(full.writeErrors() + full.flushErrors() > 0, "write failure is recorded in the counters");
        }
        return bad ? 1 : 0;
    } else if (mode == QLatin1String("conflict")) {
        const QString path = a.value(2, QStringLiteral("conflict.log"));
        int bad = 0;
        auto expect = [&bad](bool cond, const char *what) {
            std::printf("%s: %s\n", cond ? "ok" : "NG", what);
            std::fflush(stdout);
            if (!cond) ++bad;
        };
        AppLog::FileLogger logger, other;
        expect(logger.install(path), "install succeeds");
        g_prevX = qInstallMessageHandler(handlerX);   // 後から別のハンドラ X が入る(X -> ours)
        logger.uninstall();
        expect(logger.restoreConflict(), "restoreConflict is reported");
        expect(qInstallMessageHandler(handlerX) == handlerX, "the later handler X is left installed");
        expect(!logger.install(path), "reinstall on the conflicted object is refused");
        std::printf("errorString: %s\n", qPrintable(logger.errorString()));
        expect(!other.install(path), "install on another object is also refused");
        qInfo() << "logging through X after the refused installs";   // 止まらないこと(外側の timeout で検出)
        expect(true, "logging through X returned (no loop, no deadlock)");
        return bad ? 1 : 0;
    } else if (mode == QLatin1String("prevwait")) {
        const QString path = a.value(2, QStringLiteral("prevwait.log"));
        int bad = 0;
        auto expect = [&bad](bool cond, const char *what) {
            std::printf("%s: %s\n", cond ? "ok" : "NG", what);
            std::fflush(stdout);
            if (!cond) ++bad;
        };
        qInstallMessageHandler(waitingPrevious);      // 元のハンドラ(待つ)
        AppLog::FileLogger logger;
        expect(logger.install(path), "install succeeds");
        QThread *ta = QThread::create([] { qInfo("A"); });
        QThread *tb = QThread::create([] {
            QElapsedTimer t;
            t.start();
            while (!g_aEntered.load() && t.elapsed() < 5000)
                QThread::msleep(1);
            qInfo("B");                                // A が元のハンドラの中で待っている間に出す
        });
        ta->start(); tb->start();
        ta->wait(); tb->wait();
        delete ta; delete tb;
        logger.uninstall();
        expect(!g_aTimedOut.load(), "the previous handler for A received B's log while waiting (no deadlock)");
        expect(!logger.restoreConflict(), "the original handler is restored");
        qInstallMessageHandler(nullptr);
        return bad ? 1 : 0;
    } else if (mode == QLatin1String("verify")) {
        return verifyFile(a.value(2), a.value(3, QStringLiteral("4")).toInt(),
                          a.value(4, QStringLiteral("2000")).toInt());
    } else if (mode == QLatin1String("threadpattern")) {
        AppLog::init(AppLog::threadIdAndNamePattern());
        QThread *t = QThread::create([] { qInfo() << "worker"; });
        t->setObjectName(QStringLiteral("worker-A"));
        QThread *u = QThread::create([] { qInfo() << "worker"; });
        u->setObjectName(QStringLiteral("worker-A"));   // 同じ名前。ID があれば区別できる
        t->start(); t->wait();
        u->start(); u->wait();
        delete t; delete u;
    } else if (mode == QLatin1String("recurse")) {
        qInstallMessageHandler(recurseHandler);
        qDebug() << "first";
        qInfo() << "second";
        qInstallMessageHandler(nullptr);
    } else if (mode == QLatin1String("format")) {
        // 既定: 何も設定しない。QT_MESSAGE_PATTERN があればそれ。
        if (a.contains(QStringLiteral("set")))
            qSetMessagePattern(QStringLiteral("<%{type}> %{message}"));
        if (a.contains(QStringLiteral("shared")))
            AppLog::init();
        QtMessageHandler prev = qInstallMessageHandler(
            [](QtMsgType t, const QMessageLogContext &c, const QString &m) {
                std::fprintf(stderr, "formatted: %s\n", qPrintable(qFormatLogMessage(t, c, m)));
            });
        Q_UNUSED(prev)
        qDebug() << "debug";
        qCWarning(lcWork) << "with category";
        qInstallMessageHandler(nullptr);
    } else if (mode == QLatin1String("threadname")) {
        // 版による分岐を通さず、%{threadname} を直接指定する(6.9 以前では警告が出て空になる)
        qSetMessagePattern(QStringLiteral("[%{type}] (%{threadname}) %{message}"));
        qInfo() << "main";
        QThread *t1 = QThread::create([] { qInfo() << "unnamed QThread"; });
        QThread *t2 = QThread::create([] { qInfo() << "named QThread"; });
        t2->setObjectName(QStringLiteral("worker-2"));
        t1->start(); t1->wait();
        t2->start(); t2->wait();
        delete t1; delete t2;
    } else if (mode == QLatin1String("shared")) {
        // 共有ヘッダのファイルハンドラ(AppLog::installFileHandler)
        AppLog::init();
        AppLog::FileLogger logger;
        if (!logger.install(a.value(2, QStringLiteral("shared.log")))) return 1;
        qInfo() << "to file and stderr";
        qCWarning(lcWork) << "warning with category";
        logger.uninstall();
        if (logger.writeErrors() || logger.flushErrors()) return 1;
    }
    return 0;
}
