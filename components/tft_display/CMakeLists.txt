# Optional 2.8" ILI9341 + XPT2046 touch TFT (Now Playing screen, local mute).
# With CONFIG_TFT_DISPLAY_ENABLED off the component is header-only: the inline
# no-op in tft_display.h is all the firmware sees and nothing is compiled.
if(CONFIG_TFT_DISPLAY_ENABLED)
    set(srcs
        "tft_display.c"
        "tft_panel.c"
        "tft_touch.c"
        "tft_art.c"
        "tft_ui.c"
        "tft_gfx.c"
        "tft_fonts.c"
        "tft_icons.c")
    idf_component_register(
        SRCS ${srcs}
        INCLUDE_DIRS "include"
        PRIV_INCLUDE_DIRS "." "${PROJECT_DIR}/main"
        REQUIRES esp_lcd
        PRIV_REQUIRES esp_driver_spi esp_driver_gpio esp_timer esp_rom
                      esp_hw_support heap)
else()
    idf_component_register(INCLUDE_DIRS "include")
endif()
