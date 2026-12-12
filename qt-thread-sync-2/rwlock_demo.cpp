// QReadWriteLock の性質の確認。
// 危険性: upgrade-hang は意図的に止まる(読み取りロックを持ったまま、期限なしで書き込みロックを取ろうとして戻らない)。
//   必ず外部の timeout(例: timeout -k 2 3 ./rwlock_demo upgrade-hang)で止める。終了コード 124 は timeout による停止。
//   ほかのモードは待ちが有限(期限付きか、必ず放される)。どのモードも外部の timeout 付きで実行する(run_all.sh がそうしている)。
//   concurrent        : 読み取りが同時に何スレッド入れたか(QMutex との比較)
//   writer-priority   : 書き手が待っている間、新しい読み手がロックを取れるか
//   upgrade           : 読み取りロック中に同じスレッドが書き込みロックを試す(期限付き。NonRecursive / Recursive)
//   upgrade-hang      : 同じことを期限なしで行う(止まる。外部の timeout コマンドで止める)
#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QMutex>
#include <QReadLocker>
#include <QReadWriteLock>
#include <QTextStream>
#include <QThread>
#include <QWriteLocker>
#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

namespace {

template <typename LockFn>
int maxConcurrent(LockFn lockedRegion)
{
    std::atomic<int> inside{0};
    std::atomic<int> maxInside{0};
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t) {
        threads.emplace_back([&] {
            lockedRegion([&] {
                const int now = ++inside;
                int prev = maxInside.load();
                while (prev < now && !maxInside.compare_exchange_weak(prev, now)) {}
                std::this_thread::sleep_for(100ms);
                --inside;
            });
        });
    }
    for (auto &th : threads)
        th.join();
    return maxInside.load();
}

// 書き手が待っている間に、新しい読み手が tryLockForRead に成功するかを 1 回試す
bool newReaderGotLockWhileWriterWaits()
{
    QReadWriteLock lock;
    lock.lockForRead();                         // 読み手 A
    std::atomic<bool> writerStarted{false};
    std::thread writer([&] {
        writerStarted = true;
        QWriteLocker w(&lock);                  // 読み手 A が放すまで待つ
    });
    while (!writerStarted)
        std::this_thread::yield();
    std::this_thread::sleep_for(50ms);          // 書き手が待ち行列に入るのを待つ(時間頼み)
    const bool got = lock.tryLockForRead(QDeadlineTimer(100ms));   // 読み手 B
    if (got)
        lock.unlock();
    lock.unlock();                              // 読み手 A
    writer.join();
    return got;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QTextStream out(stdout);
    const QString mode = argc > 1 ? QString::fromLocal8Bit(argv[1]) : QString("concurrent");
    out << "Qt " << qVersion() << " mode=" << mode << "\n";
    out.flush();

    if (mode == "concurrent") {
        QReadWriteLock rw;
        QMutex mutex;
        out << "QReadWriteLock(read): max concurrent = "
            << maxConcurrent([&](auto body) { QReadLocker l(&rw); body(); }) << "\n";
        out << "QMutex             : max concurrent = "
            << maxConcurrent([&](auto body) { QMutexLocker l(&mutex); body(); }) << "\n";
        return 0;
    }
    if (mode == "writer-priority") {
        int got = 0;
        const int trials = 20;
        for (int i = 0; i < trials; ++i)
            got += newReaderGotLockWhileWriterWaits() ? 1 : 0;
        out << "new reader got the lock while a writer was waiting: " << got << " / " << trials << "\n";
        return 0;
    }
    if (mode == "upgrade") {
        for (auto rm : {QReadWriteLock::NonRecursive, QReadWriteLock::Recursive}) {
            QReadWriteLock lock(rm);
            lock.lockForRead();
            const bool ok = lock.tryLockForWrite(QDeadlineTimer(200ms));
            out << (rm == QReadWriteLock::Recursive ? "Recursive   " : "NonRecursive")
                << ": tryLockForWrite while holding read lock = " << (ok ? "true" : "false") << "\n";
            if (ok)
                lock.unlock();
            lock.unlock();
        }
        return 0;
    }
    if (mode == "upgrade-hang") {
        QReadWriteLock lock;
        lock.lockForRead();
        out << "calling lockForWrite() while holding the read lock...\n";
        out.flush();
        lock.lockForWrite();                    // 戻ってこない
        out << "unexpectedly returned\n";
        return 0;
    }
    out << "unknown mode\n";
    return 2;
}
