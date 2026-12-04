// 共有のログ設定(ヘッダのみ、Qt 6 用)。教育用の最小実装であり、汎用のログライブラリではない。
// 目的: 実験コードのログに、時刻・種別・カテゴリ・スレッドを入れ、必要ならファイルにも残す。
//
// 使い方(ライフサイクル。この順序を守る):
//   int main(int argc, char **argv) {
//       QCoreApplication app(argc, argv);
//       AppLog::init();                         // 任意。メッセージパターンを設定する
//       AppLog::FileLogger logger;              // main の中に置く(静的変数にしない)
//       if (!logger.install("a.log")) { ... }   // 1 ファイルを開く 2 ハンドラを登録する
//       // 3 アプリを実行する。ログを出すスレッドは install() の後に起動する
//       // 4 ログを出すワーカースレッド等を終了させる(QThread::wait() など)
//       logger.uninstall();                     // 5 元のハンドラに戻す 6 ファイルを閉じる
//       if (logger.writeErrors() || logger.flushErrors()) { ... }  // 失敗は終了時に確認する
//   }
//
// 利用条件(守らない場合の動作は保証しない):
//   - install() はログを出すスレッドの起動前に、uninstall() はそれらの終了後に呼ぶ。
//     ハンドラの登録・解除と、別スレッドのログ出力が競合しない状況で使う。
//   - install() と uninstall() は 1 つのスレッド(通常はメインスレッド)から呼ぶ。
//   - 同時に有効にできる FileLogger は 1 つだけ。2 つ目の install() は失敗する。
//   - uninstall() の後は同じオブジェクトで install() し直してよい。ただし、uninstall() が元の
//     ハンドラに戻せなかった(restoreConflict() が true。後から別のハンドラが入っていた)場合、
//     このハンドラは、その別のハンドラの連鎖に残る。ここで install() し直すと、連鎖が輪になって
//     止まるため、以降の install() はすべて失敗する(別の FileLogger でも同じ)。
//     この状態は復旧できない。ハンドラを入れる順序を守り、後から入れたものを先に外すこと。
//     なお、この戻せない経路では、元のハンドラを一時的に入れてから別のハンドラに戻し直すため、
//     その間に他のスレッドが出したログは、後から入ったハンドラを通らずに元のハンドラへ渡る
//     (競合しない状況で使う、という上の条件の範囲の話である)。
//   - 元のハンドラは、ロックの外で呼ぶ(下の handler() のコメント)。元のハンドラは並行に呼ばれうる。
//   - FileLogger は QCoreApplication より後に作り、先に破棄する(main の中のローカル変数にする)。
//
// ハンドラの中から Qt のログ API を呼ばない原則と、ファイル操作の警告:
//   - QFile の open/write/flush/close は、失敗時に QIODevice の警告(qWarning)を出しうる
//     (例: /dev/full を開くと seek の警告が出る)。ハンドラの中(write と flush)で出た警告は、
//     Qt が再帰として検出し、整形せずに stderr へ直接出す(ハンドラは通らない)。
//   - ハンドラが mutex を持っている間に、別のログがハンドラに入る経路を作らないこと。
//     install() の open() と uninstall() の flush()/close() は、そのために mutex の外で呼ぶ。
//     これらが出す警告は、通常のハンドラ(元のハンドラや後から入った別のハンドラ)に渡る。
#pragma once

#include <QByteArray>
#include <QDebug>
#include <QFile>
#include <QMutex>
#include <QMutexLocker>
#include <QString>
#include <atomic>
#include <type_traits>

namespace AppLog {

// メッセージパターン。
// QT_MESSAGE_PATTERN が設定されていれば、そちらが優先され、init() の設定は無視される。
// %{threadname} は Qt 6.10 で、「取れなければスレッド ID を出す」挙動と同時に追加された
// (ソースで確認: qtbase のコミット ec2e3e7ac9。v6.8.3・v6.9.3 のソースに threadname はなく、
// v6.10.0 以降にある。6.9.1・6.9.2 は個別に読んでいない)。6.9 以前では未対応のトークンとして
// 警告が出て値は空になるため、QT_VERSION で分岐している。
// 6.10 以降でも、スレッド名を取れない環境(取得に対応しない OS や、名前が空のスレッド)では
// スレッド ID が出る。名前が取れる環境(Linux の pthread_getname_np など)では名前が出る。
inline QString defaultPattern()
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    return QStringLiteral("%{time yyyy-MM-dd hh:mm:ss.zzz} [%{type}] %{category} (%{threadname}) %{message}");
#else
    return QStringLiteral("%{time yyyy-MM-dd hh:mm:ss.zzz} [%{type}] %{category} (%{threadid}) %{message}");
#endif
}

// スレッド ID と名前の両方を出すパターン。スレッド名だけでは、同じ名前のスレッドを区別できない。
// 6.9 以前は %{threadname} が使えないため、スレッド ID だけにする。
inline QString threadIdAndNamePattern()
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    return QStringLiteral("%{time yyyy-MM-dd hh:mm:ss.zzz} [%{type}] %{category} (%{threadid} %{threadname}) %{message}");
#else
    return QStringLiteral("%{time yyyy-MM-dd hh:mm:ss.zzz} [%{type}] %{category} (%{threadid}) %{message}");
#endif
}

// パターンは呼び出し側が渡せる(例: AppLog::init(AppLog::threadIdAndNamePattern()))。
inline void init(const QString &pattern = defaultPattern()) { qSetMessagePattern(pattern); }

class FileLogger;

namespace detail {

// ハンドラが参照する状態。プログラム全体で 1 つ。
// QBasicMutex と生ポインタだけの定数初期化で、破棄処理を持たない。
// このため、静的変数の破棄が始まった後に別スレッドのハンドラが走っても、壊れた QMutex や
// QFile を触ることはない(ファイルを持つ FileLogger は main のローカル変数で、先に閉じる)。
struct Globals {
    QBasicMutex mutex;                 // active と previous、ファイルへの書き込みを守る(元のハンドラの呼び出しは守らない)
    FileLogger *active = nullptr;      // nullptr のとき、ハンドラはファイルに何もしない
    QtMessageHandler previous = nullptr;
    bool conflicted = false;           // 元のハンドラに戻せなかった。以降の install() は拒否する
};
// 定数初期化の確認。QBasicMutex が破棄処理を持たないことは、ソースを読んで確認した版
// (6.8.3、6.12.0)の実装に依存する。他の版では、下の static_assert で気づける。
inline Q_CONSTINIT Globals g;
static_assert(std::is_trivially_destructible_v<Globals>,
              "Globals must not have a destructor (the handler may run during static destruction)");

void handler(QtMsgType type, const QMessageLogContext &context, const QString &msg);

} // namespace detail

class FileLogger {
public:
    FileLogger() = default;
    FileLogger(const FileLogger &) = delete;
    FileLogger &operator=(const FileLogger &) = delete;
    ~FileLogger() { uninstall(); }   // 解除し忘れの保険。通常は明示的に uninstall() を呼ぶ

    // 1 追記モードでファイルを開く 2 ハンドラを登録する。失敗したら false(errorString() に理由)。
    // ログを出すスレッドの起動前に呼ぶこと。
    bool install(const QString &path)
    {
        if (!reserveCheck())
            return false;
        // open() は警告を出しうるので、mutex の外で呼ぶ(ヘッダ先頭のコメント参照)。
        // この時点で active は nullptr のため、ハンドラは m_file に触れない。
        resetCounters();
        m_file.setFileName(path);
        if (!m_file.open(QIODevice::Append | QIODevice::Text)) {
            m_error = m_file.errorString();
            return false;
        }
        QMutexLocker<QBasicMutex> lock(&detail::g.mutex);
        // 1 つのスレッドから呼ぶ条件のもとでは、ここで失敗しない。守られなかった場合の保険。
        if (detail::g.active || detail::g.conflicted) {
            m_error = QStringLiteral("a file handler is already installed");
            lock.unlock();
            m_file.close();
            return false;
        }
        detail::g.previous = qInstallMessageHandler(detail::handler);
        detail::g.active = this;
        return true;
    }

    // 5 元のハンドラに戻す 6 ファイルを閉じる。ログを出すスレッドの終了後に呼ぶこと。
    //
    // 注意: qInstallMessageHandler() で戻した後も、別スレッドで実行中だったハンドラの終了までは
    // 待たない(ソースを読む限り、6.8.3 と 6.12.0 の Qt は待つ仕組みを持たない)。ここでは、
    // active を外すときに同じ mutex を取り、ファイルへの書き込み中のハンドラは終わらせてから
    // ファイルを閉じる。ただし、これは「ログを出すスレッドを先に終了させる」という利用条件の
    // 代わりにはならない。
    void uninstall()
    {
        {
            QMutexLocker<QBasicMutex> lock(&detail::g.mutex);
            if (detail::g.active != this)
                return;
            // 他のコードが後からハンドラを入れていたら、それを壊さない(戻さずに記録する)。
            QtMessageHandler current = qInstallMessageHandler(detail::g.previous);
            if (current != detail::handler) {
                qInstallMessageHandler(current);
                m_restoreConflict = true;       // このハンドラは、別のハンドラの連鎖に残る
                detail::g.conflicted = true;    // 連鎖が輪にならないよう、以降の install() を拒否する
            }
            detail::g.active = nullptr;         // 以降、ハンドラは m_file に触れない
        }
        // flush() と close() は警告を出しうるので、mutex の外で呼ぶ。
        if (m_file.isOpen()) {
            if (!m_file.flush())
                ++m_flushErrors;
            m_file.close();
        }
    }

    // 失敗の記録。ハンドラの中では Qt のログ API を呼べないため、カウンタにだけ残す。
    // 終了時(uninstall() の後)に呼び出し側が確認する。
    int writeErrors() const { return m_writeErrors.load(); }   // write の失敗・書き込み量の不足
    int flushErrors() const { return m_flushErrors.load(); }   // flush の失敗
    bool restoreConflict() const { return m_restoreConflict; } // 元のハンドラに戻せなかった
    QString errorString() const { return m_error; }

private:
    friend void detail::handler(QtMsgType, const QMessageLogContext &, const QString &);

    // install() の前半。すでに有効なハンドラがあるか、元に戻せなかった状態なら拒否する。
    bool reserveCheck()
    {
        QMutexLocker<QBasicMutex> lock(&detail::g.mutex);
        if (detail::g.active) {   // 多重インストール(自分自身を含む)の防止
            m_error = QStringLiteral("a file handler is already installed");
            return false;
        }
        if (detail::g.conflicted) {
            m_error = QStringLiteral("a previous uninstall could not restore the original handler; install is refused");
            return false;
        }
        return true;
    }

    void resetCounters() { m_writeErrors = 0; m_flushErrors = 0; m_restoreConflict = false; m_error.clear(); }

    // detail::g.mutex を持った状態で呼ぶ。
    void write(const QByteArray &line)
    {
        if (!m_file.isOpen())
            return;
        // QFile::write は書けたバイト数を返す(失敗は -1)。行全体が書けたかを確かめる。
        if (m_file.write(line) != line.size())
            ++m_writeErrors;
        // 毎回 flush するのは、異常終了の直前のログを残すため。呼び出しごとに write(2) が発生し、
        // 大量のログでは遅くなる。flush() は Qt のバッファを OS に渡すだけで、ディスクなどの
        // 物理媒体への永続化(fsync 相当)は保証しない。電源断などでは失われうる。
        if (!m_file.flush())
            ++m_flushErrors;
    }

    QFile m_file;
    std::atomic<int> m_writeErrors{0};
    std::atomic<int> m_flushErrors{0};
    bool m_restoreConflict = false;
    QString m_error;
};

namespace detail {
inline void handler(QtMsgType type, const QMessageLogContext &context, const QString &msg)
{
    // Qt はハンドラを排他しない。複数スレッドから同時に呼ばれるので、共有のファイルは自分で守る。
    // この関数の中から qDebug() などの Qt のログ API を呼ばない(Qt は再帰を検出して整形せず
    // stderr に出すだけで、ここで失敗を報告する手段にならない)。失敗は FileLogger のカウンタに残す。
    // ロックを持つのは、ファイルへの書き込みと、元のハンドラのポインタの読み出しの間だけにする。
    QtMessageHandler previous = nullptr;
    {
        QMutexLocker<QBasicMutex> lock(&g.mutex);
        if (g.active) {
            // qFormatLogMessage は、その時点で有効なメッセージパターンで整形する。
            g.active->write(qFormatLogMessage(type, context, msg).toUtf8() + '\n');
        }
        previous = g.previous;
    }
    // 元のハンドラにも渡す。呼ばないとファイル以外には出ない。元のハンドラの出力先は、
    // 既定のハンドラなら標準エラー出力などだが、必ずしも stderr とは限らない
    // (OS、ビルド構成、他のコードが入れたハンドラによる)。
    // ロックの外で呼ぶ。元のハンドラが時間のかかる処理をしても、他のスレッドのログを止めない。
    // また、元のハンドラが別のスレッドの完了を待ち、そのスレッドがログを出す場合に、デッドロックしない。
    // 代わりに、(1) 元のハンドラは Qt の仕様どおり並行に呼ばれうるので、再入可能でなければならない。
    // (2) ファイルと元の出力先で、行の順序が一致しないことがある(別々のスレッドのログの間)。
    // (3) uninstall() は、実行中の元のハンドラの終了を待たない(利用条件: 先にスレッドを終了させる)。
    if (previous)
        previous(type, context, msg);
}
} // namespace detail

} // namespace AppLog
