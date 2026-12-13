cmake_minimum_required(VERSION 3.25)
project(LinkDeck VERSION 0.1.0 LANGUAGES CXX)
include(GNUInstallDirs)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(LINKDECK_WARNINGS "Build LinkDeck targets with strict compiler warnings" ON)
option(LINKDECK_WERROR "Treat LinkDeck compiler warnings as errors" OFF)
option(LINKDECK_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
if(LINKDECK_WARNINGS AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-Wall -Wextra -Wpedantic -Wshadow -Wnon-virtual-dtor
        -Woverloaded-virtual -Wcast-align -Wformat=2 -Wimplicit-fallthrough
        # Records rely on default member initializers for trailing fields.
        -Wno-missing-field-initializers)
    if(LINKDECK_WERROR)
        add_compile_options(-Werror)
    endif()
endif()
if(LINKDECK_SANITIZE AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
endif()

find_package(Qt6 6.10 REQUIRED COMPONENTS Concurrent Core DBus Gui Network Qml Quick Sql Test Widgets)
find_package(OpenSSL REQUIRED)
qt_standard_project_setup(REQUIRES 6.10)

enable_testing()
add_subdirectory(protocol)
add_subdirectory(desktop)
add_subdirectory(tests)

# Resolve the final prefix at install time. CPack stages Debian binaries
# under /usr even when the developer configured a /usr/local build.
configure_file(packaging/deb/install-services.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/install-services.cmake @ONLY)
install(SCRIPT ${CMAKE_CURRENT_BINARY_DIR}/install-services.cmake)
install(FILES packaging/deb/linkdeck.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/linkdeck)
install(FILES packaging/deb/copyright DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/linkdeck)

set(CPACK_GENERATOR DEB)
set(CPACK_PACKAGE_NAME linkdeck)
set(CPACK_PACKAGE_VENDOR "LinkDeck contributors")
set(CPACK_PACKAGE_CONTACT "LinkDeck contributors")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY
    "Private local-network phone companion for Linux")
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
set(CPACK_DEBIAN_PACKAGE_MAINTAINER "LinkDeck contributors")
set(CPACK_DEBIAN_PACKAGE_SECTION utils)
set(LINKDECK_QT_ABI "${Qt6_VERSION_MAJOR}.${Qt6_VERSION_MINOR}")
set(CPACK_DEBIAN_PACKAGE_DEPENDS
    "libc6, libstdc++6, libssl3t64, libqt6core6t64 (>= ${LINKDECK_QT_ABI}), libqt6concurrent6 (>= ${LINKDECK_QT_ABI}), libqt6dbus6 (>= ${LINKDECK_QT_ABI}), libqt6gui6 (>= ${LINKDECK_QT_ABI}), libqt6network6 (>= ${LINKDECK_QT_ABI}), libqt6qml6 (>= ${LINKDECK_QT_ABI}), libqt6quick6 (>= ${LINKDECK_QT_ABI}), libqt6sql6 (>= ${LINKDECK_QT_ABI}), libqt6widgets6 (>= ${LINKDECK_QT_ABI}), libqt6keychain1 (>= 0.15), libqrencode4, libqt6sql6-sqlite, qml6-module-qtquick, qml6-module-qtquick-window, qml6-module-qtquick-layouts, qml6-module-qtquick-templates, qml6-module-qtquick-controls, qml6-module-qtquick-dialogs, qt6-qpa-plugins, qt6-svg-plugins, qml6-module-qtquick-effects, qml6-module-qtcore")
set(CPACK_DEBIAN_PACKAGE_RECOMMENDS "avahi-daemon, pipewire-bin, bluez-obexd, gnome-keyring")
include(CPack)
