#pragma once
#include <stdint.h>
#include <stddef.h>
#include "u8g2.h"
typedef void *i2c_master_bus_handle_t; typedef int spi_host_device_t; typedef int esp_err_t; typedef int esp_err_t;
#define ESP_OK 0
typedef struct { int dc, reset; } u8g2_esp32_hal_t;
#define U8G2_ESP32_HAL_DEFAULT {0}
uint32_t u8g2_esp32_i2c_error_count(void);
void u8g2_esp32_hal_init(u8g2_esp32_hal_t); void u8g2_esp32_hal_set_i2c_bus(i2c_master_bus_handle_t);
uint8_t u8g2_esp32_i2c_byte_cb(u8x8_t*,uint8_t,uint8_t,void*); uint8_t u8g2_esp32_gpio_and_delay_cb(u8x8_t*,uint8_t,uint8_t,void*);
esp_err_t i2c_master_probe(i2c_master_bus_handle_t,uint16_t,int); esp_err_t i2c_master_bus_reset(i2c_master_bus_handle_t);
