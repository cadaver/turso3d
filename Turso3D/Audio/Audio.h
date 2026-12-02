// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "../Math/Quaternion.h"
#include "../Math/Vector3.h"

class AudioFile;
class AudioSource;

/// %Audio subsystem using MojoAL (OpenAL implementation.)
namespace Audio
{
    /// Initialize with specified device, or null to use default.
    bool Init(const char* deviceName = nullptr);
    /// Uninitialize and close the audio device.
    void Uninit();
    bool IsInitialized();

    /// Set overall volume multiplier.
    void SetMasterGain(float gain);
    /// Set listener position and orientation, typically from the camera.
    void SetListenerTransform(const Vector3& position, const Quaternion& rotation);
    /// Set listener velocity for the Doppler effect.
    void SetListenerVelocity(const Vector3& velocity);
    /// Set Doppler effect strength. 0 disables.
    void SetDopplerFactor(float factor);
    /// Set speed of sound in world units per second, used for the Doppler effect.
    void SetSpeedOfSound(float speed);
    /// Set default attenuation for new sound sources and PlayAudio().
    void SetDefaultAttenuation(float referenceDistance, float maxDistance, float rolloffFactor = 1.0f);
    
    /// Play positional one shot audio without an existing audio source.
    void PlayAudio(AudioFile* file, const Vector3& worldPosition, float gain = 1.0f, float pitch = 1.0f);
    /// Play nonpositional one shot audio without an existing audio source.
    void PlayAudio(AudioFile* file, float gain = 1.0f, float pitch = 1.0f);

    float MasterGain();
    const Vector3& ListenerPosition();
    const Quaternion& ListenerRotation();
    const Vector3& ListenerVelocity();

    /// Internal registration of sources and files, so that their OpenAL objects can be released on Uninit()
    void RegisterSource(AudioSource* source);
    void UnregisterSource(AudioSource* source);
    void RegisterFile(AudioFile* file);
    void UnregisterFile(AudioFile* file);
}
