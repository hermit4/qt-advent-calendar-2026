#!/usr/bin/env bash
# 結果を表示するスクリプト(合否は判定しない。出力を人が読む)。合否の自動判定は check.sh。
# 使い方: run-checks.sh [--with-crash] <ビルドディレクトリ> <Qt の lib ディレクトリ> [作業ディレクトリ]
# 例: run-checks.sh build-6.8.3-Debug ~/Qt/6.8.3/gcc_64/lib
#     run-checks.sh --with-crash build-6.8.3-Debug ~/Qt/6.8.3/gcc_64/lib /tmp/work
# 作業ディレクトリ(ini や log を作る)は、省略すると mktemp -d で作り、終了時に消す。
# 指定する場合は、存在しないか、空のディレクトリにする(既存のファイルは消さない)。指定したものは消さない。
# --with-crash: 意図的に異常終了する実験も実行する。既定では実行しない。
#   (排他なしで QFile を共有する実験、qFatal、QT_FATAL_WARNINGS による abort)
#   実行時は ulimit -c 0 でコアダンプを作らず、各実行に外側の timeout を付ける。
# 標準エラーは 2>&1 でまとめて出す。
set -u

usage() { echo "usage: $0 [--with-crash] <build-dir> <qt-lib-dir> [work-dir]" >&2; exit 2; }

WITH_CRASH=0
if [ "${1:-}" = "--with-crash" ]; then WITH_CRASH=1; shift; fi
[ "$#" -ge 2 ] && [ "$#" -le 3 ] || usage
[ -x "$1/handler" ] || { echo "error: $1/handler not found (build first)" >&2; exit 2; }
[ -d "$2" ] || { echo "error: Qt lib dir not found: $2" >&2; exit 2; }
B=$(realpath "$1"); export LD_LIBRARY_PATH="$2"

CLEANUP_DIR=""
if [ "$#" -eq 3 ]; then
  W=$3
  if [ -e "$W" ]; then
    [ -d "$W" ] && [ -z "$(ls -A "$W")" ] || { echo "error: work dir must be empty: $W" >&2; exit 2; }
  else
    mkdir -p "$W" || exit 2
  fi
else
  W=$(mktemp -d "${TMPDIR:-/tmp}/qt-logging-checks.XXXXXX") || exit 2
  CLEANUP_DIR=$W
fi
W=$(realpath "$W")
# 異常終了・中断でも、自分が mktemp で作ったディレクトリだけを消す
cleanup() { [ -n "$CLEANUP_DIR" ] && rm -rf -- "$CLEANUP_DIR"; }
trap cleanup EXIT
trap 'exit 130' INT TERM

mkdir -p "$W/xdg/QtProject" && cd "$W" || exit 2
unset QT_LOGGING_RULES QT_LOGGING_CONF QT_MESSAGE_PATTERN QT_LOGGING_DEBUG \
      QT_FATAL_WARNINGS QT_FATAL_CRITICALS QT_FORCE_STDERR_LOGGING
export XDG_CONFIG_HOME="$W/xdg" XDG_CONFIG_DIRS="$W/none"   # ユーザー ini の場所を作業ディレクトリに向ける
run() { echo "\$ $*"; "$@" 2>&1; echo "(exit=$?)"; }
runenv() { local e=$1; shift; echo "\$ $e $*"; env "$e" "$@" 2>&1; echo "(exit=$?)"; }

echo "=== 1. basic ==="
run "$B/basic"
runenv "QT_LOGGING_RULES=*.debug=false" "$B/basic"
runenv "QT_LOGGING_RULES=app.db.debug=true" "$B/basic"
run "$B/basic_nodebug"
echo "=== 2. pattern ==="
runenv "QT_MESSAGE_PATTERN=[%{type}] %{file}:%{line} %{function} %{message}" "$B/basic"
runenv "QT_MESSAGE_PATTERN=[%{type}] %{file}:%{line} %{function} %{message}" "$B/basic_nodebug"
run "$B/basic" api
runenv "QT_MESSAGE_PATTERN=[ENV] %{message}" "$B/basic" api
run "$B/basic" std

echo "=== 3. rules ==="
printf '[Rules]\napp.net.debug=false\napp.db.debug=false\n' > "$W/xdg/QtProject/qtlogging.ini"
printf '[Rules]\napp.net.debug=true\n' > "$W/conf.ini"
echo "-- ユーザー ini のみ(app.net/app.db の debug=false)"; run "$B/rules"
echo "-- ini + setFilterRules(app.net.debug=true)"; run "$B/rules" --api 'app.net.debug=true'
echo "-- ini + QT_LOGGING_CONF(app.net.debug=true)"; runenv "QT_LOGGING_CONF=$W/conf.ini" "$B/rules"
rm -f "$W/xdg/QtProject/qtlogging.ini"
echo "-- setFilterRules(app.net.debug=false) + QT_LOGGING_CONF(app.net.debug=true)"
env QT_LOGGING_CONF="$W/conf.ini" "$B/rules" --api 'app.net.debug=false' 2>&1
printf '[Rules]\napp.net.debug=false\n' > "$W/conf-false.ini"
echo "-- QT_LOGGING_CONF(false) + QT_LOGGING_RULES(true)"
echo "\$ QT_LOGGING_CONF=conf-false.ini QT_LOGGING_RULES=app.net.debug=true rules"
env QT_LOGGING_CONF="$W/conf-false.ini" QT_LOGGING_RULES='app.net.debug=true' "$B/rules" 2>&1
echo "-- QT_LOGGING_RULES(false) + setFilterRules(true)"
env QT_LOGGING_RULES='app.net.debug=false' "$B/rules" --api 'app.net.debug=true' 2>&1
echo "-- 後ろのルールが優先(同じ入力内で順序を入れ替える)"
run "$B/rules" --api 'app.net.debug=true
*.debug=false'
run "$B/rules" --api '*.debug=false
app.net.debug=true'
echo "-- ワイルドカード"
run "$B/rules" --api 'app.net.*=false'
run "$B/rules" --api 'app.net*=false'
run "$B/rules" --api '*.http.debug=false'
echo "-- setFilterRules を 2 回呼ぶ(累積か置き換えか)"
run "$B/rules" --api 'app.net.debug=false' --api 'app.db.debug=false'
echo "-- setFilterRules 内の区切り: ; と改行"
run "$B/rules" --api 'app.net.debug=false;app.db.debug=false'
echo "-- カテゴリ使用後の setFilterRules"
run "$B/rules" --late 'app.net.debug=false'
echo "-- QT_LOGGING_DEBUG"
runenv "QT_LOGGING_DEBUG=1" "$B/rules"
echo "-- installFilter(カスタムフィルタ)は通常のルールを置き換える: QT_LOGGING_RULES=*.debug=true を足しても変わらない"
run "$B/rules" --filter
runenv "QT_LOGGING_RULES=*.debug=true" "$B/rules" --filter

echo "=== 4. handler ==="
run "$B/handler" concurrency
run "$B/handler" file 1 "$W/locked.log"
echo "locked.log: lines=$(wc -l < "$W/locked.log") bad=$(grep -vcE '^T[0-3] line [0-9]{5} x{40}$' "$W/locked.log")"
"$B/handler" verify "$W/locked.log" 4 2000
echo "-- AppLog::FileLogger(排他あり、4 スレッド x 2000 行)"
# 元のハンドラにも 8000 行が出るので、標準エラー出力は表示せず、最後の 1 行(失敗カウンタ)だけ見せる
"$B/handler" applog "$W/applog.log" 2> "$W/applog.err"; echo "\$ handler applog (exit=$?)"; tail -n 1 "$W/applog.err"
"$B/handler" verify "$W/applog.log" 4 2000
if [ "$WITH_CRASH" -eq 1 ]; then
  # 意図的なクラッシュ実験(Qt のスレッド安全性の保証外)。結果は観察であり保証ではない。
  echo "-- 排他なしの QFile 共有(--with-crash。クラッシュしうる。コアダンプは抑制)"
  ( ulimit -c 0
    for i in 1 2 3; do
      timeout 120 "$B/handler" file 0 "$W/unlocked$i.log" --allow-crash >/dev/null 2>&1; rc=$?
      echo "unlocked run$i: exit=$rc lines=$(wc -l < "$W/unlocked$i.log") bad=$(grep -vcE '^T[0-3] line [0-9]{5} x{40}$' "$W/unlocked$i.log")"
    done )
else
  echo "-- 排他なしの QFile 共有の実験は実行しない(--with-crash で実行する)"
fi
run "$B/handler" recurse
runenv "QT_LOGGING_RULES=*.debug=false" "$B/handler" recurse
echo "-- 元に戻せなかった場合の再 install(後から別のハンドラが入った状態。外側の timeout 60 秒)"
echo "\$ handler conflict"; timeout 60 "$B/handler" conflict "$W/conflict.log" 2>&1; echo "(exit=$?)"
echo "=== 5. qFormatLogMessage ==="
run "$B/handler" format
run "$B/handler" format set
runenv "QT_MESSAGE_PATTERN=[ENV] %{type} %{message}" "$B/handler" format set
run "$B/handler" format shared
echo "=== 6. thread name / shared handler ==="
run "$B/handler" threadname
run "$B/handler" threadpattern
rm -f "$W/shared.log"; run "$B/handler" shared "$W/shared.log"
echo "shared.log:"; cat "$W/shared.log"

echo "=== 6b. extras(05_extras。abort しない確認) ==="
run "$B/extras" reserved
runenv "QT_LOGGING_RULES=qt.myapp.debug=true" "$B/extras" reserved
run "$B/extras" backtrace
run "$B/extras" warnings
if [ "$WITH_CRASH" -eq 1 ]; then
  echo "-- abort する確認(--with-crash。コアダンプは抑制、外側の timeout 60 秒)"
  ( ulimit -c 0
    echo "\$ extras fatal"; timeout 60 "$B/extras" fatal 2>&1; echo "(exit=$?)"
    echo "\$ QT_LOGGING_RULES=*=false extras fatal"; QT_LOGGING_RULES='*=false' timeout 60 "$B/extras" fatal 2>&1; echo "(exit=$?)"
    for n in 1 2 abc 0; do
      echo "\$ QT_FATAL_WARNINGS=$n extras warnings"; QT_FATAL_WARNINGS=$n timeout 60 "$B/extras" warnings 2>&1; echo "(exit=$?)"
    done
    echo "\$ QT_FATAL_WARNINGS=1 QT_LOGGING_RULES=*.warning=false extras warnings"
    QT_FATAL_WARNINGS=1 QT_LOGGING_RULES='*.warning=false' timeout 60 "$B/extras" warnings 2>&1; echo "(exit=$?)" )
else
  echo "-- qFatal と QT_FATAL_WARNINGS の確認は実行しない(--with-crash で実行する)"
fi

echo "=== 7. ini の置き場所 ==="
rm -rf "$W/xdg" "$W/xdg2" "$W/qtdata" "$W/app"; mkdir -p "$W/xdg/QtProject" "$W/xdg2/QtProject" "$W/qtdata" "$W/app"
printf '[Rules]\napp.db.debug=false\n' > "$W/xdg/QtProject/qtlogging.ini"     # XDG_CONFIG_HOME 側
printf '[Rules]\napp.net.debug=false\n' > "$W/xdg2/QtProject/qtlogging.ini"   # XDG_CONFIG_DIRS 側
echo "-- ユーザー ini が 2 か所(HOME 側: app.db=false、DIRS 側: app.net=false)"
env XDG_CONFIG_DIRS="$W/xdg2" "$B/rules" 2>&1
echo "-- DataPath の qtlogging.ini(qt.conf の Data で場所を変えたコピーで確認)"
cp "$B/rules" "$W/app/rules"
printf '[Paths]\nData=%s\n' "$W/qtdata" > "$W/app/qt.conf"
printf '[Rules]\napp.net.debug=false\napp.db.debug=true\n' > "$W/qtdata/qtlogging.ini"
echo "   DataPath ini: app.net=false, app.db=true / ユーザー ini: app.db=false"
env QT_LOGGING_DEBUG=1 "$W/app/rules" 2>&1

echo "=== 8. QML(04_qml。Qt の Qml モジュールがあるビルドだけ) ==="
Q="$B/04_qml/qml_logging"
if [ -x "$Q" ]; then
  run "$Q"
  runenv "QT_LOGGING_RULES=*.debug=false" "$Q"
  runenv "QT_LOGGING_RULES=app.qml.net.debug=true" "$Q"
  runenv "QT_MESSAGE_PATTERN=[%{type}] %{category} | %{message}" "$Q"
  run "$Q" handler
else
  echo "(qml_logging がない: Qml モジュールなしでビルドしたため省略)"
fi
