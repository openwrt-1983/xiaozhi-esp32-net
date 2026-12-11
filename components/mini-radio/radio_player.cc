#include "radio_player.h"

#include <esp_heap_caps.h>
#include <esp_http_client.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <driver/i2s_std.h>
#include <algorithm>
#include <cstring>

#include "mp3/mp3_decoder.h"
#include "aac_decoder/aac_decoder.h"
#include "hls.h"

namespace mini_radio {

static const char* TAG = "mini_radio";

static i2s_std_slot_config_t s_slot_cfg = {};
static void init_slot_cfgs() {
    s_slot_cfg.slot_mode = I2S_SLOT_MODE_STEREO;
    s_slot_cfg.slot_mask = I2S_STD_SLOT_BOTH;
    s_slot_cfg.data_bit_width = I2S_DATA_BIT_WIDTH_16BIT;
    s_slot_cfg.slot_bit_width = I2S_SLOT_BIT_WIDTH_AUTO;
    s_slot_cfg.ws_width = I2S_DATA_BIT_WIDTH_16BIT;
    s_slot_cfg.ws_pol = false;
    s_slot_cfg.bit_shift = true;
}

MiniRadio::~MiniRadio() {}

bool MiniRadio::begin(const Config& cfg) {
    if (impl_) return true;

    impl_ = new MiniRadioImpl();
    impl_->bclk = cfg.bclk;
    impl_->ws = cfg.ws;
    impl_->dout = cfg.dout;
    impl_->port = cfg.i2s_port;
    impl_->volume = cfg.volume;
    init_slot_cfgs();

    impl_->inBuf = (uint8_t*)heap_caps_malloc(MiniRadioImpl::kInBufSize, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!impl_->inBuf) {
        impl_->inBuf = (uint8_t*)heap_caps_malloc(MiniRadioImpl::kInBufSize, MALLOC_CAP_8BIT);
    }
    impl_->outBuf = (int16_t*)heap_caps_malloc(MiniRadioImpl::kOutBufSamples * sizeof(int16_t),
                                               MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!impl_->outBuf) {
        impl_->outBuf = (int16_t*)heap_caps_malloc(MiniRadioImpl::kOutBufSamples * sizeof(int16_t), MALLOC_CAP_8BIT);
    }
    if (!impl_->inBuf || !impl_->outBuf) {
        ESP_LOGE(TAG, "buffer allocation failed");
        delete impl_;
        impl_ = nullptr;
        return false;
    }

    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(impl_->port, I2S_ROLE_MASTER);
    esp_err_t ret = i2s_new_channel(&chan_cfg, &impl_->tx, nullptr);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "i2s_new_channel failed: %s", esp_err_to_name(ret));
        delete impl_;
        impl_ = nullptr;
        return false;
    }

    i2s_std_config_t std_cfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(impl_->current_rate),
        .slot_cfg = s_slot_cfg,
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = impl_->bclk,
            .ws = impl_->ws,
            .dout = impl_->dout,
            .din = I2S_GPIO_UNUSED,
            .invert_flags = {
                .mclk_inv = false,
                .bclk_inv = false,
                .ws_inv = false,
            },
        },
    };
    ret = i2s_channel_init_std_mode(impl_->tx, &std_cfg);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "i2s_channel_init_std_mode failed: %s", esp_err_to_name(ret));
        delete impl_;
        impl_ = nullptr;
        return false;
    }

    ESP_LOGI(TAG, "I2S ready on port %d (bclk=%d ws=%d dout=%d)", (int)impl_->port,
             (int)impl_->bclk, (int)impl_->ws, (int)impl_->dout);
    return true;
}

bool MiniRadio::play(const char* url) {
    if (!impl_) return false;
    if (impl_->running) return false;
    if (strlen(url) >= sizeof(impl_->url)) return false;

    // HLS (m3u8) streams: handled by the dedicated HLS task
    if (strstr(url, ".m3u8") != nullptr) {
        impl_->running = true;
        impl_->state = State::Connecting;
        strncpy(impl_->url, url, sizeof(impl_->url) - 1);
        StartHls(this, url);
        return true;
    }

    impl_->running = true;
    impl_->playing = false;
    impl_->state = State::Connecting;
    strncpy(impl_->url, url, sizeof(impl_->url) - 1);

    xTaskCreate([](void* arg) {
        MiniRadio* self = static_cast<MiniRadio*>(arg);
        MiniRadioImpl* m = self->impl_;
        int retries = 0;

        while (m->running) {
            esp_http_client_config_t cfg = {};
            cfg.url = m->url;
            cfg.method = HTTP_METHOD_GET;
            cfg.timeout_ms = 8000;
            cfg.buffer_size = 4096;
            cfg.disable_auto_redirect = false;
            m->client = esp_http_client_init(&cfg);

            esp_err_t err = esp_http_client_open(m->client, 0);
            if (err != ESP_OK) {
                ESP_LOGW(TAG, "open failed (%s), retry %d", esp_err_to_name(err), retries);
                esp_http_client_cleanup(m->client);
                m->client = nullptr;
                m->state = State::Error;
                if (++retries > 5) break;
                vTaskDelay(pdMS_TO_TICKS(2000));
                continue;
            }
            esp_http_client_fetch_headers(m->client);
            retries = 0;

            if (!m->decoder) {
                // detect stream type: ADTS sync (AAC) vs MP3 sync
                uint8_t probe[4] = {0};
                ssize_t pr = esp_http_client_read(m->client, (char*)probe, 4);
                bool is_aac = (pr >= 2 && probe[0] == 0xFF && (probe[1] & 0xF0) == 0xF0);
                if (pr > 0) {
                    memcpy(m->inBuf, probe, pr);
                }
                if (is_aac) {
                    m->decoder = new AACDecoder(m->dummyAudio);
                } else {
                    m->decoder = new MP3Decoder(m->dummyAudio);
                }
                if (!m->decoder->init(MiniRadioImpl::kOutBufSamples)) {
                    ESP_LOGE(TAG, "decoder init failed");
                    m->state = State::Error;
                    break;
                }
            }

            m->state = State::Playing;
            m->playing = true;
            ESP_LOGI(TAG, "playing: %s", m->url);

            size_t inLen = 0;
            while (m->running) {
                ssize_t r = esp_http_client_read(m->client, (char*)(m->inBuf + inLen),
                                                MiniRadioImpl::kInBufSize - inLen);
                if (r <= 0) {
                    ESP_LOGW(TAG, "stream ended (%zd), reconnecting", r);
                    break;
                }
                inLen += (size_t)r;

                uint8_t* ptr = m->inBuf;
                int32_t left = (int32_t)inLen;
                while (left > 0 && m->running) {
                    int32_t skip = m->decoder->findSyncWord(ptr, left);
                    if (skip < 0) {
                        ESP_LOGW(TAG, "sync error, resync");
                        skip = 1;
                    }
                    if (skip > 0) {
                        ptr += skip;
                        left -= skip;
                        continue;
                    }

                    int32_t bytesLeft = left;
                    int32_t res = m->decoder->decode(ptr, &bytesLeft, (int32_t*)m->outBuf);
                    int32_t consumed = left - bytesLeft;
                    if (res == MP3Decoder::MP3_STOP || res < 0) {
                        ESP_LOGW(TAG, "decode error %d, skip frame", res);
                    }

                    if (consumed > 0 || res >= 0) {
                        uint32_t samples = m->decoder->getOutputSamples();
                        if (samples > 0) {
                            uint32_t rate = m->decoder->getSampleRate();
                            uint8_t channels = m->decoder->getChannels();
                            if (rate && rate != m->current_rate) {
                                i2s_channel_disable(m->tx);
                                i2s_std_config_t std_cfg = {
                                    .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(rate),
                                    .slot_cfg = s_slot_cfg,
                                    .gpio_cfg = {
                                        .mclk = I2S_GPIO_UNUSED,
                                        .bclk = m->bclk,
                                        .ws = m->ws,
                                        .dout = m->dout,
                                        .din = I2S_GPIO_UNUSED,
                                        .invert_flags = {
                                            .mclk_inv = false,
                                            .bclk_inv = false,
                                            .ws_inv = false,
                                        },
                                    },
                                };
                                if (i2s_channel_init_std_mode(m->tx, &std_cfg) == ESP_OK) {
                                    m->current_rate = rate;
                                    i2s_channel_enable(m->tx);
                                }
                            }
                            // software volume + mono->stereo fill
                            float gain = m->volume / 100.0f;
                            if (channels == 1 && samples % 2 == 0) {
                                for (uint32_t i = 0; i < samples; i += 2) {
                                    int32_t v = (int32_t)(m->outBuf[i] * gain);
                                    int32_t cv = v < -32768 ? -32768 : (v > 32767 ? 32767 : v);
                                    m->outBuf[i] = (int16_t)cv;
                                    m->outBuf[i + 1] = (int16_t)cv;
                                }
                            } else {
                                for (uint32_t i = 0; i < samples; i++) {
                                    int32_t v = (int32_t)(m->outBuf[i] * gain);
                                    int32_t cv = v < -32768 ? -32768 : (v > 32767 ? 32767 : v);
                                    m->outBuf[i] = (int16_t)cv;
                                }
                            }
                            size_t written = 0;
                            i2s_channel_write(m->tx, m->outBuf, samples * sizeof(int16_t), &written, portMAX_DELAY);
                        }
                    }

                    ptr += consumed;
                    left -= consumed;
                    if (consumed == 0 && res >= 0 && res < 100) {
                        break;  // decoder needs more data
                    }
                }

                // keep unconsumed tail for next round
                if (left > 0) memmove(m->inBuf, ptr, left);
                inLen = left;
            }

            m->state = State::Connecting;
            m->playing = false;
            if (m->client) {
                esp_http_client_close(m->client);
                esp_http_client_cleanup(m->client);
                m->client = nullptr;
            }
            if (m->decoder) m->decoder->clear();

            if (m->running) vTaskDelay(pdMS_TO_TICKS(1500));
        }

        m->state = State::Idle;
        m->playing = false;
        vTaskDelete(NULL);
    }, "radio_player", 12288, this, 5, nullptr);

    return true;
}

void MiniRadio::stop() {
    if (!impl_ || !impl_->running) return;
    impl_->running = false;
    impl_->state = State::Idle;
    impl_->playing = false;
}

void MiniRadio::setVolume(int v) {
    if (!impl_) return;
    impl_->volume = v < 0 ? 0 : (v > 100 ? 100 : v);
}

State MiniRadio::state() const {
    return impl_ ? impl_->state : State::Idle;
}

bool MiniRadio::isPlaying() const {
    return impl_ ? impl_->playing : false;
}

int MiniRadio::volume() const {
    return impl_ ? impl_->volume : 70;
}

MiniRadio& GetRadio() {
    static MiniRadio instance;
    return instance;
}

bool IsRadioPlaying() {
    return GetRadio().isPlaying();
}

}  // namespace mini_radio
