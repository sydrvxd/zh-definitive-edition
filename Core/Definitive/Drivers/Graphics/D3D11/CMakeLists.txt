# GeneralsX @feature Antigravity 10/12/2026 Native Windows Direct3D 11 graphics driver

set_source_files_properties(
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/D3D11Backend.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/D3D11Effects.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/D3D11SceneLight.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/D3D11GraphicsDriver.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/D3D11Landscape.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/D3D11Plants.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/D3D11Weather.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/D3D11Grass.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/D3D11Air.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/D3D11TextureStream.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/D3D11ShaderCache.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/D3D11Shaders.cpp
    TARGET_DIRECTORY core_graphics_driver
    PROPERTIES
        COMPILE_DEFINITIONS NOMINMAX
)

target_sources(core_graphics_driver PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/Include/D3D11Backend.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Include/D3D11Effects.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Include/D3D11SceneLight.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Include/SceneSharedHlsl.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Include/WaterHlsl.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Include/D3D11GraphicsDriver.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Include/D3D11Landscape.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Include/D3D11Plants.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Include/D3D11Weather.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Include/D3D11Grass.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Include/D3D11Air.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Include/D3D11TextureStream.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Include/D3D11Shaders.h
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/D3D11Backend.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/D3D11Effects.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/D3D11SceneLight.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/D3D11GraphicsDriver.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/D3D11Landscape.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/D3D11Plants.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/D3D11Weather.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/D3D11Grass.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/D3D11Air.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/D3D11TextureStream.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/D3D11ShaderCache.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/D3D11Shaders.cpp
)

target_include_directories(core_graphics_driver PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/Include
)

target_link_libraries(core_graphics_driver PRIVATE
    core_gfx_d3d8_frontend
)
