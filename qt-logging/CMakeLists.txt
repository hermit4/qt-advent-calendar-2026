cmake_minimum_required(VERSION 3.21)
project(qt_logging_examples LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Qt 6 のコンソールアプリ(QCoreApplication)だけを使う。GUI・プラットフォームプラグインは不要。
find_package(Qt6 REQUIRED COMPONENTS Core)

# Release でも %{file}/%{line}/%{function} を取りたいときに ON にする
option(LOG_CONTEXT "Define QT_MESSAGELOGCONTEXT" OFF)

function(add_log_example name)
    add_executable(${name} ${ARGN})
    target_include_directories(${name} PRIVATE common)
    target_link_libraries(${name} PRIVATE Qt6::Core)
    if(LOG_CONTEXT)
        target_compile_definitions(${name} PRIVATE QT_MESSAGELOGCONTEXT)
    endif()
endfunction()

add_log_example(basic 01_basic/main.cpp)
add_log_example(rules 02_rules/main.cpp)
add_log_example(handler 03_handler/main.cpp)
add_log_example(extras 05_extras/main.cpp)   # qFatal、QT_FATAL_WARNINGS、%{backtrace}、qt.* の最小確認

# QT_NO_DEBUG_OUTPUT を定義した版(コンパイル時に qDebug を消す確認用)
add_executable(basic_nodebug 01_basic/main.cpp)
target_include_directories(basic_nodebug PRIVATE common)
target_link_libraries(basic_nodebug PRIVATE Qt6::Core)
target_compile_definitions(basic_nodebug PRIVATE QT_NO_DEBUG_OUTPUT)

# QML のログ(console.* と LoggingCategory)の最小サンプル。Qt の Qml モジュールが必要。
# 無い環境では、他のサンプルのビルドを止めずに、この 1 つだけ省く。
find_package(Qt6 QUIET COMPONENTS Qml)
if(Qt6Qml_FOUND)
    add_subdirectory(04_qml)
else()
    message(STATUS "Qt6 Qml module not found: skipping 04_qml")
endif()
