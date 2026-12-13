add_library(linkdeck_network STATIC
    NetworkServer.cpp
    NetworkServerMedia.cpp
    NetworkServerNotifications.cpp
    NetworkServerPeople.cpp
    NetworkServerPhone.cpp
    NetworkServerShare.cpp
    NetworkServerTransfer.cpp
    NetworkValidation.cpp
    DiscoveryPublisher.cpp)
target_include_directories(linkdeck_network PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(linkdeck_network PUBLIC linkdeck_core Qt6::Network Qt6::DBus Qt6::Gui)
