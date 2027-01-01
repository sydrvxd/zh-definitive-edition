# Definitive Edition: Jolt Physics 5.7.0 (MIT) by Jorrit Rouwe computes debris, collapsing buildings and suspension for the picture.
# Nothing of it takes part in the match. https://github.com/jrouwe/JoltPhysics
#
# A target of our own instead of the one in jolt-src/Build: only the parts that the game needs, with the compiler flags of the game.
# No SSE4 or AVX: the game asks for a 64 bit processor only, that means SSE2.

FetchContent_Declare(
    jolt
    URL "https://github.com/jrouwe/JoltPhysics/archive/cf16769bb0ede9c45d57d06068ff0689e9702f5c.tar.gz"
    URL_HASH "SHA256=4a6b3fed152fd0fa3d9a855f0e8ed06e74ecd5fa1021ae2e1fc3249c30d769bd"
    SOURCE_SUBDIR "none" # do not use the CMakeLists.txt of the library
)
FetchContent_MakeAvailable(jolt)

file(GLOB_RECURSE JOLT_SOURCES "${jolt_SOURCE_DIR}/Jolt/*.cpp")
list(FILTER JOLT_SOURCES EXCLUDE REGEX "/Jolt/(Compute|ObjectStream/ObjectStream(Text|Binary|In|Out)|Physics/Hair|Renderer|Shaders)")

add_library(jolt STATIC EXCLUDE_FROM_ALL ${JOLT_SOURCES})
set_target_properties(jolt PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
target_include_directories(jolt SYSTEM PUBLIC "${jolt_SOURCE_DIR}")
target_compile_definitions(jolt PUBLIC
    JPH_OBJECT_LAYER_BITS=16
    $<$<CONFIG:Debug>:JPH_DEBUG>
)
target_precompile_headers(jolt PRIVATE "${jolt_SOURCE_DIR}/Jolt/Jolt.h")
if(MSVC)
    target_compile_options(jolt PRIVATE /w)
endif()
