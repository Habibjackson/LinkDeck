add_library(linkdeck_core STATIC DeviceRepository.cpp DeviceSchema.cpp SafeFileReceiver.cpp
    DesktopIdentity.cpp IdentityVault.cpp)
target_include_directories(linkdeck_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(linkdeck_core PUBLIC Qt6::Core Qt6::Sql OpenSSL::Crypto linkdeck_protocol)
