// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "../IO/StringHash.h"
#include "../Math/Quaternion.h"
#include "../Resource/Resource.h"

static const uint8_t CHANNEL_POSITION = 1;
static const uint8_t CHANNEL_ROTATION = 2;
static const uint8_t CHANNEL_SCALE = 4;

/// %Node hierarchy animation keyframe.
struct AnimationKeyFrame
{
    AnimationKeyFrame() :
        time(0.0f),
        scale(Vector3::ONE)
    {
    }

    float time;
    Vector3 position;
    Quaternion rotation;
    Vector3 scale;
};

/// %Node hierarchy animation track containing keyframes.
struct AnimationTrack
{
    /// Find the keyframe at or before the time. The index is used as the search start and updated, so that sequential playback is fast.
    void FindKeyFrameIndex(float time, uint32_t& index) const;

    /// Name of the node the track animates.
    std::string name;
    StringHash nameHash;
    /// Combination of CHANNEL_POSITION, CHANNEL_ROTATION and CHANNEL_SCALE that the keyframes contain.
    uint8_t channelMask;
    std::vector<AnimationKeyFrame> keyFrames;
};

/// %Node hierarchy animation resource.
class Animation : public Resource
{
    OBJECT(TYPEID_ANIMATION, Animation);

public:
    Animation();
    ~Animation();

    static void Register();

    bool Load(Stream& source) override;
    
    void SetAnimationName(const std::string& name);
    void SetLength(float length);
    /// Create a track for a node name, or return the existing track.
    AnimationTrack* CreateTrack(const std::string& name);
    void RemoveTrack(const std::string& name);
    void RemoveAllTracks();

    const std::string& AnimationName() const { return animationName; }
    StringHash AnimationNameHash() const { return animationNameHash; }
    float Length() const { return length; }
    const std::map<StringHash, AnimationTrack>& Tracks() const { return tracks; }
    size_t NumTracks() const { return tracks.size(); }
    /// Return track by index in name hash order. Linear time; prefer FindTrack() or iterating Tracks().
    AnimationTrack* Track(size_t index) const;
    AnimationTrack* FindTrack(const std::string& name) const;
    AnimationTrack* FindTrack(StringHash nameHash) const;

private:
    std::string animationName;
    StringHash animationNameHash;
    float length;
    std::map<StringHash, AnimationTrack> tracks;
};
