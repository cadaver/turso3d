// For conditions of distribution and use, see copyright notice in License.txt

#include "Logic.h"
#include "Node.h"
#include "Scene.h"
#include "../Base/Tasks.h"
#include "../Base/ThreadUtils.h"
#include "../Gfx/Gfx.h"
#include "../IO/Log.h"
#include "../Physics/PhysicsWorld.h"
#include "../Render/LightEnvironment.h"
#include "../Render/Octree.h"
#include "../Resource/JSONFile.h"

#include <tracy/Tracy.hpp>

/// %Task for updating node transforms in parent-to-child order.
struct UpdateNodesTask : public Task
{
    void Run(uint32_t threadIndex) override;

    Scene* scene;
    uint32_t pageIdx;
    std::vector<Drawable*> drawables;
};

/// %Task for notifying drawables whose scene node transform changed.
struct UpdateDrawablesTask : public Task
{
    void Run(uint32_t threadIndex) override;

    Drawable** start;
    Drawable** end;
};

/// %Task for post-updating logic components.
struct PostUpdateLogicTask : public Task
{
    void Run(uint32_t threadIndex) override;

    Scene* scene;
    Logic** start;
    Logic** end;
    float deltaTime;
};

/// %Task for simulating physics during post-update.
struct UpdatePhysicsTask : public Task
{
    void Run(uint32_t threadIndex) override;

    Scene* scene;
    float deltaTime;
};

Scene::Scene() :
    octree(Octree::Allocate()),
    physicsWorld(PhysicsWorld::Allocate()),
    lightEnvironment(LightEnvironment::Allocate()),
    updatePhysicsTask(new UpdatePhysicsTask()),
    pendingPostUpdateTasks(0),
    maxDeltaTime(DEFAULT_MAX_DELTATIME)
{
    octree->SetScene(this);
    physicsWorld->SetScene(this);
    ResetArrays();
}

Scene::~Scene()
{
    Clear();
}

void Scene::Register()
{
    // Register allocator with small initial capacity with the assumption that we don't create many of them
    RegisterType<Scene, 1>();
}

bool Scene::Load(Stream& src, ObjectResolver* idMapping)
{
    ZoneScoped;

    if (InPostUpdate())
    {
        LOGERROR("Can not load scene during threaded PostUpdate");
        return false;
    }

    LOGINFO("Loading scene from " + src.Name());

    std::string fileId = src.ReadFileID();
    if (fileId != "SCNE")
    {
        LOGERROR("File is not a binary scene file");
        return false;
    }

    ObjectResolver resolver;

    Clear();

    data.FromBinary(src);
    octree->Load(src, resolver);
    physicsWorld->Load(src, resolver);
    lightEnvironment->Load(src, resolver);

    size_t numNodes = src.ReadVLE();
    for (size_t i = 0; i < numNodes; ++i)
    {
        Node* node = CreateNode();
        node->Load(src, resolver);
    }

    PostLoad(resolver);
    if (idMapping)
        idMapping->swap(resolver);
    return true;
}

bool Scene::Save(Stream& dest)
{
    ZoneScoped;

    // If saving to a buffer, it likely doesn't have a name
    if (dest.Name().length())
        LOGINFO("Saving scene to " + dest.Name());

    if (HasUnknownComponents())
        LOGWARNING("Scene has components of unregistered types, which can not be saved in the binary format");

    dest.WriteFileID("SCNE");

    data.ToBinary(dest);
    octree->Save(dest);
    physicsWorld->Save(dest);
    lightEnvironment->Save(dest);

    std::vector<Node*> nodesToSave;
    for (auto it = nodes.begin(); it != nodes.end(); ++it)
    {
        Node* node = *it;
        if (node && !node->IsTemporary() && !node->Parent())
            nodesToSave.push_back(node);
    }

    dest.WriteVLE((uint32_t)nodesToSave.size());
    for (auto it = nodesToSave.begin(); it != nodesToSave.end(); ++it)
        (*it)->Save(dest);

    return true;
}

bool Scene::LoadJSON(Stream& src, ObjectResolver* idMapping)
{
    ZoneScoped;

    if (InPostUpdate())
    {
        LOGERROR("Can not load scene during threaded PostUpdate");
        return false;
    }

    LOGINFO("Loading scene from " + src.Name());

    JSONFile json;
    if (!json.Load(src))
        return false;

    return LoadJSON(json.Root(), idMapping);
}

bool Scene::LoadJSON(const JSONValue& src, ObjectResolver* idMapping)
{
    ZoneScoped;

    if (InPostUpdate())
    {
        LOGERROR("Can not load scene during threaded PostUpdate");
        return false;
    }

    ObjectResolver resolver;

    Clear();

    data = src["data"];
    octree->LoadJSON(src["octree"], resolver);
    physicsWorld->LoadJSON(src["physicsWorld"], resolver);
    lightEnvironment->LoadJSON(src["lightEnvironment"], resolver);

    const JSONArray& nodeArray = src["nodes"].GetArray();
    for (auto it = nodeArray.begin(); it != nodeArray.end(); ++it)
    {
        Node* node = CreateNode();
        node->LoadJSON(*it, resolver);
    }

    PostLoad(resolver);
    if (idMapping)
        idMapping->swap(resolver);

    if (HasUnknownComponents())
        LOGWARNINGF("Scene has %u nodes with components of unregistered types", (uint32_t)unknownComponents.size());

    return true;
}

bool Scene::SaveJSON(Stream& dest)
{
    ZoneScoped;

    // If saving to a buffer, it likely doesn't have a name
    if (dest.Name().length())
        LOGINFO("Saving scene to " + dest.Name());

    JSONFile json;

    json.Root()["data"] = data;
    octree->SaveJSON(json.Root()["octree"]);
    physicsWorld->SaveJSON(json.Root()["physicsWorld"]);
    lightEnvironment->SaveJSON(json.Root()["lightEnvironment"]);

    JSONValue& nodeArray = json.Root()["nodes"];
    for (auto it = nodes.begin(); it != nodes.end(); ++it)
    {
        Node* node = *it;
        if (node && !node->IsTemporary() && !node->Parent())
        {
            JSONValue nodeDest;
            node->SaveJSON(nodeDest);
            nodeArray.Push(nodeDest);
        }
    }

    return json.Save(dest);
}

Node* Scene::Instantiate(Stream& src, Node* parent, ObjectResolver* idMapping)
{
    ZoneScoped;

    ObjectResolver resolver;

    Node* node = CreateNode(JSONValue::emptyString, parent);
    if (node)
    {
        node->Load(src, resolver);
        PostLoad(resolver);
        if (idMapping)
            idMapping->swap(resolver);
    }

    return node;
}

Node* Scene::InstantiateJSON(const JSONValue& src, Node* parent, ObjectResolver* idMapping)
{
    ZoneScoped;

    ObjectResolver resolver;

    Node* node = CreateNode(JSONValue::emptyString, parent);
    if (node)
    {
        node->LoadJSON(src, resolver);
        PostLoad(resolver);
        if (idMapping)
            idMapping->swap(resolver);
    }

    return node;
}

Node* Scene::InstantiateJSON(Stream& src, Node* parent, ObjectResolver* idMapping)
{
    ZoneScoped;

    JSONFile json;
    json.Load(src);
    return InstantiateJSON(json.Root(), parent, idMapping);
}

void Scene::Update(float deltaTime)
{
    ZoneScoped;

    if (InPostUpdate())
    {
        LOGERROR("Can not start new scene update during threaded PostUpdate");
        return;
    }

    deltaTime = Min(deltaTime, maxDeltaTime);

    ProcessRemoveQueue();

    // Update logic components in order in the main thread
    UpdateLogicComponents(deltaTime);

    ProcessRemoveQueue();

    // Then update transforms & drawable components
    UpdateTransforms();

    // Octree update is left for view preparation phase, to coincide with possible occlusion culling
}

void Scene::PostUpdate(float deltaTime)
{
    ZoneScoped;
    
    deltaTime = Min(deltaTime, maxDeltaTime);

    size_t componentsPerTask = Max((size_t)16, logicPostUpdates.size() / Tasks::NumThreads() / 4);
    size_t taskIdx = 0;

    for (size_t start = 0; start < logicPostUpdates.size(); start += componentsPerTask)
    {
        size_t end = Min(start + componentsPerTask, logicPostUpdates.size());

        PostUpdateLogicTask* task = GetFreeTask(postUpdateLogicTasks, taskIdx++);
        task->scene = this;
        task->start = logicPostUpdates.data()  + start;
        task->end = logicPostUpdates.data() + end;
        task->deltaTime = deltaTime;
    }

    pendingPostUpdateTasks.store(taskIdx + 1); // Account also for the physics update task

    if (taskIdx)
        Tasks::Queue(taskIdx, reinterpret_cast<Task**>(&postUpdateLogicTasks[0]));

    updatePhysicsTask->scene = this;
    updatePhysicsTask->deltaTime = deltaTime;
    Tasks::Queue(updatePhysicsTask);
}

void Scene::SetMaxDeltaTime(float maxTime)
{
    maxDeltaTime = Max(M_EPSILON, maxTime);
}

Node* Scene::CreateNode(const std::string& name, Node* parent)
{
    if (InPostUpdate())
    {
        LOGERROR("Can not create scene nodes during threaded PostUpdate");
        return nullptr;
    }

    Node* node = Node::Allocate();

    uint32_t newId = GetFreeNodeId(parent ? parent->Id() : 0);
    StoreNodeData(newId, node, name);
    node->SetScene(this, newId);
    if (parent)
        node->SetParent(parent);
    
    return node;
}

Node* Scene::CreateNode(const char* name, Node* parent)
{
    return CreateNode(std::string(name), parent);
}

Node* Scene::CreateNodeWithId(uint32_t id, const std::string& name)
{
    if (InPostUpdate())
    {
        LOGERROR("Can not create scene nodes during threaded PostUpdate");
        return nullptr;
    }

    if (!id || GetNode(id))
        return nullptr;

    // If the id is past the end, the ids before it become free
    while (nodes.size() < id)
    {
        uint32_t freeId = (uint32_t)nodes.size();
        StoreNodeData(freeId, nullptr);
        freeNodeIds.insert(freeId);
    }

    Node* node = Node::Allocate();

    freeNodeIds.erase(id);
    StoreNodeData(id, node, name);
    node->SetScene(this, id);

    return node;
}

void Scene::RemoveNode(Node* node, bool immediate)
{
    if (!node)
        return;

    if (InPostUpdate() || !immediate)
    {
        SpinLockGuard lock(removeQueueLock);
        removeQueue.push_back(node->Id());
        return;
    }

    uint32_t id = node->Id();
    nodes[id].Reset();
}

bool Scene::Clear()
{
    ZoneScoped;

    if (InPostUpdate())
    {
        LOGERROR("Can not clear scene during threaded PostUpdate");
        return false;
    }

    // Clear logicPostUpdates beforehand to prevent need of logic components removing themselves one by one.
    removeQueue.clear();
    logicPostUpdates.clear();

    for (size_t i = 1; i < nodes.size(); ++i)
    {
        // Only destroy root-level nodes, child nodes will be destroyed as a result
        if (nodes[i] && !nodes[i]->Parent())
            nodes[i].Reset();
    }

    ResetArrays();
    return true;
}

Node* Scene::GetNode(uint32_t id) const
{
    // Get the pointer explicitly. Otherwise the conditional would construct a temporary AutoPtr that takes ownership
    return id < nodes.size() ? nodes[id].Get() : nullptr;
}

uint32_t Scene::GetFreeNodeId(uint32_t parentId)
{
    for (auto it = freeNodeIds.begin(); it != freeNodeIds.end(); ++it)
    {
        if (*it > parentId)
        {
            uint32_t ret = *it;
            freeNodeIds.erase(ret);
            return ret;
        }
    }

    return (uint32_t)nodes.size();
}

Node* Scene::FindNode(const std::string& name) const
{
    ZoneScoped;

    for (size_t i = 1; i < nodes.size(); ++i)
    {
        if (nodes[i] && names[i] == name)
            return nodes[i];
    }

    return nullptr;
}

Node* Scene::FindNode(const char* name) const
{
    return FindNode(std::string(name));
}

std::vector<Component*> Scene::FindComponents(uint32_t typeId)
{
    ZoneScoped;

    std::vector<Component*> ret;
    const std::vector<AutoPtr<Component> >* components;

    if (typeId >= TYPEID_LOGIC)
        components = &logics;
    else if (typeId >= TYPEID_PHYSICAL)
        components = &physicals;
    else if (typeId >= TYPEID_DRAWABLE)
        components = &drawables;
    else
        return ret;

    for (auto it = components->begin(); it != components->end(); ++it)
    {
        Component* component = it->Get();

        // IsDerivedType() early-outs to true if the types are same
        if (component && IsDerivedType(component->TypeId(), typeId))
            ret.push_back(component);
    }

    return ret;
}

void Scene::EnsureUpdateOrder(Node* node, uint32_t parentId)
{
    uint32_t oldId = node->Id();
    uint32_t newId = GetFreeNodeId(parentId);
    
    if (newId != oldId)
    {
        nodes[oldId].Detach();
        Component* drawable = drawables[oldId].Detach();
        Component* physical = physicals[oldId].Detach();
        Component* logic = logics[oldId].Detach();

        // Clear old id's dirty bit
        uint64_t dirtyBit = 1ULL << (oldId & NODE_BIT_MASK);
        uint32_t idx = oldId >> NODE_BIT_SHIFT;
        dirtyBits[idx] &= ~dirtyBit;

        StoreNodeData(newId, node, names[oldId], localTransforms[oldId], worldTransforms[oldId], drawable, physical, logic, lastVisible[oldId]);
        node->SetScene(this, newId, oldId);
        if (drawable)
            drawable->SetScene(this, newId, oldId);
        if (physical)
            physical->SetScene(this, newId, oldId);
        if (logic)
            logic->SetScene(this, newId, oldId);

        auto unknownIt = unknownComponents.find(oldId);
        if (unknownIt != unknownComponents.end())
        {
            unknownComponents[newId].swap(unknownIt->second);
            unknownComponents.erase(unknownIt);
        }

        // The old id can now be reused
        freeNodeIds.insert(oldId);
    }

    // Repeat with children that are now ordered before the parent. Their own children are guaranteed to be after them
    Node* child = node->FirstChild();
    while (child)
    {
        child->SetParentId(newId);
        localTransforms[child->Id()].parentId = newId;
        if (child->Id() < newId)
            EnsureUpdateOrder(child, newId);
        child = child->NextSibling();
    }
}

void Scene::PostLoad(const ObjectResolver& resolver)
{
    ZoneScoped;

    for (auto it = resolver.begin(); it != resolver.end(); ++it)
    {
        if (it->second && it->second->TypeId() == Node::TypeIdStatic())
        {
            uint32_t id = static_cast<Node*>(it->second)->Id();
            // Optimization: we know that drawables do not have cross-node references
            if (physicals[id])
                physicals[id]->PostLoad(resolver);
            if (logics[id])
                logics[id]->PostLoad(resolver);
        }
    }
}

void Scene::StoreNodeData(uint32_t id, Node* node, const std::string& name, const LocalTransform& localTransform, const Matrix3x4& worldTransform, Component* drawable, Component* physical, Component* logic, uint32_t lastVisibleFrame)
{
    // Calculate hash first, as the name may refer to an existing element of the names vector, which is invalidated if it reallocates
    StringHash nameHash(name);

    if (id == nodes.size())
    {
        nodes.push_back(node);
        names.push_back(name);
        nameHashes.push_back(nameHash);
        localTransforms.push_back(localTransform);
        worldTransforms.push_back(worldTransform);
        worldBounds.push_back(BoundingBox());
        drawables.push_back(drawable);
        physicals.push_back(physical);
        logics.push_back(logic);
        lastVisible.push_back(lastVisibleFrame);
    }
    else
    {
        nodes[id] = node;
        names[id] = name;
        nameHashes[id] = nameHash;
        localTransforms[id] = localTransform;
        worldTransforms[id] = worldTransform;
        worldBounds[id] = BoundingBox();
        drawables[id] = drawable;
        physicals[id] = physical;
        logics[id] = logic;
        lastVisible[id] = lastVisibleFrame;
    }

    if (dirtyBits.size() < (nodes.size() + NODE_BIT_MASK) >> NODE_BIT_SHIFT)
        dirtyBits.push_back(0);
    if (dirtyPages.size() < (dirtyBits.size() + NODE_BIT_MASK) >> NODE_BIT_SHIFT)
        dirtyPages.push_back(0);
    if (logicUpdateBits.size() < (nodes.size() + NODE_BIT_MASK) >> NODE_BIT_SHIFT)
        logicUpdateBits.push_back(0);
    if (logicUpdatePages.size() < (dirtyBits.size() + NODE_BIT_MASK) >> NODE_BIT_SHIFT)
        logicUpdatePages.push_back(0);
}

void Scene::ResetArrays()
{
    nodes.resize(1);
    names.resize(1);
    nameHashes.resize(1);
    localTransforms.resize(1);
    worldTransforms.resize(1);
    worldBounds.resize(1);
    drawables.resize(1);
    physicals.resize(1);
    logics.resize(1);
    lastVisible.resize(1);

    dirtyBits.clear();
    dirtyPages.clear();
    logicUpdateBits.clear();
    logicUpdatePages.clear();
    freeNodeIds.clear();
    unknownComponents.clear();
}

void Scene::UpdateLogicComponents(float deltaTime)
{
    ZoneScoped;

    uint32_t numPages = (uint32_t)logicUpdatePages.size();

    for (uint32_t i = 0; i < numPages; ++i)
    {
        uint64_t pageBits = logicUpdatePages[i];
        while (pageBits)
        {
            uint32_t bitsIdx = i * NODE_BIT_SIZE + CountTrailingZeroes(pageBits);
            uint64_t bits = logicUpdateBits[bitsIdx];

            while (bits)
            {
                uint32_t id = bitsIdx * NODE_BIT_SIZE + CountTrailingZeroes(bits);
                Logic* logic = static_cast<Logic*>(logics[id].Get());
                assert(logic);

                logic->Update(deltaTime);
                bits &= ~(1ULL << (id & NODE_BIT_MASK));
            }

            pageBits &= ~(1ULL << (bitsIdx & NODE_BIT_MASK));
        }
    }
}

void Scene::UpdateTransforms()
{
    ZoneScoped;

    if (InPostUpdate())
    {
        LOGERROR("Can not update transforms during threaded PostUpdate");
        return;
    }

    // First phase: update all world transforms
    size_t taskIdx = 0;

    for (size_t i = 0; i < dirtyPages.size(); ++i)
    {
        if (dirtyPages[i])
        {
            UpdateNodesTask* task = GetFreeTask(updateNodesTasks, taskIdx++);
            task->scene = this;
            task->pageIdx = (uint32_t)i;
            task->drawables.clear();
        }
    }

    if (taskIdx)
    {
        Tasks::Queue(taskIdx, reinterpret_cast<Task**>(updateNodesTasks.data()));
        Tasks::Complete();
    }

    // Second phase: notify components in nodes that updated their world transforms
    size_t compTaskIdx = 0;

    for (size_t i = 0; i < taskIdx; ++i)
    {
        if (updateNodesTasks[i]->drawables.size())
        {
            UpdateDrawablesTask* task = GetFreeTask(updateDrawablesTasks, compTaskIdx++);
            task->start = updateNodesTasks[i]->drawables.data();
            task->end = updateNodesTasks[i]->drawables.data() + updateNodesTasks[i]->drawables.size();
        }
    }

    if (compTaskIdx)
    {
        Tasks::Queue(compTaskIdx, reinterpret_cast<Task**>(updateDrawablesTasks.data()));
        Tasks::Complete();
    }
}

void Scene::ProcessRemoveQueue()
{
    if (InPostUpdate())
    {
        LOGWARNING("ProcessRemoveQueue() called while scene post-updates are still in progress");
        return;
    }

    for (auto it = removeQueue.begin(); it != removeQueue.end(); ++it)
        RemoveNode(nodes[*it], true);

    removeQueue.clear();
}

void UpdateNodesTask::Run(uint32_t /*threadIndex*/)
{
    ZoneScopedN("UpdateNodesTask");

    uint64_t pageBits = scene->dirtyPages[pageIdx];
    uint32_t currentFrame = Gfx::CurrentFrame();

    while (pageBits)
    {
        uint32_t bitsIdx = pageIdx * NODE_BIT_SIZE + CountTrailingZeroes(pageBits);
        uint64_t bits = scene->dirtyBits[bitsIdx];

        while (bits)
        {
            uint32_t id = bitsIdx * NODE_BIT_SIZE + CountTrailingZeroes(bits);
            LocalTransform& local = scene->localTransforms[id];

            if (local.parentId)
            {
                // If parent is on a different page, there is a possibility of a race condition. In that case calculate explicitly
                if ((local.parentId >> NODE_PAGE_SHIFT) != (id >> NODE_PAGE_SHIFT))
                    scene->nodes[id]->RecalculateWorldTransform();
                else
                    scene->worldTransforms[id] = scene->worldTransforms[local.parentId] * Matrix3x4(local.position, local.rotation, local.scale);
            }
            else
                scene->worldTransforms[id] = Matrix3x4(local.position, local.rotation, local.scale);

            local.lastUpdateFrame = currentFrame;

            // Handle drawable update later once all world transforms are current
            Drawable* drawable = static_cast<Drawable*>(scene->drawables[id].Get());
            if (drawable)
                drawables.push_back(drawable);

            // Note: physics or logic components don't need update here
            bits &= ~(1ULL << (id & NODE_BIT_MASK));
        }

        scene->dirtyBits[bitsIdx] = 0;
        pageBits &= ~(1ULL << (bitsIdx & NODE_BIT_MASK));
    }

    scene->dirtyPages[pageIdx] = 0;
}

void UpdateDrawablesTask::Run(uint32_t threadIndex)
{
    ZoneScopedN("UpdateDrawablesTask");

    Drawable** ptr = start;

    while (ptr != end)
    {
        Drawable* drawable = *ptr;
        drawable->PostTransformUpdate(threadIndex);
        ++ptr;
    }
}

void PostUpdateLogicTask::Run(uint32_t threadIndex)
{
    ZoneScopedN("PostUpdateLogicTask");

    Logic** ptr = start;

    while (ptr != end)
    {
        Logic* logic = *ptr;
        logic->PostUpdate(threadIndex, deltaTime);
        ++ptr;
    }

    scene->pendingPostUpdateTasks.fetch_sub(1);
}

void UpdatePhysicsTask::Run(uint32_t /*threadIndex*/)
{
    scene->GetPhysicsWorld()->Update(deltaTime);
    scene->pendingPostUpdateTasks.fetch_sub(1);
}
