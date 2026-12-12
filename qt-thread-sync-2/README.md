# Qt のスレッド同期(その2)のサンプル

Qt 6 の `QReadWriteLock`、`QThreadStorage`、タイムアウト付きのロック、`QWaitCondition`、C++ 標準ライブラリとの組み合わせを、コンソールアプリで確認するサンプルです。教育用の小さなコードであり、汎用のライブラリではありません。

**意図的にデータ競合やデッドロックを起こすモードがあります**(危険性は各ファイルの冒頭に書いてあります)。止まるモードは外部の `timeout` で止めます。

## 環境

| 項目 | 内容 |
|---|---|
| 対象の Qt | 6.8.3 と 6.12.0(Core と、`tss_demo` だけ Concurrent。GUI は使わない) |
| 動作を確認した環境 | Ubuntu 24.04 x86_64、gcc 13.3.0、CMake、Ninja |
| 必要なもの | C++20 コンパイラ、CMake 3.21 以上、Qt 6.6 以降(`QDeadlineTimer` を取る `tryLock` 系を使うため) |
| ビルドの方法 | CMake(qmake は使わない) |

GCC と Linux で確認したサンプルです。Qt 5、他の OS、実機では確認していません。

## ビルドと実行

```
cmake -S qt-thread-sync-2 -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug \
      -DCMAKE_PREFIX_PATH=$HOME/Qt/6.8.3/gcc_64
cmake --build build
./qt-thread-sync-2/run_all.sh build
```

- `run_all.sh` は各サンプルを順に実行します。終了コード 124 は `timeout` による停止で、止まるモード(`deadlock`、`upgrade-hang`)では期待どおりです
- `race_demo data-race` と `tss_demo not-protection` は意図的な競合で、値に意味はありません
- `rwlock_bench` は時間がかかるので `run_all.sh` に含めていません。使い方は `run_all.sh` の末尾にあります
- `tss_trivial` は警告の確認用で、`cmake --build build --target tss_trivial` で明示したときだけビルドします

## 実行ファイル

| 実行ファイル | 目的 |
|---|---|
| `race_demo` | 競合の再現(データ競合と論理的な競合) |
| `rwlock_demo`、`rwlock_cache` | `QReadWriteLock` の性質と、共有キャッシュの最小の例 |
| `rwlock_bench` | `QMutex` と `QReadWriteLock` の比較(参考値) |
| `tss_demo`、`tss_trivial` | `QThreadStorage` をどのスレッドで使えるか |
| `timeout_demo` | タイムアウト付きのロック、`QSemaphoreReleaser`、`wait` の条件 |
| `std_interop` | C++ 標準ライブラリとの組み合わせ |
| `compile_fail_waitcondition*.cpp` | ビルドエラーになることの確認用(ビルド対象外) |

## ライセンス
MIT(リポジトリの `LICENSE`)です。依存している Qt 本体は別のライセンスです。
