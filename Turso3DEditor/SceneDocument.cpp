// For conditions of distribution and use, see copyright notice in License.txt

#include "SceneDocument.h"
#include "IO/File.h"
#include "IO/FS.h"
#include "IO/Log.h"
#include "IO/VectorBuffer.h"
#include "Render/Drawable.h"
#include "Render/GLTFFile.h"
#include "Render/Material.h"
#include "Render/Model.h"
#include "Render/Octree.h"
#include "Render/StaticModel.h"
#include "Resource/Cache.h"
#include "Resource/JSONFile.h"
#include "Resource/ResourceRef.h"
#include "Scene/Component.h"
#include "Scene/Node.h"

#include <algorithm>

static const size_t MAX_UNDO_STEPS = 200;

/// Collect names of resources referred to in JSON data that are not loaded.
static void CollectMissingResources(std::set<std::string>& dest, const JSONValue& value)
{
    if (value.IsArray())
    {
        for (const JSONValue& element : value.GetArray())
            CollectMissingResources(dest, element);
    }
    else if (value.IsObject())
    {
        for (const auto& element : value.GetObject())
            CollectMissingResources(dest, element.second);
    }
    else if (value.IsString() && value.GetString().find(';') != std::string::npos)
    {
        // Both single references and lists have the resource type first, separated with a semicolon
        ResourceRefList refs;
        if (refs.FromString(value.GetString()) && refs.typeId >= TYPEID_RESOURCE && refs.typeId < TYPEID_DRAWABLE)
        {
            for (const std::string& name : refs.names)
            {
                if (!name.empty() && !Cache::Get(refs.typeId, name))
                    dest.insert(name);
            }
        }
    }
}

SceneDocument::SceneDocument() :
    playing(false),
    modified(false),
    historyPosition(0),
    savedPosition(0),
    editing(false),
    editTarget(nullptr),
    editSubTarget(nullptr)
{
}

SceneDocument::~SceneDocument()
{
}

void SceneDocument::New()
{
    SetScene(Scene::Allocate(), std::string());
}

bool SceneDocument::Open(const std::string& newFileName)
{
    File file(newFileName, FILE_READ);
    if (!file.IsOpen())
    {
        lastError = "Could not open " + newFileName;
        return false;
    }

    JSONFile json;
    if (!json.Load(file))
    {
        lastError = newFileName + " is not valid JSON";
        return false;
    }

    // Other resources are JSON as well. Avoid opening, and possibly later overwriting them by mistake
    const JSONValue& root = json.Root();
    if (!root.Contains("nodes") || !root.Contains("octree"))
    {
        lastError = newFileName + " is not a scene file";
        return false;
    }

    // Always load into a new scene. Attributes with default values are not saved, so an existing scene's settings would remain in use
    AutoPtr<Scene> newScene(Scene::Allocate());
    if (!newScene->LoadJSON(root))
    {
        lastError = "Could not load scene from " + newFileName;
        return false;
    }

    SetScene(newScene.Detach(), newFileName);
    CollectMissingResources(missingResources, root["nodes"]);
    return true;
}

bool SceneDocument::Save(const std::string& newFileName)
{
    if (playing)
    {
        lastError = "Can not save the scene while playing";
        return false;
    }

    CommitEdit();

    // Save to memory first to not destroy the existing file in case of failure
    VectorBuffer buffer;
    if (!scene->SaveJSON(buffer))
    {
        lastError = "Could not serialize the scene";
        return false;
    }

    File file(newFileName, FILE_WRITE);
    if (!file.IsOpen() || file.Write(buffer.Data(), buffer.Size()) != buffer.Size())
    {
        lastError = "Could not write " + newFileName;
        return false;
    }

    LOGINFO("Saved scene to " + newFileName);
    fileName = newFileName;
    missingResources.clear();
    SetModified(false);
    return true;
}

bool SceneDocument::SaveNode(const std::string& newFileName)
{
    if (playing)
    {
        lastError = "Can not save the scene while playing";
        return false;
    }

    if (SelectedNodes().size() != 1)
    {
        lastError = "Must have one node selected to save it";
        return false;
    }

    CommitEdit();

    // Save to memory first to not destroy the existing file in case of failure
    JSONFile json;
    SelectedNodes()[0]->SaveJSON(json.Root());

    VectorBuffer buffer;
    if (!json.Save(buffer))
    {
        lastError = "Could not serialize the node";
        return false;
    }

    File file(newFileName, FILE_WRITE);
    if (!file.IsOpen() || file.Write(buffer.Data(), buffer.Size()) != buffer.Size())
    {
        lastError = "Could not write " + newFileName;
        return false;
    }
    
    return true;
}

void SceneDocument::Close()
{
    selectionIds.clear();
    playing = false;
    editing = false;
    history.clear();
    historyPosition = savedPosition = 0;
    state = SceneState();
    scene.Reset();
}

void SceneDocument::BeginEdit(const std::string& description, const void* target, const void* subTarget)
{
    if (playing)
        return;

    if (editing)
    {
        if (description == editDescription && target == editTarget && subTarget == editSubTarget)
            return;
        CommitEdit();
    }

    editing = true;
    editDescription = description;
    editTarget = target;
    editSubTarget = subTarget;
    editSelection = selectionIds;
}

void SceneDocument::CommitEdit()
{
    if (!editing)
        return;

    editing = false;

    // Components may have queued nodes for removal. Normally that would happen on the next scene update, but it is not run while editing
    scene->ProcessRemoveQueue();
    PruneSelection();

    SceneChange change = state.Capture(scene);
    if (change.Empty())
        return;

    // The steps that could have been redone are lost
    history.resize(historyPosition);
    if (savedPosition != NO_POSITION && savedPosition > historyPosition)
        savedPosition = NO_POSITION;

    history.push_back(Edit{ editDescription, std::move(change), editSelection, selectionIds });
    ++historyPosition;

    if (history.size() > MAX_UNDO_STEPS)
    {
        history.erase(history.begin());
        --historyPosition;
        if (savedPosition != NO_POSITION)
            savedPosition = savedPosition > 0 ? savedPosition - 1 : NO_POSITION;
    }
}

bool SceneDocument::Undo()
{
    CommitEdit();
    if (!CanUndo())
        return false;

    const Edit& edit = history[--historyPosition];
    state.Patch(edit.change, true);
    RestoreState(edit.selectionBefore);
    return true;
}

bool SceneDocument::Redo()
{
    CommitEdit();
    if (!CanRedo())
        return false;

    const Edit& edit = history[historyPosition++];
    state.Patch(edit.change, false);
    RestoreState(edit.selectionAfter);
    return true;
}

void SceneDocument::ClearHistory()
{
    editing = false;
    history.clear();
    historyPosition = savedPosition = 0;
    state.Capture(scene);
}

void SceneDocument::StartPlay()
{
    if (playing)
        return;

    // Only what is recorded will exist after playing, so include also changes that were made directly
    BeginEdit("Change scene");
    CommitEdit();

    playing = true;
    RecreateScene();
}

void SceneDocument::StopPlay()
{
    if (!playing)
        return;

    playing = false;
    if (!RecreateScene())
    {
        state.Capture(scene);
        modified = true;
    }
}

void SceneDocument::SetModified(bool enable)
{
    CommitEdit();
    modified = enable;
    if (!enable)
        savedPosition = historyPosition;
}

const std::string& SceneDocument::UndoDescription() const
{
    if (editing)
        return editDescription;
    return CanUndo() ? history[historyPosition - 1].description : JSONValue::emptyString;
}

const std::string& SceneDocument::RedoDescription() const
{
    return CanRedo() ? history[historyPosition].description : JSONValue::emptyString;
}

void SceneDocument::SetAttribute(Serializable* target, Attribute* attr, const void* value)
{
    BeginEdit("Change " + attr->Name(), target, attr);

    // Bones are found by name, and changing an animated model may remove bones that are also used by other models
    if (target->TypeId() == TYPEID_NODE && attr->Name() == "name")
        ModifyBoneHierarchy(scene, static_cast<Node*>(target), [&]() { attr->FromValue(target, value); });
    else if (target->TypeId() == TYPEID_ANIMATEDMODEL && attr->Name() == "model")
    {
        Component* component = static_cast<Component*>(target);
        ModifyBoneHierarchy(scene, component->GetNode(), [&]() { attr->FromValue(target, value); }, component);
    }
    else
        attr->FromValue(target, value);
}

void SceneDocument::SetReference(Component* component, Attribute* attr, const void* value)
{
    SetAttribute(component, attr, value);

    ObjectResolver resolver;
    for (uint32_t id = 1; id < scene->nodes.size(); ++id)
    {
        if (scene->nodes[id])
            resolver[id] = scene->nodes[id];
    }
    component->PostLoad(resolver);
}

void SceneDocument::SetTransform(Node* node, const Vector3& position, const Quaternion& rotation, const Vector3& scale, const std::string& description)
{
    BeginEdit(description, node);
    node->SetTransform(position, rotation, scale);
}

Node* SceneDocument::CreateNode(const std::string& name, Node* parent)
{
    CommitEdit();
    BeginEdit("Create node");
    Node* node = scene->CreateNode(name, parent);
    Select(node);
    CommitEdit();
    return node;
}

Node* SceneDocument::DuplicateNode(Node* node)
{
    std::vector<Node*> duplicates = DuplicateNodes(std::vector<Node*>{ node });
    return duplicates.size() ? duplicates[0] : nullptr;
}

std::vector<Node*> SceneDocument::DuplicateNodes(const std::vector<Node*>& nodes)
{
    CommitEdit();
    BeginEdit("Duplicate");

    std::vector<Node*> duplicates;
    for (Node* node : nodes)
    {
        JSONValue json;
        node->SaveJSON(json);
        Node* duplicate = scene->InstantiateJSON(json, node->Parent());
        if (duplicate)
            duplicates.push_back(duplicate);
    }

    Select(duplicates);
    CommitEdit();
    return duplicates;
}

void SceneDocument::DeleteNode(Node* node)
{
    DeleteNodes(std::vector<Node*>{ node });
}

/// Return the nodes that are not inside the hierarchy of another node in the list, without duplicates.
static std::vector<Node*> OutermostNodes(const std::vector<Node*>& nodes)
{
    std::vector<Node*> roots;
    for (Node* node : nodes)
    {
        if (!node)
            continue;

        bool inside = false;
        for (Node* other : nodes)
        {
            if (other && other != node && SceneDocument::IsInHierarchy(node, other))
                inside = true;
        }
        if (!inside && std::find(roots.begin(), roots.end(), node) == roots.end())
            roots.push_back(node);
    }
    return roots;
}

void SceneDocument::DeleteNodes(const std::vector<Node*>& nodes, const std::string& description)
{
    // Deleting a node deletes also its children, so delete only the outermost
    std::vector<Node*> roots = OutermostNodes(nodes);
    if (roots.empty())
        return;

    CommitEdit();
    BeginEdit(description);

    std::vector<Node*> remaining;
    for (Node* selected : SelectedNodes())
    {
        bool deleted = false;
        for (Node* root : roots)
            deleted |= IsInHierarchy(selected, root);
        if (!deleted)
            remaining.push_back(selected);
    }

    for (Node* root : roots)
        ModifyBoneHierarchy(scene, root, [this, root]() { scene->RemoveNode(root, true); });

    // Ids of the remaining nodes may have changed
    Select(remaining);
    CommitEdit();
}

void SceneDocument::CopyNodes(const std::vector<Node*>& nodes)
{
    std::vector<Node*> roots = OutermostNodes(nodes);
    if (roots.empty())
        return;

    copyBuffer.clear();
    for (Node* node : roots)
    {
        CopiedNode copied;
        node->SaveJSON(copied.json);
        const Matrix3x4& worldTransform = node->WorldTransform();
        copied.worldPosition = worldTransform.Translation();
        copied.worldRotation = worldTransform.Rotation();
        copied.worldScale = worldTransform.Scale();
        copyBuffer.push_back(copied);
    }
}

void SceneDocument::CutNodes(const std::vector<Node*>& nodes)
{
    CopyNodes(nodes);
    DeleteNodes(nodes, "Cut");
}

std::vector<Node*> SceneDocument::PasteNodes(Node* parent)
{
    std::vector<Node*> pasted;
    if (!scene || copyBuffer.empty())
        return pasted;

    CommitEdit();
    BeginEdit("Paste");

    for (const CopiedNode& copied : copyBuffer)
    {
        Node* node = scene->InstantiateJSON(copied.json, parent);
        if (!node)
            continue;
        // Place where the original was, also when pasted under a different parent. Avoid rounding errors when the transform is already right
        const Matrix3x4& worldTransform = node->WorldTransform();
        if (!worldTransform.Translation().Equals(copied.worldPosition) || !worldTransform.Rotation().Equals(copied.worldRotation) || !worldTransform.Scale().Equals(copied.worldScale))
            node->SetWorldTransform(copied.worldPosition, copied.worldRotation, copied.worldScale);
        pasted.push_back(node);
    }

    Select(pasted);
    CommitEdit();
    return pasted;
}

bool SceneDocument::ReparentNode(Node* node, Node* newParent)
{
    return ReparentNodes(std::vector<Node*>{ node }, newParent);
}

bool SceneDocument::ReparentNodes(const std::vector<Node*>& nodes, Node* newParent)
{
    std::vector<Node*> moved;
    for (Node* node : nodes)
    {
        if (node->Parent() != newParent && (!newParent || !IsInHierarchy(newParent, node)))
            moved.push_back(node);
    }
    if (moved.empty())
        return false;

    CommitEdit();
    BeginEdit("Change parent");

    // Changing the parent can change the node ids
    std::vector<Node*> selection = SelectedNodes();

    for (Node* node : moved)
    {
        Vector3 position, scale;
        Quaternion rotation;
        node->WorldTransform().Decompose(position, rotation, scale);
        ModifyBoneHierarchy(scene, node, [node, newParent, &position, &rotation, &scale]()
        {
            node->SetParent(newParent);
            node->SetWorldTransform(position, rotation, scale);
            // May be inexact if there is non-uniform scale in the hierarchy
            node->SetRotation(node->Rotation().Normalized());
        });
    }

    Select(selection);
    CommitEdit();
    return true;
}

void SceneDocument::Select(Node* node)
{
    selectionIds.clear();
    if (node)
        selectionIds.push_back(node->Id());
}

void SceneDocument::Select(const std::vector<Node*>& nodes)
{
    selectionIds.clear();
    for (Node* node : nodes)
        AddToSelection(node);
}

void SceneDocument::AddToSelection(Node* node)
{
    if (node && std::find(selectionIds.begin(), selectionIds.end(), node->Id()) == selectionIds.end())
        selectionIds.push_back(node->Id());
}

void SceneDocument::ToggleSelection(Node* node)
{
    if (!node)
        return;

    auto it = std::find(selectionIds.begin(), selectionIds.end(), node->Id());
    if (it != selectionIds.end())
        selectionIds.erase(it);
    else
        selectionIds.push_back(node->Id());
}

Node* SceneDocument::Selection() const
{
    Node* ret = nullptr;
    if (!scene)
        return ret;

    for (uint32_t id : selectionIds)
    {
        Node* node = scene->GetNode(id);
        if (node)
        {
            if (ret)
                return nullptr;
            ret = node;
        }
    }

    return ret;
}

std::vector<Node*> SceneDocument::SelectedNodes() const
{
    std::vector<Node*> ret;
    if (!scene)
        return ret;

    for (uint32_t id : selectionIds)
    {
        Node* node = scene->GetNode(id);
        if (node)
            ret.push_back(node);
    }

    return ret;
}

std::vector<Node*> SceneDocument::SelectionRoots() const
{
    std::vector<Node*> ret;

    for (Node* node : SelectedNodes())
    {
        bool inside = false;
        for (Node* parent = node->Parent(); parent && !inside; parent = parent->Parent())
            inside = IsSelected(parent);
        if (!inside)
            ret.push_back(node);
    }

    return ret;
}

bool SceneDocument::IsSelected(const Node* node) const
{
    return node && scene && scene->GetNode(node->Id()) == node && std::find(selectionIds.begin(), selectionIds.end(), node->Id()) != selectionIds.end();
}

Component* SceneDocument::CreateComponent(Node* node, uint32_t typeId)
{
    // Creating would replace the existing component, do not lose it by accident
    if (ComponentInCategory(node, typeId))
        return nullptr;

    CommitEdit();
    BeginEdit("Add " + Object::FindTypeName(typeId));
    Component* component = node->CreateComponent(typeId);
    CommitEdit();
    return component;
}

void SceneDocument::RemoveComponent(Component* component)
{
    CommitEdit();
    BeginEdit("Remove " + component->TypeName());
    component->GetNode()->RemoveComponent(component->TypeId());
    CommitEdit();
}

Node* SceneDocument::InstantiateGLTF(const std::string& resourceName, Node* parent, const Vector3* position)
{
    GLTFFile* gltf = Cache::Load<GLTFFile>(resourceName);
    if (!gltf || gltf->RootNodes().empty())
        return nullptr;

    CommitEdit();
    BeginEdit("Instantiate GLTF");

    const std::vector<NodeDesc>& roots = gltf->RootNodes();
    Node* node;

    if (roots.size() == 1)
    {
        node = roots[0].Instantiate(scene);
        if (node && node->Name().empty())
            node->SetName(FS::FileName(resourceName));
    }
    else
    {
        // Group several root nodes under a common parent
        node = scene->CreateNode(FS::FileName(resourceName));
        for (const NodeDesc& root : roots)
        {
            Node* child = root.Instantiate(scene);
            if (child)
                child->SetParent(node);
        }
    }

    if (node && parent)
        node->SetParent(parent);
    if (node && position)
        node->SetWorldPosition(*position);

    Select(node);
    CommitEdit();
    return node;
}

Node* SceneDocument::InstantiateNode(const std::string& resourceName, Node* parent, const Vector3* position)
{
    AutoPtr<Stream> file = Cache::Open(resourceName);
    if (!file)
        return nullptr;

    CommitEdit();
    BeginEdit("Instantiate node");

    JSONFile json;
    if (!json.Load(file))
        return nullptr;

    ObjectResolver resolver;
    Node* node = scene->CreateNode();
    node->LoadJSON(json.Root(), resolver);
    scene->PostLoad(resolver);

    if (node && parent)
        node->SetParent(parent);
    if (node && position)
        node->SetWorldPosition(*position);

    Select(node);
    CommitEdit();
    return node;
}

Node* SceneDocument::CreateModelNode(const std::string& modelName, Node* parent, const Vector3* position)
{
    Model* model = Cache::Load<Model>(modelName);
    if (!model || !model->NumGeometries())
        return nullptr;

    CommitEdit();
    BeginEdit("Add model");

    // Models inside a GLTF file have the mesh name after the file name
    size_t pos = modelName.find('#');
    Node* node = scene->CreateNode(pos != std::string::npos ? modelName.substr(pos + 1) : FS::FileName(modelName), parent);
    if (position)
        node->SetWorldPosition(*position);

    // AnimatedModel derives from StaticModel
    StaticModel* drawable = static_cast<StaticModel*>(node->CreateComponent(model->SkinData().empty() ? TYPEID_STATICMODEL : TYPEID_ANIMATEDMODEL));
    drawable->SetModel(model);
    std::vector<ResourceRef> materials = DefaultMaterials(modelName);
    for (size_t i = 0; i < materials.size(); ++i)
        drawable->SetMaterial(i, Cache::Load<Material>(materials[i].name));
    drawable->SetCastShadows(true);

    Select(node);
    CommitEdit();
    return node;
}

bool SceneDocument::AssignMaterial(Node* node, const std::string& materialName, uint32_t geometryIndex)
{
    Component* drawable = scene->drawables[node->Id()];
    if (!drawable || !Cache::Load<Material>(materialName))
        return false;

    Attribute* attr = drawable->FindAttribute("materials");
    if (attr)
    {
        ResourceRefList value;
        attr->ToValue(drawable, &value);
        for (size_t i = 0; i < value.names.size(); ++i)
        {
            if (geometryIndex == M_MAX_UINT || geometryIndex == i)
                value.names[i] = materialName;
        }

        CommitEdit();
        SetAttribute(drawable, attr, &value);
        CommitEdit();
        return true;
    }

    // Billboards have only one material
    attr = drawable->FindAttribute("material");
    if (attr)
    {
        ResourceRef value(TYPEID_MATERIAL, materialName);
        CommitEdit();
        SetAttribute(drawable, attr, &value);
        CommitEdit();
        return true;
    }

    return false;
}

Component* SceneDocument::ComponentInCategory(Node* node, uint32_t typeId)
{
    Scene* scene = node->GetScene();

    if (typeId >= TYPEID_LOGIC)
        return scene->logics[node->Id()];
    else if (typeId >= TYPEID_PHYSICAL)
        return scene->physicals[node->Id()];
    else
        return scene->drawables[node->Id()];
}

bool SceneDocument::IsInHierarchy(Node* node, Node* ancestor)
{
    for (; node; node = node->Parent())
    {
        if (node == ancestor)
            return true;
    }

    return false;
}

BoundingBox SceneDocument::HierarchyBounds(Node* node)
{
    Scene* scene = node->GetScene();
    scene->UpdateTransforms();
    // Process the queued octree updates immediately, in case drawables are removed before rendering
    scene->GetOctree()->Update();

    BoundingBox bounds;
    std::vector<Node*> nodes;
    nodes.push_back(node);

    while (!nodes.empty())
    {
        Node* current = nodes.back();
        nodes.pop_back();

        // Lights have the size of their whole range, so ignore them
        Component* drawable = scene->drawables[current->Id()];
        if (drawable && drawable->TypeId() != TYPEID_LIGHT && scene->worldBounds[current->Id()].IsDefined())
            bounds.Merge(scene->worldBounds[current->Id()]);

        for (Node* child = current->FirstChild(); child; child = child->NextSibling())
            nodes.push_back(child);
    }

    if (!bounds.IsDefined())
        bounds.Define(node->WorldPosition() - Vector3::ONE, node->WorldPosition() + Vector3::ONE);

    return bounds;
}

/// Find the first node description that uses a model.
static const NodeDesc* FindModelUser(const std::vector<NodeDesc>& nodes, const std::string& modelName)
{
    for (const NodeDesc& node : nodes)
    {
        if (node.model.name == modelName)
            return &node;
        const NodeDesc* ret = FindModelUser(node.children, modelName);
        if (ret)
            return ret;
    }

    return nullptr;
}

std::vector<ResourceRef> SceneDocument::DefaultMaterials(const std::string& modelName)
{
    size_t pos = modelName.find('#');
    GLTFFile* gltf = pos != std::string::npos ? Cache::Load<GLTFFile>(modelName.substr(0, pos)) : nullptr;
    const NodeDesc* node = gltf ? FindModelUser(gltf->RootNodes(), modelName) : nullptr;
    return node ? node->materials : std::vector<ResourceRef>();
}

void SceneDocument::SetScene(Scene* newScene, const std::string& newFileName)
{
    selectionIds.clear();
    playing = false;
    scene = newScene;
    fileName = newFileName;
    missingResources.clear();
    modified = false;
    ClearHistory();
}

void SceneDocument::RestoreState(const std::vector<uint32_t>& newSelection)
{
    // If something could not be restored exactly, continue from the actual state
    if (!state.Restore(scene))
        state.Capture(scene);
    selectionIds = newSelection;
    PruneSelection();
}

void SceneDocument::PruneSelection()
{
    selectionIds.erase(std::remove_if(selectionIds.begin(), selectionIds.end(), [this](uint32_t id) { return !scene || !scene->GetNode(id); }), selectionIds.end());
}

bool SceneDocument::RecreateScene()
{
    JSONValue data = scene->Data();

    // Destroy the old scene before creating any objects to the new, as game code can keep track of its objects globally
    scene.Reset();
    scene = Scene::Allocate();
    scene->SetData(data);

    bool success = state.Restore(scene);
    // The selection may also have been an object that existed only in the old scene
    PruneSelection();
    return success;
}
