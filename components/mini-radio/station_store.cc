#include "station_store.h"

#include <nvs_flash.h>
#include <nvs.h>
#include <esp_log.h>
#include <cstring>

namespace mini_radio {

static const char* TAG = "station_store";

// Built-in default stations (Chinese + international popular streams)
static const Station kDefaults[] = {
    {"喜马拉雅 动听", "http://stream.chinabroadcast.cn/audio/2016/wlmygbcs1.mp3"},
    {"经典 FM 94.7", "http://radio.louternfm.com/947.mp3"},
    {"CRI Hit FM 劲曲调频", "http://ngcdn001.lizhi.fm/live/sl_1_1_947_480k.mp3"},
    {"City Pop Radio", "https://s8.drphzo8.com:19556/cpopl"},
    {"Chillhop Radio", "https://stream.zeno.fm/0vyr2zgrs6uvv"},
    {"Lofi Girl", "https://radio.hyperion.stream/1lofi.mp3"},
    {"Radio Paradise Main Mix", "https://stream.radioparadise.com/a/play"},
};

void StationStore::LoadDefaults() {
    stations_.clear();
    for (const auto& s : kDefaults) {
        Station st;
        st.name = s.name;
        st.url = s.url;
        st.is_podcast = false;
        stations_.push_back(st);
    }
}

void StationStore::LoadNvs() {
    nvs_handle_t nvs = 0;
    esp_err_t err = nvs_open("mini_radio", NVS_READONLY, &nvs);
    if (err != ESP_OK) return;

    // load last played
    size_t len = 0;
    if (nvs_get_str(nvs, "last_url", nullptr, &len) == ESP_OK && len > 1) {
        std::string url(len, '\0');
        nvs_get_str(nvs, "last_url", url.data(), &len);
        url.resize(len - 1);
        last_played_ = url;
    }

    // load station count
    uint32_t count = 0;
    if (nvs_get_u32(nvs, "st_count", &count) == ESP_OK && count > 0 && count <= 200) {
        stations_.clear();
        for (uint32_t i = 0; i < count; i++) {
            char key[24];
            snprintf(key, sizeof(key), "st%lu_n", (unsigned long)i);
            size_t nlen = 0;
            if (nvs_get_str(nvs, key, nullptr, &nlen) != ESP_OK || nlen == 0) continue;
            std::string name(nlen, '\0');
            nvs_get_str(nvs, key, name.data(), &nlen);
            name.resize(nlen - 1);

            snprintf(key, sizeof(key), "st%lu_u", (unsigned long)i);
            size_t ulen = 0;
            if (nvs_get_str(nvs, key, nullptr, &ulen) != ESP_OK || ulen == 0) continue;
            std::string url(ulen, '\0');
            nvs_get_str(nvs, key, url.data(), &ulen);
            url.resize(ulen - 1);

            Station st;
            st.name = name;
            st.url = url;
            st.is_podcast = false;
            stations_.push_back(st);
        }
    }
    nvs_close(nvs);
}

void StationStore::Load() {
    LoadDefaults();
    LoadNvs();  // NVS overrides defaults if user edited via web portal
}

int StationStore::FindByUrl(const std::string& url) const {
    for (size_t i = 0; i < stations_.size(); i++) {
        if (stations_[i].url == url) return (int)i;
    }
    return -1;
}

bool StationStore::Save() {
    nvs_handle_t nvs = 0;
    esp_err_t err = nvs_open("mini_radio", NVS_READWRITE, &nvs);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs_open failed");
        return false;
    }
    nvs_set_u32(nvs, "st_count", (uint32_t)stations_.size());
    for (size_t i = 0; i < stations_.size(); i++) {
        char key[24];
        snprintf(key, sizeof(key), "st%u_n", (unsigned)i);
        nvs_set_str(nvs, key, stations_[i].name.c_str());
        snprintf(key, sizeof(key), "st%u_u", (unsigned)i);
        nvs_set_str(nvs, key, stations_[i].url.c_str());
    }
    if (!last_played_.empty()) {
        nvs_set_str(nvs, "last_url", last_played_.c_str());
    }
    nvs_commit(nvs);
    nvs_close(nvs);
    return true;
}

StationStore& GetStationStore() {
    static StationStore instance;
    return instance;
}

}  // namespace mini_radio
