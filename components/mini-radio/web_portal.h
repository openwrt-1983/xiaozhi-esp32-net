#pragma once

#include <esp_http_server.h>

namespace mini_radio {

// Web portal for station management:
//   GET  /stations        -> JSON list of stations
//   POST /stations        -> body: name|url per line, replaces list
//   POST /stations/add    -> body: name|url, appends one station
//   POST /podcast         -> body: rss url, fetches feed and adds episodes
//   GET  /last            -> last played URL
void StartWebPortal();

}  // namespace mini_radio
