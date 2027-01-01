cmake_minimum_required(VERSION 3.28)

# Use packagename_ROOT for FindPackage.
if(POLICY CMP0074)
    cmake_policy(SET CMP0074 NEW)
endif()

# Disable default MSVC setting CRT type so we can set it ourselves.
if(POLICY CMP0091)
    cmake_policy(SET CMP0091 NEW)
endif()

# Disable default MSVC warning level so we can set it ourselves.
if(POLICY CMP0092)
    cmake_policy(SET CMP0092 NEW)
endif()

# Allow specifying MSVC debug configurations.
#if(POLICY CMP0141)
#    cmake_policy(SET CMP0141 NEW)
#endif()

set(CMAKE_MODULE_PATH ${CMAKE_MODULE_PATH} "${CMAKE_SOURCE_DIR}/cmake/")

include(FeatureSummary)
include(CMakeDependentOption)

# We don't support in tree builds, so help people make the right choice.
if (CMAKE_BINARY_DIR STREQUAL CMAKE_SOURCE_DIR)
    message(FATAL_ERROR "Building in-source is not supported! Create a build dir and remove ${CMAKE_SOURCE_DIR}/CMakeCache.txt")
endif()

# Define VCPKG feature before the project block
# since they need to be initialized before the toolchain is
include(cmake/config-vcpkg.cmake)

# Top level project, doesn't really affect anything.
include(cmake/product.cmake)
project(Definitive VERSION ${PRODUCT_VERSION} LANGUAGES C CXX)

# GeneralsX @build BenderAI 10/02/2026
# Linux port: Make CompatLib headers globally accessible so Core libraries (WWLib, WWMath, etc.)
# can access platform compatibility types when building for non-Windows platforms
if(UNIX)
    include_directories(${CMAKE_SOURCE_DIR}/Core/Definitive/CompatLib/Include)
endif()

# Compiler cache (ccache) – must be included before compilers.cmake so the
# launcher is registered before CMake finalizes the compiler selection.
include(cmake/ccache.cmake)

# This file handles extra settings wanted/needed for different compilers.
include(cmake/compilers.cmake)

# Debug symbol stripping for Release builds (MinGW)
include(cmake/debug_strip.cmake)

include(FetchContent)

# GeneralsX @build Mr. Meeseeks 08/12/2026 Normalize graphics driver options early.
include(cmake/graphics-options.cmake)

# GeneralsX @feature Configure WebAssembly, WebGPU, and WebGL2 before backend selection.
if(EMSCRIPTEN)
    include(cmake/emscripten.cmake)
endif()

if(SAGE_GFX_WEBGPU)
    include(cmake/webgpu.cmake)
endif()

if(SAGE_GFX_WEBGL2)
    include(cmake/webgl.cmake)
endif()

# MinGW-w64 specific configuration
if(MINGW)
    include(cmake/mingw.cmake)
endif()

# Always include Direct3D 8 API headers (decoupled from DXVK runtime)
include(cmake/d3d8-headers.cmake)
include(cmake/dxvk.cmake)

# GeneralsX @build BenderAI 10/02/2026
# Linux/macOS port: Make D3D8/Wine compatibility headers accessible globally so Core libraries
# (Debug, WWLib, WWMath, etc.) can access platform compatibility and Windows base types
if(UNIX AND SAGE_D3D8_HEADER_INCLUDE_DIRS)
    include_directories(${SAGE_D3D8_HEADER_INCLUDE_DIRS})
endif()

# SDL3 windowing/input for Linux builds (Phase 1)
# GeneralsX @build BenderAI 11/02/2026
if(SAGE_USE_SDL3)
    include(cmake/sdl3.cmake)
endif()

if (IS_VS6_BUILD)
    include(cmake/stlport.cmake)
else()
    add_library(stlport INTERFACE)
endif()

include(cmake/config.cmake)
target_include_directories(core_config INTERFACE "${CMAKE_BINARY_DIR}/product")
include(cmake/fileinfo.cmake)
include(cmake/icu.cmake)
include(cmake/gamespy.cmake)
if (IS_VS6_BUILD)
    add_library(gamemath INTERFACE)
else()
    include(cmake/gamemath.cmake)
endif()
include(cmake/lzhl.cmake)
include(cmake/stb.cmake)
include(cmake/jolt.cmake)

# GeneralsX @bugfix fbraz 10/03/2026 Include openal.cmake here (before Core subdirectory)
# so OpenAL::OpenAL target is available when Core/GameEngineDevice/CMakeLists.txt processes.
# openal.cmake is self-guarded with if(SAGE_USE_OPENAL), so this is always safe to include.
include(cmake/openal.cmake)

# GeneralsX @feature fbraz 11/06/2026 Include miniaudio.cmake here (before Core subdirectory)
# so miniaudio_lib target is available when Core/GameEngineDevice/CMakeLists.txt processes.
# miniaudio.cmake is self-guarded with if(SAGE_USE_MINIAUDIO), so this is always safe to include.
include(cmake/miniaudio.cmake)

if(RTS_BUILD_OPTION_TESTS)
    # Must come before the subdirectories that add tests.
    enable_testing()
    include(cmake/googletest.cmake)
endif()

add_subdirectory(Dependencies)

add_subdirectory(resources)

add_subdirectory(Core)

# GeneralsX @refactor Mr. Meeseeks 21/12/2026 Unified CompatLib (sets up corei_gx_compatlib_headers, d3dx8, d3d8lib, and CompatLib)
if(UNIX OR (WIN32 AND CMAKE_SIZEOF_VOID_P EQUAL 8))
    add_subdirectory(Core/Definitive/CompatLib)
endif()

# The own menus and effects, packed into one archive.
# GeneralsX @feature fbraz3 14/10/2026
find_package(Python3 COMPONENTS Interpreter REQUIRED)
set(CORE_PACK "${CMAKE_BINARY_DIR}/Game/Packs/Core.pack")
file(GLOB_RECURSE CORE_PACK_SOURCES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/assets/core/*" "${CMAKE_SOURCE_DIR}/assets/pictures/*")
add_custom_command(
    OUTPUT "${CORE_PACK}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/Game/Packs"
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_SOURCE_DIR}/scripts/tooling/make_core_pack.py" "${CMAKE_SOURCE_DIR}/assets" "${CORE_PACK}"
    DEPENDS ${CORE_PACK_SOURCES} "${CMAKE_SOURCE_DIR}/scripts/tooling/make_core_pack.py"
    COMMENT "Packing the own menus"
    VERBATIM
)
add_custom_target(core_pack ALL DEPENDS "${CORE_PACK}")

# Add main build targets
if(RTS_BUILD_ZEROHOUR)
    add_subdirectory(Game)
    if(TARGET dxvk_d3d8_install)
        add_dependencies(z_generals dxvk_d3d8_install)
    endif()
    add_dependencies(z_generals core_pack)
endif()

if(RTS_BUILD_OPTION_TESTS)
    add_subdirectory(Tests)
endif()

feature_summary(WHAT ENABLED_FEATURES DESCRIPTION "Enabled features:")
feature_summary(WHAT DISABLED_FEATURES DESCRIPTION "Disabled features:")
