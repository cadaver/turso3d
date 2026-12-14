// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Base/AutoPtr.h"
#include "SceneState.h"
#include "Scene/Node.h"

#include <set>
#include <string>
#include <vector>

class Attribute;
class Component;
class Node;
class Serializable;
struct BoundingBox;
struct ResourceRef;

/// %Scene being edited, with file name, selection, modified state and undo history. The history is based on comparing the scene to its state before the edit, so that also side effects of an edit are undone.
class SceneDocument
{
public:
    SceneDocument();
    ~SceneDocument();

    /// Replace with a new empty scene without a file name.
    void New();
    /// Replace with a scene loaded from a JSON file. On failure return false, and keep the existing scene.
    bool Open(const std::string& fileName);
    /// Save to a JSON file and make it the current file name. Return true on success.
    bool Save(const std::string& fileName);
    /// Save selected node to a JSON file.
    bool SaveNode(const std::string& fileName);
    /// Destroy the scene. Must be called before uninitializing graphics.
    void Close();

    /// Set an attribute from untyped memory, which must hold a value of the attribute's type. Successive changes to the same attribute become one undo step until committed.
    void SetAttribute(Serializable* target, Attribute* attr, const void* value);
    /// Set a component's attribute that contains ids of other nodes, like SetAttribute(), and let the component find the nodes immediately like after loading a scene.
    void SetReference(Component* component, Attribute* attr, const void* value);
    /// Set the local transform of a node. Successive changes to the same node with the same description become one undo step until committed.
    void SetTransform(Node* node, const Vector3& position, const Quaternion& rotation, const Vector3& scale, const std::string& description);
    /// Create a node, on the root level if parent is null. It becomes selected.
    Node* CreateNode(const std::string& name, Node* parent = nullptr);
    /// Duplicate a node hierarchy under the same parent. The duplicate becomes selected.
    Node* DuplicateNode(Node* node);
    /// Duplicate several node hierarchies under their parents as one undo step. The duplicates become selected. The nodes should not be inside each other's hierarchy.
    std::vector<Node*> DuplicateNodes(const std::vector<Node*>& nodes);
    /// Delete a node hierarchy.
    void DeleteNode(Node* node);
    /// Delete several node hierarchies as one undo step.
    void DeleteNodes(const std::vector<Node*>& nodes, const std::string& description = "Delete");
    /// Copy node hierarchies to the copy buffer as JSON, replacing its previous contents. Nodes inside another copied node's hierarchy are copied only as part of it.
    void CopyNodes(const std::vector<Node*>& nodes);
    /// Copy node hierarchies to the copy buffer and delete them as one undo step.
    void CutNodes(const std::vector<Node*>& nodes);
    /// Create the nodes in the copy buffer under a parent, or on the root level if null, keeping their world transforms. The new nodes become selected.
    std::vector<Node*> PasteNodes(Node* parent);
    /// Return whether the copy buffer has nodes. It is kept when the scene is replaced, so nodes can be copied between scenes.
    bool CanPaste() const { return !copyBuffer.empty(); }
    /// Change parent while keeping the world transform. Null parent moves to the root level. Return false if not allowed.
    bool ReparentNode(Node* node, Node* newParent);
    /// Change parent of several nodes as one undo step, keeping their world transforms. Nodes for which it is not allowed are skipped. Return false if none could be moved.
    bool ReparentNodes(const std::vector<Node*>& nodes, Node* newParent);
    /// Create a component. Return null on failure, or if the node already has a component of the same category.
    Component* CreateComponent(Node* node, uint32_t typeId);
    void RemoveComponent(Component* component);
    /// Instantiate the node hierarchy from a GLTF resource, optionally under a parent node and to a specific world position. The created node becomes selected. Return null on failure.
    Node* InstantiateGLTF(const std::string& resourceName, Node* parent = nullptr, const Vector3* position = nullptr);
    /// Instantiate a node prefab. The created node becomes selected. Return null on failure.
    Node* InstantiateNode(const std::string& resourceName, Node* parent = nullptr, const Vector3* position = nullptr);
    /// Create a node that shows a model, optionally under a parent node and to a specific world position. The created node becomes selected. Return null on failure.
    Node* CreateModelNode(const std::string& modelName, Node* parent = nullptr, const Vector3* position = nullptr);
    /// Assign material to one geometry of the node's drawable, or to all if the index is M_MAX_UINT. Return false if the drawable does not use materials.
    bool AssignMaterial(Node* node, const std::string& materialName, uint32_t geometryIndex = M_MAX_UINT);

    /// Begin an undo step for modifying the scene directly instead of using the edit functions. The previous step is committed first, unless it has the same description and target.
    void BeginEdit(const std::string& description, const void* target = nullptr, const void* subTarget = nullptr);
    /// Finish the undo step in progress. If nothing was actually changed, it is discarded. The edit functions do this automatically, except SetAttribute() and SetTransform().
    void CommitEdit();
    /// Revert the last undo step. Pointers to nodes and components may become invalid. Return false if there is nothing to undo.
    bool Undo();
    /// Perform the last reverted undo step again. Pointers to nodes and components may become invalid. Return false if there is nothing to redo.
    bool Redo();
    /// Forget all undo steps. Call after setting up the scene's initial content directly.
    void ClearHistory();

    /// Replace the scene with a newly created copy for running the game. The edited contents are kept only as recorded state, so that the game does not find two sets of its objects. Modifications are not recorded while playing.
    void StartPlay();
    /// Discard the scene used for playing and recreate the edited scene. Pointers to nodes and components become invalid.
    void StopPlay();

    /// Select one node, or nothing if null.
    void Select(Node* node);
    /// Select several nodes.
    void Select(const std::vector<Node*>& nodes);
    /// Add a node to the selection.
    void AddToSelection(Node* node);
    /// Add a node to the selection, or remove it if already selected.
    void ToggleSelection(Node* node);
    void SetModified(bool enable);

    /// Return the edited scene, or the copy of it while playing.
    Scene* GetScene() const { return scene; }
    /// Return the selected node if exactly one is selected, otherwise null. Editing functions that work on a single node use this.
    Node* Selection() const;
    /// Return the selected nodes that still exist, in the order they were selected.
    std::vector<Node*> SelectedNodes() const;
    /// Return the selected nodes that are not inside the hierarchy of another selected node. Moving, duplicating or deleting these affects each selected node once.
    std::vector<Node*> SelectionRoots() const;
    /// Return whether a node is selected.
    bool IsSelected(const Node* node) const;
    /// Return whether the scene differs from what was last saved. Undoing back to the saved state makes it unmodified again.
    bool IsModified() const { return modified || editing || historyPosition != savedPosition; }
    bool IsPlaying() const { return playing; }
    bool CanUndo() const { return !playing && (editing || historyPosition > 0); }
    bool CanRedo() const { return !playing && !editing && historyPosition < history.size(); }
    /// Return description of the step that would be undone, or empty if none.
    const std::string& UndoDescription() const;
    /// Return description of the step that would be redone, or empty if none.
    const std::string& RedoDescription() const;
    /// Return file name, or empty if not saved yet.
    const std::string& FileName() const { return fileName; }
    /// Return names of resources that the opened file referred to, but which could not be loaded. References to them will be lost on saving.
    const std::set<std::string>& MissingResources() const { return missingResources; }
    /// Return description of the last failed open or save.
    const std::string& LastError() const { return lastError; }

    /// Return the node's existing component in the same category (drawable, physical or logic) as the type, or null if none.
    static Component* ComponentInCategory(Node* node, uint32_t typeId);
    /// Return whether the node is the other node, or is inside its hierarchy.
    static bool IsInHierarchy(Node* node, Node* ancestor);
    /// Return the combined world bounds of the drawables in a node hierarchy, or a small box if there are none. Updates the scene's transforms.
    static BoundingBox HierarchyBounds(Node* node);
    /// Return the materials that a GLTF file specifies for a model inside it, or empty if none.
    static std::vector<ResourceRef> DefaultMaterials(const std::string& modelName);

private:
    /// Node hierarchy in the copy buffer.
    struct CopiedNode
    {
        /// Saved node with its children and components.
        JSONValue json;
        /// World transform when copied.
        Vector3 worldPosition;
        Quaternion worldRotation;
        Vector3 worldScale;
    };

    /// Undo step.
    struct Edit
    {
        std::string description;
        SceneChange change;
        /// Selected node ids before and after.
        std::vector<uint32_t> selectionBefore;
        std::vector<uint32_t> selectionAfter;
    };

    void SetScene(Scene* newScene, const std::string& newFileName);
    void RestoreState(const std::vector<uint32_t>& newSelection);
    /// Forget selected nodes that no longer exist.
    void PruneSelection();
    /// Replace the scene with a new one created from the recorded state. Return false if could not be recreated exactly.
    bool RecreateScene();

    AutoPtr<Scene> scene;
    /// Selected node ids. Pointers would not stay valid, as nodes can be removed by the game while playing, or recreated by undo.
    std::vector<uint32_t> selectionIds;
    /// Running a copy of the scene.
    bool playing;
    /// Modified in a way that is not tracked by the history.
    bool modified;

    /// Scene contents after the last committed edit.
    SceneState state;
    std::vector<Edit> history;
    /// Number of steps in the history that are currently in effect.
    size_t historyPosition;
    /// History position when last saved, or NO_POSITION if no longer reachable.
    size_t savedPosition;
    static const size_t NO_POSITION = (size_t)-1;

    // Undo step in progress
    bool editing;
    std::string editDescription;
    const void* editTarget;
    const void* editSubTarget;
    std::vector<uint32_t> editSelection;

    std::vector<CopiedNode> copyBuffer;

    std::string fileName;
    std::set<std::string> missingResources;
    std::string lastError;
};
