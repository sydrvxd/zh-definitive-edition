# GeneralsX @refactor fbraz3 17/12/2026 Modular AI Strategy Subsystem

add_library(corei_definitive_ai_public INTERFACE)
add_library(corei_definitive_ai_private INTERFACE)

target_include_directories(corei_definitive_ai_public INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/Include
)

target_sources(corei_definitive_ai_private INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/Include/Definitive/AI/AIStrategyFactory.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Include/Definitive/AI/AIStrategyRegistry.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Include/Definitive/AI/GuestAIStrategy.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Include/Definitive/AI/IAIStrategy.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Include/Definitive/AI/PlainAIStrategy.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/AIStrategyFactory.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/GuestAIStrategy.cpp
)

target_include_directories(corei_definitive_ai_private INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/Include
)

add_subdirectory(Maverick)
target_link_libraries(corei_definitive_ai_private INTERFACE corei_definitive_ai_maverick_private)
