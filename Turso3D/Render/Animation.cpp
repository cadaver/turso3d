// For conditions of distribution and use, see copyright notice in License.txt

#include "../IO/Log.h"
#include "../IO/Stream.h"
#include "Animation.h"

#include <tracy/Tracy.hpp>

void AnimationTrack::FindKeyFrameIndex(float time, uint32_t& index) const
{
    if (time < 0.0f)
        time = 0.0f;

    uint32_t numKeyFrames = (uint32_t)keyFrames.size();

    if (index >= numKeyFrames)
        index = numKeyFrames - 1;

    // Check for being too far ahead
    while (index && time < keyFrames[index].time)
        --index;

    // Check for being too far behind
    while (index < numKeyFrames - 1 && time >= keyFrames[index + 1].time)
        ++index;
}

Animation::Animation() :
    length(0.0f)
{
}

Animation::~Animation()
{
}

void Animation::Register()
{
    RegisterType<Animation>();
}

bool Animation::Load(Stream& source)
{
    ZoneScoped;

    /// \todo Develop own format for Turso3D
    if (source.ReadFileID() != "UANI")
    {
        LOGERROR(source.Name() + " is not a valid animation file");
        return false;
    }

    // Read name and length
    animationName = source.ReadStringLegacy();
    animationNameHash = animationName;
    length = source.Read<float>();
    tracks.clear();

    size_t numTracks = source.Read<unsigned>();

    // Read tracks
    for (size_t i = 0; i < numTracks; ++i)
    {
        AnimationTrack* newTrack = CreateTrack(source.ReadStringLegacy());
        newTrack->channelMask = source.Read<uint8_t>();

        size_t numKeyFrames = source.Read<uint32_t>();
        newTrack->keyFrames.resize(numKeyFrames);

        // Read keyframes of the track
        for (size_t j = 0; j < numKeyFrames; ++j)
        {
            AnimationKeyFrame& newKeyFrame = newTrack->keyFrames[j];
            newKeyFrame.time = source.Read<float>();
            if (newTrack->channelMask & CHANNEL_POSITION)
                newKeyFrame.position = source.Read<Vector3>();
            if (newTrack->channelMask & CHANNEL_ROTATION)
                newKeyFrame.rotation = source.Read<Quaternion>();
            if (newTrack->channelMask & CHANNEL_SCALE)
                newKeyFrame.scale = source.Read<Vector3>();
        }
    }

    return true;
}

void Animation::SetAnimationName(const std::string& name_)
{
    animationName = name_;
    animationNameHash = StringHash(name_);
}

void Animation::SetLength(float length_)
{
    length = Max(length_, 0.0f);
}

AnimationTrack* Animation::CreateTrack(const std::string& name_)
{
    StringHash nameHash_(name_);
    AnimationTrack* oldTrack = FindTrack(nameHash_);
    if (oldTrack)
        return oldTrack;

    AnimationTrack& newTrack = tracks[nameHash_];
    newTrack.name = name_;
    newTrack.nameHash = nameHash_;
    return &newTrack;
}

void Animation::RemoveTrack(const std::string& name_)
{
    auto it = tracks.find(StringHash(name_));
    if (it != tracks.end())
        tracks.erase(it);
}

void Animation::RemoveAllTracks()
{
    tracks.clear();
}

AnimationTrack* Animation::Track(size_t index) const
{
    if (index >= tracks.size())
        return nullptr;

    size_t j = 0;
    for (auto it = tracks.begin(); it != tracks.end(); ++it)
    {
        if (j == index)
            return const_cast<AnimationTrack*>(&(it->second));
        ++j;
    }

    return nullptr;
}

AnimationTrack* Animation::FindTrack(const std::string& name_) const
{
    auto it = tracks.find(StringHash(name_));
    return it != tracks.end() ? const_cast<AnimationTrack*>(&(it->second)) : nullptr;
}

AnimationTrack* Animation::FindTrack(StringHash nameHash_) const
{
    auto it = tracks.find(nameHash_);
    return it != tracks.end() ? const_cast<AnimationTrack*>(&(it->second)) : nullptr;
}
