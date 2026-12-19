cmake_minimum_required(VERSION 3.16)
project(layout_b VERSION 0.1 LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS Quick)
qt_standard_project_setup(REQUIRES 6.8)

qt_add_executable(appLayoutB main.cpp)

# シングルトンは、qt_add_qml_module より前に、ファイルへ QT_QML_SINGLETON_TYPE を付ける
set_source_files_properties(style/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_qml_module(appLayoutB
    URI layoutb
    VERSION 1.0
    QML_FILES
        Main.qml
        components/Card.qml
        style/Theme.qml
    RESOURCES
        images/dot.svg
)

target_link_libraries(appLayoutB PRIVATE Qt6::Quick)
