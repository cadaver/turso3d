// For conditions of distribution and use, see copyright notice in License.txt

// Internal OpenAL definitions for the audio subsystem implementation. Not to be included by users.

#pragma once

#include "../Math/Vector3.h"

#include <AL/al.h>
#include <AL/alc.h>

#ifndef AL_FORMAT_MONO_FLOAT32
#define AL_FORMAT_MONO_FLOAT32 0x10010
#endif
#ifndef AL_FORMAT_STEREO_FLOAT32
#define AL_FORMAT_STEREO_FLOAT32 0x10011
#endif

// AL_SOFT_callback_buffer extension, implemented by MojoAL. The callback is called from the audio mixing thread and should return the number of bytes written;
// returning less than requested ends playback
extern "C"
{
typedef ALsizei (AL_APIENTRY *ALBUFFERCALLBACKTYPESOFT)(ALvoid* userptr, ALvoid* sampledata, ALsizei numbytes);
AL_API void AL_APIENTRY alBufferCallbackSOFT(ALuint buffer, ALenum format, ALsizei freq, ALBUFFERCALLBACKTYPESOFT callback, ALvoid* userptr);
}

// Convert a vector from the engine's left-handed coordinates to OpenAL's right-handed coordinates.
inline Vector3 ToALVector(const Vector3& vec) { return Vector3(vec.x, vec.y, -vec.z); }

// Return OpenAL buffer format for channels and sample bits (8 = unsigned integer, 16 = signed integer, 32 = float), or 0 if unsupported.
inline ALenum ALFormat(uint32_t channels, uint32_t sampleBits)
{
    if (channels == 1)
        return sampleBits == 8 ? AL_FORMAT_MONO8 : sampleBits == 16 ? AL_FORMAT_MONO16 : sampleBits == 32 ? AL_FORMAT_MONO_FLOAT32 : 0;
    else if (channels == 2)
        return sampleBits == 8 ? AL_FORMAT_STEREO8 : sampleBits == 16 ? AL_FORMAT_STEREO16 : sampleBits == 32 ? AL_FORMAT_STEREO_FLOAT32 : 0;
    else
        return 0;
}
