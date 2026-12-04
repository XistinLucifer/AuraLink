# The retained board initializer uses GPIO, I2C, logging and sleep APIs.
set(PRIV_REQUIRES esp_driver_gpio esp_hw_support log)

if(CONFIG_BOARD_TARGET_PATH)
    set(boards_dir ${CONFIG_BOARD_TARGET_PATH})
else()
    # Requirements scan phase cannot see CONFIG_BOARD_TARGET_PATH.
    set(boards_dir "esp32s3-generic")
endif()

idf_component_register(
    SRC_DIRS "${boards_dir}" "."
    INCLUDE_DIRS "${boards_dir}" "."
    REQUIRES esp_driver_i2c board_utils
    PRIV_REQUIRES ${PRIV_REQUIRES}
)
