// For conditions of distribution and use, see copyright notice in License.txt

#include "Animation.h"
#include "AnimationState.h"
#include "../IO/Log.h"
#include "../Scene/Node.h"

AnimationStateTrack::AnimationStateTrack() :
    track(nullptr),
    node(nullptr),
    weight(1.0f),
    keyFrame(0)
{
}

AnimationStateTrack::~AnimationStateTrack()
{
}

AnimationState::AnimationState() :
    animation(nullptr),
    startNode(nullptr),
    looped(false),
    time(0.0f),
    speed(1.0f),
    // Start from zero weight so that user can control the initial fade
    weight(0.0f),
    weightSpeed(0.0f)
{
}

AnimationState::~AnimationState()
{
}

void AnimationState::SetAnimation(Animation* animation_)
{
    animation = animation_;
}

void AnimationState::SetStartNode(Node* startNode_)
{
    if (startNode_ == startNode)
        return;

    startNode = startNode_;
    stateTracks.clear();
    if (!animation || !startNode)
        return;

    const std::map<StringHash, AnimationTrack>& tracks = animation->Tracks();

    for (auto it  = tracks.begin(); it != tracks.end(); ++it)
    {
        if (it->second.keyFrames.empty())
            continue;

        AnimationStateTrack stateTrack;
        stateTrack.track = &it->second;

        // Include those tracks that are either the start node itself, or its children
        const StringHash& nameHash = it->second.nameHash;

        if (nameHash == startNode->NameHash())
            stateTrack.node = startNode;
        else
            stateTrack.node = startNode->FindChild(nameHash);

        if (stateTrack.node)
            stateTracks.push_back(stateTrack);
    }
}

void AnimationState::SetLooped(bool looped_)
{
    looped = looped_;
}

void AnimationState::SetWeight(float weight_)
{
    weight_ = Clamp(weight_, 0.0f, 1.0f);
    weight = targetWeight = weight_;
    weightSpeed = 0.0f;
}

void AnimationState::SetTargetWeight(float target, float fadeTime)
{
    target = Clamp(target, 0.0f, 1.0f);
    if (target == weight)
        return;

    targetWeight = target;
    weightSpeed = 1.0f / Max(fadeTime, M_EPSILON);
}

void AnimationState::SetTime(float time_)
{
    time = Clamp(time_, 0.0f, animation ? animation->Length() : 0.0f);
}

void AnimationState::SetSpeed(float speed_)
{
    speed = speed_;
}

void AnimationState::SetNodeWeight(size_t index, float weight_)
{
    if (index >= stateTracks.size())
        return;

    weight_ = Clamp(weight_, 0.0f, 1.0f);

    if (weight_ != stateTracks[index].weight)
        stateTracks[index].weight = weight_;
}

void AnimationState::SetNodeWeight(const std::string& name, float weight_)
{
    SetNodeWeight(FindTrackIndex(name), weight_);
}

void AnimationState::SetNodeWeight(StringHash nameHash, float weight_)
{
    SetNodeWeight(FindTrackIndex(nameHash), weight_);
}

float AnimationState::NodeWeight(size_t index) const
{
    return index < stateTracks.size() ? stateTracks[index].weight : 0.0f;
}

float AnimationState::NodeWeight(const std::string& name) const
{
    return NodeWeight(FindTrackIndex(name));
}

float AnimationState::NodeWeight(StringHash nameHash) const
{
    return NodeWeight(FindTrackIndex(nameHash));
}

size_t AnimationState::FindTrackIndex(Node* node) const
{
    for (unsigned i = 0; i < stateTracks.size(); ++i)
    {
        if (stateTracks[i].node == node)
            return i;
    }

    return M_MAX_UINT;
}

size_t AnimationState::FindTrackIndex(const std::string& name) const
{
    for (size_t i = 0; i < stateTracks.size(); ++i)
    {
        Node* node = stateTracks[i].node;
        if (node && node->Name() == name)
            return i;
    }

    return M_MAX_UINT;
}

size_t AnimationState::FindTrackIndex(StringHash nameHash) const
{
    for (size_t i = 0; i < stateTracks.size(); ++i)
    {
        Node* node = stateTracks[i].node;
        if (node && node->NameHash() == nameHash)
            return i;
    }

    return M_MAX_UINT;
}

float AnimationState::Length() const
{
    return animation ? animation->Length() : 0.0f;
}

void AnimationState::Update(float deltaTime)
{
    if (!animation)
        return;

    if (weightSpeed != 0.0f)
        UpdateTargetWeight(weightSpeed * deltaTime);

    if (weight == 0.0f)
        return;

    UpdateTime(speed * deltaTime);
}

void AnimationState::UpdateTime(float delta)
{
    float length = animation ? animation->Length() : 0.0f;
    if (delta == 0.0f || length == 0.0f)
        return;

    float oldTime = time;
    float newTime = oldTime + delta;
    if (looped)
    {
        while (newTime >= length)
            newTime -= length;
        while (newTime < 0.0f)
            newTime += length;
    }

    SetTime(newTime);
}

void AnimationState::UpdateTargetWeight(float delta)
{
    if (weight < targetWeight)
    {
        weight += delta;
        if (weight >= targetWeight)
        {
            weight = targetWeight;
            weightSpeed = 0.0f;
        }
    }
    if (weight > targetWeight)
    {
        weight -= delta;
        if (weight <= targetWeight)
        {
            weight = targetWeight;
            weightSpeed = 0.0f;
        }
    }
}

void AnimationState::Apply(bool markDirty)
{
    for (auto it = stateTracks.begin(); it != stateTracks.end(); ++it)
    {
        AnimationStateTrack& stateTrack = *it;
        const AnimationTrack* track = stateTrack.track;
        float finalWeight = weight * stateTrack.weight;
        Node* node = stateTrack.node;

        // Do not apply if zero effective weight
        if (Equals(finalWeight, 0.0f))
            continue;

        track->FindKeyFrameIndex(time, stateTrack.keyFrame);
        const AnimationKeyFrame& keyFrame = track->keyFrames[stateTrack.keyFrame];

        // Check if next frame to interpolate to is valid, or if wrapping is needed (looping animation only)
        size_t nextFrame = stateTrack.keyFrame + 1;
        bool interpolate = true;
        if (nextFrame >= track->keyFrames.size())
        {
            if (!looped)
            {
                nextFrame = stateTrack.keyFrame;
                interpolate = false;
            }
            else
                nextFrame = 0;
        }

        LocalTransform& local = node->GetLocalTransform();

        Vector3 newPosition = local.position;
        Quaternion newRotation = local.rotation;
        Vector3 newScale = local.scale;

        if (interpolate)
        {
            const AnimationKeyFrame& nextKeyFrame = track->keyFrames[nextFrame];
            float timeInterval = nextKeyFrame.time - keyFrame.time;
            if (timeInterval < 0.0f)
                timeInterval += animation->Length();
            float t = timeInterval > 0.0f ? (time - keyFrame.time) / timeInterval : 1.0f;

            if (track->channelMask & CHANNEL_POSITION)
                newPosition = keyFrame.position.Lerp(nextKeyFrame.position, t);
            if (track->channelMask & CHANNEL_ROTATION)
                newRotation = keyFrame.rotation.Slerp(nextKeyFrame.rotation, t);
            if (track->channelMask & CHANNEL_SCALE)
                newScale = keyFrame.scale.Lerp(nextKeyFrame.scale, t);
        }
        else
        {
            if (track->channelMask & CHANNEL_POSITION)
                newPosition = keyFrame.position;
            if (track->channelMask & CHANNEL_ROTATION)
                newRotation = keyFrame.rotation;
            if (track->channelMask & CHANNEL_SCALE)
                newScale = keyFrame.scale;
        }

        // If not full weight, blend
        if (finalWeight < 1.0f)
        {
            if (track->channelMask & CHANNEL_POSITION)
                newPosition = local.position.Lerp(newPosition, finalWeight);
            if (track->channelMask & CHANNEL_ROTATION)
                newRotation = local.rotation.Slerp(newRotation, finalWeight);
            if (track->channelMask & CHANNEL_SCALE)
                newScale = local.scale.Lerp(newScale, finalWeight);
        }

        if (markDirty)
            node->SetTransform(newPosition, newRotation, newScale);
        else
        {
            local.position = newPosition;
            local.rotation = newRotation;
            local.scale = newScale;
        }
    }
}
