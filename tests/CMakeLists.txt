qt_add_executable(test_protocol test_protocol.cpp)
target_link_libraries(test_protocol PRIVATE linkdeck_protocol Qt6::Test)
add_test(NAME protocol COMMAND test_protocol)
target_compile_definitions(test_protocol PRIVATE
    LINKDECK_FIXTURE_DIR="${PROJECT_SOURCE_DIR}/protocol/fixtures")

qt_add_executable(test_repository test_repository.cpp)
target_link_libraries(test_repository PRIVATE linkdeck_core Qt6::Test)
add_test(NAME repository COMMAND test_repository)

qt_add_executable(test_communication_format test_communication_format.cpp
    ${PROJECT_SOURCE_DIR}/desktop/app/CommunicationFormat.cpp)
target_include_directories(test_communication_format PRIVATE ${PROJECT_SOURCE_DIR}/desktop/app)
target_link_libraries(test_communication_format PRIVATE Qt6::Core Qt6::Test)
add_test(NAME communication_format COMMAND test_communication_format)

qt_add_executable(test_snapshot_list test_snapshot_list.cpp
    ${PROJECT_SOURCE_DIR}/desktop/app/SnapshotListModel.cpp)
target_include_directories(test_snapshot_list PRIVATE ${PROJECT_SOURCE_DIR}/desktop/app)
target_link_libraries(test_snapshot_list PRIVATE Qt6::Qml Qt6::Test)
add_test(NAME snapshot_list COMMAND test_snapshot_list)

qt_add_executable(test_file_receiver test_file_receiver.cpp)
target_link_libraries(test_file_receiver PRIVATE linkdeck_core Qt6::Test)
add_test(NAME file_receiver COMMAND test_file_receiver)

qt_add_executable(test_identity test_identity.cpp)
target_link_libraries(test_identity PRIVATE linkdeck_core Qt6::Test)
add_test(NAME identity COMMAND test_identity)

qt_add_executable(test_identity_vault test_identity_vault.cpp)
target_link_libraries(test_identity_vault PRIVATE linkdeck_core Qt6::Test)
add_test(NAME identity_vault COMMAND test_identity_vault)

qt_add_executable(test_network_pairing test_network_pairing.cpp)
target_link_libraries(test_network_pairing PRIVATE linkdeck_network Qt6::Test Qt6::Network)
add_test(NAME network_pairing COMMAND test_network_pairing)

find_program(DBUS_RUN_SESSION dbus-run-session)
find_program(BUSCTL busctl)
if(DBUS_RUN_SESSION AND BUSCTL)
    qt_add_executable(test_service_notifications test_service_notifications.cpp
        ${PROJECT_SOURCE_DIR}/desktop/daemon/Service.cpp)
    target_include_directories(test_service_notifications PRIVATE ${PROJECT_SOURCE_DIR}/desktop/daemon)
    target_link_libraries(test_service_notifications PRIVATE linkdeck_network Qt6::DBus Qt6::Test)
    add_test(NAME service_notifications
        COMMAND ${DBUS_RUN_SESSION} -- $<TARGET_FILE:test_service_notifications>)
    qt_add_executable(test_communication_controller test_communication_controller.cpp
        ${PROJECT_SOURCE_DIR}/desktop/adapters/audio/CallDucking.cpp
        ${PROJECT_SOURCE_DIR}/desktop/app/CommunicationController.cpp
        ${PROJECT_SOURCE_DIR}/desktop/app/CommunicationFormat.cpp)
    target_include_directories(test_communication_controller PRIVATE ${PROJECT_SOURCE_DIR}/desktop/app)
    target_link_libraries(test_communication_controller PRIVATE Qt6::Core Qt6::DBus Qt6::Qml Qt6::Test)
    add_test(NAME communication_controller
        COMMAND ${DBUS_RUN_SESSION} -- $<TARGET_FILE:test_communication_controller>)
    qt_add_executable(test_service_client test_service_client.cpp
        ${PROJECT_SOURCE_DIR}/desktop/app/ServiceClient.cpp
        ${PROJECT_SOURCE_DIR}/desktop/app/DeviceListModel.cpp)
    target_include_directories(test_service_client PRIVATE ${PROJECT_SOURCE_DIR}/desktop/app)
    target_link_libraries(test_service_client PRIVATE Qt6::Concurrent Qt6::DBus Qt6::Qml Qt6::Widgets Qt6::Test)
    add_test(NAME service_client COMMAND ${DBUS_RUN_SESSION} -- $<TARGET_FILE:test_service_client>)
    set_tests_properties(service_client PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QPA_PLATFORMTHEME=generic")

    qt_add_executable(test_ui_layout test_ui_layout.cpp
        ${PROJECT_SOURCE_DIR}/desktop/app/LiveClipboard.cpp
        ${PROJECT_SOURCE_DIR}/desktop/app/TrayController.cpp
        ${PROJECT_SOURCE_DIR}/desktop/app/ServiceClient.cpp
        ${PROJECT_SOURCE_DIR}/desktop/app/DeviceListModel.cpp
        ${PROJECT_SOURCE_DIR}/desktop/adapters/audio/CallDucking.cpp
        ${PROJECT_SOURCE_DIR}/desktop/app/CommunicationController.cpp
        ${PROJECT_SOURCE_DIR}/desktop/app/CommunicationFormat.cpp
        ${PROJECT_SOURCE_DIR}/desktop/app/PairingQr.cpp
        ${PROJECT_SOURCE_DIR}/desktop/app/SnapshotListModel.cpp)
    target_include_directories(test_ui_layout PRIVATE ${PROJECT_SOURCE_DIR}/desktop/app)
    target_link_libraries(test_ui_layout PRIVATE Qt6::Concurrent Qt6::DBus Qt6::Quick Qt6::Widgets Qt6::Test qrencode)
    # Exercise the actual application QML, including its normal import paths.
    get_target_property(linkdeck_qml_files linkdeck QT_QML_MODULE_QML_FILES)
    qt_add_resources(test_ui_layout ui_sources PREFIX "/qt/qml/LinkDeck"
        BASE "${PROJECT_SOURCE_DIR}/desktop/app"
        FILES ${linkdeck_qml_files}
              ${PROJECT_SOURCE_DIR}/desktop/app/qml/assets/linkdeck.svg
              ${PROJECT_SOURCE_DIR}/desktop/app/qml/assets/home-landscape.svg
              ${PROJECT_SOURCE_DIR}/desktop/app/qml/assets/phone-wallpaper.svg)
    qt_add_resources(test_ui_layout ui_imports PREFIX "/qt/qml/LinkDeck"
        BASE "${PROJECT_BINARY_DIR}/desktop/app/LinkDeck"
        FILES ${PROJECT_BINARY_DIR}/desktop/app/LinkDeck/qmldir
              ${PROJECT_BINARY_DIR}/desktop/app/LinkDeck/qml/qmldir)
    add_dependencies(test_ui_layout linkdeck)
    add_test(NAME ui_layout COMMAND ${DBUS_RUN_SESSION} -- $<TARGET_FILE:test_ui_layout>)
    set_tests_properties(ui_layout PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_QPA_PLATFORMTHEME=generic")
    add_test(NAME daemon_lifecycle
        COMMAND ${DBUS_RUN_SESSION} -- bash
            ${CMAKE_CURRENT_SOURCE_DIR}/integration_daemon.sh $<TARGET_FILE:linkdeckd>)
endif()
