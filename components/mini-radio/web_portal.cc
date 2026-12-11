#include "web_portal.h"

#include <esp_http_server.h>
#include <esp_log.h>
#include <cJSON.h>
#include <cstring>
#include <string>
#include <vector>

#include "station_store.h"
#include "podcast.h"

namespace mini_radio {

static const char* TAG = "web_portal";

// GET /stations -> JSON array
static esp_err_t StationsGet(httpd_req_t* req) {
    auto& store = GetStationStore();
    cJSON* arr = cJSON_CreateArray();
    for (const auto& st : store.stations()) {
        cJSON* o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "name", st.name.c_str());
        cJSON_AddStringToObject(o, "url", st.url.c_str());
        cJSON_AddBoolToObject(o, "podcast", st.is_podcast);
        cJSON_AddItemToArray(arr, o);
    }
    char* json = cJSON_PrintUnformatted(arr);
    httpd_resp_set_type(req, "application/json");
    esp_err_t err = httpd_resp_send(req, json, strlen(json));
    cJSON_Delete(arr);
    free(json);
    return err;
}

// read whole POST body
static esp_err_t ReadBody(httpd_req_t* req, std::string& out) {
    out.clear();
    char buf[512];
    ssize_t r;
    while ((r = httpd_req_recv(req, buf, sizeof(buf))) > 0) {
        out.append(buf, r);
    }
    if (r == HTTPD_SOCK_ERR_FAIL) return ESP_FAIL;
    return ESP_OK;
}

// POST /stations  body lines "name|url" -> replaces list
static esp_err_t StationsPost(httpd_req_t* req) {
    std::string body;
    if (ReadBody(req, body) != ESP_OK) return ESP_FAIL;
    std::vector<Station> parsed;
    size_t pos = 0;
    while (pos < body.size()) {
        size_t eol = body.find('\n', pos);
        if (eol == std::string::npos) eol = body.size();
        std::string line = body.substr(pos, eol - pos);
        size_t sep = line.find('|');
        if (sep != std::string::npos) {
            Station st;
            st.name = line.substr(0, sep);
            st.url = line.substr(sep + 1);
            st.is_podcast = false;
            if (!st.name.empty() && !st.url.empty()) parsed.push_back(st);
        }
        pos = eol + 1;
    }
    auto& store = GetStationStore();
    store.stations_mutable() = parsed;
    store.Save();
    httpd_resp_send(req, "saved", 5);
    return ESP_OK;
}

// POST /stations/add  body "name|url"
static esp_err_t StationAddPost(httpd_req_t* req) {
    std::string body;
    if (ReadBody(req, body) != ESP_OK) return ESP_FAIL;
    size_t sep = body.find('|');
    if (sep == std::string::npos) {
        httpd_resp_send(req, "bad format", 10);
        return ESP_OK;
    }
    Station st;
    st.name = body.substr(0, sep);
    st.url = body.substr(sep + 1);
    st.is_podcast = false;
    auto& store = GetStationStore();
    store.stations_mutable().push_back(st);
    store.Save();
    httpd_resp_send(req, "added", 5);
    return ESP_OK;
}

// POST /podcast  body: rss url
static esp_err_t PodcastPost(httpd_req_t* req) {
    std::string body;
    if (ReadBody(req, body) != ESP_OK) return ESP_FAIL;
    while (!body.empty() && (body.back() == '\r' || body.back() == '\n' || body.back() == ' ')) body.pop_back();
    int added = 0;
    if (!body.empty()) added = AddPodcastFeed(body);
    char msg[32];
    snprintf(msg, sizeof(msg), "added %d", added);
    httpd_resp_send(req, msg, strlen(msg));
    return ESP_OK;
}

static httpd_handle_t start_server() {
    httpd_handle_t server = nullptr;
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.max_uri_handlers = 8;
    config.stack_size = 8192;

    if (httpd_start(&server, &config) != ESP_OK) return nullptr;

    static httpd_uri_t stations_get = {
        .uri = "/stations",
        .method = HTTP_GET,
        .handler = StationsGet,
        .user_ctx = nullptr,
    };
    httpd_register_uri_handler(server, &stations_get);

    static httpd_uri_t stations_post = {
        .uri = "/stations",
        .method = HTTP_POST,
        .handler = StationsPost,
        .user_ctx = nullptr,
    };
    httpd_register_uri_handler(server, &stations_post);

    static httpd_uri_t station_add = {
        .uri = "/stations/add",
        .method = HTTP_POST,
        .handler = StationAddPost,
        .user_ctx = nullptr,
    };
    httpd_register_uri_handler(server, &station_add);

    static httpd_uri_t podcast_post = {
        .uri = "/podcast",
        .method = HTTP_POST,
        .handler = PodcastPost,
        .user_ctx = nullptr,
    };
    httpd_register_uri_handler(server, &podcast_post);

    return server;
}

static httpd_handle_t g_server = nullptr;

void StartWebPortal() {
    if (g_server) return;
    g_server = start_server();
    if (g_server) {
        ESP_LOGI(TAG, "web portal started on port 80");
    }
}

}  // namespace mini_radio
