find_path(QRENCODE_INCLUDE_DIR qrencode.h REQUIRED)
find_library(QRENCODE_LIBRARY qrencode REQUIRED)

qt_add_executable(linkdeck main.cpp ../adapters/audio/CallDucking.cpp LiveClipboard.cpp TrayController.cpp ServiceClient.cpp DeviceListModel.cpp PairingQr.cpp
    CommunicationController.cpp CommunicationFormat.cpp SnapshotListModel.cpp)
target_include_directories(linkdeck PRIVATE "${QRENCODE_INCLUDE_DIR}")
target_link_libraries(linkdeck PRIVATE Qt6::Concurrent Qt6::Core Qt6::DBus Qt6::Qml Qt6::Quick Qt6::Widgets
    "${QRENCODE_LIBRARY}")

set_source_files_properties(qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(linkdeck
    URI LinkDeck
    VERSION 1.0
    SOURCES LiveClipboard.h PairingQr.h CommunicationController.h SnapshotListModel.h
    QML_FILES
        qml/Main.qml
        qml/GlobalSearch.qml
        qml/HomePane.qml
        qml/ConnectionDialog.qml
        qml/ShareDialog.qml
        qml/ClipboardPane.qml
        qml/PhoneSidebar.qml
        qml/AppHeader.qml
        qml/ContextListPane.qml
        qml/PhotosView.qml
        qml/TransfersPane.qml
        qml/FileSendDialog.qml
        qml/SettingsPane.qml
        qml/UnpairDialog.qml
        qml/WindowChrome.qml
        qml/WindowResizeEdges.qml
        qml/Theme.qml
        qml/NavButton.qml
        qml/LineIcon.qml
        qml/IconButton.qml
        qml/PersonAvatar.qml
        qml/AppIcon.qml
        qml/PeopleRow.qml
        qml/NotificationCard.qml
        qml/NotificationCenter.qml
        qml/CallWindow.qml
        qml/CallControl.qml
        qml/MessageComposer.qml
        qml/PhoneConnection.qml
        qml/AmbientBackdrop.qml
        qml/GlassSurface.qml
        qml/SettingsToggle.qml
        qml/PairingDialog.qml
        qml/PhonePeopleView.qml
        qml/PhonePreview.qml
        qml/CompactPhoneRail.qml
        qml/PhoneActions.qml
        qml/ContactDialer.qml
    RESOURCES
        qml/assets/linkdeck.svg
        qml/assets/home-landscape.svg
        qml/assets/phone-wallpaper.svg
)

install(TARGETS linkdeck RUNTIME DESTINATION bin)
install(FILES qml/assets/linkdeck.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
