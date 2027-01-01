# The library for the unit tests. Normally the small one in Tests/Google/Mini, nothing has to be loaded for it.
option(RTS_TESTS_USE_GOOGLETEST "Load the real Google Test from the internet for the unit tests." OFF)
if(NOT RTS_TESTS_USE_GOOGLETEST)
    add_library(gtest INTERFACE)
    target_include_directories(gtest INTERFACE ${CMAKE_SOURCE_DIR}/Tests/Google/Mini)
    target_compile_features(gtest INTERFACE cxx_std_17)
    add_library(GTest::gtest ALIAS gtest)
    add_library(gtest_main STATIC EXCLUDE_FROM_ALL ${CMAKE_SOURCE_DIR}/Tests/Google/Mini/gtest_main.cpp)
    target_link_libraries(gtest_main PUBLIC gtest)
    add_library(GTest::gtest_main ALIAS gtest_main)
    return()
endif()

# Fetch Google Test for the unit test executables.
# It is always built from source, so that it uses the same compiler, architecture and runtime library as the game.

set(BUILD_GMOCK OFF)

FetchContent_Declare(
    googletest
    EXCLUDE_FROM_ALL # Exclude Google Test's development files from the INSTALL target.
    GIT_REPOSITORY https://github.com/TheSuperHackers/google-test
    GIT_TAG        063de7e9578f82b369302001269680b4b1553359 # 1.18.0
)

FetchContent_MakeAvailable(googletest)
