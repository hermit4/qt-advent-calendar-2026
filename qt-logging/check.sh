#!/usr/bin/env bash
# 合否を自動判定するテスト。run-checks.sh(結果を表示するだけ)とは別。
# 排他ありの 4 スレッド x 2000 行の出力を検査し、不合格なら非 0 で終了する。
#   1. AppLog::FileLogger で書く(終了コード 0 = 書き込み・flush の失敗なし)
#   2. 行数 8000、各行の書式、各スレッドの連番(0〜1999)に重複・欠落・逆順がないこと
#   3. FileLogger の利用条件(多重 install の拒否、復帰、書き込み失敗の記録、元に戻せなかった
#      場合の再 install の拒否)。止まる場合に備え、外側の timeout(60 秒)で打ち切る
#   3b. 元のハンドラが別スレッドのログの到着を待っても、デッドロックしない(prevwait)
#   4. 検査自体の確認: 1 行削除、1 行重複、書式破壊のコピーを不合格と判定できること
# 使い方: check.sh <ビルドディレクトリ> <Qt の lib ディレクトリ>
# 終了コード: 0=合格、1=不合格、2=使い方・環境の誤り
set -u
[ "$#" -eq 2 ] || { echo "usage: $0 <build-dir> <qt-lib-dir>" >&2; exit 2; }
[ -x "$1/handler" ] || { echo "error: $1/handler not found (build first)" >&2; exit 2; }
[ -d "$2" ] || { echo "error: Qt lib dir not found: $2" >&2; exit 2; }
H=$(realpath "$1")/handler; export LD_LIBRARY_PATH="$2"
# 呼び出し元の環境が結果を変えないようにする(ルール、パターン、abort の設定)
unset QT_LOGGING_RULES QT_LOGGING_CONF QT_MESSAGE_PATTERN QT_LOGGING_DEBUG \
      QT_FATAL_WARNINGS QT_FATAL_CRITICALS QT_FORCE_STDERR_LOGGING
W=$(mktemp -d "${TMPDIR:-/tmp}/qt-logging-check.XXXXXX") || exit 2
trap 'rm -rf -- "$W"' EXIT
trap 'exit 130' INT TERM
mkdir -p "$W/xdg" || exit 2
export XDG_CONFIG_HOME="$W/xdg" XDG_CONFIG_DIRS="$W/none"   # ユーザーの qtlogging.ini を読ませない
fail=0
ng() { echo "FAIL: $*"; fail=1; }

"$H" applog "$W/ok.log" >"$W/applog.out" 2>&1 || { ng "applog exited non-zero"; cat "$W/applog.out"; }
"$H" verify "$W/ok.log" 4 2000 || ng "verify of normal output"

"$H" lifecycle "$W/lc.log" || ng "lifecycle (install conditions)"
timeout 60 "$H" conflict "$W/conflict.log" >"$W/conflict.out" 2>&1; rc=$?
cat "$W/conflict.out"
[ "$rc" -eq 0 ] || ng "conflict (reinstall after a failed restore; exit=$rc, 124 = timeout)"

# 元のハンドラが別スレッドのログを待っても、デッドロックしないこと(元のハンドラをロックの外で呼ぶ)
timeout 60 "$H" prevwait "$W/prevwait.log" >"$W/prevwait.out" 2>&1; rc=$?
cat "$W/prevwait.out"
[ "$rc" -eq 0 ] || ng "prevwait (previous handler waiting for another thread; exit=$rc, 124 = timeout)"

# 検査の確認(合格するデータだけでは、検査が働いているか分からない)
sed '100d' "$W/ok.log" > "$W/missing.log"
{ cat "$W/ok.log"; sed -n '100p' "$W/ok.log"; } > "$W/dup.log"
sed '100s/line/LINE/' "$W/ok.log" > "$W/bad.log"
for n in missing dup bad; do
  if "$H" verify "$W/$n.log" 4 2000 >/dev/null; then ng "verify accepted corrupted data ($n)"; else echo "ok: corrupted data ($n) rejected"; fi
done

if [ "$fail" -eq 0 ]; then echo "CHECK PASS"; else echo "CHECK FAIL"; fi
exit "$fail"
