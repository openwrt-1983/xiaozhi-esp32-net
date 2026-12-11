#pragma once

#include <atomic>
#include <cstdint>
#include <driver/gpio.h>
#include <driver/i2s_types.h>
#include "mini_radio_impl.h"

namespace mini_radio {

// MiniRadio: minimal MP3 network radio player ported from the ATS-Mini
// "network playback" stack (ESP32AudioI2S helix MP3 decoder + I2S output).
// Built as an ESP-IDF component so it can live inside the xiaozhi-esp32
// project. First milestone: single MP3 stream, volume control, auto-reconnect.

class MiniRadio {
  public:
    struct Config {
        gpio_num_t bclk = GPIO_NUM_14;
        gpio_num_t ws   = GPIO_NUM_27;
        gpio_num_t dout = GPIO_NUM_33;
        int i2s_port = 1;  // xiaozhi codec owns port 0 (IDF v6: plain int)
        int volume = 70;
    };

    MiniRadio() = default;
    ~MiniRadio();

    bool begin(const Config& cfg);
    bool play(const char* url);
    void stop();

    void setVolume(int v);   // 0..100
    int  volume() const;

    State state() const;
    bool  isPlaying() const;

  public:
    MiniRadioImpl* impl() { return impl_; }

  private:
    MiniRadioImpl* impl_ = nullptr;  // pimpl: keeps ESP-IDF types out of the header
};

// Process-wide instance + helpers used by the MCP tools / audio arbitration.
MiniRadio& GetRadio();
bool IsRadioPlaying();

}  // namespace mini_radio
