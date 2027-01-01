add_library(corei_gx_online_public INTERFACE)
add_library(corei_gx_online_private INTERFACE)

target_include_directories(corei_gx_online_public INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/Include)

target_sources(corei_gx_online_private INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/Include/Definitive/Online/OnlineLifecycle.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/OnlineLifecycle.cpp
)
