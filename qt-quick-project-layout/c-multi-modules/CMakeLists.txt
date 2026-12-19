cmake_minimum_required(VERSION 3.16)
project(layout_c VERSION 0.1 LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS Quick)
qt_standard_project_setup(REQUIRES 6.8)

# ディレクトリ名 = URI。モジュールごとに CMakeLists.txt を持つ
add_subdirectory(Core)
add_subdirectory(Ui)

qt_add_executable(appLayoutC app/main.cpp)

# 静的ライブラリ版のモジュールは、<ターゲット名>plugin もリンクする
target_link_libraries(appLayoutC PRIVATE
    Qt6::Quick
    Coreplugin
    Uiplugin
)
