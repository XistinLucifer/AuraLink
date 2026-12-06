# SSD1306 OLED display support for the AuraLink N16R8 profile.
idf_component_register(
    SRCS "display_stub.c"
    INCLUDE_DIRS "include"
)

if(CONFIG_DISPLAY_ENABLED)
    target_sources(${COMPONENT_LIB} PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/display.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/display_gfx.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/display_screens.c")
    target_link_libraries(${COMPONENT_LIB} PRIVATE
        idf::u8g2
        idf::u8g2-hal-esp-idf
        idf::esp_timer
        idf::esp_hw_support)
    target_include_directories(${COMPONENT_LIB} PRIVATE
        "${PROJECT_DIR}/main/rtsp"
        "${PROJECT_DIR}/main/audio"
        "${PROJECT_DIR}/main"
        "${PROJECT_DIR}/components/boards"
        "${PROJECT_DIR}/components/board_utils"
        "${CMAKE_CURRENT_SOURCE_DIR}"
    )
endif()
