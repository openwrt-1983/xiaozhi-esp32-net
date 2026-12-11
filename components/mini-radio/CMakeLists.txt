# mini_radio: MP3 network radio player for xiaozhi-esp32
# Reuses the helix MP3 decoder from ESP32AudioI2S (Arduino-free subset).

set(srcs
    "mp3/mp3_decoder.cpp"
    "radio_player.cc"
    "station_store.cc"
    "radio_ui.cc"
    "web_portal.cc"
    "podcast.cc"
)

idf_component_register(
    SRCS "${srcs}"
    INCLUDE_DIRS "." "mp3"
    PRIV_REQUIRES esp_http_client esp_driver_i2s esp_timer esp_driver_gpio esp_http_server nvs_flash lvgl cjson
)
