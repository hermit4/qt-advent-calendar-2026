// QThreadStorage の挙動の確認。モードを第 1 引数で選ぶ(既定は kinds)。
//
//   kinds            : main / QThread / std::thread / pthread / QThreadPool / QtConcurrent::run で、
//                      設定前後の hasLocalData()、localData() の中身、破棄の回数と時点、タスク間のデータ残存を確認する
//                      (出力の [in-thread] はスレッドの中で取得した値、[outside] はスレッドの外から観測した値)
//   separation       : スレッドごとのカウンタ(ロックなし)。共有しないので合計が合う
//   not-protection   : 全スレッドに同じ変数を指す Holder* を持たせる。QThreadStorage は中身を守らない(意図的な競合)
//   ownership        : ポインタ型の所有権。setLocalData の再呼び出し・nullptr・スレッド終了での delete のタイミング
//   storage-outlived : QThreadStorage を、それを使うスレッドより先に破棄する(データは delete されない)
//   storage-id-reuse : 上の続き。破棄後に作った別の QThreadStorage から、古いデータが見える場合がある
//   exit-access      : スレッド終了時のデータの破棄中に、デストラクタから同じ QThreadStorage を触る
//   pool-reuse       : スレッドプールのスレッドの再利用。thread_local と QThreadStorage のどちらも、タスクをまたいでデータが残る
//   main-exit        : main スレッドのデータは QCoreApplication の破棄時に delete されるか(QThreadStorage が大域)
//   main-exit-local  : 同じことを、QThreadStorage が QCoreApplication より先に破棄される場合で
//
// 危険性と実行方法:
//   - not-protection は意図的にデータ競合(未定義動作)を起こす。値に意味はない。
//   - 同じポインタを複数のスレッドの QThreadStorage に登録してはいけない。各スレッドが自分の終了時に delete するので
//     二重解放になる(未定義動作)。このサンプルでは実行しない。
//   - storage-id-reuse は同じ型のポインタだけを使う。型の違う QThreadStorage が id を再利用して古いデータを
//     読むと、型の違うオブジェクトとして扱うことになり危険なので、実行していない。
//   - どのモードも、必ず外部の timeout 付きで実行する(例: timeout -k 2 30 ./tss_demo ownership)。
//     run_all.sh がそうしている。終了コード 124 は timeout による停止。
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QList>
#include <QMutex>
#include <QMutexLocker>
#include <QRunnable>
#include <QSemaphore>
#include <QTextStream>
#include <QThread>
#include <QThreadPool>
#include <QThreadStorage>
#include <QtConcurrent>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <chrono>
#include <functional>
#include <pthread.h>
#include <thread>
#include <vector>

namespace {

// 出力用の QTextStream。Qt 5 の QTextStream は const char * を Latin-1 として読むため、
// UTF-8 の日本語が文字化けする。const char * だけ UTF-8 として渡すように包む(Qt 6 では同じ動作)。
class Out : public QTextStream
{
public:
    explicit Out(FILE *f) : QTextStream(f) {}
    template <typename T> Out &operator<<(const T &v) { static_cast<QTextStream &>(*this) << v; return *this; }
    Out &operator<<(const char *s) { static_cast<QTextStream &>(*this) << QString::fromUtf8(s); return *this; }
};

std::atomic<int> g_destroyed{0};
std::atomic<int> g_warnings{0};
std::atomic<int> g_failures{0};           // 期待と違った項目の数
QtMessageHandler g_prevHandler = nullptr;
QTextStream *g_out = nullptr;             // 標準出力の QTextStream(標準エラーへの記録の前に flush する)
const std::thread::id g_mainId = std::this_thread::get_id();   // 大域の初期化は main スレッドで行われる

// QTextStream は main スレッドだけが触る。他のスレッド(プールの期限切れのスレッドなど)からは flush しない
void flushOut()
{
    if (g_out && std::this_thread::get_id() == g_mainId)
        g_out->flush();
}

void handler(QtMsgType type, const QMessageLogContext &ctx, const QString &msg)
{
    if (type == QtWarningMsg && msg.contains("QThreadStorage"))
        ++g_warnings;
    flushOut();                            // 出力の順序を時系列に近づける
    if (g_prevHandler)
        g_prevHandler(type, ctx, msg);
}

// 標準エラーへの記録。標準出力側の QTextStream に溜まった分を先に出して、出力の順序を時系列に近づける
void logErr(const char *fmt, ...)
{
    flushOut();
    va_list ap;
    va_start(ap, fmt);
    std::vfprintf(stderr, fmt, ap);
    va_end(ap);
    std::fflush(stderr);
}

unsigned tidNumber(std::thread::id id)    // 表示用の短い番号
{
    return static_cast<unsigned>(std::hash<std::thread::id>{}(id) % 100000);
}

// 破棄の回数と、破棄がどのスレッドで起きたかを記録する
struct Tracker
{
    explicit Tracker(const char *l) : label(l), creator(std::this_thread::get_id()) {}
    ~Tracker()
    {
        ++g_destroyed;
        logErr("  [~Tracker %s: %s thread]\n", label,
               creator == std::this_thread::get_id() ? "creating" : "another");
    }
    const char *label;
    std::thread::id creator;
};

QThreadStorage<Tracker *> storage;

struct TlsTracker
{
    ~TlsTracker() { ++g_destroyed; logErr("  [~TlsTracker]\n"); }
    int touch() { return 1; }
};

// スレッドの中で取得した値(スレッドの中で書き、join や QSemaphore の後に読む)
struct Probe
{
    bool hadBefore = false;               // setLocalData 前の hasLocalData()
    bool hasAfter = false;                // 設定(または既存データの確認)後の hasLocalData()
    bool dataOk = false;                  // localData() で期待したデータが取れたか
    const char *seenLabel = "";           // 取れたデータの label
    std::thread::id tid;
};

// 各スレッドの中で呼ぶ。
// 既にデータがあれば(前の仕事の残り)設定せず、そのデータを読む。なければ新しく設定して読み直す。
Probe probe(const char *label)
{
    Probe p;
    p.tid = std::this_thread::get_id();
    p.hadBefore = storage.hasLocalData();
    Tracker *mine = nullptr;
    if (!p.hadBefore) {
        mine = new Tracker(label);
        storage.setLocalData(mine);
    }
    p.hasAfter = storage.hasLocalData();                       // 実際の値を取る(固定値にしない)
    Tracker *got = p.hasAfter ? storage.localData() : nullptr;
    p.seenLabel = got ? got->label : "(null)";
    // 新しく設定した場合は、同じポインタと label が返ること。既存データの場合は null でないこと
    p.dataOk = got && (mine ? (got == mine && std::strcmp(got->label, label) == 0) : true);
    return p;
}

void check(Out &out, bool ok, const char *what)
{
    if (!ok) {
        ++g_failures;
        out << "  CHECK FAILED: " << what << "\n";
    }
}

// expectHadBefore: setLocalData の前にデータが見えるはずか
void report(Out &out, const char *kind, const Probe &p, bool expectHadBefore)
{
    out << kind << ": [in-thread] hadBefore=" << p.hadBefore << " hasLocalData(after set)=" << p.hasAfter
        << " localData-ok=" << p.dataOk << " seen=" << p.seenLabel << " tid=" << tidNumber(p.tid)
        << " | [outside] warnings=" << g_warnings.load() << " destroyed=" << g_destroyed.load() << "\n";
    out.flush();
    check(out, p.hadBefore == expectHadBefore, "hadBefore");
    check(out, p.hasAfter, "hasLocalData(after set)");
    check(out, p.dataOk, "localData()");
}

void *pthreadMain(void *arg)
{
    *static_cast<Probe *>(arg) = probe("pthread");
    return nullptr;
}

void runKinds(Out &out)
{
    // main スレッド
    {
        g_warnings = 0;
        const Probe p = probe("main");
        report(out, "main (QCoreApplication のスレッド)", p, false);
    }
    // QThread
    {
        g_warnings = 0; g_destroyed = 0;
        Probe p;
        QThread *t = QThread::create([&] { p = probe("QThread"); });
        check(out, t != nullptr, "QThread::create");
        t->start();
        const bool finished = t->wait(10000);
        check(out, finished, "QThread::wait");
        report(out, "QThread (wait 後)", p, false);
        check(out, g_destroyed == 1, "QThread: wait 後に破棄済み");
        delete t;
    }
    // std::thread
    {
        g_warnings = 0; g_destroyed = 0;
        Probe p;
        std::thread t([&] { p = probe("std::thread"); });
        t.join();
        report(out, "std::thread (join 後)", p, false);
        check(out, g_destroyed == 1, "std::thread: join 後に破棄済み");
    }
    // pthread を直接。pthread_create / pthread_join の戻り値を確認する
    {
        g_warnings = 0; g_destroyed = 0;
        Probe p;
        pthread_t th;
        const int rc = pthread_create(&th, nullptr, pthreadMain, &p);
        if (rc != 0) {
            out << "pthread_create failed: " << std::strerror(rc) << "\n";
            ++g_failures;
        } else {
            const int jrc = pthread_join(th, nullptr);
            if (jrc != 0) {
                out << "pthread_join failed: " << std::strerror(jrc) << "\n";
                ++g_failures;
            }
            report(out, "pthread_create (join 後)", p, false);
            check(out, g_destroyed == 1, "pthread: join 後に破棄済み");
        }
    }
    // thread_local(比較用)
    {
        g_destroyed = 0;
        std::thread t([] { static thread_local TlsTracker tl; tl.touch(); });
        t.join();
        out << "thread_local in std::thread (join 後): destroyed=" << g_destroyed.load() << "\n";
        check(out, g_destroyed == 1, "thread_local: join 後に破棄済み");
    }
    // QThreadPool(有効期限を短くしたプール)。スレッドは再利用される。
    // waitForDone() は(Qt 6.8.3 のソースでは)プールのスレッドを終了させるので、ここでは使わず QSemaphore で完了を待つ。
    // タスクの中で観測した値([in-thread])と、タスクが終わった後に外側から見た値([outside])を分けて出す
    {
        g_warnings = 0; g_destroyed = 0;
        QThreadPool pool;
        pool.setMaxThreadCount(1);
        pool.setExpiryTimeout(100);                       // ms。新しく作られるスレッドに効く
        Probe p1, p2;
        QSemaphore done;
        pool.start(QRunnable::create([&] { p1 = probe("pool-task1"); done.release(); }));
        done.acquire();
        QThread::msleep(20);
        report(out, "QThreadPool task1 完了直後(スレッドは待機中。データは残っている)", p1, false);
        check(out, g_destroyed == 0, "task1 完了直後はまだ破棄されない");
        pool.start(QRunnable::create([&] { p2 = probe("pool-task2"); done.release(); }));
        done.acquire();
        const bool same = p1.tid == p2.tid;
        report(out, "QThreadPool task2(task1 と同じスレッドを再利用)", p2, same);
        out << "  task2 は task1 と同じスレッド: " << same << "(task2 が見たデータの label=" << p2.seenLabel << ")\n";
        check(out, same, "task2 が task1 と同じスレッドで動いた");
        QThread::msleep(600);                             // 有効期限(100ms)を過ぎるまで待つ
        out << "QThreadPool 600ms 待った後(スレッドが期限切れで終了): [outside] destroyed=" << g_destroyed.load() << "\n";
        check(out, g_destroyed == 1, "期限切れでスレッドが終わり、データが 1 回破棄された");
    }
    // QThreadPool(既定の有効期限 30 秒)。プールの破棄でスレッドが終わるまでデータは残る
    {
        g_warnings = 0; g_destroyed = 0;
        auto *pool = new QThreadPool;
        pool->setMaxThreadCount(1);
        Probe p;
        QSemaphore done;
        pool->start(QRunnable::create([&] { p = probe("pool-default"); done.release(); }));
        done.acquire();
        QThread::msleep(20);
        report(out, "QThreadPool 既定の有効期限 完了直後", p, false);
        check(out, g_destroyed == 0, "既定の有効期限: 完了直後は残っている");
        delete pool;
        out << "QThreadPool 既定の有効期限 プール破棄後: [outside] destroyed=" << g_destroyed.load() << "\n";
        check(out, g_destroyed == 1, "プール破棄後に破棄済み");
    }
    // waitForDone() を呼んだ場合
    {
        g_warnings = 0; g_destroyed = 0;
        QThreadPool pool;
        pool.setMaxThreadCount(1);
        Probe p;
        pool.start(QRunnable::create([&] { p = probe("pool-waitForDone"); }));
        pool.waitForDone();
        report(out, "QThreadPool waitForDone() 後", p, false);
    }
    // QtConcurrent::run(グローバルスレッドプール)。
    // 完了は QSemaphore で待つ。QFuture::waitForFinished() を先に呼ぶと、まだ始まっていないタスクが
    // 呼び出し側(main)のスレッドで実行されることがある(下の steal の確認を参照)
    const std::thread::id mainTid = std::this_thread::get_id();
    {
        g_warnings = 0; g_destroyed = 0;
        Probe p1, p2;
        QSemaphore done;
        auto f1 = QtConcurrent::run([&] { p1 = probe("concurrent1"); done.release(); });
        done.acquire();
        f1.waitForFinished();
        report(out, "QtConcurrent::run 1 回目", p1, false);
        check(out, p1.tid != mainTid, "1 回目はプールのスレッドで動いた");
        auto f2 = QtConcurrent::run([&] { p2 = probe("concurrent2"); done.release(); });
        done.acquire();
        f2.waitForFinished();
        const bool same = p1.tid == p2.tid;               // グローバルプールは複数スレッドを持てるので、同じとは限らない
        report(out, "QtConcurrent::run 2 回目", p2, same);
        out << "  2 回目は 1 回目と同じスレッド: " << same << "(見えたデータの label=" << p2.seenLabel << ")。main で実行: "
            << (p2.tid == mainTid) << "\n";
    }
    {
        Probe p;
        QtConcurrent::run([&] { p = probe("concurrent-steal"); }).waitForFinished();   // すぐ待つ
        out << "QtConcurrent::run(...).waitForFinished() をすぐ呼んだ場合: タスクが main スレッドで実行された=" << (p.tid == mainTid)
            << " hadBefore=" << p.hadBefore << " seen=" << p.seenLabel
            << "(情報。実行ごとに変わりうる。main で動いた場合、見えたデータは main 自身のもの)\n";
        out.flush();
    }
}

// ---- separation / not-protection -------------------------------------------------------------

struct Counter { long value = 0; };
QThreadStorage<Counter *> counters;

void runSeparation(Out &out)
{
    constexpr int kThreads = 4;
    constexpr int kIterations = 500000;
    std::atomic<long> sum{0};
    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([&] {
            counters.setLocalData(new Counter);          // スレッドごとに別のオブジェクト
            for (int i = 0; i < kIterations; ++i)
                ++counters.localData()->value;           // ロックなし。他のスレッドとは共有しない
            sum += counters.localData()->value;
        });
    }
    for (auto &th : threads)
        th.join();
    out << "separation: expected=" << long(kThreads) * kIterations << " sum of per-thread counters=" << sum.load() << "\n";
}

// 所有権の整理(Holder 自体と、Holder が指す共有データは別):
//   - QThreadStorage<Holder *> が所有して delete するのは、setLocalData に渡した Holder だけ。
//   - Holder::target が指す先は QThreadStorage の所有物ではない。delete もされないし、守られもしない。
//   - 4 つのスレッドが別々の Holder を持っていても、target は全部同じ変数を指す。
//     だから、target を通した更新は競合する(入れ物がスレッドごとでも、中身が共有なら守られない)。
std::atomic<int> g_holderDestroyed{0};
struct Holder
{
    explicit Holder(int *t) : target(t) {}
    ~Holder() { ++g_holderDestroyed; }                   // target は delete しない(所有していない)
    int *target;
};
QThreadStorage<Holder *> holders;

__attribute__((noinline)) void unsafeIncrement(int *p)
{
    int v = *p;
    asm volatile("" ::: "memory");
    *p = v + 1;
}

void runNotProtection(Out &out)
{
    constexpr int kThreads = 4;
    constexpr int kIterations = 200000;
    int shared = 0;                                       // 全スレッドが指す共有データ(main のスタック変数。所有者は main)
    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([&] {
            holders.setLocalData(new Holder(&shared));   // Holder はスレッドごと(所有は QThreadStorage)。指す先は 1 つ
            for (int i = 0; i < kIterations; ++i)
                unsafeIncrement(holders.localData()->target);
        });
    }
    for (auto &th : threads)
        th.join();
    out << "not-protection: expected=" << kThreads * kIterations << " actual=" << shared << "\n";
    out << "  Holder destroyed=" << g_holderDestroyed.load()
        << "(スレッドの終了時に QThreadStorage が delete した)。shared はまだ有効で、読むと " << shared
        << "(delete されていない。所有者は main)\n";
}

// ---- ownership -------------------------------------------------------------------------------

struct Owned
{
    explicit Owned(const char *l) : label(l) {}
    ~Owned() { ++g_destroyed; logErr("  [~Owned %s]\n", label); }
    const char *label;
};
QThreadStorage<Owned *> ownedStorage;

void runOwnership(Out &out)
{
    g_destroyed = 0;
    std::thread t([&] {
        ownedStorage.setLocalData(new Owned("A"));
        out << "set A: destroyed=" << g_destroyed.load() << " hasLocalData=" << ownedStorage.hasLocalData() << "\n";
        ownedStorage.setLocalData(new Owned("B"));       // A は、この呼び出しの中で delete される
        out << "set B (A を上書き): destroyed=" << g_destroyed.load() << "(A が即座に破棄された)\n";
        check(out, g_destroyed == 1, "上書きで前のデータが破棄された");
        ownedStorage.setLocalData(nullptr);              // B も delete される。保持するデータはなくなる
        out << "set nullptr: destroyed=" << g_destroyed.load() << " hasLocalData=" << ownedStorage.hasLocalData() << "\n";
        check(out, g_destroyed == 2 && !ownedStorage.hasLocalData(), "nullptr の設定で B が破棄され、hasLocalData が false");
        ownedStorage.setLocalData(new Owned("C"));       // C はスレッドの終了時に delete される
        out << "set C (thread 終了前): destroyed=" << g_destroyed.load() << "\n";
        out.flush();
    });
    t.join();
    out << "after join: destroyed=" << g_destroyed.load() << "(C がスレッドの終了時に破棄された)\n";
    check(out, g_destroyed == 3, "スレッドの終了時に C が破棄された");
    out << "ポインタを自分で delete してから setLocalData / スレッド終了を迎えると二重解放になる(実行していない)\n";
}

// ---- storage-outlived / storage-id-reuse -----------------------------------------------------

// QThreadStorage を、それを使うスレッドより先に破棄する。
// 公式ドキュメント: デストラクタはスレッドごとのデータを delete しない(漏れる)。
// Qt 6.8.3 のソースでは、スレッド終了時に destructor が登録されていない id に出会うと警告を出して読み飛ばす。
void runStorageOutlived(Out &out)
{
    g_destroyed = 0; g_warnings = 0;
    auto *s = new QThreadStorage<Tracker *>;
    std::atomic<int> step{0};                             // 1: データを設定した 2: main が s を破棄した
    Tracker *leaked = nullptr;
    std::thread t([&] {
        leaked = new Tracker("outlived");
        s->setLocalData(leaked);
        step = 1;
        while (step < 2)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
    });
    while (step < 1)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    delete s;                                             // スレッドが生きているうちに QThreadStorage を破棄する
    out << "QThreadStorage を破棄(スレッドは生存中): destroyed=" << g_destroyed.load() << "(データは破棄されない)\n";
    step = 2;
    t.join();
    out << "スレッド終了後: destroyed=" << g_destroyed.load() << " warnings=" << g_warnings.load()
        << "(データは delete されず漏れる)\n";
    check(out, g_destroyed == 0, "破棄済みの QThreadStorage のデータは delete されない");
    if (g_destroyed == 0) {
        delete leaked;                                    // 所有者がいないので、確認の後に自分で解放する
        out << "自分で delete した後: destroyed=" << g_destroyed.load() << "\n";
    }
}

// id の再利用の確認。s を破棄した直後に作った fresh が同じ id を取ると、
// 破棄済みの s が残したデータが fresh から見える(同じ型なので、ここでは害がない)。
// スレッドの終了時に、そのデータを delete するのは、再利用された id に登録されている delete 用の関数である
// (QThreadStorage のデストラクタが delete するのではない)。
// 型の違う QThreadStorage が同じ id を取ると、型の違うオブジェクトとして読むことになり危険なので、その実験はしていない。
void runStorageIdReuse(Out &out)
{
    g_destroyed = 0; g_warnings = 0;
    auto *s = new QThreadStorage<Tracker *>;
    std::atomic<QThreadStorage<Tracker *> *> freshPtr{nullptr};
    std::atomic<int> step{0};                             // 1: データを設定 2: s を破棄して fresh を作った 3: スレッドが確認した
    bool seen = false;
    const char *seenLabel = "(none)";
    std::thread t([&] {
        s->setLocalData(new Tracker("stale-data"));
        step = 1;
        while (step < 2)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        QThreadStorage<Tracker *> *f = freshPtr.load();
        seen = f->hasLocalData();                         // fresh から、このスレッドの古いデータが見えるか
        if (seen)
            seenLabel = f->localData()->label;
        step = 3;
    });
    while (step < 1)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    delete s;
    auto *fresh = new QThreadStorage<Tracker *>;          // 空いた id を使う
    freshPtr = fresh;
    step = 2;
    t.join();
    out << "storage-id-reuse: fresh.hasLocalData()=" << seen << " seen=" << seenLabel
        << "(fresh は何も設定していない)\n";
    out << "スレッド終了後: destroyed=" << g_destroyed.load() << " warnings=" << g_warnings.load()
        << "(delete したのは fresh ではない。終了時の処理が、再利用された id に登録されている delete 用の関数を呼んだ。"
           "QThreadStorage のデストラクタが delete したわけではない)\n";
    delete fresh;
}

// ---- exit-access -----------------------------------------------------------------------------

// スレッド終了時のデータの破棄中(デストラクタの中)で、同じ QThreadStorage を触る。
std::atomic<int> g_exitHas{-1};
std::atomic<int> g_reDestroyed{0};
struct Reenter;
QThreadStorage<Reenter *> exitStorage;
Reenter *g_reLeaf = nullptr;
struct Reenter
{
    explicit Reenter(bool a) : again(a) {}
    ~Reenter()
    {
        ++g_reDestroyed;
        if (!again)
            return;
        g_exitHas = exitStorage.hasLocalData();           // 破棄の最中に同じ storage を読む
        g_reLeaf = new Reenter(false);
        exitStorage.setLocalData(g_reLeaf);               // 破棄の最中に同じ storage へ設定しなおす
    }
    bool again;
};

void runExitAccess(Out &out)
{
    for (int kind = 0; kind < 2; ++kind) {                // 0: std::thread 1: QThread
        g_exitHas = -1; g_reDestroyed = 0; g_reLeaf = nullptr;
        const char *name = kind == 0 ? "std::thread" : "QThread";
        auto body = [&] { exitStorage.setLocalData(new Reenter(true)); };
        if (kind == 0) {
            std::thread t(body);
            t.join();
        } else {
            QThread *qt = QThread::create(body);
            qt->start();
            qt->wait(10000);
            delete qt;
        }
        out << "exit-access(" << name << "): destructor の中の hasLocalData()=" << g_exitHas.load()
            << " / 破棄中に設定した新しいデータ: 破棄された回数 total=" << g_reDestroyed.load()
            << "(1 なら元のデータだけで、新しいデータは漏れた)\n";
        if (g_reLeaf && g_reDestroyed == 1) {
            delete g_reLeaf;                              // 漏れたものを自分で片付ける(破棄されていないと確認した場合だけ)
            out << "  自分で delete した後: total=" << g_reDestroyed.load() << "\n";
        }
    }
}

// ---- main-exit -------------------------------------------------------------------------------

QThreadStorage<Tracker *> g_mainStorage;                  // 大域(QCoreApplication より後に破棄される)

void atexitMarker() { logErr("  [atexit: process is exiting, destroyed=%d]\n", g_destroyed.load()); }

// Qt 5 の QTextStream は、既定でロケールの文字コードを使う(C ロケールでは日本語が文字化けする)。Qt 6 は UTF-8
void setUtf8(Out &out)
{
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    out.setCodec("UTF-8");
#else
    (void)out;
#endif
}

} // namespace

// スレッドプールでは、1 つのスレッドが複数のタスクを順に実行する。
// thread_local も QThreadStorage も、タスクの終了では破棄されず、次のタスクにデータが見える。
// QSemaphore で完了を待つ(waitForDone() はスレッドを終了させ、QtConcurrent の waitForFinished() は
// 未開始のタスクを呼び出し側のスレッドで実行しうるので、どちらも使わない)。
thread_local int t_taskCounter = 0;

int runPoolReuse(Out &out)
{
    g_destroyed = 0;
    QThreadPool pool;
    pool.setMaxThreadCount(1);                            // 同じスレッドが再利用される条件にする
    pool.setExpiryTimeout(60000);                         // テスト中にスレッドが終了しないようにする
    struct Seen
    {
        std::thread::id tid;
        int tlBefore = -1;                                // タスク開始時の thread_local の値
        bool tssBefore = false;                           // タスク開始時の hasLocalData()
    };
    Seen s[2];
    QSemaphore done;
    for (int i = 0; i < 2; ++i) {
        pool.start(QRunnable::create([&, i] {
            s[i].tid = std::this_thread::get_id();
            s[i].tlBefore = t_taskCounter;
            s[i].tssBefore = storage.hasLocalData();
            ++t_taskCounter;
            if (!storage.hasLocalData())
                storage.setLocalData(new Tracker("pool-reuse"));
            done.release();
        }));
        done.acquire();
    }
    out << "pool-reuse: task1 thread_local=" << s[0].tlBefore << " hasLocalData=" << s[0].tssBefore
        << " / task2 thread_local=" << s[1].tlBefore << " hasLocalData=" << s[1].tssBefore
        << " / 同じスレッド=" << (s[0].tid == s[1].tid) << " / [outside] destroyed=" << g_destroyed.load() << "\n";
    check(out, s[0].tid == s[1].tid, "2 つのタスクが同じスレッドで動いた");
    check(out, s[0].tlBefore == 0 && s[1].tlBefore == 1, "thread_local の値が task2 に残っている");
    check(out, !s[0].tssBefore && s[1].tssBefore, "QThreadStorage のデータが task2 に残っている");
    check(out, g_destroyed == 0, "タスクが終わってもデータは破棄されない");
    return 0;
}

int main(int argc, char *argv[])
{
    const QString mode = argc > 1 ? QString::fromLocal8Bit(argv[1]) : QString("kinds");
    std::atexit(atexitMarker);
    if (mode == "main-exit" || mode == "main-exit-local") {
        // QCoreApplication を内側のスコープで作り、スコープを抜けたとき(破棄の直後)の destroyed を出力する
        {
        QCoreApplication app(argc, argv);
        g_prevHandler = qInstallMessageHandler(handler);
        Out out(stdout);
        setUtf8(out);
        g_out = &out;
        struct ResetOut { ~ResetOut() { g_out = nullptr; } } resetOut;   // out より先に破棄され、g_out を無効にする
        out << "Qt " << qVersion() << " mode=" << mode << "\n";
        if (mode == "main-exit") {
            g_mainStorage.setLocalData(new Tracker("main-exit(global storage)"));
        } else {
            // app より後に作るので、app より先に破棄される(スコープを抜けるとき)
            auto *local = new QThreadStorage<Tracker *>;
            local->setLocalData(new Tracker("main-exit-local(storage destroyed first)"));
            delete local;                                 // データは delete されない
            out << "QThreadStorage を破棄した直後: destroyed=" << g_destroyed.load() << "\n";
        }
        out << "main() が戻る直前: destroyed=" << g_destroyed.load() << " warnings=" << g_warnings.load() << "\n";
        out.flush();
        }                                                 // ここで app が破棄され、main スレッドのデータが処理される
        logErr("  [QCoreApplication 破棄の直後: destroyed=%d]\n", g_destroyed.load());
        return 0;
    }

    QCoreApplication app(argc, argv);
    g_prevHandler = qInstallMessageHandler(handler);
    Out out(stdout);
    setUtf8(out);
    g_out = &out;
    out << "Qt " << qVersion() << " mode=" << mode << "\n";
    if (mode == "kinds")
        runKinds(out);
    else if (mode == "separation")
        runSeparation(out);
    else if (mode == "not-protection")
        runNotProtection(out);
    else if (mode == "ownership")
        runOwnership(out);
    else if (mode == "storage-outlived")
        runStorageOutlived(out);
    else if (mode == "storage-id-reuse")
        runStorageIdReuse(out);
    else if (mode == "exit-access")
        runExitAccess(out);
    else if (mode == "pool-reuse")
        runPoolReuse(out);
    else
        return 2;
    out.flush();
    g_out = nullptr;
    if (g_failures != 0) {
        out << "CHECK FAILURES: " << g_failures.load() << "\n";
        out.flush();
        return 1;
    }
    return 0;
}
