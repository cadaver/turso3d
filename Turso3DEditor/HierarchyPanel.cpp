// For conditions of distribution and use, see copyright notice in License.txt

#include "EditorUI.h"
#include "HierarchyPanel.h"
#include "SceneDocument.h"
#include "IO/StringUtils.h"
#include "Scene/Component.h"
#include "Scene/Node.h"

#include <imgui.h>


HierarchyPanel::HierarchyPanel(SceneDocument& document_) :
    document(document_),
    revealSelection(false),
    anchorId(0),
    cursorId(0),
    scrollToCursor(false),
    pageRows(1),
    action(ACTION_NONE),
    actionNode(nullptr),
    actionParent(nullptr)
{
    filter[0] = 0;
}

void HierarchyPanel::Draw()
{
    drop = AssetDrop();

    if (ImGui::Button("Create node"))
    {
        document.CreateNode("Node");
        revealSelection = true;
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##filter", "Filter by name", filter, sizeof filter);

    if (ImGui::Selectable("Scene", document.SelectedNodes().empty()))
        document.Select(nullptr);
    AcceptDrop(nullptr);
    ImGui::Separator();

    std::vector<Node*> selectedNodes = document.SelectedNodes();
    if (revealSelection && selectedNodes.size())
    {
        filter[0] = 0;
        for (Node* node : selectedNodes)
        {
            for (Node* parent = node->Parent(); parent; parent = parent->Parent())
                openNodes.insert(parent->Id());
        }
    }

    CollectRows();

    // Keys work also when the filter field is focused, except for those used in text editing
    if (ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows))
        HandleKeys();

    if (ImGui::BeginChild("Nodes"))
    {
        ImGuiListClipper clipper;
        clipper.Begin((int)rows.size(), ImGui::GetFrameHeight());

        pageRows = Max((int)(ImGui::GetWindowHeight() / ImGui::GetFrameHeight()) - 1, 1);

        if (revealSelection)
        {
            for (size_t i = 0; i < rows.size(); ++i)
            {
                if (document.IsSelected(rows[i].node))
                {
                    ScrollToRow(i, true);
                    cursorId = anchorId = rows[i].node->Id();
                    break;
                }
            }
            revealSelection = false;
        }
        else if (scrollToCursor)
        {
            size_t cursorRow = CursorRow();
            if (cursorRow < rows.size())
                ScrollToRow(cursorRow, false);
        }
        scrollToCursor = false;

        ImGui::PushStyleVarY(ImGuiStyleVar_ItemSpacing, 0.0f);
        while (clipper.Step())
        {
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
                DrawRow(i);
        }
        ImGui::PopStyleVar();
    }
    ImGui::EndChild();

    PerformAction();
}

void HierarchyPanel::CollectRows()
{
    rows.clear();

    Scene* scene = document.GetScene();
    std::string lowerFilter = ToLower(filter);

    for (size_t i = 1; i < scene->nodes.size(); ++i)
    {
        Node* node = scene->nodes[i];
        if (!node)
            continue;

        if (!lowerFilter.empty())
        {
            // When filtering, show matches as a flat list
            if (!node->IsTemporary() && ToLower(node->Name()).find(lowerFilter) != std::string::npos)
                rows.push_back(Row{ node, 0, false });
        }
        else if (!node->Parent())
            CollectRows(node, 0);
    }
}

void HierarchyPanel::CollectRows(Node* node, int depth)
{
    // Temporary nodes are not saved, so editing them would be misleading
    if (node->IsTemporary())
        return;

    rows.push_back(Row{ node, depth, node->FirstChild() != nullptr });

    if (openNodes.find(node->Id()) != openNodes.end())
    {
        for (Node* child = node->FirstChild(); child; child = child->NextSibling())
            CollectRows(child, depth + 1);
    }
}

void HierarchyPanel::DrawRow(size_t index)
{
    const Row& row = rows[index];
    Node* node = row.node;
    bool open = openNodes.find(node->Id()) != openNodes.end();

    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_NoTreePushOnOpen | ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick | ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_FramePadding;
    if (!row.hasChildren)
        flags |= ImGuiTreeNodeFlags_Leaf;
    if (document.IsSelected(node))
        flags |= ImGuiTreeNodeFlags_Selected;

    float indent = row.depth * ImGui::GetStyle().IndentSpacing;
    if (indent > 0.0f)
        ImGui::Indent(indent);

    ImGui::PushID(node);
    ImGui::SetNextItemOpen(open);
    if (node->Name().empty())
        ImGui::TreeNodeEx("##node", flags, "(%u)", node->Id());
    else
        ImGui::TreeNodeEx("##node", flags, "%s", node->Name().c_str());

    if (ImGui::IsItemToggledOpen())
    {
        if (open)
            openNodes.erase(node->Id());
        else
            openNodes.insert(node->Id());
    }
    else if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
    {
        // Keep a multiple selection for the context menu actions
        if (!document.IsSelected(node))
        {
            document.Select(node);
            anchorId = node->Id();
        }
    }
    else if (ImGui::IsItemHovered() && ImGui::IsMouseReleased(ImGuiMouseButton_Left) && !ImGui::GetDragDropPayload())
        ClickRow(index);

    if (ImGui::BeginPopupContextItem())
    {
        actionNode = node;
        if (ImGui::MenuItem("Create child"))
            action = ACTION_CREATE_CHILD;
        ImGui::Separator();
        if (ImGui::MenuItem("Cut", "Ctrl+X"))
            action = ACTION_CUT;
        if (ImGui::MenuItem("Copy", "Ctrl+C"))
            action = ACTION_COPY;
        if (ImGui::MenuItem("Paste", "Ctrl+V", false, document.CanPaste()))
            action = ACTION_PASTE;
        if (ImGui::MenuItem("Paste as child", nullptr, false, document.CanPaste()))
            action = ACTION_PASTE_CHILD;
        if (ImGui::MenuItem("Duplicate", "Ctrl+D"))
            action = ACTION_DUPLICATE;
        if (ImGui::MenuItem("Delete"))
            action = ACTION_DELETE;
        ImGui::EndPopup();
    }

    DragNode(node->Id(), node->Name().c_str());
    AcceptDrop(node);

    // Show component types after the name
    std::string types;
    for (Component* component : node->Components())
        types += (types.empty() ? "" : ", ") + component->TypeName();
    if (!types.empty())
    {
        ImGui::SameLine();
        ImGui::TextDisabled("%s", types.c_str());
    }

    ImGui::PopID();

    if (indent > 0.0f)
        ImGui::Unindent(indent);
}

void HierarchyPanel::ClickRow(size_t index)
{
    Node* node = rows[index].node;
    const ImGuiIO& io = ImGui::GetIO();

    if (io.KeyShift)
    {
        for (size_t i = 0; i < rows.size(); ++i)
        {
            if (rows[i].node->Id() != anchorId)
                continue;

            std::vector<Node*> range;
            for (size_t j = Min(i, index); j <= Max(i, index); ++j)
                range.push_back(rows[j].node);

            if (io.KeyCtrl)
            {
                for (Node* rangeNode : range)
                    document.AddToSelection(rangeNode);
            }
            else
                document.Select(range);
            return;
        }

        // No previous click visible: just add
        document.AddToSelection(node);
    }
    else if (io.KeyCtrl)
        document.ToggleSelection(node);
    else
        document.Select(node);

    anchorId = node->Id();
    cursorId = node->Id();
}

void HierarchyPanel::HandleKeys()
{
    const ImGuiIO& io = ImGui::GetIO();
    if (rows.empty() || io.KeyCtrl || io.KeyAlt || ImGui::GetDragDropPayload() || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
        return;

    size_t cursorRow = CursorRow();
    bool hasCursor = cursorRow < rows.size();
    size_t lastRow = rows.size() - 1;
    bool extend = io.KeyShift;

    // Up, down, home and end are used by the filter text field
    if (!io.WantTextInput)
    {
        if (ImGui::IsKeyPressed(ImGuiKey_UpArrow))
            MoveCursor(hasCursor ? (cursorRow > 0 ? cursorRow - 1 : 0) : lastRow, extend);
        if (ImGui::IsKeyPressed(ImGuiKey_DownArrow))
            MoveCursor(hasCursor ? Min(cursorRow + 1, lastRow) : 0, extend);
        if (ImGui::IsKeyPressed(ImGuiKey_Home))
            MoveCursor(0, extend);
        if (ImGui::IsKeyPressed(ImGuiKey_End))
            MoveCursor(lastRow, extend);

        // Left and right close and open, or move to the parent and first child
        if (hasCursor && !extend)
        {
            const Row& row = rows[cursorRow];
            bool open = openNodes.find(row.node->Id()) != openNodes.end();
            if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow))
            {
                if (open && row.hasChildren)
                    openNodes.erase(row.node->Id());
                else
                {
                    for (size_t i = cursorRow; i-- > 0;)
                    {
                        if (rows[i].depth < row.depth)
                        {
                            MoveCursor(i, false);
                            break;
                        }
                    }
                }
            }
            if (ImGui::IsKeyPressed(ImGuiKey_RightArrow) && row.hasChildren)
            {
                if (!open)
                    openNodes.insert(row.node->Id());
                else if (cursorRow < lastRow)
                    MoveCursor(cursorRow + 1, false);
            }
        }
    }

    if (ImGui::IsKeyPressed(ImGuiKey_PageUp))
        MoveCursor(hasCursor ? (cursorRow > (size_t)pageRows ? cursorRow - pageRows : 0) : 0, extend);
    if (ImGui::IsKeyPressed(ImGuiKey_PageDown))
        MoveCursor(hasCursor ? Min(cursorRow + pageRows, lastRow) : Min((size_t)pageRows, lastRow), extend);
}

void HierarchyPanel::MoveCursor(size_t index, bool extend)
{
    Node* node = rows[index].node;
    cursorId = node->Id();
    scrollToCursor = true;

    if (extend)
    {
        for (size_t i = 0; i < rows.size(); ++i)
        {
            if (rows[i].node->Id() != anchorId)
                continue;

            std::vector<Node*> range;
            for (size_t j = Min(i, index); j <= Max(i, index); ++j)
                range.push_back(rows[j].node);
            document.Select(range);
            return;
        }
    }

    document.Select(node);
    anchorId = node->Id();
}

size_t HierarchyPanel::CursorRow() const
{
    // Follow a selection made elsewhere, such as in the viewport
    uint32_t id = cursorId;
    Node* selection = document.Selection();
    if (selection && !document.IsSelected(document.GetScene()->GetNode(cursorId)))
        id = selection->Id();

    for (size_t i = 0; i < rows.size(); ++i)
    {
        if (rows[i].node->Id() == id)
            return i;
    }
    return rows.size();
}

void HierarchyPanel::ScrollToRow(size_t index, bool center)
{
    float rowHeight = ImGui::GetFrameHeight();
    float rowY = index * rowHeight;
    float scrollY = ImGui::GetScrollY();
    float viewHeight = ImGui::GetWindowHeight();

    // Scroll only if not already fully visible
    if (rowY >= scrollY && rowY + rowHeight <= scrollY + viewHeight)
        return;

    if (center)
        ImGui::SetScrollY(rowY - viewHeight * 0.5f);
    else if (rowY < scrollY)
        ImGui::SetScrollY(rowY);
    else
        ImGui::SetScrollY(rowY + rowHeight - viewHeight);
}

std::vector<Node*> HierarchyPanel::ActionNodes() const
{
    if (document.IsSelected(actionNode))
        return document.SelectionRoots();
    else
        return std::vector<Node*>{ actionNode };
}

void HierarchyPanel::AcceptDrop(Node* newParent)
{
    ResourceRef asset = DraggedAsset();
    if (asset.typeId)
    {
        bool suitable = asset.typeId == TYPEID_MODEL || asset.typeId == TYPEID_GLTFFILE || (asset.typeId == TYPEID_MATERIAL && newParent);
        if (suitable && AcceptAssetDrop())
        {
            drop.asset = asset;
            drop.nodeId = newParent ? newParent->Id() : 0;
        }
        return;
    }

    // The game can remove the node during dragging
    uint32_t nodeId = AcceptNodeDrop();
    Node* node = nodeId ? document.GetScene()->GetNode(nodeId) : nullptr;
    if (node)
    {
        action = ACTION_REPARENT;
        actionNode = node;
        actionParent = newParent;
    }
}

void HierarchyPanel::PerformAction()
{
    switch (action)
    {
    case ACTION_CREATE_CHILD:
        document.CreateNode("Node", actionNode);
        revealSelection = true;
        break;

    case ACTION_DUPLICATE:
        document.DuplicateNodes(ActionNodes());
        revealSelection = true;
        break;

    case ACTION_DELETE:
        document.DeleteNodes(ActionNodes());
        break;

    case ACTION_REPARENT:
        document.ReparentNodes(ActionNodes(), actionParent);
        revealSelection = true;
        break;

    case ACTION_CUT:
        document.CutNodes(ActionNodes());
        break;

    case ACTION_COPY:
        document.CopyNodes(ActionNodes());
        break;

    case ACTION_PASTE:
        document.PasteNodes(actionNode->Parent());
        revealSelection = true;
        break;

    case ACTION_PASTE_CHILD:
        document.PasteNodes(actionNode);
        revealSelection = true;
        break;

    default:
        break;
    }

    action = ACTION_NONE;
}
