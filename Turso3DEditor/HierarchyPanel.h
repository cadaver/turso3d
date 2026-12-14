// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "AssetUtils.h"

#include <unordered_set>
#include <vector>

class Node;
class SceneDocument;

/// Panel for viewing and modifying the scene node hierarchy.
class HierarchyPanel
{
public:
    HierarchyPanel(SceneDocument& document);

    /// Draw contents to the current window.
    void Draw();
    /// Return the asset that was dropped on a node or the scene in the last draw. The type is checked to be suitable.
    const AssetDrop& Drop() const { return drop; }
    /// Open the parents of the selected nodes and scroll the first into view on the next draw.
    void RevealSelection() { revealSelection = true; }
    /// Forget which nodes are open. Call when the scene has been replaced.
    void Reset() { openNodes.clear(); }

private:
    struct Row
    {
        Node* node;
        int depth;
        bool hasChildren;
    };

    /// Modification requested while drawing, to be performed after the rows are no longer needed.
    enum Action
    {
        ACTION_NONE = 0,
        ACTION_CREATE_CHILD,
        ACTION_DUPLICATE,
        ACTION_DELETE,
        ACTION_REPARENT,
        ACTION_CUT,
        ACTION_COPY,
        ACTION_PASTE,
        ACTION_PASTE_CHILD
    };

    void CollectRows();
    void CollectRows(Node* node, int depth);
    void DrawRow(size_t index);
    /// Select according to a click on a row. Ctrl adds or removes one node, Shift selects the rows from the previous click.
    void ClickRow(size_t index);
    /// Move the keyboard cursor with arrow, page, home and end keys when the panel has focus.
    void HandleKeys();
    /// Move the keyboard cursor to a row and select it. With extend, select the rows from the previous click instead.
    void MoveCursor(size_t index, bool extend);
    /// Return the row of the keyboard cursor, or the number of rows if it is not visible.
    size_t CursorRow() const;
    /// Scroll so that a row is fully visible. Call inside the child window of the rows.
    void ScrollToRow(size_t index, bool center);
    void AcceptDrop(Node* newParent);
    void PerformAction();
    /// Return the nodes an action applies to: the whole selection if the action node is selected, otherwise just the node.
    std::vector<Node*> ActionNodes() const;

    SceneDocument& document;
    std::vector<Row> rows;
    /// Ids of open nodes. Pointers would not stay valid in undo.
    std::unordered_set<uint32_t> openNodes;
    bool revealSelection;
    /// Id of the node clicked last without Shift, where selecting a range starts.
    uint32_t anchorId;
    /// Id of the node at the keyboard cursor, the last clicked or moved to.
    uint32_t cursorId;
    /// Scroll the keyboard cursor into view on the next draw.
    bool scrollToCursor;
    /// Number of rows that fit in the view, for page up and down.
    int pageRows;
    Action action;
    Node* actionNode;
    Node* actionParent;
    AssetDrop drop;
    char filter[256];
};
