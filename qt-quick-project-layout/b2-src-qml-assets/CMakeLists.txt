cmake_minimum_required(VERSION 3.16)
project(layout_b2 VERSION 0.1 LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS Quick)
qt_standard_project_setup(REQUIRES 6.8)

qt_add_executable(appLayoutB2 src/main.cpp)

# シングルトンは、qt_add_qml_module より前に、ファイルへ QT_QML_SINGLETON_TYPE を付ける
set_source_files_properties(qml/style/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

# QML_FILES(QML)・SOURCES(C++)・RESOURCES(画像など QML 以外)は、別々の引数に書く。
# QT_RESOURCE_ALIAS は使っていない。画像のリソースパスはソースの相対パスのまま(README)
qt_add_qml_module(appLayoutB2
    URI layoutb2
    VERSION 1.0
    QML_FILES
        qml/Main.qml
        qml/components/Card.qml
        qml/pages/HomePage.qml
        qml/style/Theme.qml
    SOURCES
        src/counter.h
        src/counter.cpp
    RESOURCES
        assets/images/dot.svg
)

# 生成される型登録のコードは、ヘッダーを #include "counter.h" と書く。
# ヘッダーが src/ にあるので、src/ を include パスに足す(足さないと、ビルドで 'Counter' was not declared)
target_include_directories(appLayoutB2 PRIVATE src)
target_link_libraries(appLayoutB2 PRIVATE Qt6::Quick)
