#pragma once

#include "radio_player.h"

namespace mini_radio {

// Start HLS playback: fetches m3u8 playlist, downloads TS segments,
// demuxes to ADTS and decodes via AAC. Runs on its own task.
void StartHls(MiniRadio* self, const char* playlist_url);

}  // namespace mini_radio
