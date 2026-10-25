cmake_minimum_required(VERSION 3.25)
project(LinkDeck VERSION 0.1.0 LANGUAGES CXX)
include(GNUInstallDirs)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

find_package(Qt6 6.10 REQUIRED COMPONENTS Concurrent Core DBus Gui Network Qml Quick Sql Test Widgets)
find_package(OpenSSL REQUIRED)
qt_standard_project_setup(REQUIRES 6.10)

enable_testing()
add_subdirectory(protocol)
add_subdirectory(desktop)
add_subdirectory(tests)

configure_file(packaging/deb/linkdeckd.service.in
    ${CMAKE_CURRENT_BINARY_DIR}/linkdeckd.service @ONLY)
configure_file(packaging/deb/org.linkdeck.Service1.service.in
    ${CMAKE_CURRENT_BINARY_DIR}/org.linkdeck.Service1.service @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/linkdeckd.service DESTINATION lib/systemd/user)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/org.linkdeck.Service1.service
    DESTINATION ${CMAKE_INSTALL_DATADIR}/dbus-1/services)
install(FILES packaging/deb/linkdeck.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
