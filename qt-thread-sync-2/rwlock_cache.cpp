// 目的: Read-Write Lock パターンの最小の例。待ちは有限で、止まらない(危険な操作はない)。
// 実行: 外部の timeout 付きで実行する(例: timeout -k 2 30 ./rwlock_cache)。run_all.sh がそうしている。
// Read-Write Lock パターンの最小の例。読み取りが多い共有キャッシュを QReadWriteLock で守る。
// 書き込みは「すべてのキーの世代番号を同じ値にそろえる」更新で、読み取りは途中の状態(世代が混ざった状態)を見てはいけない。
#include <QCoreApplication>
#include <QHash>
#include <QReadLocker>
#include <QReadWriteLock>
#include <QString>
#include <QTextStream>
#include <QWriteLocker>
#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

class GenerationCache
{
public:
    GenerationCache()
    {
        for (int i = 0; i < 16; ++i)
            data_.insert(i, 0);
    }

    // 読み取り: 全キーの世代がそろっているかを調べる。そろっていれば世代を返し、混ざっていれば -1
    int snapshotGeneration() const
    {
        QReadLocker locker(&lock_);
        const int first = data_.value(0);
        for (auto it = data_.cbegin(); it != data_.cend(); ++it) {
            if (it.value() != first)
                return -1;
        }
        return first;
    }

    // 書き込み: 全キーを新しい世代に更新する
    void advance()
    {
        QWriteLocker locker(&lock_);
        const int next = data_.value(0) + 1;
        for (auto it = data_.begin(); it != data_.end(); ++it)
            it.value() = next;
    }

    // 読み取りロックのまま書き込みロックには変更できない。いったん放して、書き込みロックを取り直す。
    // 待っている間に他のスレッドが入れたかもしれないので、書き込みロックの中で調べ直す
    int valueOrCompute(int key)
    {
        {
            QReadLocker locker(&lock_);
            const auto it = extra_.constFind(key);
            if (it != extra_.cend())
                return it.value();
        }
        QWriteLocker locker(&lock_);
        const auto it = extra_.constFind(key);
        if (it != extra_.cend())
            return it.value();
        return extra_.insert(key, key * 2).value();
    }

private:
    mutable QReadWriteLock lock_;   // const のメンバ関数からもロックするので mutable
    QHash<int, int> data_;
    QHash<int, int> extra_;
};

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QTextStream out(stdout);
    GenerationCache cache;
    std::atomic<bool> stop{false};
    std::atomic<long> reads{0};
    std::atomic<long> mixed{0};
    std::vector<std::thread> readers;
    for (int i = 0; i < 4; ++i) {
        readers.emplace_back([&] {
            while (!stop) {
                if (cache.snapshotGeneration() < 0)
                    ++mixed;
                ++reads;
            }
        });
    }
    std::thread writer([&] {
        for (int i = 0; i < 2000; ++i)
            cache.advance();
        stop = true;
    });
    writer.join();
    for (auto &t : readers)
        t.join();

    // 読み取りロック → 書き込みロックの取り直し
    std::atomic<long> wrong{0};
    std::vector<std::thread> users;
    for (int i = 0; i < 4; ++i) {
        users.emplace_back([&] {
            for (int n = 0; n < 1000; ++n) {
                const int key = n % 8;
                if (cache.valueOrCompute(key) != key * 2)
                    ++wrong;
            }
        });
    }
    for (auto &t : users)
        t.join();
    out << "valueOrCompute wrong_values=" << wrong.load() << "\n";
    out << "Qt " << qVersion() << " reads=" << reads.load() << " mixed_generation_seen=" << mixed.load() << "\n";
    return (mixed.load() == 0 && wrong.load() == 0) ? 0 : 1;
}
