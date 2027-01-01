# GeneralsX @refactor fbraz3 17/12/2026 Modular Maverick AI Strategy

add_library(corei_definitive_ai_maverick_private INTERFACE)

target_include_directories(corei_definitive_ai_maverick_private INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/Include
)

target_sources(corei_definitive_ai_maverick_private INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/Include/Definitive/AI/Maverick/MaverickAIStrategy.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Include/Definitive/AI/Maverick/MaverickArmy.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Include/Definitive/AI/Maverick/MaverickCapture.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Include/Definitive/AI/Maverick/MaverickCare.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Include/Definitive/AI/Maverick/MaverickGap.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Include/Definitive/AI/Maverick/MaverickHeroes.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Include/Definitive/AI/Maverick/MaverickProduction.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Include/Definitive/AI/Maverick/MaverickStrategy.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Include/Definitive/AI/Maverick/MaverickTools.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/MaverickAIStrategy.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/MaverickArmy.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/MaverickCapture.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/MaverickCare.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/MaverickHeroes.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/MaverickProduction.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/MaverickStrategy.cpp
)
