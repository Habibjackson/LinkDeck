qt_add_executable(test_protocol test_protocol.cpp)
target_link_libraries(test_protocol PRIVATE linkdeck_protocol Qt6::Test)
add_test(NAME protocol COMMAND test_protocol)
target_compile_definitions(test_protocol PRIVATE
    LINKDECK_FIXTURE_DIR="${PROJECT_SOURCE_DIR}/protocol/fixtures")

qt_add_executable(test_repository test_repository.cpp)
target_link_libraries(test_repository PRIVATE linkdeck_core Qt6::Test)
add_test(NAME repository COMMAND test_repository)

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
    add_test(NAME daemon_lifecycle
        COMMAND ${DBUS_RUN_SESSION} -- bash
            ${CMAKE_CURRENT_SOURCE_DIR}/integration_daemon.sh $<TARGET_FILE:linkdeckd>)
endif()
