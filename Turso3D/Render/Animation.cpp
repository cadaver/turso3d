// For conditions of distribution and use, see copyright notice in License.txt

#include "Animation.h"
#include "Urho3DLoader.h"
#include "../Base/ThreadSafeAllocator.h"
#include "../IO/Log.h"
#include "../IO/Stream.h"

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
    RegisterType(TypeIdStatic(), TypeNameStatic(), new ThreadSafeAllocator<Animation>());
}

bool Animation::Load(Stream& src)
{
    ZoneScoped;

    std::string fileId = src.ReadFileID();
    if (fileId == "UANI")
        return LoadUrho3DAnimation(*this, src);
    if (fileId != "TANI")
        return false;
    
    name = src.Read<std::string>();
    length = src.Read<float>();
    RemoveAllTracks();

    size_t numTracks = src.ReadVLE();

    // Read tracks
    for (size_t i = 0; i < numTracks; ++i)
    {
        AnimationTrack* newTrack = CreateTrack(src.Read<std::string>());
        newTrack->channelMask = src.Read<uint8_t>();
        newTrack->keyFrames.resize(src.ReadVLE());

        // Read keyframes of the track
        for (auto kIt = newTrack->keyFrames.begin(); kIt != newTrack->keyFrames.end(); ++kIt)
        {
            kIt->time = src.Read<float>();
            if (newTrack->channelMask & CHANNEL_POSITION)
                kIt->position = src.Read<Vector3>();
            if (newTrack->channelMask & CHANNEL_ROTATION)
                kIt->rotation = src.Read<Quaternion>();
            if (newTrack->channelMask & CHANNEL_SCALE)
                kIt->scale = src.Read<Vector3>();
        }
    }

    return true;
}

bool Animation::Save(Stream& dest)
{
    dest.WriteFileID("TANI");
    dest.Write(animationName);
    dest.Write(length);
    dest.WriteVLE((uint32_t)tracks.size());

    for (auto it = tracks.begin(); it != tracks.end(); ++it)
    {
        const AnimationTrack& track = it->second;
        dest.Write(track.name);
        dest.Write(track.channelMask);
        size_t numKeyFrames = track.keyFrames.size();
        dest.WriteVLE((uint32_t)numKeyFrames);
  
        for (auto kIt = track.keyFrames.begin(); kIt != track.keyFrames.end(); ++kIt)
        {
            dest.Write(kIt->time);
            if (track.channelMask & CHANNEL_POSITION)
                dest.Write(kIt->position);
            if (track.channelMask & CHANNEL_ROTATION)
                dest.Write(kIt->rotation);
            if (track.channelMask & CHANNEL_SCALE)
                dest.Write(kIt->scale);
        }
    }

    return true;
}

void Animation::SetAnimationName(const std::string& name_)
{
    animationName = name_;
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
