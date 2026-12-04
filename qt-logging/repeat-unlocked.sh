#!/usr/bin/env bash
# 排他なしの QFile 共有(handler file 0)を繰り返し実行し、終了コードと行の状態を並べる。
# 意図的にクラッシュしうる実験。明示して実行するときだけ使う(check.sh、run-checks.sh は呼ばない)。
# 使い方: repeat-unlocked.sh <ビルドディレクトリ> <Qt の lib ディレクトリ> <回数>
# 各回に外部 timeout(120 秒)を付け、コアダンプは作らない(ulimit -c 0 と、handler 側の RLIMIT_CORE)。
# 結果は観察であり、クラッシュの保証でも、クラッシュしないことの保証でもない。
set -u
[ "$#" -eq 3 ] || { echo "usage: $0 <build-dir> <qt-lib-dir> <count>" >&2; exit 2; }
[ -x "$1/handler" ] || { echo "error: $1/handler not found (build first)" >&2; exit 2; }
[ -d "$2" ] || { echo "error: Qt lib dir not found: $2" >&2; exit 2; }
case "$3" in ''|*[!0-9]*) echo "error: count must be a number" >&2; exit 2;; esac
H=$(realpath "$1")/handler; export LD_LIBRARY_PATH="$2"
unset QT_LOGGING_RULES QT_LOGGING_CONF QT_MESSAGE_PATTERN QT_LOGGING_DEBUG \
      QT_FATAL_WARNINGS QT_FATAL_CRITICALS QT_FORCE_STDERR_LOGGING
W=$(mktemp -d "${TMPDIR:-/tmp}/qt-logging-repeat.XXXXXX") || exit 2
trap 'rm -rf -- "$W"' EXIT
trap 'exit 130' INT TERM
ulimit -c 0
for i in $(seq 1 "$3"); do
  timeout 120 "$H" file 0 "$W/u.log" --allow-crash >/dev/null 2>&1; rc=$?
  echo "run$i: exit=$rc lines=$(wc -l < "$W/u.log") bad=$(grep -vcE '^T[0-3] line [0-9]{5} x{40}$' "$W/u.log")"
done
