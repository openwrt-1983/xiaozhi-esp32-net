#pragma once

#include <string>

namespace mini_radio {

// Fetch an RSS podcast feed and add its episodes to the station store.
// Returns number of episodes added.
int AddPodcastFeed(const std::string& rss_url);

}  // namespace mini_radio
