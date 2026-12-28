// For conditions of distribution and use, see copyright notice in License.txt

#include "Logic.h"
#include "Scene.h"

#include <algorithm>

Logic::Logic() :
    updateMode(UPDATE_MANUAL)
{
}

Logic::~Logic()
{
    // Remove from updates
    SetUpdateMode(UPDATE_MANUAL);
}

void Logic::Register()
{
    RegisterType<Logic>();
    RegisterAttribute("updateMode", &Logic::UpdateMode, &Logic::SetUpdateMode, UPDATE_MANUAL);
}

void Logic::SetUpdateMode(uint32_t newMode)
{
    if (newMode == updateMode || !scene)
        return;

    uint64_t updateBit = 1ULL << (id & NODE_BIT_MASK);
    uint32_t idx = id >> NODE_BIT_SHIFT;
    uint64_t& updateBits = scene->logicUpdateBits[idx];

    if (newMode & UPDATE_MAIN)
    {
        if (!updateBits)
        {
            uint64_t pageBit = 1ULL << (idx & NODE_BIT_MASK);
            uint32_t pageIdx = idx >> NODE_BIT_SHIFT;
            scene->logicUpdatePages[pageIdx] |= pageBit;
        }
        updateBits |= updateBit;
    }
    else
    {
        updateBits &= ~updateBit;
        if (!updateBits)
        {
            uint64_t pageBit = 1ULL << (idx & NODE_BIT_MASK);
            uint32_t pageIdx = idx >> NODE_BIT_SHIFT;
            scene->logicUpdatePages[pageIdx] &= ~pageBit;
        }
    }

    if ((newMode & UPDATE_WORKER_POST) != (updateMode & UPDATE_WORKER_POST))
    {
        if (newMode & UPDATE_WORKER_POST)
            scene->logicPostUpdates.push_back(this);
        else
        {
            auto it = std::find(scene->logicPostUpdates.begin(), scene->logicPostUpdates.end(), this);
            if (it != scene->logicPostUpdates.end())
            {
                *it = scene->logicPostUpdates.back();
                scene->logicPostUpdates.pop_back();
            }
        }
    }

    if ((newMode & UPDATE_VIEW_POST) != (updateMode & UPDATE_VIEW_POST))
    {
        if (newMode & UPDATE_VIEW_POST)
            scene->logicPostViewUpdates.push_back(this);
        else
        {
            auto it = std::find(scene->logicPostViewUpdates.begin(), scene->logicPostViewUpdates.end(), this);
            if (it != scene->logicPostViewUpdates.end())
            {
                *it = scene->logicPostViewUpdates.back();
                scene->logicPostViewUpdates.pop_back();
            }
        }
    }

    updateMode = newMode;
}

void Logic::SetScene(Scene* scene_, uint32_t id_, uint32_t oldId)
{
    Component::SetScene(scene_, id_, oldId);

    // If this is the first SetScene() call (not id reassignment) call Init
    if (!oldId)
        Init();
    else
    {
        // Remove from main thread updates with the old id
        if (oldId)
        {
            uint64_t updateBit = 1ULL << (oldId & NODE_BIT_MASK);
            uint32_t idx = oldId >> NODE_BIT_SHIFT;
            uint64_t& updateBits = scene->logicUpdateBits[idx];
            updateBits &= ~updateBit;
            if (!updateBits)
            {
                uint64_t pageBit = 1ULL << (idx & NODE_BIT_MASK);
                uint32_t pageIdx = idx >> NODE_BIT_SHIFT;
                scene->logicUpdatePages[pageIdx] &= ~pageBit;
            }
        }

        // Re-establish main thread update with new id as necessary
        uint32_t currentMode = updateMode;
        updateMode &= ~UPDATE_MAIN;
        SetUpdateMode(currentMode);
    }
}

void Logic::Init()
{
}

void Logic::Update(float /*deltaTime*/)
{
}

void Logic::PostUpdate(uint32_t /*threadIndex*/, float /*deltaTime*/)
{
}

void Logic::PostViewUpdate(View* /*view*/)
{
}
