add_subdirectory(Dependencies)
add_subdirectory(Core)

if(RTS_BUILD_ZEROHOUR)
    add_executable(z_googletest)
    target_link_libraries(z_googletest PRIVATE
        corei_googletest
        z_gameenginedevice
        zi_always
        # The same as for the game, see Game/Code/Main. The old audio library is not a part of it.
        core_debug
        d3dx8
        deps_bink
        dxguid
        $<$<BOOL:${SAGE_USE_SDL3}>:sdl3lib>
    )
    add_test(NAME z_googletest COMMAND z_googletest)
endif()

if(RTS_BUILD_GENERALS)
    add_executable(g_googletest)
    target_link_libraries(g_googletest PRIVATE
        corei_googletest
        g_gameenginedevice
        g_wwaudio
        gi_always
    )
    add_test(NAME g_googletest COMMAND g_googletest)
endif()

# Standalone cross-platform graphics driver factory test (free of Windows-only WWAudio)
add_executable(graphics_driver_test
    Core/Definitive/Drivers/D3D8FormatUtilsTest.cpp
    Core/Definitive/Drivers/D3D8FrontendTest.cpp
    Core/Definitive/Drivers/D3D8ShaderIRTest.cpp
    Core/Definitive/Drivers/D3D8VertexLayoutTest.cpp
    Core/Definitive/Drivers/D3D11DriverTest.cpp
    Core/Definitive/Drivers/GpuSelectionTest.cpp
    Core/Definitive/Drivers/GraphicsDriverFactoryTest.cpp
    Core/Definitive/Drivers/MetalDriverTest.cpp
    Core/Definitive/Drivers/OpenGLDriverTest.cpp
    Core/Definitive/Drivers/VulkanDriverTest.cpp
    Core/Definitive/Drivers/WebGLDriverTest.cpp
    $<$<NOT:$<BOOL:${SAGE_GFX_WEBGL2}>>:${CMAKE_SOURCE_DIR}/Core/Definitive/Drivers/Graphics/WebGL/Source/WebGLShaders.cpp>
)
set_property(TARGET graphics_driver_test PROPERTY CXX_STANDARD 20)
target_include_directories(graphics_driver_test PRIVATE
    ${CMAKE_SOURCE_DIR}/Core/Libraries/Source/WWVegas/WWLib
    $<$<BOOL:${SAGE_GFX_D3D11}>:${CMAKE_SOURCE_DIR}/Core/Definitive/Drivers/Graphics/D3D11/Include>
    $<$<BOOL:${SAGE_GFX_METAL}>:${CMAKE_SOURCE_DIR}/Core/Definitive/Drivers/Graphics/Metal/Include>
    $<$<BOOL:${SAGE_GFX_OPENGL}>:${CMAKE_SOURCE_DIR}/Core/Definitive/Drivers/Graphics/OpenGL/Include>
    $<$<BOOL:${SAGE_GFX_VULKAN}>:${CMAKE_SOURCE_DIR}/Core/Definitive/Drivers/Graphics/Vulkan/Include>
    ${CMAKE_SOURCE_DIR}/Core/Definitive/Drivers/Graphics/WebGL/Include
)
target_link_libraries(graphics_driver_test PRIVATE
    core_config
    corei_graphics_driver_public
    core_gfx_d3d8_frontend
    d3d8_headers
    GTest::gtest
    GTest::gtest_main
)
add_test(NAME graphics_driver_test COMMAND graphics_driver_test)

# Rigid bodies of the picture. No game is needed for it.
add_executable(physics_test
    Core/Definitive/Physics/BreakerTest.cpp
    Core/Definitive/Physics/PhysicsWorldTest.cpp
    Core/Definitive/Physics/RideTest.cpp
)
set_property(TARGET physics_test PROPERTY CXX_STANDARD 20)
target_link_libraries(physics_test PRIVATE
    core_definitive_physics
    GTest::gtest
    GTest::gtest_main
)
add_test(NAME physics_test COMMAND physics_test)
