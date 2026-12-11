#pragma once

// Minimal Decoder base for the mini-radio component.
// Extracted from ESP32AudioI2S (Audio.h) so the MP3 decoder can be built
// inside a plain ESP-IDF project without pulling in the Arduino Audio class.

#include <cstddef>
#include <cstdint>
#include <vector>
#include "psram_unique_ptr.hpp"

// Dummy Audio stand-in: decoders hold an Audio& reference (bound in their
// constructors) but never call it. Defined here so every translation unit
// that pulls in a decoder sees the same complete type.
class Audio {
  public:
    template <typename... Args>
    static void AUDIO_LOG_IMPL(uint8_t level, const char* path, int line, const char* func, const char* fmt, Args&&...) {
        (void)level; (void)path; (void)line; (void)func; (void)fmt;
    }
};

class Audio; // forward declaration only

class Decoder {
  public:
    virtual ~Decoder() = default;
    virtual bool                  init(size_t outBuffSize) = 0;
    virtual void                  clear() = 0;
    virtual void                  reset() = 0;
    virtual bool                  isValid() = 0;
    virtual int32_t               findSyncWord(uint8_t* buf, int32_t nBytes) = 0;
    virtual uint8_t               getChannels() = 0;
    virtual uint32_t               getSampleRate() = 0;
    virtual uint8_t               getBitsPerSample() = 0;
    virtual uint32_t               getBitRate() = 0;
    virtual uint32_t               getAudioDataStart() = 0;
    virtual uint32_t               getAudioFileDuration() = 0;
    virtual uint32_t               getOutputSamples() = 0;
    virtual int32_t               decode(uint8_t* inbuf, int32_t* bytesLeft, int32_t* outbuf1) = 0;
    virtual void                  setRawBlockParams(uint8_t param1, uint32_t param2, uint8_t param3, uint32_t param4, uint32_t param5) = 0;
    // AAC/M4A only: hand the original esds AudioSpecificConfig to the decoder so
    // SBR/PS (HE-AAC) is initialised. Other decoders ignore it.
    virtual void                  setAudioSpecificConfig(const uint8_t* asc, size_t len) { (void)asc; (void)len; }
    virtual const char*           getStreamTitle() = 0;
    virtual const char*           whoIsIt() = 0;
    virtual std::vector<uint32_t> getMetadataBlockPicture() = 0;
    virtual const char*           arg1() = 0; // decoder specific
    virtual const char*           arg2() = 0; // decoder specific
    virtual int32_t               val1() = 0; // decoder specific
    virtual int32_t               val2() = 0; // decoder specific

  protected:
    Decoder(Audio& audioRef) : audio(audioRef) {}
    Audio& audio; // protected reference, usable by all subclasses
  private:
    Decoder() = delete; // Deactivate default constructor explicitly
};
