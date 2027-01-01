# GeneralsX @refactor Mr. Meeseeks 21/12/2026 Unified Definitive UI callbacks
add_library(corei_gx_ui_private INTERFACE)
target_sources(corei_gx_ui_private INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/DefinitiveMenu.cpp
)
