# The one place that names the game. Change it here, everything else follows:
# program file, file properties, window title, menu, folder for saves and settings.
set(PRODUCT_NAME "ZH Definitive Edition")
option(PRODUCT_PREVIEW "A preview has its own name, so its settings and saves stay apart from the released game" OFF)
if(PRODUCT_PREVIEW)
	set(PRODUCT_NAME "ZH Definitive Edition Vorschau")
endif()
set(PRODUCT_FILE_NAME "ZHDefinitive")
set(PRODUCT_MENU_NAME "DEFINITIVE EDITION") # button in the main menu, there is little space
set(PRODUCT_VERSION 0.3.0)

configure_file("${CMAKE_SOURCE_DIR}/resources/product/ProductInfo.h.in" "${CMAKE_BINARY_DIR}/product/ProductInfo.h" @ONLY)
