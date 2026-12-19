qt_add_library(Core STATIC)

qt_add_qml_module(Core
    URI Core
    VERSION 1.0
    SOURCES
        counter.h
        counter.cpp
)

target_link_libraries(Core PRIVATE Qt6::Quick)
