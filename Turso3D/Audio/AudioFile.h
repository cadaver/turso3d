// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "../Resource/Resource.h"

#include <vector>

/// Sound data resource. Loads WAV (8/16-bit integer or 32-bit float PCM) and Ogg Vorbis files.
class AudioFile : public Resource
{
    OBJECT(TYPEID_AUDIOFILE, AudioFile);

public:
    AudioFile();
    ~AudioFile();

    static void Register();

    bool Load(Stream& source) override;

    /// Define from raw PCM data. Sample bits 8 = unsigned integer, 16 = signed integer, 32 = float. Channels must be 1 or 2.
    bool Define(const void* data, size_t numBytes, uint32_t frequency, uint32_t channels, uint32_t sampleBits);

    /// Return OpenAL buffer, creating it on first use. Return 0 for streamed files or if audio is not initialized.
    uint32_t ALBuffer();
    /// Release the OpenAL buffer. Called by Audio::Uninit().
    void ReleaseALBuffer();

    /// Return whether is a large Vorbis file that is decoded during playback instead of on load.
    bool IsStreamed() const { return streamed; }
    uint32_t Frequency() const { return frequency; }
    uint32_t Channels() const { return channels; }
    uint32_t SampleBits() const { return sampleBits; }
    /// Return length in seconds.
    float Length() const;
    /// Return decoded PCM data, or the compressed file data for streamed files.
    const std::vector<uint8_t>& Data() const { return data; }

    /// Set decoded size in bytes above which Vorbis files are streamed. Affects files loaded afterward. Default 1MB.
    static void SetStreamThreshold(size_t bytes);
    static size_t StreamThreshold();

private:
    bool LoadWav(const std::vector<uint8_t>& fileData);
    bool LoadVorbis(std::vector<uint8_t>& fileData);

    std::vector<uint8_t> data;
    uint32_t frequency;
    uint32_t channels;
    uint32_t sampleBits;
    uint32_t numFrames;
    uint32_t buffer;
    bool streamed;
};
