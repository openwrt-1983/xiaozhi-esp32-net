#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace mini_radio {

// A radio station entry
struct Station {
    std::string name;   // display name
    std::string url;    // stream URL
    bool is_podcast = false;  // from RSS feed
};

// Station store: built-in default stations + NVS persistence + last-played memory
class StationStore {
  public:
    // Load defaults + NVS overrides. Safe to call once at boot.
    void Load();

    // Current station list (defaults merged with user edits from web portal)
    const std::vector<Station>& stations() const { return stations_; }
    std::vector<Station>& stations_mutable() { return stations_; }

    // Find station index by URL; returns -1 if not found
    int FindByUrl(const std::string& url) const;

    // Persist the (possibly edited) list to NVS
    bool Save();

    // Remember last played station URL (memory playback)
    std::string last_played_url() const { return last_played_; }
    void set_last_played(const std::string& url) { last_played_ = url; }

  private:
    std::vector<Station> stations_;
    std::string last_played_;

    void LoadDefaults();
    void LoadNvs();
    void SaveNvs();
};

// Process-wide station store
StationStore& GetStationStore();

}  // namespace mini_radio
