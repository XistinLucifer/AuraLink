set(srcs)
if(CONFIG_AURALINK_HOMEKIT)
    list(APPEND srcs
        "homekit_server.c"
        "homekit_state.c"
        "homekit_radio.c"
        "homekit_led.c"
        "homekit_soil.c"
        "homekit_port.c")
endif()

idf_component_register(
    SRCS ${srcs}
    INCLUDE_DIRS "include"
    PRIV_REQUIRES esp_hap_core esp_hap_platform esp_http_server mdns nvs_flash
                  esp_app_format esp_hw_support)

if(CONFIG_AURALINK_HOMEKIT)
    # Replace SDK functions without patching the SDK; see homekit_port.c.
    foreach(sym hap_mdns_init hap_mdns_deinit
                hap_platform_memory_malloc hap_platform_memory_calloc)
        target_link_libraries(${COMPONENT_LIB} INTERFACE
            "-Wl,--wrap=${sym}" "-Wl,-u,__wrap_${sym}")
    endforeach()
endif()
