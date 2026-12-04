# Qt のログ出力サンプル

Qt 6 の標準のログ機能(`qDebug`、ログカテゴリ、メッセージパターン、実行時のルール、メッセージハンドラ)を、`QCoreApplication` のコンソールアプリで確認するサンプルです。教育用の小さなコードであり、汎用のログライブラリではありません。

## 環境

| 項目 | 内容 |
|---|---|
| 対象の Qt | 6.8.3 と 6.12.0(Core と、QML のサンプルだけ Qml。GUI・プラットフォームプラグインは使わない) |
| 動作を確認した環境 | Ubuntu 24.04 x86_64、gcc 13.3.0、CMake 3.28.3、Ninja 1.11.1 |
| 必要なもの | C++17 コンパイラ、CMake 3.21 以上、Qt 6 の開発環境(`Qt6::Core`。QML のサンプルだけ `Qt6::Qml`) |
| ビルドの方法 | CMake(qmake は使わない) |
| 検証スクリプト | bash(`run-checks.sh`、`check.sh`) |

Qt 5 では確認していません。他の OS(Windows、macOS、組み込み Linux、Android)でも確認していません。

## ビルド

```
cmake -S qt-logging -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug \
      -DCMAKE_PREFIX_PATH=$HOME/Qt/6.8.3/gcc_64
cmake --build build
```

- `-DCMAKE_BUILD_TYPE=Release` で Release ビルドになる。Release では `%{file}`、`%{line}`、`%{function}` が `unknown` になる
- `-DLOG_CONTEXT=ON` で `QT_MESSAGELOGCONTEXT` を定義し、Release でもそれらが出る
- Qt を実行時に見つけられない環境では、`LD_LIBRARY_PATH=$HOME/Qt/6.8.3/gcc_64/lib` を指定する(`run-checks.sh`、`check.sh` は第 2 引数でこれを設定する)

## サンプルの目的と実行

| 実行ファイル | 目的 | 実行例 |
|---|---|---|
| `basic` | `qDebug` などの種別、カテゴリ、メッセージパターン | `build/basic`、`build/basic api`、`build/basic std` |
| `basic_nodebug` | `QT_NO_DEBUG_OUTPUT` を定義した版(コンパイル時に `qDebug` を消す) | `build/basic_nodebug` |
| `rules` | ログのルール(`setFilterRules`、`QT_LOGGING_RULES`、ini)と優先順位 | `build/rules`、`build/rules --api 'app.net.debug=false'` |
| `qml_logging`(`04_qml/`) | QML の `console.*` と `LoggingCategory`(画面なし。`Qt6::Qml` が必要) | `build/04_qml/qml_logging`、`build/04_qml/qml_logging handler` |
| `handler` | ハンドラ(並行呼び出し、排他、再帰、`qFormatLogMessage`、ファイル出力) | `build/handler applog out.log` |
| `extras` | `qFatal()`、`QT_FATAL_WARNINGS`、`%{backtrace}`、`qt.` で始まるカテゴリの最小の確認(abort するモードは `run-checks.sh --with-crash` で実行する) | `build/extras reserved`、`build/extras backtrace` |

`handler` の引数(モード)は、ソース先頭のコメント(`03_handler/main.cpp`)に一覧がある。主なもの:

- `applog PATH`: 共有ヘッダ `common/logging_setup.h` の `AppLog::FileLogger` で、4 スレッド x 2000 行を排他ありでファイルに書く
- `verify PATH [N M]`: ファイルが `T<スレッド番号> line <通し番号> ...` の書式で、N スレッド(既定 4)の各 M 行(既定 2000)に、重複・欠落・逆順がないかを検査する。不合格なら非 0 で終了する
- `lifecycle PATH`: `FileLogger` の利用条件(多重 install の拒否、解除後の再 install、元のハンドラへの復帰、書き込み失敗の記録)を確認する
- `conflict PATH`: 後から別のハンドラが入った状態で `uninstall()` し(元に戻せない)、再 `install()` が拒否されることと、ログが止まらないことを確認する(止まる場合は外側の `timeout` で検出する)
- `prevwait PATH`: 元のハンドラが、別スレッドのログが届くまで待つ状況でも、`FileLogger` がデッドロックしないことを確認する(元のハンドラをロックの外で呼ぶことの回帰テスト。待ちは最大 5 秒)
- `shared PATH`: `FileLogger` の最小の使用例。ファイルと、元のハンドラの出力先の両方に出る
- `threadname`、`threadpattern`: スレッド名とスレッド ID の出力
- `file LOCK PATH [--allow-crash]`: ハンドラの排他の有無を比べる実験。`LOCK=0` は `--allow-crash` を付けたときだけ実行する(下の「意図的なクラッシュ実験」を読むこと)

## QML のサンプル(`04_qml/`)

`04_qml/main.cpp` は、QML の文字列を `QQmlComponent` で読み込み、`console.*` と `LoggingCategory` のログを出す最小の例です。`QCoreApplication` で動き、画面は使いません。トップの `CMakeLists.txt` から `add_subdirectory(04_qml)` で組み込んであり、Qt の Qml モジュールが見つからない環境ではこのサンプルだけが省かれます。単体でもビルドできます。

```
cmake -S qt-logging/04_qml -B build-qml -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_PREFIX_PATH=$HOME/Qt/6.8.3/gcc_64
cmake --build build-qml
build-qml/qml_logging              # 既定のハンドラ
build-qml/qml_logging handler      # カスタムハンドラ
QT_LOGGING_RULES='app.qml.*=true' build-qml/qml_logging
```

- QML の `LoggingCategory` の `name` は宣言時に決める。`defaultLogLevel: LoggingCategory.Warning` にすると、そのカテゴリの debug と info は既定で出ない
- カテゴリを渡さない `console.*` のカテゴリ名は `qml` になる。`QT_LOGGING_RULES` は C++ と同じ書式で効く
- ハンドラを入れると、`QT_MESSAGE_PATTERN` は、ハンドラが `qFormatLogMessage()` を呼ばない限り使われない

## 環境変数でのログ設定

```
# カテゴリ app.net の debug だけを消す(後に書いたルールが優先)
QT_LOGGING_RULES='app.net.debug=false' build/basic

# すべての debug を消し、app.db の debug だけ出す
QT_LOGGING_RULES='*.debug=false;app.db.debug=true' build/basic

# メッセージパターンを変える(コード内の qSetMessagePattern よりも優先される)
QT_MESSAGE_PATTERN='[%{type}] %{category}: %{message}' build/basic

# ルールの読み込み元を表示する
QT_LOGGING_DEBUG=1 build/rules
```

環境変数 `QT_LOGGING_RULES` はコード内の `setFilterRules` より優先される。`QT_MESSAGE_PATTERN` が設定されていると、`qSetMessagePattern` の呼び出しは無視される。

## 共有ヘッダ(`common/logging_setup.h`)の使い方

ログファイルへの出力は、次の順序で使う。詳しい条件はヘッダ先頭のコメントにある。

1. `AppLog::FileLogger` を `main` のローカル変数として作り、`install(path)` でファイルを開いてハンドラを登録する
2. アプリを実行する。ログを出すスレッドは、`install()` の後に起動する
3. ログを出すスレッドを終了させる(`QThread::wait()` など)
4. `uninstall()` で元のハンドラに戻し、ファイルを閉じる
5. `writeErrors()`、`flushErrors()` で、書き込みと flush の失敗を確認する

- 登録・解除とログ出力が競合しない使い方が条件である(登録はスレッド起動前、解除はスレッド終了後)。解除しても、実行中のハンドラの終了は保証されない
- 同時に有効にできる `FileLogger` は 1 つだけ(2 つ目の `install()` は失敗する)
- `uninstall()` が元のハンドラに戻せなかった場合(後から別のハンドラが入っていた。`restoreConflict()` が true)、このハンドラは別のハンドラの連鎖に残る。ここで `install()` し直すと連鎖が輪になって止まる(以前の実装では、ハングを実行確認した。確認は、以前の実装を戻した調査用コードで、両版で行った)ため、以降の `install()` は、別のオブジェクトでも失敗する。復旧はできないので、ハンドラは入れた順と逆に外す
- 元のハンドラは、ロックの外で呼ぶ(ファイルへの書き込みと、元のハンドラのポインタの読み出しだけをロックで守る)。元のハンドラが時間のかかる処理をしても他のスレッドのログを止めず、元のハンドラが別のスレッドの完了を待ち、そのスレッドがログを出す場合にもデッドロックしない(`handler prevwait` で確認。ロックの中で呼ぶ以前の実装では、同じテストが不合格になることを確認した。確認は 6.8.3 の Debug だけ)。その代わり、(1) 元のハンドラは Qt の仕様どおり並行に呼ばれうるので、再入可能でなければならない、(2) 別々のスレッドのログは、ファイルと元の出力先で順序が一致しないことがある(同じスレッド内の順序は保たれる)、(3) `uninstall()` は、別のスレッドで実行中の元のハンドラの終了を待たない(ログを出すスレッドを先に終了させる、という利用条件のとおり)
- ハンドラの中では Qt のログ API を呼ばない。失敗は内部のカウンタに残る。`QFile` の `open()`・`flush()`・`close()` は警告を出しうるため、`install()` の `open()` と `uninstall()` の `flush()`・`close()` は mutex の外で呼ぶ(mutex を持ったまま別のログがハンドラに入る経路を作らない)。ハンドラの中の `write()`・`flush()` が出す警告は、Qt が再帰として扱い、stderr に出る
- 状態(`detail::g`)は、定数初期化で破棄処理を持たない構造にしている(`Q_CONSTINIT` と `static_assert(std::is_trivially_destructible_v<...>)`)。`QBasicMutex` が破棄処理を持たないことは、ソースで確認した版(6.8.3、6.12.0)の実装に依存する
- 毎回 `flush()` するため、大量のログでは遅くなる。`flush()` は OS へ渡すだけで、物理媒体への永続化は保証しない
- メッセージパターンは `AppLog::init(pattern)` に渡せる。`AppLog::threadIdAndNamePattern()` は、スレッド ID と名前の両方を出す(同じ名前のスレッドを区別できる)

## 検証スクリプト

結果を表示するスクリプトと、合否を判定するテストは別である。

| スクリプト | 役割 | 合否の判定 |
|---|---|---|
| `run-checks.sh` | 各サンプルを順に実行し、出力を表示する。人が出力を読んで確認する | しない(終了コードは引数・環境の誤りだけを示す) |
| `check.sh` | 排他ありの 4 スレッド x 2000 行の出力と、`FileLogger` の利用条件(元のハンドラがロックの外で呼ばれることを含む)を検査する | する(不合格なら非 0 で終了) |
| `repeat-unlocked.sh` | 排他なしの実験を N 回繰り返し、終了コードを並べる(意図的にクラッシュしうる。明示して実行する) | しない |

```
# 出力の表示(作業ディレクトリは省略すると mktemp -d で作り、終了時に消す)
qt-logging/run-checks.sh build $HOME/Qt/6.8.3/gcc_64/lib > run.txt 2>&1

# 合否の判定(0 = 合格、1 = 不合格、2 = 使い方・環境の誤り)
qt-logging/check.sh build $HOME/Qt/6.8.3/gcc_64/lib
```

- `check.sh`、`run-checks.sh` は、呼び出し元の `QT_FATAL_WARNINGS`、`QT_FATAL_CRITICALS`、`QT_FORCE_STDERR_LOGGING`、`QT_LOGGING_RULES`、`QT_LOGGING_CONF`、`QT_MESSAGE_PATTERN`、`QT_LOGGING_DEBUG` を unset し、`XDG_CONFIG_HOME`、`XDG_CONFIG_DIRS` を作業ディレクトリに向ける
- `run-checks.sh` の作業ディレクトリを指定する場合は、存在しないか空のディレクトリにする。既存のファイルは消さない。指定したディレクトリは終了時に消さない
- `check.sh` は、行数 8000、各行の書式、各スレッドの連番(0〜1999)の重複・欠落・逆順を調べる。あわせて `FileLogger` の利用条件を確認し、検査自体が壊れたデータ(1 行削除、1 行重複、書式破壊)を不合格にできることも確かめる

## 意図的なクラッシュ実験(`--with-crash`)

`handler file 0 PATH --allow-crash` は、排他なしで複数スレッドから 1 つの `QFile` に書き込む。これは Qt のスレッド安全性の保証の外にある使い方で、意図的にクラッシュしうる。

- 通常の `run-checks.sh` では実行しない。`run-checks.sh --with-crash ...` を付けたときだけ実行し、コアダンプを作らないように `ulimit -c 0` を設定し、各実行に外側の `timeout` を付ける。`--with-crash` は、`extras` の `qFatal()` と `QT_FATAL_WARNINGS` による abort も実行する
- `--allow-crash` を付けない `handler file 0` は、実行を拒否する。付けると、`setrlimit(RLIMIT_CORE, 0)` でコアダンプを無効にしてから実行する
- このリポジトリの検証環境(Qt 6.8.3 と 6.12.0、Linux、Debug / Release / Release + `QT_MESSAGELOGCONTEXT` の 6 構成 x 3 回)では、18 回すべてクラッシュした(終了コード 134 または 139)。`repeat-unlocked.sh` で 6 構成を 5 回ずつ繰り返した 30 回も、すべてクラッシュした。これは観察結果であり、クラッシュする保証でも、しない保証でもない。別の日の再実行で、クラッシュせず行が壊れるだけの回が 1 回あった(ログは保存していない)


## サンプルの制約

- 教育用の最小実装。ログのローテーション、非同期書き込み、複数プロセスからの同一ファイルへの書き込み、`fsync` による永続化は扱わない
- `%{threadname}` は Qt 6.10 で追加された(スレッド名を取れなければスレッド ID を出す挙動も同時。ソースで確認)。6.9 以前では警告が出て空になるため、`logging_setup.h` は 6.10 の前後でパターンを切り替えている。6.8.3 ではスレッド ID だけが出る(6.9 系と 6.10・6.11 は実行していない)
- `/dev/full` を使う書き込み失敗の確認(`handler lifecycle`)は Linux 専用で、`/dev/full` がない環境では省かれる
- journald、syslog、Android、Windows など、出力先が変わる環境、実機での動作は確認していない
- Qt 5 では確認していない
