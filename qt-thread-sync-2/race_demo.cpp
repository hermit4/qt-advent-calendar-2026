// 競合の再現。モードを引数で選ぶ。
// 目的: データ競合(同期なしの共有メモリへの書き込み)と、論理的な競合(個々の操作は守られているが手順が壊れる)の違いを示す。
// 危険性: data-race は意図的にデータ競合を起こす。C++ では未定義動作で、出力の値に意味はない(別のサンプルや
//   他のプロセスに影響はしない。このプロセスの中の変数だけを壊す)。他のモードは待ちが有限で、止まらない。
// 実行: どのモードも外部の timeout 付きで実行する(例: timeout -k 2 30 ./race_demo data-race)。run_all.sh がそうしている。
//   data-race : 保護なしの int を複数スレッドで加算する(データ競合 = 未定義動作)
//   locked    : 同じ処理を QMutex で守る
//   logical   : 個々の操作は QMutex で守られているが、「確認してから引き出す」が 2 手に分かれている
//   logical-fixed : 確認と引き出しを 1 回のロックの中で行う
#include <QCoreApplication>
#include <QMutex>
#include <QMutexLocker>
#include <QTextStream>
#include <QThread>
#include <atomic>
#include <thread>
#include <vector>

namespace {

constexpr int kThreads = 4;
constexpr int kIterations = 200000;

// 最適化でループが 1 回の加算にまとめられないよう、別関数に分けて呼ぶ
__attribute__((noinline)) void unsafeIncrement(int *p)
{
    int v = *p;
    asm volatile("" ::: "memory");
    *p = v + 1;
}

int runDataRace(bool locked)
{
    int counter = 0;
    QMutex mutex;
    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([&] {
            for (int i = 0; i < kIterations; ++i) {
                if (locked) {
                    QMutexLocker locker(&mutex);
                    unsafeIncrement(&counter);
                } else {
                    unsafeIncrement(&counter);
                }
            }
        });
    }
    for (auto &th : threads)
        th.join();
    return counter;
}

// 残高 balance から amount を引き出す口座。各メンバ関数は QMutex で守られている
class Account
{
public:
    explicit Account(int balance) : balance_(balance) {}
    int balance() const { QMutexLocker l(&mutex_); return balance_; }
    void withdraw(int amount) { QMutexLocker l(&mutex_); balance_ -= amount; }
    // 確認と引き出しを 1 回のロックの中で行う
    bool tryWithdraw(int amount)
    {
        QMutexLocker l(&mutex_);
        if (balance_ < amount)
            return false;
        balance_ -= amount;
        return true;
    }
private:
    mutable QMutex mutex_;
    int balance_;
};

int runLogical(bool fixed, int *negativeSeen)
{
    constexpr int kInitial = 1000;
    constexpr int kWithdraw = 10;
    Account account(kInitial);
    std::atomic<int> negative{0};
    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([&] {
            for (int i = 0; i < kInitial; ++i) {   // 全体では十分に多く試みる
                if (fixed) {
                    account.tryWithdraw(kWithdraw);
                } else {
                    if (account.balance() >= kWithdraw) {   // 確認(ロックされている)
                        QThread::yieldCurrentThread();      // 他のスレッドが割り込みやすくする
                        account.withdraw(kWithdraw);        // 引き出し(ロックされている)
                    }
                }
                if (account.balance() < 0)
                    negative.store(1);
            }
        });
    }
    for (auto &th : threads)
        th.join();
    *negativeSeen = negative.load();
    return account.balance();
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QTextStream out(stdout);
    const QString mode = argc > 1 ? QString::fromLocal8Bit(argv[1]) : QString("data-race");
    out << "Qt " << qVersion() << " mode=" << mode << "\n";
    if (mode == "data-race" || mode == "locked") {
        const int expected = kThreads * kIterations;
        const int actual = runDataRace(mode == "locked");
        out << "expected=" << expected << " actual=" << actual
            << (expected == actual ? " (一致)" : " (不一致)") << "\n";
        return expected == actual ? 0 : 1;
    }
    if (mode == "logical" || mode == "logical-fixed") {
        int negative = 0;
        const int final = runLogical(mode == "logical-fixed", &negative);
        out << "final balance=" << final << " negative_seen=" << negative << "\n";
        return final < 0 || negative ? 1 : 0;
    }
    out << "unknown mode\n";
    return 2;
}
