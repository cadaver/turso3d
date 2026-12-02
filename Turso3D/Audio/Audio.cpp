// For conditions of distribution and use, see copyright notice in License.txt

#include "ALDefs.h"
#include "Audio.h"
#include "AudioFile.h"
#include "AudioSource.h"
#include "../Base/AutoPtr.h"
#include "../IO/Log.h"

#include <algorithm>
#include <mutex>
#include <vector>

namespace Audio
{

static ALCdevice* device = nullptr;
static ALCcontext* context = nullptr;
static float masterGain = 1.0f;
static float dopplerFactor = 1.0f;
static float speedOfSound = 343.3f;
static Vector3 listenerPosition = Vector3::ZERO;
static Quaternion listenerRotation = Quaternion::IDENTITY;
static Vector3 listenerVelocity = Vector3::ZERO;
static std::vector<AudioSource*> sources;
static std::vector<AudioFile*> files;
// Files may be loaded from worker threads, so protect their registration
static std::mutex filesMutex;
static std::vector<AutoPtr<AudioSource> > oneshotSources;

static float defaultReferenceDistance = 1.0f;
static float defaultMaxDistance = M_MAX_FLOAT;
static float defaultRolloffFactor = 1.0f;

static void ApplyListener()
{
    Vector3 position = ToALVector(listenerPosition);
    Vector3 velocity = ToALVector(listenerVelocity);
    Vector3 forward = ToALVector(listenerRotation * Vector3::FORWARD);
    Vector3 up = ToALVector(listenerRotation * Vector3::UP);
    float orientation[] = { forward.x, forward.y, forward.z, up.x, up.y, up.z };

    alListenerf(AL_GAIN, masterGain);
    alListener3f(AL_POSITION, position.x, position.y, position.z);
    alListener3f(AL_VELOCITY, velocity.x, velocity.y, velocity.z);
    alListenerfv(AL_ORIENTATION, orientation);
}

static AudioSource* FindFreeOneshotSource()
{
    AudioSource* ret = nullptr;

    for (auto it = oneshotSources.begin(); it != oneshotSources.end();)
    {
        AudioSource* source = *it;
        if (!source->IsPlaying())
        {
            if (!ret)
                ret = source;
            else
            {
                it = oneshotSources.erase(it);
                continue;
            }
        }
        ++it;
    }

    if (!ret)
    {
        ret = new AudioSource();
        oneshotSources.push_back(ret);
    }

    return ret;
}

bool Init(const char* deviceName)
{
    if (context)
        return true;

    device = alcOpenDevice(deviceName);
    if (!device)
    {
        LOGERROR("Could not open audio device");
        return false;
    }

    context = alcCreateContext(device, nullptr);
    if (!context || !alcMakeContextCurrent(context))
    {
        LOGERROR("Could not create audio context");
        if (context)
            alcDestroyContext(context);
        alcCloseDevice(device);
        context = nullptr;
        device = nullptr;
        return false;
    }

    alDistanceModel(AL_INVERSE_DISTANCE_CLAMPED);
    alDopplerFactor(dopplerFactor);
    alSpeedOfSound(speedOfSound);
    ApplyListener();

    LOGINFOF("Audio initialized: %s", alcGetString(device, ALC_DEVICE_SPECIFIER));
    return true;
}

void Uninit()
{
    if (!context)
        return;

    // Cleanup oneshot sources
    oneshotSources.clear();

    // Then release remaining sources, as they may hold buffers of the files
    for (auto it = sources.begin(); it != sources.end(); ++it)
        (*it)->ReleaseALSource();

    {
        std::lock_guard<std::mutex> lock(filesMutex);
        for (auto it = files.begin(); it != files.end(); ++it)
            (*it)->ReleaseALBuffer();
    }

    alcMakeContextCurrent(nullptr);
    alcDestroyContext(context);
    alcCloseDevice(device);
    context = nullptr;
    device = nullptr;
}

bool IsInitialized()
{
    return context != nullptr;
}

void SetMasterGain(float gain)
{
    masterGain = Max(gain, 0.0f);
    if (context)
        alListenerf(AL_GAIN, masterGain);
}

void SetListenerTransform(const Vector3& position, const Quaternion& rotation)
{
    listenerPosition = position;
    listenerRotation = rotation;
    if (context)
        ApplyListener();
}

void SetListenerVelocity(const Vector3& velocity)
{
    listenerVelocity = velocity;
    if (context)
    {
        Vector3 alVelocity = ToALVector(velocity);
        alListener3f(AL_VELOCITY, alVelocity.x, alVelocity.y, alVelocity.z);
    }
}

void SetDopplerFactor(float factor)
{
    dopplerFactor = Max(factor, 0.0f);
    if (context)
        alDopplerFactor(dopplerFactor);
}

void SetSpeedOfSound(float speed)
{
    speedOfSound = Max(speed, M_EPSILON);
    if (context)
        alSpeedOfSound(speedOfSound);
}

void SetDefaultAttenuation(float referenceDistance, float maxDistance, float rolloffFactor)
{
    defaultReferenceDistance = referenceDistance;
    defaultMaxDistance = maxDistance;
    defaultRolloffFactor = rolloffFactor;
}

void PlayAudio(AudioFile* file, const Vector3& position, float gain, float pitch)
{
    if (!file)
        return;

    AudioSource* source = FindFreeOneshotSource();
    source->SetPositional(true);
    source->SetPosition(position);
    source->SetGain(gain);
    source->SetPitch(pitch);
    source->Play(file);
}

void PlayAudio(AudioFile* file, float gain, float pitch)
{
    if (!file)
        return;

    AudioSource* source = FindFreeOneshotSource();
    source->SetPositional(false);
    source->SetGain(gain);
    source->SetPitch(pitch);
    source->Play(file);
}

float MasterGain()
{
    return masterGain;
}

const Vector3& ListenerPosition()
{
    return listenerPosition;
}

const Quaternion& ListenerRotation()
{
    return listenerRotation;
}

const Vector3& ListenerVelocity()
{
    return listenerVelocity;
}

void RegisterSource(AudioSource* source)
{
    source->SetAttenuation(defaultReferenceDistance, defaultMaxDistance, defaultRolloffFactor);
    sources.push_back(source);
}

void UnregisterSource(AudioSource* source)
{
    auto it = std::find(sources.begin(), sources.end(), source);
    if (it != sources.end())
        sources.erase(it);
}

void RegisterFile(AudioFile* file)
{
    std::lock_guard<std::mutex> lock(filesMutex);
    files.push_back(file);
}

void UnregisterFile(AudioFile* file)
{
    std::lock_guard<std::mutex> lock(filesMutex);
    auto it = std::find(files.begin(), files.end(), file);
    if (it != files.end())
        files.erase(it);
}

}
