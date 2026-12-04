# QML のログ(console.* と LoggingCategory)を、画面なしで確認する最小サンプル。
# 自己完結の独立ビルド。上の階層の CMakeLists.txt には依存しない。
#   cmake -S qt-logging/04_qml -B <build> -G Ninja -DCMAKE_BUILD_TYPE=Release \
#         -DCMAKE_PREFIX_PATH=~/Qt/<版>/gcc_64
cmake_minimum_required(VERSION 3.21)
project(qt_logging_qml LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# QQmlEngine / QQmlComponent は Qt6::Qml。QCoreApplication で動くので Gui とプラットフォームプラグインは不要。
find_package(Qt6 REQUIRED COMPONENTS Core Qml)

add_executable(qml_logging main.cpp)
target_link_libraries(qml_logging PRIVATE Qt6::Core Qt6::Qml)
# %{file}/%{line}/%{function} を Release でも取りたいときは -DLOG_CONTEXT=ON
option(LOG_CONTEXT "Define QT_MESSAGELOGCONTEXT" OFF)
if(LOG_CONTEXT)
    target_compile_definitions(qml_logging PRIVATE QT_MESSAGELOGCONTEXT)
endif()
