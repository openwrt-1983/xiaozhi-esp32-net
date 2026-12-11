#pragma once

#include <driver/gpio.h>
#include <driver/i2s_std.h>
#include <esp_http_client.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <cstdint>
#include <cstddef>

#include "mini_decoder_base.h"
#include "mp3/mp3_decoder.h"
#include "aac_decoder/aac_decoder.h"

namespace mini_radio {

enum class State { Idle, Connecting, Playing, Error };

// Shared implementation struct (defined once, used by radio_player + hls).
// Mirrors the pimpl struct previously private in radio_player.cc.
struct MiniRadioImpl {
    // I2S
    i2s_chan_handle_t tx = nullptr;
    gpio_num_t bclk = GPIO_NUM_14, ws = GPIO_NUM_27, dout = GPIO_NUM_33;
    int port = 1;  // xiaozhi codec owns port 0
    uint32_t current_rate = 44100;

    // HTTP stream
    esp_http_client_handle_t client = nullptr;
    char url[256] = {0};

    // MP3 decoder
    Decoder* decoder = nullptr;
    static constexpr size_t kInBufSize = 16 * 1024;
    static constexpr size_t kOutBufSamples = 4608 * 2;  // same as ESP32AudioI2S
    uint8_t* inBuf = nullptr;
    int16_t* outBuf = nullptr;

    // runtime
    bool running = false;
    bool playing = false;
    int volume = 70;
    State state = State::Idle;

    Audio dummyAudio;  // bound reference for decoders

    ~MiniRadioImpl() {
        if (decoder) {
            delete decoder;
            decoder = nullptr;
        }
        if (tx) {
            i2s_channel_disable(tx);
        }
    }
};

// forward decl for slot config shared by radio + hls
extern i2s_std_slot_config_t g_radio_slot_cfg;

}  // namespace mini_radio
