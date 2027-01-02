# Core GameEngine code needs a game to compile, so g_googletest and z_googletest compile these sources.
set(COREI_GOOGLETEST_SRC
    GoogleTestMain.cpp
    Definitive/Drivers/D3D8FormatUtilsTest.cpp
    Definitive/Drivers/D3D8FrontendTest.cpp
    Definitive/Drivers/D3D8ShaderIRTest.cpp
    Definitive/Drivers/D3D8VertexLayoutTest.cpp
    Definitive/Drivers/D3D11DriverTest.cpp
    Definitive/Drivers/GpuSelectionTest.cpp
    Definitive/Drivers/GraphicsDriverFactoryTest.cpp
    Definitive/Drivers/MetalDriverTest.cpp
    Definitive/Drivers/OpenGLDriverTest.cpp
    Definitive/Drivers/VulkanDriverTest.cpp
    Definitive/Platform/UpdateTest.cpp
    GameEngine/Common/AsciiStringTest.cpp
    GameEngine/Common/BIGFileSystemTest.cpp
    GameEngine/Common/FileSystemTest.cpp
    GameEngine/Common/FileSystemTestFixture.h
    GameEngine/Common/AuthoredGameplayTimingTest.cpp
    GameEngine/Common/FixedSimulationProfileTest.cpp
    GameEngine/Common/FrameRateLimitTest.cpp
    GameEngine/Common/INITest.cpp
    GameEngine/Common/LanResyncPacketsTest.cpp
    GameEngine/Common/ReplayChecksumTimingTest.cpp
    GameEngine/Common/SimulationTimingTest.cpp
    GameEngine/Common/VisualTimingTest.cpp
    GameEngine/Common/XferUnicodeStringTest.cpp
    GameEngine/GameClient/DisplayStringDummyTest.cpp
    GameEngine/GameLogic/PathfindTieBreakingTest.cpp
    GameEngine/GameNetwork/ConnectionTest.cpp
    GameEngine/GameNetwork/LANDiscoveryPeersTest.cpp
    GameEngine/GameNetwork/LANSimulationRateTest.cpp
    GameEngineDevice/StdDevice/Common/StdLocalFileSystemTest.cpp
    Libraries/Compression/CompressionManagerTest.cpp
    Libraries/WWVegas/WW3D2/TextureAtlasTest.cpp
    Libraries/WWVegas/WW3D2/hlod_test.cpp
    Libraries/WWVegas/WWMath/ExactSqrtTest.cpp
    Libraries/WWVegas/WWMath/WWMathCalls.h
    Libraries/WWVegas/WWMath/WWMathDumps.h
    Libraries/WWVegas/WWMath/WWMathKeys.h
    Libraries/WWVegas/WWMath/WWMathTest.cpp
    Libraries/WWVegas/WWMath/WWMathTestCase.h
)

# These objects need the old audio library, which is not a part of the game with miniaudio or OpenAL.
if(NOT SAGE_USE_MINIAUDIO AND NOT SAGE_USE_OPENAL)
    list(APPEND COREI_GOOGLETEST_SRC Libraries/WWVegas/WW3D2/soundrobj_test.cpp)
endif()

add_library(corei_googletest INTERFACE)

target_sources(corei_googletest INTERFACE ${COREI_GOOGLETEST_SRC})
if(SAGE_USE_MINIAUDIO AND RTS_BUILD_OPTION_FFMPEG AND NOT EMSCRIPTEN)
    target_sources(corei_googletest INTERFACE GameEngineDevice/MiniAudioMusicStreamTest.cpp GameEngineDevice/SampleLoaderTest.cpp)
    target_include_directories(corei_googletest INTERFACE
        ${CMAKE_SOURCE_DIR}/Core/Definitive/Drivers/Audio/Miniaudio/Include
    )
    target_link_libraries(corei_googletest INTERFACE
        miniaudio_lib
    )
endif()

if(SAGE_GFX_D3D11)
    target_include_directories(corei_googletest INTERFACE
        ${CMAKE_SOURCE_DIR}/Core/Definitive/Drivers/Graphics/D3D11/Include
    )
endif()

if(SAGE_GFX_METAL)
    target_include_directories(corei_googletest INTERFACE
        ${CMAKE_SOURCE_DIR}/Core/Definitive/Drivers/Graphics/Metal/Include
    )
endif()

if(SAGE_GFX_OPENGL)
    target_include_directories(corei_googletest INTERFACE
        ${CMAKE_SOURCE_DIR}/Core/Definitive/Drivers/Graphics/OpenGL/Include
    )
endif()

if(SAGE_GFX_VULKAN)
    target_include_directories(corei_googletest INTERFACE
        ${CMAKE_SOURCE_DIR}/Core/Definitive/Drivers/Graphics/Vulkan/Include
    )
endif()

target_link_libraries(corei_googletest INTERFACE
    comctl32
    core_gfx_d3d8_frontend
    d3d8_headers
    depsi_googletest
    GTest::gtest
    imm32
    vfw32
    winmm
)
