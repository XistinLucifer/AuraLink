# The 2.8" ILI9341 + XPT2046 touch TFT.
idf_component_register(
    SRCS
        "tft_display.c"
        "tft_panel.c"
        "tft_touch.c"
        "tft_art.c"
        "tft_ui.c"
        "tft_gfx.c"
        "tft_spectrum.c"
        "tft_clock.c"
        "tft_fonts.c"
        "tft_icons.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_lcd esp_driver_spi
    PRIV_REQUIRES esp_driver_gpio esp_timer esp_rom esp_hw_support heap
                  display esp_netif esp_wifi
)
target_include_directories(${COMPONENT_LIB} PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${PROJECT_DIR}/main"
    "${PROJECT_DIR}/main/audio"
    "${PROJECT_DIR}/main/network")
