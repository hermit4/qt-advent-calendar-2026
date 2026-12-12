cmake_minimum_required(VERSION 3.21)
project(qt_thread_sync_2 LANGUAGES CXX)

# GCC(g++)と Linux で確認したサンプル。Qt 6.6 以降が必要(QDeadlineTimer を取る tryLock 系を使うため)
find_package(Qt6 6.6 REQUIRED COMPONENTS Core Concurrent)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC OFF)

# 競合の再現(データ競合と論理的な競合)
add_executable(race_demo race_demo.cpp)
target_link_libraries(race_demo PRIVATE Qt6::Core)

# QReadWriteLock の性質(並列読み取り、書き込み優先、読み取りから書き込みへの変更)
add_executable(rwlock_demo rwlock_demo.cpp)
target_link_libraries(rwlock_demo PRIVATE Qt6::Core)

# Read-Write Lock パターンの最小の例(共有キャッシュ)
add_executable(rwlock_cache rwlock_cache.cpp)
target_link_libraries(rwlock_cache PRIVATE Qt6::Core)

# QMutex と QReadWriteLock の比較(参考値)
add_executable(rwlock_bench rwlock_bench.cpp)
target_link_libraries(rwlock_bench PRIVATE Qt6::Core)

# QThreadStorage をどのスレッドで使えるか
add_executable(tss_demo tss_demo.cpp)
target_link_libraries(tss_demo PRIVATE Qt6::Core Qt6::Concurrent)

# タイムアウト付きのロック、QSemaphoreReleaser、wait の条件確認
add_executable(timeout_demo timeout_demo.cpp)
target_link_libraries(timeout_demo PRIVATE Qt6::Core)

# C++ 標準ライブラリとの組み合わせ(ビルドできるかの確認が中心)
add_executable(std_interop std_interop.cpp)
target_link_libraries(std_interop PRIVATE Qt6::Core)

# 非ポインタの QThreadStorage の警告確認用。ビルドは明示したときだけ(cmake --build . --target tss_trivial)
add_executable(tss_trivial EXCLUDE_FROM_ALL tss_trivial.cpp)
target_link_libraries(tss_trivial PRIVATE Qt6::Core)

find_package(Threads REQUIRED)
foreach(t race_demo rwlock_demo rwlock_cache rwlock_bench tss_demo timeout_demo std_interop tss_trivial)
    target_link_libraries(${t} PRIVATE Threads::Threads)
    target_compile_options(${t} PRIVATE -Wall -Wextra)
endforeach()
