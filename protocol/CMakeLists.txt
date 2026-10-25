add_library(linkdeck_protocol STATIC Envelope.cpp)
target_include_directories(linkdeck_protocol PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(linkdeck_protocol PUBLIC Qt6::Core)
