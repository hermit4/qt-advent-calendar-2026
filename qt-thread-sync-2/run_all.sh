#!/usr/bin/env bash
# ビルド済みの各サンプルを順に実行する(rwlock_bench は時間がかかるので含めない。末尾の使い方を参照)。
# 使い方: ./run_all.sh <ビルドディレクトリ>
# すべての実行に外部の timeout を付ける。止まるモード(deadlock、upgrade-hang)は短い timeout で止める。
# 終了コード 124 は timeout による停止(止まるモードでは期待どおり)。
# 意図的に競合するモード(race_demo data-race、tss_demo not-protection)は未定義動作で、値に意味はない。
# 二重解放(double free)など、プロセスを壊すおそれのある操作は実行しない。
set -u
B="${1:?build directory}"
export QT_QPA_PLATFORM=offscreen
run() { echo "\$ timeout -k 2 30 $*"; timeout -k 2 30 "$@"; echo "exit=$?"; }
run_hang() { echo "\$ timeout -k 2 3 $*"; timeout -k 2 3 "$@"; echo "exit=$?"; }

for i in 1 2 3; do run "$B/race_demo" data-race; done
run "$B/race_demo" locked
for i in $(seq 1 20); do timeout -k 2 30 "$B/race_demo" logical | tail -1; done | sort | uniq -c | sed 's/^/logical x20: /'
run "$B/race_demo" logical-fixed
run "$B/rwlock_demo" concurrent
run "$B/rwlock_demo" writer-priority
run "$B/rwlock_demo" upgrade
run "$B/rwlock_cache"
run_hang "$B/rwlock_demo" upgrade-hang
run "$B/tss_demo" kinds
run "$B/tss_demo" pool-reuse
run "$B/tss_demo" separation
run "$B/tss_demo" not-protection
run "$B/tss_demo" ownership
run "$B/tss_demo" storage-outlived
run "$B/tss_demo" storage-id-reuse
run "$B/tss_demo" exit-access
run "$B/tss_demo" main-exit
run "$B/tss_demo" main-exit-local
run "$B/timeout_demo" trylock
run "$B/timeout_demo" trylock-deadline
run "$B/timeout_demo" trylock-livelock-risk
run "$B/timeout_demo" slow-holder
run "$B/timeout_demo" ordered-scoped
run "$B/timeout_demo" ordered-explicit
run "$B/timeout_demo" semaphore
run "$B/timeout_demo" wait-timeout
run "$B/timeout_demo" wait-deadline
for i in 1 2 3 4 5; do timeout -k 2 30 "$B/timeout_demo" wait-if | tail -1; done
for i in 1 2 3 4 5; do timeout -k 2 30 "$B/timeout_demo" wait-while | tail -1; done
run_hang "$B/timeout_demo" deadlock
run "$B/std_interop"

# 性能の参考値(rwlock_bench)は、既定の条件で約 3 分かかる。別に、外部の timeout 付きで実行する:
#   timeout -k 5 900 "$B/rwlock_bench" 8 5 300 > bench-<Qt の版>-<日付>.csv
