// For conditions of distribution and use, see copyright notice in License.txt

#include "SceneState.h"
#include "IO/Log.h"
#include "IO/VectorBuffer.h"
#include "Physics/PhysicsWorld.h"
#include "Render/LightEnvironment.h"
#include "Render/Octree.h"
#include "Scene/Component.h"
#include "Scene/Node.h"

#include <algorithm>
#include <set>

// Creating components may modify other components or nodes, so it can take several passes until the scene matches
static const int MAX_RESTORE_PASSES = 4;

/// Return the scene's component storage by category.
static std::vector<AutoPtr<Component> >& ComponentArray(Scene* scene, size_t category)
{
    return category == 0 ? scene->drawables : (category == 1 ? scene->physicals : scene->logics);
}

static void CaptureObject(ObjectState& dest, Serializable* object)
{
    // Nodes override saving to include the whole hierarchy. Save only the attributes
    VectorBuffer buffer;
    object->Serializable::Save(buffer);
    dest.typeId = object->TypeId();
    dest.attributes = buffer.Buffer();
}

/// Restore attributes that differ. Return true if any did.
static bool RestoreObject(Serializable* object, const ObjectState& state)
{
    ObjectState current;
    CaptureObject(current, object);
    const std::vector<RefPtr<Attribute> >* attributes = object->Attributes();
    if (!attributes || current == state)
        return false;

    VectorBuffer source(state.attributes);
    VectorBuffer currentSource(current.attributes);
    size_t numAttrs = source.ReadVLE();
    currentSource.ReadVLE();
    bool changed = false;

    for (size_t i = 0; i < numAttrs && i < attributes->size(); ++i)
    {
        Attribute* attr = attributes->at(i);
        size_t start = source.Position() + 1;
        Attribute::Skip((AttributeType)source.Read<uint8_t>(), source);
        size_t end = source.Position();

        // Setting an attribute can affect those after it, for example a model affects the materials. So set also the rest once the first difference is found
        if (!changed)
        {
            size_t currentStart = currentSource.Position() + 1;
            Attribute::Skip((AttributeType)currentSource.Read<uint8_t>(), currentSource);
            size_t size = end - start;
            changed = currentSource.Position() - currentStart != size || !std::equal(state.attributes.begin() + start, state.attributes.begin() + end, current.attributes.begin() + currentStart);
        }

        if (changed)
        {
            source.Seek(start);
            attr->FromBinary(object, source);
            source.Seek(end);
        }
    }

    return true;
}

static Node* RootNode(Node* node)
{
    while (node->Parent())
        node = node->Parent();
    return node;
}

bool NodeState::operator == (const NodeState& rhs) const
{
    if (parentId != rhs.parentId || node != rhs.node || children != rhs.children || unknownComponents != rhs.unknownComponents)
        return false;

    for (size_t i = 0; i < NUM_COMPONENTS; ++i)
    {
        if (components[i] != rhs.components[i])
            return false;
    }

    return true;
}

SceneChange SceneState::Capture(Scene* scene)
{
    SceneChange ret;

    for (size_t i = 0; i < NUM_OBJECTS; ++i)
    {
        ObjectState newState;
        CaptureObject(newState, SceneObject(scene, i));
        if (newState != objects[i])
        {
            ret.objects.push_back(SceneObjectChange{ i, objects[i], newState });
            objects[i] = newState;
        }
    }

    NodeStateMap newNodes;

    for (uint32_t id = 1; id < scene->nodes.size(); ++id)
    {
        Node* node = scene->nodes[id];

        // Parents have always lower ids than children, so they have been recorded already unless the hierarchy is temporary
        if (!node || node->IsTemporary() || (node->Parent() && newNodes.find(node->Parent()->Id()) == newNodes.end()))
            continue;

        std::shared_ptr<NodeState> newState = std::make_shared<NodeState>();
        newState->parentId = node->Parent() ? node->Parent()->Id() : 0;
        CaptureObject(newState->node, node);

        for (size_t i = 0; i < NodeState::NUM_COMPONENTS; ++i)
        {
            Component* component = ComponentArray(scene, i)[id];
            if (component)
                CaptureObject(newState->components[i], component);
        }

        auto unknownIt = scene->unknownComponents.find(id);
        if (unknownIt != scene->unknownComponents.end())
            newState->unknownComponents = unknownIt->second;

        for (Node* child = node->FirstChild(); child; child = child->NextSibling())
        {
            if (!child->IsTemporary())
                newState->children.push_back(child->Id());
        }

        // Share the memory of unchanged nodes
        auto oldIt = nodes.find(id);
        if (oldIt != nodes.end() && *oldIt->second == *newState)
            newNodes.emplace_hint(newNodes.end(), id, oldIt->second);
        else
        {
            ret.nodes.push_back(NodeChange{ id, oldIt != nodes.end() ? oldIt->second : nullptr, newState });
            newNodes.emplace_hint(newNodes.end(), id, newState);
        }
    }

    for (auto it = nodes.begin(); it != nodes.end(); ++it)
    {
        if (newNodes.find(it->first) == newNodes.end())
            ret.nodes.push_back(NodeChange{ it->first, it->second, nullptr });
    }

    nodes.swap(newNodes);
    return ret;
}

void SceneState::Patch(const SceneChange& change, bool revert)
{
    for (const SceneObjectChange& objectChange : change.objects)
        objects[objectChange.index] = revert ? objectChange.before : objectChange.after;

    for (const NodeChange& nodeChange : change.nodes)
    {
        const std::shared_ptr<const NodeState>& newState = revert ? nodeChange.before : nodeChange.after;
        if (newState)
            nodes[nodeChange.id] = newState;
        else
            nodes.erase(nodeChange.id);
    }
}

bool SceneState::Restore(Scene* scene) const
{
    for (int i = 0; i < MAX_RESTORE_PASSES; ++i)
    {
        SceneState current(*this);
        SceneChange change = current.Capture(scene);
        if (change.Empty())
            return true;

        RestoreChanges(scene, change);
    }

    SceneState current(*this);
    if (current.Capture(scene).Empty())
        return true;

    LOGWARNING("Could not restore scene state exactly");
    return false;
}

void SceneState::RestoreChanges(Scene* scene, const SceneChange& change) const
{
    // In the change the recorded contents are "before" and the scene's current contents are "after"
    std::set<uint32_t> changedIds;
    std::set<uint32_t> affectedRoots;

    for (const SceneObjectChange& objectChange : change.objects)
        RestoreObject(SceneObject(scene, objectChange.index), objectChange.before);

    for (const NodeChange& nodeChange : change.nodes)
    {
        if (nodeChange.before)
            changedIds.insert(nodeChange.id);
        if (!nodeChange.after)
            affectedRoots.insert(RootId(nodeChange.id));
        else if (!nodeChange.before)
            affectedRoots.insert(RootNode(scene->nodes[nodeChange.id])->Id());
        else
        {
            const ObjectState& drawableBefore = nodeChange.before->components[0];
            const ObjectState& drawableAfter = nodeChange.after->components[0];
            if (drawableBefore != drawableAfter && (drawableBefore.typeId == TYPEID_ANIMATEDMODEL || drawableAfter.typeId == TYPEID_ANIMATEDMODEL))
                affectedRoots.insert(RootId(nodeChange.id));
        }
    }

    // Animated models store pointers to bones, so they need to be recreated if nodes are created or removed in the same hierarchy. Also when one of them changes, as they may share bones
    if (!affectedRoots.empty())
    {
        for (uint32_t id = 1; id < scene->nodes.size(); ++id)
        {
            Component* drawable = scene->drawables[id];
            if (drawable && drawable->TypeId() == TYPEID_ANIMATEDMODEL && FindNode(id) && 
                (affectedRoots.count(RootId(id)) || affectedRoots.count(RootNode(scene->nodes[id])->Id())))
            {
                scene->drawables[id].Reset();
                changedIds.insert(id);
            }
        }
    }

    // Remove components that should not exist, and detach child nodes that are to be moved
    for (const NodeChange& nodeChange : change.nodes)
    {
        if (!nodeChange.after)
            continue;

        Node* node = scene->nodes[nodeChange.id];

        if (nodeChange.before)
        {
            for (size_t i = 0; i < NodeState::NUM_COMPONENTS; ++i)
            {
                AutoPtr<Component>& component = ComponentArray(scene, i)[nodeChange.id];
                if (component && component->TypeId() != nodeChange.before->components[i].typeId)
                    component.Reset();
            }
        }

        if (!nodeChange.before || nodeChange.before->children != nodeChange.after->children)
        {
            for (Node* child : node->Children())
            {
                if (!child->IsTemporary())
                    child->SetParent(nullptr);
            }
        }
    }

    // Remove nodes that should not exist
    for (const NodeChange& nodeChange : change.nodes)
    {
        if (!nodeChange.before)
            scene->RemoveNode(scene->GetNode(nodeChange.id), true);
    }

    // Create missing nodes
    for (const NodeChange& nodeChange : change.nodes)
    {
        if (nodeChange.after)
            continue;

        // If a temporary node is in the way, give it another id
        Node* temporary = scene->GetNode(nodeChange.id);
        if (temporary)
            scene->EnsureUpdateOrder(temporary, temporary->Parent() ? temporary->Parent()->Id() : 0);

        scene->CreateNodeWithId(nodeChange.id);
    }

    for (uint32_t id : changedIds)
        RestoreObject(scene->nodes[id], FindNode(id)->node);

    for (const NodeChange& nodeChange : change.nodes)
    {
        if (!nodeChange.before || (nodeChange.after && nodeChange.before->children == nodeChange.after->children))
            continue;

        for (uint32_t childId : nodeChange.before->children)
            scene->nodes[childId]->SetParent(scene->nodes[nodeChange.id]);
    }

    // Create and restore components in the same order as when loading a scene: children first. They always have higher ids
    std::vector<std::pair<size_t, uint32_t> > restoredComponents;
    for (auto it = changedIds.rbegin(); it != changedIds.rend(); ++it)
    {
        const NodeState* state = FindNode(*it);
        for (size_t i = 0; i < NodeState::NUM_COMPONENTS; ++i)
        {
            if (!state->components[i].typeId)
                continue;

            bool exists = ComponentArray(scene, i)[*it];
            Component* component = scene->nodes[*it]->CreateComponent(state->components[i].typeId);
            if (component && (RestoreObject(component, state->components[i]) || !exists))
                restoredComponents.push_back(std::make_pair(i, *it));
        }

        if (state->unknownComponents.empty())
            scene->unknownComponents.erase(*it);
        else
            scene->unknownComponents[*it] = state->unknownComponents;
    }

    // Finally resolve references to other nodes. The ids are not remapped. Leave unchanged components alone, as this can also have side effects
    ObjectResolver resolver;
    for (uint32_t id = 1; id < scene->nodes.size(); ++id)
    {
        if (scene->nodes[id])
            resolver[id] = scene->nodes[id];
    }

    for (auto it = restoredComponents.begin(); it != restoredComponents.end(); ++it)
    {
        Component* component = ComponentArray(scene, it->first)[it->second];
        if (component)
            component->PostLoad(resolver);
    }

    scene->ProcessRemoveQueue();
}

uint32_t SceneState::RootId(uint32_t id) const
{
    for (;;)
    {
        const NodeState* state = FindNode(id);
        if (!state || !state->parentId)
            return id;
        id = state->parentId;
    }
}

const NodeState* SceneState::FindNode(uint32_t id) const
{
    auto it = nodes.find(id);
    return it != nodes.end() ? it->second.get() : nullptr;
}

Serializable* SceneState::SceneObject(Scene* scene, size_t index)
{
    if (index == 0)
        return scene->GetOctree();
    else if (index == 1)
        return scene->GetPhysicsWorld();
    else
        return scene->GetLightEnvironment();
}

void ModifyBoneHierarchy(Scene* scene, Node* node, const std::function<void()>& function, Component* excludeModel)
{
    Node* root = RootNode(node);
    std::map<Node*, ObjectState> animatedModels;

    for (size_t i = 1; i < scene->nodes.size(); ++i)
    {
        Component* drawable = scene->drawables[i];
        if (drawable && drawable != excludeModel && drawable->TypeId() == TYPEID_ANIMATEDMODEL && RootNode(scene->nodes[i]) == root)
            CaptureObject(animatedModels[scene->nodes[i]], drawable);
    }

    // Remove only after all have been recorded
    for (auto it = animatedModels.begin(); it != animatedModels.end(); ++it)
        scene->drawables[it->first->Id()].Reset();

    function();

    if (animatedModels.empty())
        return;

    // Nodes may have been removed or changed their ids. Find the remaining before creating bones, which may reuse the memory and ids of the removed nodes
    std::vector<std::pair<Node*, const ObjectState*> > remaining;
    for (size_t i = 1; i < scene->nodes.size(); ++i)
    {
        auto it = animatedModels.find(scene->nodes[i]);
        if (it != animatedModels.end())
            remaining.push_back(std::make_pair(it->first, &it->second));
    }

    // Use the same order as when loading a scene: children first
    for (auto it = remaining.rbegin(); it != remaining.rend(); ++it)
        RestoreObject(it->first->CreateComponent(TYPEID_ANIMATEDMODEL), *it->second);
}
