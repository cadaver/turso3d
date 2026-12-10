// For conditions of distribution and use, see copyright notice in License.txt

#include "ALDefs.h"
#include "Audio.h"
#include "AudioFile.h"
#include "../Base/ThreadSafeAllocator.h"
#include "../IO/Log.h"
#include "../IO/Stream.h"

#include <stb_vorbis.h>
#include <cstring>

#include <tracy/Tracy.hpp>

static size_t streamThreshold = 1024 * 1024;

static uint16_t ReadU16(const uint8_t* ptr)
{
    return (uint16_t)(ptr[0] | (ptr[1] << 8));
}

static uint32_t ReadU32(const uint8_t* ptr)
{
    return (uint32_t)ptr[0] | ((uint32_t)ptr[1] << 8) | ((uint32_t)ptr[2] << 16) | ((uint32_t)ptr[3] << 24);
}

AudioFile::AudioFile() :
    frequency(0),
    channels(0),
    sampleBits(0),
    numFrames(0),
    buffer(0),
    streamed(false)
{
    Audio::RegisterFile(this);
}

AudioFile::~AudioFile()
{
    ReleaseALBuffer();
    Audio::UnregisterFile(this);
}

void AudioFile::Register()
{
    RegisterType(TypeIdStatic(), TypeNameStatic(), new ThreadSafeAllocator<AudioFile>());
}

bool AudioFile::Load(Stream& source)
{
    ZoneScoped;

    std::vector<uint8_t> fileData(source.Size());
    if (fileData.size() != source.Read(fileData.data(), fileData.size()))
    {
        LOGERROR("Could not read audio file " + source.Name());
        return false;
    }

    if (fileData.size() >= 12 && !memcmp(&fileData[0], "RIFF", 4) && !memcmp(&fileData[8], "WAVE", 4))
        return LoadWav(fileData);
    else if (fileData.size() >= 4 && !memcmp(&fileData[0], "OggS", 4))
        return LoadVorbis(fileData);

    LOGERROR("Unrecognized audio file format in " + source.Name());
    return false;
}

bool AudioFile::Define(const void* data_, size_t numBytes, uint32_t frequency_, uint32_t channels_, uint32_t sampleBits_)
{
    if (!ALFormat(channels_, sampleBits_) || !frequency_)
    {
        LOGERROR("Unsupported audio data format");
        return false;
    }

    ReleaseALBuffer();

    const uint8_t* bytes = static_cast<const uint8_t*>(data_);
    data.assign(bytes, bytes + numBytes);
    frequency = frequency_;
    channels = channels_;
    sampleBits = sampleBits_;
    numFrames = (uint32_t)(numBytes / (channels * sampleBits / 8));
    streamed = false;
    return true;
}

uint32_t AudioFile::ALBuffer()
{
    if (!buffer && !streamed && data.size() && Audio::IsInitialized())
    {
        alGenBuffers(1, &buffer);
        alBufferData(buffer, ALFormat(channels, sampleBits), data.data(), (ALsizei)data.size(), (ALsizei)frequency);
        if (alGetError() != AL_NO_ERROR)
        {
            LOGERROR("Could not create audio buffer for " + name);
            ReleaseALBuffer();
        }
    }

    return buffer;
}

void AudioFile::ReleaseALBuffer()
{
    if (buffer)
    {
        if (Audio::IsInitialized())
            alDeleteBuffers(1, &buffer);
        buffer = 0;
    }
}

float AudioFile::Length() const
{
    return frequency ? (float)numFrames / (float)frequency : 0.0f;
}

void AudioFile::SetStreamThreshold(size_t bytes)
{
    streamThreshold = bytes;
}

size_t AudioFile::StreamThreshold()
{
    return streamThreshold;
}

bool AudioFile::LoadWav(const std::vector<uint8_t>& fileData)
{
    uint16_t format = 0;
    uint16_t numChannels = 0;
    uint32_t sampleRate = 0;
    uint16_t bitsPerSample = 0;
    const uint8_t* pcmData = nullptr;
    size_t pcmSize = 0;

    // Go through chunks after the RIFF header. Chunks are padded to even size
    size_t pos = 12;
    while (pos + 8 <= fileData.size())
    {
        const uint8_t* chunk = &fileData[pos];
        size_t chunkSize = ReadU32(chunk + 4);
        size_t chunkDataPos = pos + 8;
        size_t available = fileData.size() - chunkDataPos;

        if (!memcmp(chunk, "fmt ", 4) && chunkSize >= 16 && available >= 16)
        {
            const uint8_t* fmt = &fileData[chunkDataPos];
            format = ReadU16(fmt);
            numChannels = ReadU16(fmt + 2);
            sampleRate = ReadU32(fmt + 4);
            bitsPerSample = ReadU16(fmt + 14);

            // WAVE_FORMAT_EXTENSIBLE: actual format is in the first two bytes of the subformat GUID
            if (format == 0xfffe && chunkSize >= 40 && available >= 40)
                format = ReadU16(fmt + 24);
        }
        else if (!memcmp(chunk, "data", 4))
        {
            pcmData = &fileData[chunkDataPos];
            pcmSize = chunkSize < available ? chunkSize : available;
        }

        pos = chunkDataPos + chunkSize + (chunkSize & 1);
    }

    if (!pcmData || !numChannels)
    {
        LOGERROR("Missing format or data chunk in WAV file " + name);
        return false;
    }

    bool validFormat = (format == 1 && (bitsPerSample == 8 || bitsPerSample == 16)) || (format == 3 && bitsPerSample == 32);
    if (!validFormat || numChannels > 2)
    {
        LOGERRORF("Unsupported WAV format %d, %d bits, %d channels in %s; supported are 8/16-bit integer or 32-bit float PCM, mono or stereo",
            (int)format, (int)bitsPerSample, (int)numChannels, name.c_str());
        return false;
    }

    return Define(pcmData, pcmSize, sampleRate, numChannels, bitsPerSample);
}

bool AudioFile::LoadVorbis(std::vector<uint8_t>& fileData)
{
    int error = 0;
    stb_vorbis* vorbis = stb_vorbis_open_memory(fileData.data(), (int)fileData.size(), &error, nullptr);
    if (!vorbis)
    {
        LOGERRORF("Could not open Vorbis file %s, error %d", name.c_str(), error);
        return false;
    }

    stb_vorbis_info info = stb_vorbis_get_info(vorbis);
    uint32_t outChannels = info.channels > 2 ? 2 : (uint32_t)info.channels;
    uint32_t length = stb_vorbis_stream_length_in_samples(vorbis);
    size_t decodedSize = (size_t)length * outChannels * sizeof(short);

    ReleaseALBuffer();

    frequency = info.sample_rate;
    channels = outChannels;
    sampleBits = 16;
    numFrames = length;

    if (decodedSize > streamThreshold)
    {
        // Keep the compressed data. Each playing source opens its own decoder on it
        stb_vorbis_close(vorbis);
        data.swap(fileData);
        streamed = true;
    }
    else
    {
        data.resize(decodedSize);
        int decodedFrames = stb_vorbis_get_samples_short_interleaved(vorbis, (int)outChannels, reinterpret_cast<short*>(data.data()), (int)(decodedSize / sizeof(short)));
        stb_vorbis_close(vorbis);
        numFrames = (uint32_t)decodedFrames;
        data.resize((size_t)numFrames * outChannels * sizeof(short));
        streamed = false;
    }

    return true;
}
