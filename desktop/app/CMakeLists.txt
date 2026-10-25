find_path(QRENCODE_INCLUDE_DIR qrencode.h REQUIRED)
find_library(QRENCODE_LIBRARY qrencode REQUIRED)

qt_add_executable(linkdeck main.cpp ServiceClient.cpp DeviceListModel.cpp PairingQr.cpp)
target_include_directories(linkdeck PRIVATE "${QRENCODE_INCLUDE_DIR}")
target_link_libraries(linkdeck PRIVATE Qt6::Concurrent Qt6::Core Qt6::DBus Qt6::Qml Qt6::Quick Qt6::Widgets
    "${QRENCODE_LIBRARY}")

set_source_files_properties(qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(linkdeck
    URI LinkDeck
    VERSION 1.0
    SOURCES PairingQr.h
    QML_FILES
        qml/Main.qml
        qml/Theme.qml
        qml/NavButton.qml
        qml/PairingDialog.qml
        qml/PhotosView.qml
)

install(TARGETS linkdeck RUNTIME DESTINATION bin)
