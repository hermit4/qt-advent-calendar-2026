// Qt の同期クラスと C++ 標準ライブラリの組み合わせ。ビルドできるか、動くかの確認が中心。
#include <QCoreApplication>
#include <QMutex>
#include <QMutexLocker>
#include <QRecursiveMutex>
#include <QSemaphore>
#include <QTextStream>
#include <QWaitCondition>
#include <condition_variable>
#include <mutex>
#include <shared_mutex>
#include <thread>

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QTextStream out(stdout);
    out << "Qt " << qVersion() << " __cplusplus=" << __cplusplus << "\n";

    QMutex m1, m2;
    {
        QMutexLocker locker(&m1);                    // その1と同じ書き方(型引数の省略 = CTAD)
        static_assert(std::is_same_v<decltype(locker), QMutexLocker<QMutex>>);
        out << "1 QMutexLocker locker(&m): CTAD OK -> QMutexLocker<QMutex>\n";
    }
    {
        std::lock_guard<QMutex> g(m1);               // QMutex は lock()/unlock() を持つ
        out << "2 std::lock_guard<QMutex> OK\n";
    }
    {
        std::scoped_lock both(m1, m2);               // try_lock() を使うデッドロック回避つきの取得
        out << "3 std::scoped_lock(QMutex, QMutex) OK\n";
    }
    {
        std::mutex sm;
        QMutexLocker locker(&sm);                    // 標準の mutex を Qt の locker に
        static_assert(std::is_same_v<decltype(locker), QMutexLocker<std::mutex>>);
        out << "4 QMutexLocker<std::mutex> OK\n";
    }
    {
        QMutex m;
        std::condition_variable_any cv;              // 任意の BasicLockable で待てる
        bool ready = false;
        std::thread t([&] { std::lock_guard<QMutex> g(m); ready = true; cv.notify_one(); });
        {
            std::unique_lock<QMutex> lk(m);
            cv.wait(lk, [&] { return ready; });
        }
        t.join();
        out << "5 std::condition_variable_any + QMutex OK\n";
    }
    {
        QRecursiveMutex rm;
        std::lock_guard<QRecursiveMutex> a(rm);
        std::lock_guard<QRecursiveMutex> b(rm);
        out << "6 QRecursiveMutex nested lock OK\n";
    }
    out << "7 QSemaphore::try_acquire (std-style name): " << QSemaphore(1).try_acquire() << "\n";
    // 以下はビルドできないはず(compile_fail_*.cpp で別途確認する)
    //   QWaitCondition cond; std::mutex sm; cond.wait(&sm);
    return 0;
}
