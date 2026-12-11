# mini_radio: MP3/AAC network radio player for xiaozhi-esp32
# Reuses the helix MP3 + faad AAC decoders from ESP32AudioI2S (Arduino-free subset).

set(srcs
    "mp3/mp3_decoder.cpp"
    "radio_player.cc"
    "station_store.cc"
    "radio_ui.cc"
    "web_portal.cc"
    "podcast.cc"
    "aac_decoder/aac_decoder.cpp"
    "aac_decoder/libfaad/neaacdec.cpp"
    "hls.cc"
)

idf_component_register(
    SRCS "${srcs}"
    INCLUDE_DIRS "." "mp3" "aac_decoder" "aac_decoder/libfaad"
    REQUIRES esp_http_client esp_driver_i2s esp_timer esp_driver_gpio esp_http_server nvs_flash lvgl cjson
)
