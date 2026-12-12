// タイムアウト付きのロックと、QSemaphoreReleaser、QWaitCondition の使い方の確認。モードを第 1 引数で選ぶ。
//
//   deadlock             : 2 つのスレッドが 2 つの QMutex を逆順に取る(期限なし)。
//                          【意図的にデッドロックして止まる(目的: 止まることの確認)。危険性: プロセスが戻らない。
//                           必ず外部の timeout(例: timeout -k 2 3 ./timeout_demo deadlock)で止める】
//   trylock              : 同じ状況を tryLock(QDeadlineTimer) で。毎回新しい QDeadlineTimer を作り、回数の上限もない簡単な版
//                          (期限がない再試行になるので、実用には trylock-deadline を使う)
//   trylock-deadline     : 処理全体で共通の QDeadlineTimer を使い、期限に達したら取得済みのロックを解放して失敗を返す
//                          (最初のロックの取得も期限付き。無期限に待つ箇所はない。厳密な上限は保証しない)
//   trylock-livelock-risk: 解放して再試行しても、互いに同じ間隔で譲り合うとぶつかり続けうることの確認
//                          (結果は実行ごとに変わる。ライブロック/飢餓の確認であって、デッドロックの検出ではない)
//   slow-holder          : デッドロックではないが、保持者が遅いと tryLock も false になる
//   ordered-scoped       : std::scoped_lock(a, b) の検証。ordered はこの別名(旧名)。
//                          scoped_lock は取得順を固定する仕組みではなく、規格が方法を指定しないデッドロック回避の取得を行う
//   ordered-explicit     : ロックの取得順序を明示的に統一する(アドレスの小さい方から)
//   semaphore            : QSemaphoreReleaser と tryAcquire(QDeadlineTimer)
//   wait-timeout         : QWaitCondition::wait(QMutex*, QDeadlineTimer) の戻り値と、戻った後に mutex が再取得されていること
//                          (別のスレッドから tryLock して確かめる)
//   wait-deadline        : while と共通の期限で待つ小さな例(QWaitCondition と std::condition_variable_any)
//   wait-if              : wait を if で囲むと、複数の消費者が空のキューを読む
//   wait-while           : while で囲んだ場合
//
// 前提: GCC(g++)と Linux で確認したコード(CMakeLists.txt の警告オプションも GCC 向け)。
// 引数なしで起動すると、何も実行せず使い方を出して終わる(止まるモードを誤って動かさないため)。
// どのモードも、外部の timeout 付きで実行すること(run_all.sh がそうしている)。終了コード 124 は timeout による停止。
#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QElapsedTimer>
#include <QMutex>
#include <QMutexLocker>
#include <QQueue>
#include <QSemaphore>
#include <QTextStream>
#include <QThread>
#include <QWaitCondition>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

namespace {

QTextStream out(stdout);

void deadlock()
{
    QMutex a, b;
    std::thread t1([&] { a.lock(); std::this_thread::sleep_for(200ms); b.lock(); b.unlock(); a.unlock(); });
    std::thread t2([&] { b.lock(); std::this_thread::sleep_for(200ms); a.lock(); a.unlock(); b.unlock(); });
    out << "waiting for threads (they will deadlock)...\n";
    out.flush();
    t1.join();
    t2.join();
    out << "unexpectedly finished\n";
}

// 注意: tryLock の失敗だけでデッドロックとは判定できない。保持者が遅いだけかもしれない(slow-holder)。
// また、解放して再試行する方法も、互いに同じ間隔で譲り合えばぶつかり続けうる(ライブロック)し、
// 取れないスレッドが出続けることもある(飢餓)。期限を付けるのは「止まらないようにする」ためで、「進むことの保証」ではない。
const char *const kTryLockNote =
    "note: tryLock が false でも、デッドロックとは限らない(保持者が遅いだけかもしれない)。"
    "解放して再試行しても、ライブロックや飢餓はありうる。\n";

// 期限付きで 2 つ目を取り、取れなければ 1 つ目も手放して少し待ち、やり直す(簡単な版)。
// 限界: 再試行のたびに新しい QDeadlineTimer(50ms)を作るので、処理全体の期限はなく、回数の上限もない。
//       1 つ目の lock() は期限なし。衝突し続ければ終わらない(ここでは退避の長さを変えて避けている)。
//       期限を処理全体で共通にした版は trylock-deadline(lockBoth)を見る。
int trylock()
{
    QMutex a, b;
    std::atomic<int> retries{0};
    auto worker = [&](QMutex &first, QMutex &second, int backoffMs) {
        for (;;) {
            first.lock();
            std::this_thread::sleep_for(100ms);       // 逆順に取り合う状況を作る
            if (second.tryLock(QDeadlineTimer(50ms))) {
                second.unlock();
                first.unlock();
                return;
            }
            ++retries;
            first.unlock();                            // 手放してやり直す
            std::this_thread::sleep_for(std::chrono::milliseconds(backoffMs));
        }
    };
    std::thread t1(worker, std::ref(a), std::ref(b), 30);
    std::thread t2(worker, std::ref(b), std::ref(a), 70);   // 退避の長さを変えて衝突し続けないようにする
    t1.join();
    t2.join();
    out << "trylock: both finished, retries=" << retries.load() << "\n";
    out << kTryLockNote;
    return 0;
}

int slowHolder()
{
    QMutex m;
    std::thread holder([&] { QMutexLocker l(&m); std::this_thread::sleep_for(300ms); });   // 遅いだけ
    std::this_thread::sleep_for(50ms);
    const bool got = m.tryLock(QDeadlineTimer(100ms));
    out << "slow-holder: tryLock(100ms) = " << (got ? "true" : "false")
        << " (デッドロックではない。保持者が 300ms 持っているだけ)\n";
    if (got)
        m.unlock();
    holder.join();
    return 0;
}

using std::chrono::milliseconds;
using std::chrono::nanoseconds;

// 処理全体で共通の期限(deadline)内に、first と second の両方を取る。取れなければ、取得済みのロックを解放して false を返す。
//   - 1 つ目の取得も期限付き。無期限に待つ呼び出しはない(deadline が無期限なら、受け付けず false)。
//   - 2 つ目は短い区切り(slice)で試す。失敗したら 1 つ目を解放し、退避(backoff)してからやり直す。
//     区切りと退避は、どちらも期限の残りを超えない。処理全体の期限(deadline)は 1 つのオブジェクトを使い続け、
//     再試行のたびに作り直さない(2 つ目の区間用の QDeadlineTimer は毎回作るが、必ず残り時間で頭打ちにする)。
//   - 厳密な上限は保証しない。tryLock やスリープがスケジューラの都合で期限を少し超えて戻ることがあるので、
//     呼び出し側の返りは「期限の少し後」までありうる(出力の elapsed で確認できる)。
//   - 成功したら両方のロックを持った状態で戻る(呼び出し側が unlock する)。失敗なら、どちらも持たずに戻る。
//   - holdFirst はデモ用: 1 つ目を取った後に置く間(逆順の取り合いを起こしやすくする)
bool lockBoth(QMutex &first, QMutex &second, const QDeadlineTimer &deadline, milliseconds slice, milliseconds backoff,
              milliseconds holdFirst, int &attempts)
{
    if (deadline.isForever())
        return false;
    for (;;) {
        ++attempts;
        if (!first.tryLock(deadline))                    // 1 つ目も期限付き
            return false;
        std::this_thread::sleep_for(holdFirst);
        const nanoseconds sliceLeft = std::min<nanoseconds>(deadline.remainingTimeAsDuration(), slice);
        if (second.tryLock(QDeadlineTimer(sliceLeft, Qt::PreciseTimer)))
            return true;
        first.unlock();                                  // 取得済みのロックを放す
        if (deadline.hasExpired())
            return false;
        std::this_thread::sleep_for(std::min<nanoseconds>(deadline.remainingTimeAsDuration(), backoff));
        if (deadline.hasExpired())
            return false;
    }
}

struct LockOutcome
{
    bool ok = false;
    int attempts = 0;
    qint64 elapsedMs = 0;
};

LockOutcome runLockBoth(QMutex &first, QMutex &second, milliseconds total, milliseconds slice, milliseconds backoff,
                        milliseconds holdFirst, std::atomic<bool> *go = nullptr)
{
    while (go && !go->load())
        std::this_thread::yield();
    QElapsedTimer timer;
    timer.start();
    const QDeadlineTimer deadline(total, Qt::PreciseTimer);   // 処理全体で 1 つ
    LockOutcome r;
    r.ok = lockBoth(first, second, deadline, slice, backoff, holdFirst, r.attempts);
    r.elapsedMs = timer.elapsed();
    if (r.ok) {
        second.unlock();
        first.unlock();
    }
    return r;
}

int trylockDeadline()
{
    int failures = 0;
    const auto report = [&](const char *label, const LockOutcome &r, qint64 totalMs) {
        out << "  " << label << ": " << (r.ok ? "ok" : "failed") << " attempts=" << r.attempts << " elapsed=" << r.elapsedMs
            << " ms (期限 " << totalMs << " ms)\n";
    };
    // 1) 逆順に取り合う 2 スレッド。退避の長さを変えて、ぶつかり続けないようにする
    {
        QMutex a, b;
        LockOutcome r1, r2;
        std::thread t1([&] { r1 = runLockBoth(a, b, milliseconds(1000), milliseconds(50), milliseconds(30), milliseconds(100)); });
        std::thread t2([&] { r2 = runLockBoth(b, a, milliseconds(1000), milliseconds(50), milliseconds(70), milliseconds(100)); });
        t1.join();
        t2.join();
        out << "[1] 逆順の 2 スレッド(共通の期限 1000 ms)\n";
        report("thread 1 (a -> b)", r1, 1000);
        report("thread 2 (b -> a)", r2, 1000);
        out << "  両方成功か(成功は保証されない。この実行の結果): " << (r1.ok && r2.ok) << "\n";
    }
    // 2) 1 つ目を別のスレッドが 600 ms 持っている。期限 200 ms で、1 つ目の取得が期限切れになる
    {
        QMutex a, b;
        std::atomic<bool> held{false};
        std::thread holder([&] { QMutexLocker l(&a); held = true; std::this_thread::sleep_for(milliseconds(600)); });
        while (!held)
            std::this_thread::yield();
        int attempts = 0;
        QElapsedTimer timer;
        timer.start();
        const bool ok = lockBoth(a, b, QDeadlineTimer(milliseconds(200), Qt::PreciseTimer), milliseconds(50), milliseconds(30),
                                 milliseconds(0), attempts);
        const qint64 e = timer.elapsed();
        const bool bFree = b.tryLock();
        if (bFree)
            b.unlock();
        out << "[2] 1 つ目(a)を別スレッドが 600 ms 保持、期限 200 ms: " << (ok ? "ok" : "failed") << " attempts=" << attempts
            << " elapsed=" << e << " ms, 失敗後に b を取れた(何も持ち越していない)=" << bFree << "\n";
        if (ok || !bFree)
            ++failures;
        if (ok) { b.unlock(); a.unlock(); }
        holder.join();
    }
    // 3) 2 つ目を別のスレッドが 600 ms 持っている。1 つ目を取っては放すのを期限まで繰り返し、失敗して戻る
    {
        QMutex a, b;
        std::atomic<bool> held{false};
        std::thread holder([&] { QMutexLocker l(&b); held = true; std::this_thread::sleep_for(milliseconds(600)); });
        while (!held)
            std::this_thread::yield();
        int attempts = 0;
        QElapsedTimer timer;
        timer.start();
        const bool ok = lockBoth(a, b, QDeadlineTimer(milliseconds(200), Qt::PreciseTimer), milliseconds(50), milliseconds(30),
                                 milliseconds(0), attempts);
        const qint64 e = timer.elapsed();
        const bool aFree = a.tryLock();                  // 失敗したなら、a は放されているはず
        if (aFree)
            a.unlock();
        out << "[3] 2 つ目(b)を別スレッドが 600 ms 保持、期限 200 ms: " << (ok ? "ok" : "failed") << " attempts=" << attempts
            << " elapsed=" << e << " ms, 失敗後に a を取れた(取得済みのロックを解放した)=" << aFree << "\n";
        if (ok || !aFree)
            ++failures;
        if (ok) { b.unlock(); a.unlock(); }
        holder.join();
    }
    out << "(elapsed が期限より少し大きくなることがある。厳密な上限は保証しない)\n";
    out << kTryLockNote;
    return failures ? 1 : 0;
}

// 解放して再試行しても、同じ間隔で譲り合うとぶつかり続けうる(ライブロックの危険)ことを、試行の回数で確かめる。
int trylockLivelockRisk()
{
    constexpr int kTrials = 10;
    const auto run = [&](const char *label, milliseconds backoff1, milliseconds backoff2) {
        int bothOk = 0, oneOk = 0, noneOk = 0;
        for (int i = 0; i < kTrials; ++i) {
            QMutex a, b;
            std::atomic<bool> go{false};
            LockOutcome r1, r2;
            std::thread t1([&] { r1 = runLockBoth(a, b, milliseconds(200), milliseconds(10), backoff1, milliseconds(20), &go); });
            std::thread t2([&] { r2 = runLockBoth(b, a, milliseconds(200), milliseconds(10), backoff2, milliseconds(20), &go); });
            go = true;
            t1.join();
            t2.join();
            const int n = int(r1.ok) + int(r2.ok);
            (n == 2 ? bothOk : n == 1 ? oneOk : noneOk)++;
        }
        out << label << ": " << kTrials << " 回中 両方成功=" << bothOk << " 片方だけ成功=" << oneOk << " 両方失敗=" << noneOk << "\n";
    };
    run("同じ間隔で譲り合う(退避 5 ms と 5 ms)", milliseconds(5), milliseconds(5));
    run("間隔を変える(退避 5 ms と 13 ms)", milliseconds(5), milliseconds(13));
    out << "(結果は実行ごとに変わる。期限を付けたので止まりはしないが、成功は保証されない。"
           "ぶつかり続ける例が出なかったことは、起きないことの証明ではない)\n";
    out << kTryLockNote;
    out.flush();
    return 0;
}

// std::scoped_lock(a, b) の検証。引数の順序が逆の 2 スレッドから呼んでも止まらないかを確かめる。
// scoped_lock は、取得の順序を固定する仕組みではない。規格は方法を指定せず、
// GCC 13 の libstdc++ のヘッダ(std::lock)では、1 つ取って残りを try_lock し、失敗したら放して順を回してやり直す方法になっている
// (この方法はヘッダで確認した。Qt や他の標準ライブラリで同じとは限らない)。
// counter は両方のロックの下で増やす。200000 になれば、相互排他も保たれている。
int orderedScoped()
{
    QMutex a, b;
    long counter = 0;
    std::atomic<int> done{0};
    std::thread t1([&] { for (int i = 0; i < 100000; ++i) { std::scoped_lock l(a, b); ++counter; } ++done; });
    std::thread t2([&] { for (int i = 0; i < 100000; ++i) { std::scoped_lock l(b, a); ++counter; } ++done; });   // 引数の順は逆
    t1.join();
    t2.join();
    out << "ordered-scoped: std::scoped_lock(a,b) と (b,a) を 10 万回ずつ。done=" << done.load() << " counter=" << counter
        << "(期待 200000)\n";
    out << "  これは std::scoped_lock の検証で、取得順序を統一する方法の検証ではない(ordered-explicit を参照)\n";
    return counter == 200000 && done == 2 ? 0 : 1;
}

// ロックの取得順序を、呼び出し側のコードで明示的に統一する。ここでは「アドレスの小さい方を先に取る」。
// 異なるオブジェクトを指すポインタの < の結果は規格上は不定なので、std::less を使う。
// 規則(アドレス順、階層番号など)を、2 つのロックを取るすべての箇所が守る必要がある。1 か所でも破れば順序は崩れる。
class OrderedPairLock
{
public:
    OrderedPairLock(QMutex &x, QMutex &y)
    {
        const bool xFirst = std::less<QMutex *>()(&x, &y);
        first_ = xFirst ? &x : &y;
        second_ = xFirst ? &y : &x;
        first_->lock();
        second_->lock();
    }
    ~OrderedPairLock()
    {
        second_->unlock();
        first_->unlock();
    }
    OrderedPairLock(const OrderedPairLock &) = delete;
    OrderedPairLock &operator=(const OrderedPairLock &) = delete;

private:
    QMutex *first_;
    QMutex *second_;
};

int orderedExplicit()
{
    QMutex a, b;
    long counter = 0;
    std::atomic<int> done{0};
    std::thread t1([&] { for (int i = 0; i < 100000; ++i) { OrderedPairLock l(a, b); ++counter; } ++done; });
    std::thread t2([&] { for (int i = 0; i < 100000; ++i) { OrderedPairLock l(b, a); ++counter; } ++done; });   // 引数の順は逆
    t1.join();
    t2.join();
    out << "ordered-explicit: アドレス順に統一して (a,b) と (b,a) を 10 万回ずつ。done=" << done.load() << " counter=" << counter
        << "(期待 200000)\n";
    return counter == 200000 && done == 2 ? 0 : 1;
}

void useSemaphore(QSemaphore &sem, int mode)
{
    sem.acquire();
    QSemaphoreReleaser releaser(sem);                  // 破棄時に release()。Qt 5.10 から
    if (mode == 1)
        return;                                        // 早期 return
    if (mode == 2)
        throw std::runtime_error("failed");            // 例外
}

int semaphore()
{
    QSemaphore sem(1);
    useSemaphore(sem, 0);
    out << "after normal path: available=" << sem.available() << "\n";
    useSemaphore(sem, 1);
    out << "after early return: available=" << sem.available() << "\n";
    try { useSemaphore(sem, 2); } catch (const std::exception &) {}
    out << "after exception: available=" << sem.available() << "\n";
    // 手動の acquire/release だと、早期 return で戻し忘れる
    sem.acquire();
    out << "manual acquire without release: available=" << sem.available() << "\n";
    const bool ok = sem.tryAcquire(1, QDeadlineTimer(100ms));
    out << "tryAcquire(1, QDeadlineTimer(100ms)) = " << (ok ? "true" : "false") << "\n";
    return 0;
}

// 別のスレッドから tryLock して、mutex を取れるかを調べる(取れたら、そのスレッドで放す)。
// QMutex を持っているかどうかは、持ち主ではないスレッドから確かめる。
bool otherThreadCanLock(QMutex &m)
{
    bool got = false;
    std::thread t([&] {
        got = m.tryLock();
        if (got)
            m.unlock();
    });
    t.join();
    return got;
}

int waitTimeout()
{
    QMutex m;
    QWaitCondition cond;
    m.lock();
    QElapsedTimer t;
    t.start();
    const bool woke = cond.wait(&m, QDeadlineTimer(200ms));
    const qint64 elapsed = t.elapsed();
    const bool lockedAfterWait = !otherThreadCanLock(m);   // wait から戻った後は、このスレッドが持っているはず
    m.unlock();
    const bool freeAfterUnlock = otherThreadCanLock(m);    // 比較用: 放した後は、別のスレッドが取れる
    out << "wait(QDeadlineTimer(200ms)) returned " << (woke ? "true" : "false") << " after " << elapsed
        << " ms; another thread could not lock after wait: " << lockedAfterWait
        << "; another thread could lock after unlock: " << freeAfterUnlock << "\n";
    return lockedAfterWait && freeAfterUnlock ? 0 : 1;
}

// 空のキューに 2 人の消費者が待ち、生産者が 1 件入れて wakeAll する
int waitDemo(bool useWhile)
{
    QMutex m;
    QWaitCondition cond;
    QQueue<int> queue;
    std::atomic<int> emptyReads{0};
    std::atomic<int> waiting{0};
    auto consumer = [&] {
        QMutexLocker l(&m);
        ++waiting;
        if (useWhile) {
            while (queue.isEmpty())
                cond.wait(&m);
        } else {
            if (queue.isEmpty())
                cond.wait(&m);
        }
        if (queue.isEmpty()) {
            ++emptyReads;                              // if 版では、ここで dequeue すると未定義動作
            return;
        }
        queue.dequeue();
    };
    std::thread c1(consumer), c2(consumer);
    while (waiting < 2)
        std::this_thread::sleep_for(1ms);
    std::this_thread::sleep_for(100ms);                // 2 人とも wait に入るのを待つ(時間頼み)
    {
        QMutexLocker l(&m);
        queue.enqueue(1);
        cond.wakeAll();
    }
    if (useWhile) {
        std::this_thread::sleep_for(200ms);
        QMutexLocker l(&m);                            // 2 人目はまだ待っている。もう 1 件入れて終わらせる
        queue.enqueue(2);
        cond.wakeAll();
    }
    c1.join();
    c2.join();
    out << (useWhile ? "wait-while" : "wait-if") << ": consumers that woke up and found the queue empty = "
        << emptyReads.load() << "\n";
    return 0;
}

// 共通の期限つきで、条件(キューが空でない)を待つ。QWaitCondition::wait(QMutex *, QDeadlineTimer) の false は
// 「期限切れ」の意味だけで、条件が成り立っているかは別に確かめる。呼び出しのたびに期限を作り直さず、1 つの期限を使い続ける。
// 戻ったときは、true でも false でもロックは再取得済み(QMutexLocker が解放する)。
bool popWithin(QMutex &m, QWaitCondition &cond, QQueue<int> &queue,
               const QDeadlineTimer &deadline, int &value)
{
    if (deadline.isForever())
        return false;                                    // 無期限は受け付けない
    QMutexLocker l(&m);
    while (queue.isEmpty()) {                            // if ではなく while
        if (!cond.wait(&m, deadline))                    // false: 期限切れ
            break;
    }
    if (queue.isEmpty())                                 // 期限切れ。break の後にもう一度条件を見る(直前に入った可能性)
        return false;
    value = queue.dequeue();
    return true;
}

// 同じことを C++ 標準の std::condition_variable_any で。述語つきの wait_until は、述語の結果を返す。
bool popWithinStd(QMutex &m, std::condition_variable_any &cv, QQueue<int> &queue,
                  std::chrono::steady_clock::time_point deadline, int &value)
{
    std::unique_lock<QMutex> lk(m);
    if (!cv.wait_until(lk, deadline, [&] { return !queue.isEmpty(); }))
        return false;                                    // 期限切れで、条件も成り立たない
    value = queue.dequeue();
    return true;
}

int waitDeadline()
{
    int failures = 0;
    for (int scenario = 0; scenario < 2; ++scenario) {
        const bool produce = scenario == 0;
        QMutex m;
        QWaitCondition cond;
        std::condition_variable_any cv;
        QQueue<int> q1, q2;
        std::thread producer([&] {
            if (!produce)
                return;
            std::this_thread::sleep_for(milliseconds(100));
            { QMutexLocker l(&m); q1.enqueue(42); cond.wakeAll(); }
            { std::lock_guard<QMutex> l(m); q2.enqueue(43); cv.notify_all(); }
        });
        int v1 = 0, v2 = 0;
        QElapsedTimer t;
        t.start();
        const bool ok1 = popWithin(m, cond, q1, QDeadlineTimer(milliseconds(300), Qt::PreciseTimer), v1);
        const qint64 e1 = t.elapsed();
        t.restart();
        const bool ok2 = popWithinStd(m, cv, q2, std::chrono::steady_clock::now() + milliseconds(300), v2);
        const qint64 e2 = t.elapsed();
        producer.join();
        out << "wait-deadline(" << (produce ? "100 ms 後に生産者が入れる" : "生産者なし") << "): QWaitCondition ok=" << ok1
            << " value=" << v1 << " elapsed=" << e1 << " ms / std::condition_variable_any ok=" << ok2 << " value=" << v2
            << " elapsed=" << e2 << " ms(期限 300 ms)\n";
        if (ok1 != produce || ok2 != produce)
            ++failures;
    }
    return failures ? 1 : 0;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    if (argc < 2) {
        out << "usage: timeout_demo <mode>  (modes: see the comment at the top of timeout_demo.cpp)\n"
               "no mode given: nothing is run. 'deadlock' stops forever; always run it under an external timeout.\n";
        return 2;
    }
    const QString mode = QString::fromLocal8Bit(argv[1]);
    out << "Qt " << qVersion() << " mode=" << mode << "\n";
    out.flush();
    if (mode == "deadlock") { deadlock(); return 0; }
    if (mode == "trylock") return trylock();
    if (mode == "trylock-deadline") return trylockDeadline();
    if (mode == "trylock-livelock-risk") return trylockLivelockRisk();
    if (mode == "slow-holder") return slowHolder();
    if (mode == "ordered" || mode == "ordered-scoped") return orderedScoped();
    if (mode == "ordered-explicit") return orderedExplicit();
    if (mode == "semaphore") return semaphore();
    if (mode == "wait-timeout") return waitTimeout();
    if (mode == "wait-deadline") return waitDeadline();
    if (mode == "wait-if") return waitDemo(false);
    if (mode == "wait-while") return waitDemo(true);
    return 2;
}
