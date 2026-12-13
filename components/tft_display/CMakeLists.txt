# Optional 2.8" ILI9341 + XPT2046 touch TFT (Now Playing screen, local mute).
#
# The registration (and its requirements) must not depend on CONFIG_* values:
# ESP-IDF scans component requirements before sdkconfig is loaded. Only the
# sources are conditional, so with CONFIG_TFT_DISPLAY_ENABLED off nothing is
# compiled and the inline no-op in tft_display.h is all the firmware sees.
idf_component_register(
    SRCS "tft_display_stub.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_lcd esp_driver_spi
    PRIV_REQUIRES esp_driver_gpio esp_timer esp_rom esp_hw_support heap
                  display esp_netif esp_wifi
)

if(CONFIG_TFT_DISPLAY_ENABLED)
    target_sources(${COMPONENT_LIB} PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/tft_display.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/tft_panel.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/tft_touch.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/tft_art.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/tft_ui.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/tft_gfx.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/tft_spectrum.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/tft_clock.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/tft_fonts.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/tft_icons.c")
    target_include_directories(${COMPONENT_LIB} PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${PROJECT_DIR}/main"
        "${PROJECT_DIR}/main/audio"
        "${PROJECT_DIR}/main/network")
endif()
