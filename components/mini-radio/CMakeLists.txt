# mini-radio: MP3 network radio player for xiaozhi-esp32
# Reuses the helix MP3 decoder from ESP32AudioI2S (Arduino-free subset).

set(srcs
    "mp3/mp3_decoder.cpp"
    "radio_player.cc"
)

idf_component_register(
    SRCS "${srcs}"
    INCLUDE_DIRS "." "mp3"
    PRIV_REQUIRES esp_http_client esp_driver_i2s esp_timer esp_driver_gpio
)

