#include "radio_player.h"
#include "mini_radio_impl.h"

#include <esp_http_client.h>
#include <driver/i2s_std.h>
#include <esp_log.h>
#include <cstring>
#include <string>
#include <vector>

namespace mini_radio {

static const char* TAG = "hls";

// Fetch a URL into a string (HTTP GET, no TLS verification issues for radio streams)
static bool FetchUrl(const std::string& url, std::string& out) {
    esp_http_client_config_t cfg = {};
    cfg.url = url.c_str();
    cfg.method = HTTP_METHOD_GET;
    cfg.timeout_ms = 10000;
    cfg.buffer_size = 4096;
    cfg.disable_auto_redirect = false;
    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (!client) return false;
    if (esp_http_client_open(client, 0) != ESP_OK) {
        esp_http_client_cleanup(client);
        return false;
    }
    esp_http_client_fetch_headers(client);
    char buf[4096];
    int r;
    while ((r = esp_http_client_read(client, buf, sizeof(buf))) > 0) {
        out.append(buf, r);
    }
    esp_http_client_close(client);
    esp_http_client_cleanup(client);
    return !out.empty();
}

// Resolve a possibly-relative URL against a base URL
static std::string ResolveUrl(const std::string& base, const std::string& ref) {
    if (ref.empty()) return base;
    if (ref.rfind("http", 0) == 0) return ref;
    if (ref.rfind("/", 0) == 0) {
        // absolute path: find host root
        size_t p = base.find('/', 8);  // skip http://host
        if (p == std::string::npos) return base;
        return base.substr(0, p) + ref;
    }
    // relative to directory of base
    size_t p = base.rfind('/');
    if (p == std::string::npos) return base;
    return base.substr(0, p + 1) + ref;
}

// Extract segment URLs from an m3u8 playlist.
// Handles master playlists by picking the first variant stream.
static std::vector<std::string> ParseM3u8(const std::string& text, const std::string& base_url) {
    std::vector<std::string> urls;
    bool is_master = false;
    std::string first_variant;

    size_t pos = 0;
    while (pos < text.size()) {
        size_t eol = text.find('\n', pos);
        if (eol == std::string::npos) eol = text.size();
        std::string line = text.substr(pos, eol - pos);
        // trim \r
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        pos = eol + 1;

        if (line.empty() || line[0] == '#') {
            // master playlist: pick first BANDWIDTH variant URI (in URI="..." attribute)
            if (line.rfind("#EXT-X-STREAM-INF", 0) == 0 && first_variant.empty()) {
                // next non-comment line is the variant URI
                is_master = true;
                continue;
            }
            continue;
        }
        if (is_master && first_variant.empty()) {
            first_variant = ResolveUrl(base_url, line);
            continue;
        }
        if (line.rfind("http", 0) == 0 || line[0] == '/') {
            urls.push_back(ResolveUrl(base_url, line));
        } else if (line.find("://") == std::string::npos) {
            urls.push_back(ResolveUrl(base_url, line));
        }
    }
    if (is_master && !first_variant.empty() && urls.empty()) {
        urls.push_back(first_variant);
    }
    return urls;
}

// Demux a TS segment into a raw ADTS/AAC byte stream.
// Walks 188-byte packets (sync 0x47), skips PSI tables (PID 0),
// concatenates payload of all other packets (PES or raw).
static void DemuxTs(const uint8_t* data, size_t len, std::vector<uint8_t>& out) {
    const size_t PKT = 188;
    uint16_t audio_pid = 0;
    bool pmt_found = false;

    for (size_t off = 0; off + PKT <= len; off += PKT) {
        const uint8_t* pkt = data + off;
        if (pkt[0] != 0x47) continue;  // resync
        uint16_t pid = ((uint16_t)(pkt[1] & 0x1F) << 8) | pkt[2];
        bool payload_unit_start = (pkt[1] & 0x40) != 0;
        size_t payload_off = 4;
        if (pkt[3] & 0x20) payload_off += (pkt[4] << 8 | pkt[5]) + 1;  // AFI

        if (pid == 0) {
            // PAT: find PMT program -> PMT PID
            // simplified: scan PAT sections for PMT pid (stream_type 0x1B/0x10/0x0F)
            size_t sec_len = ((pkt[payload_off + 1] & 0x0F) << 8) | pkt[payload_off + 2];
            size_t sec_start = payload_off + 8;  // skip table header
            for (size_t p = sec_start; p + 4 <= payload_off + 3 + sec_len; p += 4) {
                uint16_t prog = (pkt[p] << 8) | pkt[p + 1];
                uint16_t pmt_pid = (pkt[p + 2] & 0x1F) << 8 | pkt[p + 3];
                if (prog != 0 && pmt_pid != 0 && pmt_pid != 0x1FFF) {
                    audio_pid = pmt_pid;
                    break;
                }
            }
            continue;
        }
        if (pid == audio_pid) {
            // PES or raw payload
            if (payload_unit_start && pkt[payload_off] == 0 && pkt[payload_off + 1] == 0 && pkt[payload_off + 2] == 1) {
                // PES header: skip to payload
                size_t pes_len = ((pkt[payload_off + 4] & 0x0F) << 8) | pkt[payload_off + 5];
                size_t hdr_len = pkt[payload_off + 8];
                size_t data_start = payload_off + 9 + hdr_len;
                size_t data_len = payload_off + 6 + pes_len - data_start;
                if (data_len > 0 && data_start + data_len <= PKT) {
                    out.insert(out.end(), pkt + data_start, pkt + data_start + data_len);
                }
            } else {
                // continuation
                size_t avail = PKT - payload_off;
                out.insert(out.end(), pkt + payload_off, pkt + payload_off + avail);
            }
        }
    }
}

static i2s_std_slot_config_t s_slot_cfg_global = {};
// HLS player task: playlist -> segments -> TS demux -> ADTS -> AAC decode -> I2S
struct HlsContext {
    MiniRadio* self;
    char playlist_url[256];
    std::vector<std::string> segments;
    size_t seg_idx = 0;
    bool running = false;
};

static void HlsTask(void* arg) {
    HlsContext* ctx = (HlsContext*)arg;
    MiniRadio* self = ctx->self;

    // fetch playlist
    std::string text;
    if (!FetchUrl(ctx->playlist_url, text)) {
        ESP_LOGE(TAG, "playlist fetch failed");
        delete ctx;
        vTaskDelete(NULL);
        return;
    }
    ctx->segments = ParseM3u8(text, ctx->playlist_url);
    if (ctx->segments.empty()) {
        ESP_LOGE(TAG, "no segments in playlist");
        delete ctx;
        vTaskDelete(NULL);
        return;
    }
    ESP_LOGI(TAG, "hls: %u segments", (unsigned)ctx->segments.size());

    // create AAC decoder
    MiniRadioImpl* m = self->impl();
    if (!m->decoder) {
        m->decoder = new AACDecoder(m->dummyAudio);
        if (!m->decoder->init(MiniRadioImpl::kOutBufSamples)) {
            ESP_LOGE(TAG, "aac decoder init failed");
            delete ctx;
            vTaskDelete(NULL);
            return;
        }
    }
    m->state = State::Playing;
    m->playing = true;

    while (ctx->running) {
        if (ctx->seg_idx >= ctx->segments.size()) {
            // live playlist: refetch
            ctx->seg_idx = 0;
            std::string t2;
            if (!FetchUrl(ctx->playlist_url, t2)) break;
            ctx->segments = ParseM3u8(t2, ctx->playlist_url);
            if (ctx->segments.empty()) break;
            vTaskDelay(pdMS_TO_TICKS(2000));
            continue;
        }
        const std::string& seg = ctx->segments[ctx->seg_idx];

        // download segment
        std::string raw;
        if (!FetchUrl(seg, raw)) {
            ESP_LOGW(TAG, "segment fetch failed, retry");
            vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }

        // demux TS -> ADTS stream
        std::vector<uint8_t> adts(raw.size());
        DemuxTs((const uint8_t*)raw.data(), raw.size(), adts);

        // decode ADTS frames
        size_t inLen = adts.size();
        uint8_t* ptr = adts.data();
        int32_t left = (int32_t)inLen;
        while (left > 0 && ctx->running) {
            int32_t skip = m->decoder->findSyncWord(ptr, left);
            if (skip <= 0) break;
            ptr += skip;
            left -= skip;

            int32_t bytesLeft = left;
            int32_t res = m->decoder->decode(ptr, &bytesLeft, (int32_t*)m->outBuf);
            int32_t consumed = left - bytesLeft;
            if (res == AACDecoder::AAC_NONE || res < 0) {
                // bad frame, skip one byte
                ptr++;
                left--;
                continue;
            }
            uint32_t samples = m->decoder->getOutputSamples();
            if (samples > 0) {
                uint32_t rate = m->decoder->getSampleRate();
                uint8_t channels = m->decoder->getChannels();
                if (rate && rate != m->current_rate) {
                    i2s_channel_disable(m->tx);
                    i2s_std_config_t cfg = {
                        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(rate),
                        .slot_cfg = s_slot_cfg_global,
                        .gpio_cfg = {
                            .mclk = I2S_GPIO_UNUSED,
                            .bclk = m->bclk, .ws = m->ws, .dout = m->dout, .din = I2S_GPIO_UNUSED,
                            .invert_flags = {.mclk_inv = false, .bclk_inv = false, .ws_inv = false},
                        },
                    };
                    if (i2s_channel_init_std_mode(m->tx, &cfg) == ESP_OK) {
                        m->current_rate = rate;
                        i2s_channel_enable(m->tx);
                    }
                }
                float gain = m->volume / 100.0f;
                if (channels == 1 && samples % 2 == 0) {
                    for (uint32_t i = 0; i < samples; i += 2) {
                        int32_t v = (int32_t)(m->outBuf[i] * gain);
                        int32_t cv = v < -32768 ? -32768 : (v > 32767 ? 32767 : v);
                        m->outBuf[i] = m->outBuf[i + 1] = (int16_t)cv;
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
            ptr += consumed;
            left -= consumed;
            if (consumed == 0) break;
        }
        ctx->seg_idx++;
        if (ctx->running) vTaskDelay(pdMS_TO_TICKS(50));
    }

    m->state = State::Idle;
    m->playing = false;
    delete ctx;
    vTaskDelete(NULL);
}



void StartHls(MiniRadio* self, const char* playlist_url) {

    HlsContext* ctx = new HlsContext();
    ctx->self = self;
    strncpy(ctx->playlist_url, playlist_url, sizeof(ctx->playlist_url) - 1);
    ctx->running = true;
    xTaskCreate(HlsTask, "hls_player", 12288, ctx, 5, nullptr);
}

}  // namespace mini_radio
