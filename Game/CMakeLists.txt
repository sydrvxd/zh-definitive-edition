project(z_generals LANGUAGES C CXX)

if (RTS_BUILD_ZEROHOUR_DOCS)
    find_package(Doxygen REQUIRED)
    doxygen_add_docs(z_docs Code)
endif()

# Set where the build results will end up
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})

set_common_file_info(
    PRODUCT_NAME "${PRODUCT_NAME}"
    VERSION ${PRODUCT_VERSION}
)

# Add main build targets
add_subdirectory(Code)
