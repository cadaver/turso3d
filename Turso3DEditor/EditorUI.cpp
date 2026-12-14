// For conditions of distribution and use, see copyright notice in License.txt

#include "EditorUI.h"
#include "Math/Math.h"
#include "Math/Quaternion.h"
#include "Math/Vector3.h"
#include "Scene/Node.h"
#include "Scene/Scene.h"

#include <cmath>

static const char* NODE_PAYLOAD = "Node";

/// Text of the field that is currently being edited.
static std::string editText;
static ImGuiID editId = 0;

static int ResizeCallback(ImGuiInputTextCallbackData* data)
{
    if (data->EventFlag == ImGuiInputTextFlags_CallbackResize)
    {
        std::string* str = static_cast<std::string*>(data->UserData);
        str->resize(data->BufTextLen);
        data->Buf = &(*str)[0];
    }

    return 0;
}

// Rotation that was last edited. Stored to not have the angles jump during editing, as several angles represent the same rotation
static ImGuiID rotationId = 0;
static Quaternion rotationValue;
static Vector3 rotationAngles;

/// Return dragging speed that is suitable for the magnitude of the values.
static float DragSpeed(const float* values, int count)
{
    float maxValue = 1.0f;
    for (int i = 0; i < count; ++i)
        maxValue = Max(maxValue, fabsf(values[i]));
    return maxValue * 0.01f;
}

static std::string NodeName(Node* node)
{
    std::string id = "(" + std::to_string(node->Id()) + ")";
    return node->Name().empty() ? id : node->Name() + " " + id;
}

static bool IsNodeSuitable(Node* node, uint32_t componentTypeId)
{
    return node && !node->IsTemporary() && (!componentTypeId || node->GetComponent(componentTypeId));
}

bool BeginProperties(const char* id)
{
    if (!ImGui::BeginTable(id, 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_Resizable))
        return false;

    ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 0.4f);
    ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch, 0.6f);
    return true;
}

void NextProperty(const char* name, const char* description)
{
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(name);
    if (description)
        ImGui::SetItemTooltip("%s", description);
    ImGui::TableNextColumn();
    ImGui::SetNextItemWidth(-1.0f);
}

void EndProperties()
{
    ImGui::EndTable();
}

bool EditFloats(const char* label, float* values, int count)
{
    return ImGui::DragScalarN(label, ImGuiDataType_Float, values, count, DragSpeed(values, count), nullptr, nullptr, "%.3f");
}

bool EditRotation(const char* label, Quaternion& value)
{
    ImGuiID id = ImGui::GetID(label);
    // Several rotations can be shown at the same time. Remember the angles only for the one being edited
    Vector3 angles = rotationId == id && rotationValue.Equals(value, 0.00001f) ? rotationAngles : value.EulerAngles();

    if (!ImGui::DragFloat3(label, &angles.x, 0.5f, 0.0f, 0.0f, "%.2f"))
        return false;

    value = Quaternion(angles.x, angles.y, angles.z);
    rotationId = id;
    rotationValue = value;
    rotationAngles = angles;
    return true;
}

bool EditFlags(const char* label, uint32_t& value, uint32_t numBits, const std::vector<std::string>& names)
{
    uint32_t allBits = numBits < 32 ? (1u << numBits) - 1 : M_MAX_UINT;
    uint32_t oldValue = value;

    std::string text;
    if ((value & allBits) == allBits)
        text = "All";
    else if (!(value & allBits))
        text = "None";
    else
    {
        for (uint32_t i = 0; i < numBits; ++i)
        {
            if (value & (1u << i))
                text += (text.empty() ? "" : ", ") + (i < names.size() ? names[i] : std::to_string(i + 1));
        }
    }

    if (ImGui::BeginCombo(label, text.c_str(), ImGuiComboFlags_HeightLarge))
    {
        if (ImGui::Button("All"))
            value |= allBits;
        ImGui::SameLine();
        if (ImGui::Button("None"))
            value &= ~allBits;

        for (uint32_t i = 0; i < numBits; ++i)
        {
            bool enabled = (value & (1u << i)) != 0;
            if (ImGui::Checkbox(i < names.size() ? names[i].c_str() : std::to_string(i + 1).c_str(), &enabled))
                value ^= 1u << i;
        }
        ImGui::EndCombo();
    }

    return value != oldValue;
}

bool EditNode(const char* label, Scene* scene, uint32_t& nodeId, uint32_t componentTypeId, const char* noneText)
{
    Node* current = nodeId ? scene->GetNode(nodeId) : nullptr;
    uint32_t oldId = nodeId;

    if (ImGui::BeginCombo(label, current ? NodeName(current).c_str() : noneText))
    {
        std::vector<Node*> nodes;
        for (uint32_t i = 1; i < scene->nodes.size(); ++i)
        {
            if (IsNodeSuitable(scene->nodes[i], componentTypeId))
                nodes.push_back(scene->nodes[i]);
        }

        if (ImGui::Selectable(noneText, !nodeId))
            nodeId = 0;

        ImGuiListClipper clipper;
        clipper.Begin((int)nodes.size());
        while (clipper.Step())
        {
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
            {
                if (ImGui::Selectable(NodeName(nodes[i]).c_str(), nodes[i] == current))
                    nodeId = nodes[i]->Id();
            }
        }
        ImGui::EndCombo();
    }
    else
    {
        uint32_t droppedId = AcceptNodeDrop();
        if (droppedId && IsNodeSuitable(scene->GetNode(droppedId), componentTypeId))
            nodeId = droppedId;
    }

    return nodeId != oldId;
}

bool EditString(const char* label, std::string& value, bool multiLine)
{
    ImGuiID id = ImGui::GetID(label);
    std::string text = editId == id ? editText : value;

    if (multiLine)
    {
        ImVec2 size(ImGui::CalcItemWidth(), ImGui::GetTextLineHeight() * 5.0f);
        ImGui::InputTextMultiline(label, &text[0], text.capacity() + 1, size, ImGuiInputTextFlags_CallbackResize, ResizeCallback, &text);
    }
    else
        ImGui::InputText(label, &text[0], text.capacity() + 1, ImGuiInputTextFlags_CallbackResize, ResizeCallback, &text);

    if (ImGui::IsItemActive())
    {
        editId = id;
        editText = text;
    }
    else if (editId == id)
    {
        editId = 0;
        if (ImGui::IsItemDeactivatedAfterEdit() && text != value)
        {
            value = text;
            return true;
        }
    }

    return false;
}

bool EditEnum(const char* label, int& value, const char* const* names)
{
    int count = 0;
    while (names[count])
        ++count;

    bool changed = false;

    if (ImGui::BeginCombo(label, value >= 0 && value < count ? names[value] : "?"))
    {
        for (int i = 0; i < count; ++i)
        {
            if (ImGui::Selectable(names[i], i == value) && i != value)
            {
                value = i;
                changed = true;
            }
        }
        ImGui::EndCombo();
    }

    return changed;
}

void DragNode(uint32_t nodeId, const char* name)
{
    if (ImGui::BeginDragDropSource())
    {
        ImGui::SetDragDropPayload(NODE_PAYLOAD, &nodeId, sizeof nodeId);
        ImGui::TextUnformatted(name);
        ImGui::EndDragDropSource();
    }
}

uint32_t AcceptNodeDrop()
{
    uint32_t nodeId = 0;

    if (ImGui::BeginDragDropTarget())
    {
        const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(NODE_PAYLOAD);
        if (payload)
            nodeId = *static_cast<const uint32_t*>(payload->Data);
        ImGui::EndDragDropTarget();
    }

    return nodeId;
}

bool ShortcutPressed(ImGuiKeyChord keyChord)
{
    return !ImGui::GetIO().WantTextInput && !ImGui::GetDragDropPayload() && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel) && ImGui::IsKeyChordPressed(keyChord);
}
