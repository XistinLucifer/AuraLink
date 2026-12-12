set( SRC_FILES
    "main.c"
    "album_art.c"
    "alac_magic_cookie.c"
    "settings.c"
    "audio/audio_receiver.c"
    "audio/audio_stream.c"
    "audio/audio_stream_realtime.c"
    "audio/rtp_resend.c"
    "audio/audio_stream_buffered.c"
    "audio/audio_decoder.c"
    "audio/audio_buffer.c"
    "audio/audio_timing.c"
    "audio/audio_epoch.c"
    "audio/audio_clock_map.c"
    "audio/audio_timeline.c"
    "audio/audio_scheduler.c"
    "audio/audio_engine_v2.c"
    "audio/audio_decode_worker.c"
    "audio/audio_crypto.c"
    "audio/audio_resample.c"
    "rtsp/rtsp_server.c"
    "rtsp/rtsp_conn.c"
    "rtsp/rtsp_message.c"
    "rtsp/rtsp_handlers.c"
    "rtsp/rtsp_fairplay.c"
    "rtsp/rtsp_crypto.c"
    "rtsp/rtsp_rsa.c"
    "plist/plist_xml.c"
    "plist/bplist_parser.c"
    "plist/bplist_builder.c"
    "plist/base64.c"
    "hap/hap.c"
    "hap/hap_pair_verify.c"
    "hap/hap_pair_setup.c"
    "hap/hap_crypto.c"
    "hap/srp.c"
    "hap/tlv8.c"
    "network/wifi.c"
    "network/mdns_airplay.c"
    "network/ptp_clock.c"
    "network/ntp_clock.c"
    "network/socket_utils.c"
    "network/web_server.c"
    "network/dns_server.c"
    "network/log_stream.c"
    "led.c"
    "playback_control.c"
    "playback_events.c"
    "radio.c"
    "dacp_client.c"
    "homekit_glue.c"
)

if(CONFIG_SOIL_SENSOR)
    list(APPEND SRC_FILES "soil.c")
endif()

# PCM copy for the TFT visualizer.
if(CONFIG_TFT_DISPLAY_ENABLED)
    list(APPEND SRC_FILES "audio/audio_tap.c")
endif()

# The N16R8 product uses the PCM5102A over I2S.
list(APPEND SRC_FILES
    "audio/audio_output_common.c"
    "audio/audio_output.c"
    "audio/audio_delay.c"
)

set( INC_DIRS
    "."
    "audio"
    "rtsp"
    "plist"
    "hap"
    "network"
)

set( DEPS
    esp_driver_gpio
    esp_adc
    esp_driver_spi
    nvs_flash
    esp_wifi
    esp_netif
    esp_event
    esp_ringbuf
    esp_driver_i2s
    esp_timer
    esp_http_server
    esp_http_client
    esp_audio_codec
    esp_app_format
    cjson
    mbedtls
    esp_driver_ledc
    boards
    dac
    dac_pcm51xx
    display
    tft_display
    audio-resampler
    spiffs_storage
    homekit
)

idf_component_register(
    SRCS ${SRC_FILES}
    INCLUDE_DIRS ${INC_DIRS}
    PRIV_REQUIRES ${DEPS}
)

