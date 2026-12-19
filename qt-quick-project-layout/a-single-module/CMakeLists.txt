cmake_minimum_required(VERSION 3.16)
project(layout_a VERSION 0.1 LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS Quick)
qt_standard_project_setup(REQUIRES 6.8)

qt_add_executable(appLayoutA main.cpp)

qt_add_qml_module(appLayoutA
    URI small
    VERSION 1.0
    QML_FILES
        Main.qml
        Card.qml
)

target_link_libraries(appLayoutA PRIVATE Qt6::Quick)
