qt_add_executable(linkdeckd main.cpp Service.cpp)
target_link_libraries(linkdeckd PRIVATE linkdeck_core linkdeck_secret_store
    linkdeck_network Qt6::DBus Qt6::Network)
install(TARGETS linkdeckd RUNTIME DESTINATION bin)
