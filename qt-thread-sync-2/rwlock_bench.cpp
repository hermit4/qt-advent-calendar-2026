// QMutex、QReadWriteLock、std::shared_mutex の比較(参考値)。
// 使い方: rwlock_bench [threads] [reps] [millis_per_run]   (既定 8 5 300)
//   時間がかかる(既定で約 3 分)ので、外部の timeout を付けて実行する(例: timeout -k 5 900 ./rwlock_bench)。
// 共有データ(uint32_t 4096 個)を、読み取りは work 個を合計し、書き込みは work 個に加算する。
// 条件(スレッド数、読み取り割合、work)を総当たりし、1 秒あたりの操作数の中央値・最小・最大(reps 回)を CSV で出す。
//
// 用語:
//   work         : 1 回の操作で処理する「配列の要素数」。ロックを保持する時間そのものではない
//                  (保持時間は要素数に比例して長くなるが、CPU やキャッシュの状態で変わる。測っていない)。
//   読み取り割合 : 全操作の回数に対する、読み取り操作の回数の割合(%)。時間の割合ではない。
//                  各操作で乱数を引き、割合に応じて読み取りか書き込みかを選ぶ。
//
// 整数のオーバーフロー対策(測定方法の版 2。旧版は int の配列、long の合計・回数だった):
//   (旧版も、1 回の実行が millis=300 ms の既定では、書き込みが毎秒数百万回でも int の上限 2^31 に届かない。
//    届きうるのは millis や reps を大きくした長時間の実行だけ。長時間の安全のための修正である)
//   - 配列の要素は uint32_t。書き込みで増え続けても、符号なしなので 2^32 で 0 に戻る(未定義動作にならない)。
//     旧版の int は、1 回の実行が長い(millis が大きい)場合に、符号付きオーバーフローの恐れがあった。
//   - 合計・操作回数は uint64_t。long は Windows などで 32 ビットなので使わない。
//     uint64_t の合計は 2^64 で 0 に戻る。読み取りの合計は結果に使わず(最適化で消えないように保持するだけ)、
//     操作回数は 1 回の実行時間 millis 以内なので、現実的な引数でオーバーフローしない。
//   - 引数は範囲を検査する(threads 1〜1024、reps 1〜1000、millis 1〜3600000)。work は kDataSize 以下を静的に検査する。
#include <QCoreApplication>
#include <QMutex>
#include <QMutexLocker>
#include <QReadLocker>
#include <QReadWriteLock>
#include <QWriteLocker>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <mutex>
#include <shared_mutex>
#include <thread>
#include <vector>

namespace {

constexpr int kDataSize = 4096;
constexpr int kWorks[] = {1, 256, 4096};                 // work: 1 回の操作で処理する要素数(保持時間ではない)
static_assert(kWorks[0] >= 1 && kWorks[2] <= kDataSize, "work は kDataSize を超えてはいけない");

struct Shared
{
    uint32_t data[kDataSize] = {};                       // 符号なし: 増え続けても未定義動作にならない
};

// 読み取り・書き込み専用の関数(最適化で消えないよう戻り値を使う)
inline uint64_t doRead(const Shared &s, int work)
{
    uint64_t sum = 0;
    for (int i = 0; i < work; ++i)
        sum += s.data[i];
    return sum;
}
inline void doWrite(Shared &s, int work)
{
    for (int i = 0; i < work; ++i)
        s.data[i] += 1u;
}

struct MutexLock
{
    QMutex m;
    static constexpr const char *name = "QMutex";
    template <typename F> void read(F f) { QMutexLocker l(&m); f(); }
    template <typename F> void write(F f) { QMutexLocker l(&m); f(); }
};
struct RwLock
{
    QReadWriteLock m;
    static constexpr const char *name = "QReadWriteLock";
    template <typename F> void read(F f) { QReadLocker l(&m); f(); }
    template <typename F> void write(F f) { QWriteLocker l(&m); f(); }
};
struct StdShared
{
    std::shared_mutex m;
    static constexpr const char *name = "std::shared_mutex";
    template <typename F> void read(F f) { std::shared_lock l(m); f(); }
    template <typename F> void write(F f) { std::unique_lock l(m); f(); }
};

// 戻り値: 1 秒あたりの操作数。readPercent は操作回数に対する読み取りの割合(%)
template <typename Lock>
double runOnce(int threads, int readPercent, int work, int millis)
{
    Lock lock;
    Shared shared;
    std::atomic<bool> start{false};
    std::atomic<bool> stop{false};
    std::vector<uint64_t> counts(threads, 0);
    std::vector<uint64_t> sinks(threads, 0);
    std::vector<std::thread> pool;
    for (int t = 0; t < threads; ++t) {
        pool.emplace_back([&, t] {
            unsigned x = 2463534242u + t * 7919u;   // xorshift
            uint64_t ops = 0, sink = 0;
            while (!start.load(std::memory_order_acquire)) {}
            while (!stop.load(std::memory_order_relaxed)) {
                x ^= x << 13; x ^= x >> 17; x ^= x << 5;
                if (static_cast<int>(x % 100) < readPercent)
                    lock.read([&] { sink += doRead(shared, work); });
                else
                    lock.write([&] { doWrite(shared, work); });
                ++ops;
            }
            counts[t] = ops;
            sinks[t] = sink;
        });
    }
    const auto t0 = std::chrono::steady_clock::now();
    start.store(true, std::memory_order_release);
    std::this_thread::sleep_for(std::chrono::milliseconds(millis));
    stop.store(true);
    for (auto &th : pool)
        th.join();
    const auto t1 = std::chrono::steady_clock::now();
    uint64_t total = 0;
    for (uint64_t c : counts)
        total += c;
    volatile uint64_t keep = 0;
    for (uint64_t s : sinks)
        keep = keep + s;
    return static_cast<double>(total) / std::chrono::duration<double>(t1 - t0).count();
}

template <typename Lock>
void measure(int threads, int readPercent, int work, int reps, int millis)
{
    std::vector<double> v;
    for (int r = 0; r < reps; ++r)
        v.push_back(runOnce<Lock>(threads, readPercent, work, millis));
    std::sort(v.begin(), v.end());
    std::printf("%s,%d,%d,%d,%d,%.0f,%.0f,%.0f\n", Lock::name, threads, readPercent, work, reps,
                v[v.size() / 2], v.front(), v.back());
    std::fflush(stdout);
}

bool parseArg(const char *text, long lo, long hi, int &dst)
{
    char *end = nullptr;
    const long v = std::strtol(text, &end, 10);
    if (end == text || *end != '\0' || v < lo || v > hi)
        return false;
    dst = static_cast<int>(v);
    return true;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    int maxThreads = 8, reps = 5, millis = 300;
    if ((argc > 1 && !parseArg(argv[1], 1, 1024, maxThreads)) || (argc > 2 && !parseArg(argv[2], 1, 1000, reps))
        || (argc > 3 && !parseArg(argv[3], 1, 3600000, millis))) {
        std::fprintf(stderr, "usage: %s [threads 1-1024] [reps 1-1000] [millis 1-3600000]\n", argv[0]);
        return 2;
    }
    std::printf("# Qt %s, hardware_concurrency=%u, max_threads=%d, reps=%d, millis=%d, method=v2(uint32_t data, uint64_t counters)\n",
                qVersion(), std::thread::hardware_concurrency(), maxThreads, reps, millis);
    std::printf("lock,threads,read_percent,work,reps,median_ops_per_s,min,max\n");
    for (int threads : {1, 2, maxThreads}) {
        for (int readPercent : {100, 99, 90, 50}) {
            for (int work : kWorks) {
                measure<MutexLock>(threads, readPercent, work, reps, millis);
                measure<RwLock>(threads, readPercent, work, reps, millis);
                measure<StdShared>(threads, readPercent, work, reps, millis);
            }
        }
    }
    return 0;
}
