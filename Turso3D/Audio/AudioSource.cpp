// For conditions of distribution and use, see copyright notice in License.txt

#include "ALDefs.h"
#include "AudioFile.h"
#include "AudioSource.h"
#include "../IO/Log.h"

#include <stb_vorbis.h>
#include <cfloat>

AudioSource::AudioSource() :
    source(0),
    streamBuffer(0),
    decoder(nullptr),
    streamChannels(0),
    gain(1.0f),
    pitch(1.0f),
    looping(false),
    positional(false),
    position(Vector3::ZERO),
    velocity(Vector3::ZERO)
{
    Audio::RegisterSource(this);
}

AudioSource::~AudioSource()
{
    ReleaseALSource();
    CloseDecoder();
    Audio::UnregisterSource(this);
}

void AudioSource::Play(AudioFile* newFile, bool loop)
{
    if (!CreateALSource())
        return;

    StopSource();
    CloseDecoder();
    synthCallback = nullptr;
    file = newFile;
    looping = loop;

    if (!file || !file->Data().size())
        return;

    if (file->IsStreamed())
    {
        const std::vector<uint8_t>& vorbisData = file->Data();
        int error = 0;
        decoder = stb_vorbis_open_memory(vorbisData.data(), (int)vorbisData.size(), &error, nullptr);
        if (!decoder)
        {
            LOGERRORF("Could not open Vorbis stream %s, error %d", file->Name().c_str(), error);
            return;
        }

        streamChannels = file->Channels();
        if (!SetupStreamBuffer(ALFormat(streamChannels, 16), file->Frequency()))
            return;

        // Looping is handled by the stream callback
        alSourcei(source, AL_LOOPING, AL_FALSE);
    }
    else
    {
        uint32_t buffer = file->ALBuffer();
        if (!buffer)
            return;

        alSourcei(source, AL_BUFFER, (ALint)buffer);
        alSourcei(source, AL_LOOPING, loop ? AL_TRUE : AL_FALSE);
    }

    alSourcePlay(source);
}

void AudioSource::Play(const AudioSynthCallback& callback, uint32_t frequency, uint32_t channels)
{
    if (!CreateALSource())
        return;

    StopSource();
    CloseDecoder();
    file.Reset();

    if (!callback || !frequency || (channels != 1 && channels != 2))
    {
        synthCallback = nullptr;
        return;
    }

    synthCallback = callback;
    streamChannels = channels;
    if (!SetupStreamBuffer(ALFormat(channels, 32), frequency))
        return;

    alSourcei(source, AL_LOOPING, AL_FALSE);
    alSourcePlay(source);
}

void AudioSource::Stop()
{
    StopSource();
    CloseDecoder();
    synthCallback = nullptr;
    file.Reset();
}

void AudioSource::Pause()
{
    if (source)
        alSourcePause(source);
}

void AudioSource::Resume()
{
    if (IsPaused())
        alSourcePlay(source);
}

void AudioSource::SetGain(float gain_)
{
    gain = Max(gain_, 0.0f);
    if (source)
        alSourcef(source, AL_GAIN, gain);
}

void AudioSource::SetPitch(float pitch_)
{
    pitch = Max(pitch_, M_EPSILON);
    if (source)
        alSourcef(source, AL_PITCH, pitch);
}

void AudioSource::SetLooping(bool enable)
{
    looping = enable;

    // Streams loop in the callback, static buffers through OpenAL
    if (source && !decoder && !synthCallback)
        alSourcei(source, AL_LOOPING, enable ? AL_TRUE : AL_FALSE);
}

void AudioSource::SetPositional(bool enable)
{
    positional = enable;
    if (source)
    {
        // Non-positional sources are placed at the listener
        Vector3 alPosition = positional ? ToALVector(position) : Vector3::ZERO;
        Vector3 alVelocity = positional ? ToALVector(velocity) : Vector3::ZERO;
        alSourcei(source, AL_SOURCE_RELATIVE, positional ? AL_FALSE : AL_TRUE);
        alSource3f(source, AL_POSITION, alPosition.x, alPosition.y, alPosition.z);
        alSource3f(source, AL_VELOCITY, alVelocity.x, alVelocity.y, alVelocity.z);
    }
}

void AudioSource::SetPosition(const Vector3& position_)
{
    position = position_;
    if (source && positional)
    {
        Vector3 alPosition = ToALVector(position);
        alSource3f(source, AL_POSITION, alPosition.x, alPosition.y, alPosition.z);
    }
}

void AudioSource::SetVelocity(const Vector3& velocity_)
{
    velocity = velocity_;
    if (source && positional)
    {
        Vector3 alVelocity = ToALVector(velocity);
        alSource3f(source, AL_VELOCITY, alVelocity.x, alVelocity.y, alVelocity.z);
    }
}

void AudioSource::SetAttenuation(float referenceDistance_, float maxDistance_, float rolloffFactor_)
{
    referenceDistance = Max(referenceDistance_, 0.0f);
    maxDistance = Max(maxDistance_, referenceDistance);
    rolloffFactor = Max(rolloffFactor_, 0.0f);

    if (source)
    {
        alSourcef(source, AL_REFERENCE_DISTANCE, referenceDistance);
        alSourcef(source, AL_MAX_DISTANCE, maxDistance);
        alSourcef(source, AL_ROLLOFF_FACTOR, rolloffFactor);
    }
}

bool AudioSource::IsPlaying() const
{
    if (!source)
        return false;

    ALint state = AL_STOPPED;
    alGetSourcei(source, AL_SOURCE_STATE, &state);
    return state == AL_PLAYING;
}

bool AudioSource::IsPaused() const
{
    if (!source)
        return false;

    ALint state = AL_STOPPED;
    alGetSourcei(source, AL_SOURCE_STATE, &state);
    return state == AL_PAUSED;
}

bool AudioSource::CreateALSource()
{
    if (source)
        return true;
    if (!Audio::IsInitialized())
        return false;

    alGetError();
    alGenSources(1, &source);
    if (alGetError() != AL_NO_ERROR)
    {
        LOGERROR("Could not create audio source");
        source = 0;
        return false;
    }

    // Apply the stored properties
    alSourcef(source, AL_GAIN, gain);
    alSourcef(source, AL_PITCH, pitch);
    SetPositional(positional);
    SetAttenuation(referenceDistance, maxDistance, rolloffFactor);
    return true;
}

void AudioSource::ReleaseALSource()
{
    if (!source)
        return;

    if (Audio::IsInitialized())
    {
        StopSource();
        alDeleteSources(1, &source);
        if (streamBuffer)
            alDeleteBuffers(1, &streamBuffer);
    }

    source = 0;
    streamBuffer = 0;
}

void AudioSource::StopSource()
{
    if (source)
    {
        // Stopping locks the source against the mixing thread, so the stream callback is not running after this
        alSourceStop(source);
        alSourcei(source, AL_BUFFER, 0);
    }
}

bool AudioSource::SetupStreamBuffer(int format, uint32_t frequency)
{
    if (!streamBuffer)
        alGenBuffers(1, &streamBuffer);

    // The buffer must not be attached to the source while the callback is set
    alGetError();
    alBufferCallbackSOFT(streamBuffer, format, (ALsizei)frequency, reinterpret_cast<ALBUFFERCALLBACKTYPESOFT>(&StreamCallback), this);
    alSourcei(source, AL_BUFFER, (ALint)streamBuffer);

    if (alGetError() != AL_NO_ERROR)
    {
        LOGERROR("Could not set up audio stream buffer");
        StopSource();
        return false;
    }

    return true;
}

void AudioSource::CloseDecoder()
{
    if (decoder)
    {
        stb_vorbis_close(decoder);
        decoder = nullptr;
    }
}

int AudioSource::FillStream(void* dest, int numBytes)
{
    if (synthCallback)
    {
        uint32_t frameSize = streamChannels * sizeof(float);
        uint32_t numFrames = (uint32_t)numBytes / frameSize;
        uint32_t written = synthCallback(static_cast<float*>(dest), numFrames);
        return (int)(Min(written, numFrames) * frameSize);
    }

    if (decoder)
    {
        short* samples = static_cast<short*>(dest);
        int totalShorts = numBytes / (int)sizeof(short);
        int numShorts = totalShorts - totalShorts % (int)streamChannels;
        int filled = 0;
        bool rewound = false;

        while (filled < numShorts)
        {
            int frames = stb_vorbis_get_samples_short_interleaved(decoder, (int)streamChannels, samples + filled, numShorts - filled);
            if (frames > 0)
            {
                filled += frames * (int)streamChannels;
                rewound = false;
            }
            // At the end: rewind if looping, but guard against a stream that produces no samples
            else if (looping && !rewound)
            {
                stb_vorbis_seek_start(decoder);
                rewound = true;
            }
            else
                break;
        }

        return filled * (int)sizeof(short);
    }

    return 0;
}

int AudioSource::StreamCallback(void* userPtr, void* dest, int numBytes)
{
    return static_cast<AudioSource*>(userPtr)->FillStream(dest, numBytes);
}
