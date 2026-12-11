#include "podcast.h"

#include <esp_http_client.h>
#include <esp_log.h>
#include <cstring>
#include <string>
#include <vector>

#include "station_store.h"

namespace mini_radio {

static const char* TAG = "podcast";

// minimal RSS 2.0 parsing: extract <item><title>...</title><enclosure url="..."/>
struct RssItem {
    std::string title;
    std::string url;
};

static std::vector<RssItem> ParseRss(const std::string& xml) {
    std::vector<RssItem> items;
    size_t pos = 0;
    while (true) {
        size_t item = xml.find("<item>", pos);
        if (item == std::string::npos) break;
        size_t end = xml.find("</item>", item);
        if (end == std::string::npos) break;
        std::string block = xml.substr(item, end - item + 7);
        pos = end + 7;

        RssItem it;
        size_t t = block.find("<title>");
        if (t != std::string::npos) {
            size_t te = block.find("</title>", t);
            if (te != std::string::npos) {
                it.title = block.substr(t + 7, te - (t + 7));
            }
        }
        size_t e = block.find("<enclosure");
        if (e != std::string::npos) {
            size_t u = block.find("url=\"", e);
            if (u != std::string::npos) {
                u += 5;
                size_t ue = block.find('"', u);
                if (ue != std::string::npos) {
                    it.url = block.substr(u, ue - u);
                }
            }
        }
        if (!it.url.empty()) {
            // skip CDATA markers if present
            if (it.title.size() > 9 && it.title.substr(0, 9) == "<![CDATA[") {
                it.title = it.title.substr(9, it.title.size() - 9 - 3);
            }
            items.push_back(it);
        }
    }
    return items;
}

int AddPodcastFeed(const std::string& rss_url) {
    esp_http_client_config_t cfg = {};
    cfg.url = rss_url.c_str();
    cfg.method = HTTP_METHOD_GET;
    cfg.timeout_ms = 10000;
    cfg.buffer_size = 4096;

    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (!client) return 0;

    int status = esp_http_client_open(client, 0);
    if (status != ESP_OK) {
        esp_http_client_cleanup(client);
        return 0;
    }
    esp_http_client_fetch_headers(client);

    std::string xml;
    char buf[2048];
    int r;
    while ((r = esp_http_client_read(client, buf, sizeof(buf))) > 0) {
        xml.append(buf, r);
    }
    esp_http_client_close(client);
    esp_http_client_cleanup(client);

    if (xml.empty()) {
        ESP_LOGW(TAG, "empty rss feed");
        return 0;
    }

    auto items = ParseRss(xml);
    auto& store = GetStationStore();
    int added = 0;
    for (auto& it : items) {
        if (it.url.empty()) continue;
        Station st;
        st.name = it.title.empty() ? it.url : it.title;
        st.url = it.url;
        st.is_podcast = true;
        store.stations_mutable().push_back(st);
        added++;
    }
    if (added > 0) {
        store.Save();
    }
    ESP_LOGI(TAG, "podcast feed added %d episodes", added);
    return added;
}

}  // namespace mini_radio
