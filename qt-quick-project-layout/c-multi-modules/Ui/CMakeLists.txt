qt_add_library(Ui STATIC)

qt_add_qml_module(Ui
    URI Ui
    VERSION 1.0
    QML_FILES
        Main.qml
        Badge.qml
    DEPENDENCIES
        TARGET Core
)

target_link_libraries(Ui PRIVATE Qt6::Quick)
