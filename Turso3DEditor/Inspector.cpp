// For conditions of distribution and use, see copyright notice in License.txt

#include "AssetUtils.h"
#include "AttributeEditors.h"
#include "EditorUI.h"
#include "Inspector.h"
#include "ResourcePicker.h"
#include "SceneDocument.h"
#include "IO/JSONValue.h"
#include "IO/Log.h"
#include "Math/BoundingBox.h"
#include "Math/Color.h"
#include "Math/IntBox.h"
#include "Math/IntRect.h"
#include "Math/Math.h"
#include "Physics/PhysicsWorld.h"
#include "Render/LightEnvironment.h"
#include "Render/Octree.h"
#include "Resource/ResourceRef.h"
#include "Scene/Component.h"
#include "Scene/Node.h"


/// Return current value of an attribute, whose type must match.
template <class T> static T Value(Serializable* target, Attribute* attr)
{
    T ret;
    attr->ToValue(target, &ret);
    return ret;
}

/// Return attribute description by type and name, or null with a logged error if not found.
static Attribute* RegisteredAttribute(uint32_t typeId, const std::string& attrName)
{
    Attribute* attr = Serializable::FindAttribute(typeId, attrName);
    if (!attr)
        LOGERROR("Can not customize attribute " + attrName + " of type " + Object::FindTypeName(typeId) + ", as it is not registered");
    return attr;
}

/// Return value of an integer attribute.
static uint32_t IntegerValue(Serializable* target, Attribute* attr)
{
    uint32_t ret = 0;
    // Leaves the higher bytes zero for the smaller types
    if (attr->ByteSize() <= sizeof ret)
        attr->ToValue(target, &ret);
    return ret;
}

Inspector::Inspector(SceneDocument& document_, ResourcePicker& picker_) :
    document(document_),
    picker(picker_)
{
}

void Inspector::Init()
{
    RegisterAttributeEditors(*this);
}

void Inspector::SetObjectEditor(uint32_t typeId, const ObjectEditor& editor)
{
    objectEditors[typeId] = editor;
}

void Inspector::SetAttributeEditor(uint32_t typeId, const std::string& attrName, const AttributeEditor& editor, bool section)
{
    Attribute* attr = RegisteredAttribute(typeId, attrName);
    if (!attr)
        return;

    if (editor)
        customAttributes[attr] = CustomAttribute{ editor, section };
    else
        customAttributes.erase(attr);
}

void Inspector::SetFlagNames(uint32_t typeId, const std::string& attrName, const std::vector<std::string>& names)
{
    SetAttributeEditor(typeId, attrName, [this, names](Serializable* target, Attribute* attr)
    {
        uint32_t value = IntegerValue(target, attr);
        if (EditFlags("##value", value, (uint32_t)attr->ByteSize() * 8, names))
            document.SetAttribute(target, attr, &value);
    });
}

void Inspector::SetNodeReference(uint32_t typeId, const std::string& attrName, uint32_t componentTypeId)
{
    SetAttributeEditor(typeId, attrName, [this, componentTypeId](Serializable* target, Attribute* attr)
    {
        uint32_t value = IntegerValue(target, attr);
        if (EditNode("##value", document.GetScene(), value, componentTypeId))
            document.SetReference(static_cast<Component*>(target), attr, &value);
    });
}

void Inspector::Draw()
{
    size_t numSelected = document.SelectedNodes().size();
    if (numSelected > 1)
        ImGui::TextDisabled("%u nodes selected", (unsigned)numSelected);
    else if (numSelected)
        DrawNode();
    else
        DrawScene();
}

void Inspector::DrawScene()
{
    Scene* scene = document.GetScene();
    Serializable* objects[] = { scene->GetLightEnvironment(), scene->GetPhysicsWorld(), scene->GetOctree() };

    for (Serializable* object : objects)
    {
        if (ImGui::CollapsingHeader(object->TypeName().c_str(), ImGuiTreeNodeFlags_DefaultOpen))
            DrawObject(object);
    }
}

void Inspector::DrawNode()
{
    Node* node = document.Selection();

    if (ImGui::CollapsingHeader("Node", ImGuiTreeNodeFlags_DefaultOpen))
        DrawObject(node);

    Component* removeComponent = nullptr;

    for (Component* component : node->Components())
    {
        // A custom editor may have removed components, or the whole node
        if (document.Selection() != node)
            return;
        if (!IsShown(component))
            continue;

        bool keep = true;
        if (ImGui::CollapsingHeader(component->TypeName().c_str(), &keep, ImGuiTreeNodeFlags_DefaultOpen))
            DrawObject(component);
        if (!keep)
            removeComponent = component;
    }

    if (document.Selection() != node)
        return;

    auto unknownIt = document.GetScene()->unknownComponents.find(node->Id());
    if (unknownIt != document.GetScene()->unknownComponents.end())
    {
        for (const JSONValue& component : unknownIt->second)
            ImGui::TextDisabled("%s (unknown type)", component["type"].GetString().c_str());
    }

    if (removeComponent)
        document.RemoveComponent(removeComponent);

    DrawAddComponent();
}

void Inspector::DrawAddComponent()
{
    ImGui::Spacing();
    if (ImGui::Button("Add component", ImVec2(-1.0f, 0.0f)))
        ImGui::OpenPopup("AddComponent");

    if (ImGui::BeginPopup("AddComponent"))
    {
        Node* node = document.Selection();

        for (uint32_t typeId : Object::RegisteredTypes())
        {
            // Skip other than components. The logic base class can be instantiated, but does nothing by itself
            if (typeId < TYPEID_DRAWABLE || typeId == TYPEID_LOGIC)
                continue;

            bool enabled = SceneDocument::ComponentInCategory(node, typeId) == nullptr;
            if (ImGui::MenuItem(Object::FindTypeName(typeId).c_str(), nullptr, false, enabled))
                document.CreateComponent(node, typeId);
        }

        ImGui::EndPopup();
    }
}

void Inspector::DrawObject(Serializable* target)
{
    auto it = objectEditors.find(target->TypeId());

    ImGui::PushID(target);
    if (it != objectEditors.end() && it->second)
        it->second(target);
    else
        DrawAttributes(target);
    ImGui::PopID();
}

void Inspector::DrawAttributes(Serializable* target)
{
    const std::vector<RefPtr<Attribute> >* attributes = target->Attributes();
    if (!attributes)
        return;

    std::vector<Attribute*> visibleAttributes;
    for (Attribute* attr : *attributes)
    {
        if (!attr->IsHidden())
            visibleAttributes.push_back(attr);
    }

    DrawAttributes(target, visibleAttributes);
}

void Inspector::DrawAttributes(Serializable* target, const std::vector<std::string>& attrNames)
{
    std::vector<Attribute*> namedAttributes;
    for (const std::string& name : attrNames)
    {
        Attribute* attr = target->FindAttribute(name);
        if (attr)
            namedAttributes.push_back(attr);
    }

    DrawAttributes(target, namedAttributes);
}

void Inspector::DrawAttributes(Serializable* target, const std::vector<Attribute*>& attributes)
{
    // The list is interrupted by attributes that have their own section. The column widths stay the same, as the id is the same
    bool listOpen = false;

    for (Attribute* attr : attributes)
    {
        auto it = customAttributes.find(attr);
        bool section = it != customAttributes.end() && it->second.section;

        if (section && listOpen)
        {
            EndProperties();
            listOpen = false;
        }
        else if (!section && !listOpen)
        {
            listOpen = BeginProperties("Attributes");
            if (!listOpen)
                continue;
        }

        ImGui::PushID(attr->Name().c_str());
        if (section)
        {
            ImGui::SetNextItemOpen(openSections.find(attr) != openSections.end());
            bool open = ImGui::TreeNodeEx(attr->Name().c_str(), ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_FramePadding);
            if (ImGui::IsItemToggledOpen())
            {
                if (open)
                    openSections.insert(attr);
                else
                    openSections.erase(attr);
            }
            if (attr->Description())
                ImGui::SetItemTooltip("%s", attr->Description());
            if (open)
            {
                it->second.editor(target, attr);
                ImGui::TreePop();
            }
        }
        else
        {
            NextProperty(attr->Name().c_str(), attr->Description());
            if (it != customAttributes.end())
                it->second.editor(target, attr);
            else
                DrawAttribute(target, attr);
        }
        ImGui::PopID();
    }

    if (listOpen)
        EndProperties();
}

void Inspector::DrawAttribute(Serializable* target, Attribute* attr)
{
    const char* label = "##value";

    switch (attr->Type())
    {
    case ATTR_BOOL:
        {
            bool value = Value<bool>(target, attr);
            if (ImGui::Checkbox(label, &value))
                document.SetAttribute(target, attr, &value);
        }
        break;

    case ATTR_BYTE:
        {
            uint8_t value = Value<uint8_t>(target, attr);
            if (ImGui::InputScalar(label, ImGuiDataType_U8, &value))
                document.SetAttribute(target, attr, &value);
        }
        break;

    case ATTR_USHORT:
        {
            uint16_t value = Value<uint16_t>(target, attr);
            if (ImGui::InputScalar(label, ImGuiDataType_U16, &value))
                document.SetAttribute(target, attr, &value);
        }
        break;

    case ATTR_UINT:
    case ATTR_OBJECTREF:
        {
            uint32_t value = Value<uint32_t>(target, attr);
            if (ImGui::InputScalar(label, ImGuiDataType_U32, &value))
                document.SetAttribute(target, attr, &value);
        }
        break;

    case ATTR_INT:
        {
            int value = Value<int>(target, attr);
            bool changed;
            if (attr->EnumNames())
                changed = EditEnum(label, value, attr->EnumNames());
            else if (attr->HasRange())
                changed = ImGui::SliderInt(label, &value, (int)attr->MinValue(), (int)attr->MaxValue());
            else
                changed = ImGui::InputInt(label, &value);
            if (changed)
                document.SetAttribute(target, attr, &value);
        }
        break;

    case ATTR_INTVECTOR2:
        {
            IntVector2 value = Value<IntVector2>(target, attr);
            if (ImGui::DragInt2(label, &value.x))
                document.SetAttribute(target, attr, &value);
        }
        break;

    case ATTR_INTVECTOR3:
        {
            IntVector3 value = Value<IntVector3>(target, attr);
            if (ImGui::DragInt3(label, &value.x))
                document.SetAttribute(target, attr, &value);
        }
        break;

    case ATTR_INTRECT:
        {
            IntRect value = Value<IntRect>(target, attr);
            if (ImGui::DragInt4(label, &value.left))
                document.SetAttribute(target, attr, &value);
        }
        break;

    case ATTR_FLOAT:
        {
            float value = Value<float>(target, attr);
            bool changed;
            if (attr->HasRange())
                changed = ImGui::SliderFloat(label, &value, attr->MinValue(), attr->MaxValue());
            else
                changed = EditFloats(label, &value, 1);
            if (changed)
                document.SetAttribute(target, attr, &value);
        }
        break;

    case ATTR_VECTOR2:
        {
            Vector2 value = Value<Vector2>(target, attr);
            if (EditFloats(label, &value.x, 2))
                document.SetAttribute(target, attr, &value);
        }
        break;

    case ATTR_VECTOR3:
        {
            Vector3 value = Value<Vector3>(target, attr);
            if (EditFloats(label, &value.x, 3))
                document.SetAttribute(target, attr, &value);
        }
        break;

    case ATTR_VECTOR4:
        {
            Vector4 value = Value<Vector4>(target, attr);
            if (EditFloats(label, &value.x, 4))
                document.SetAttribute(target, attr, &value);
        }
        break;

    case ATTR_QUATERNION:
        {
            Quaternion value = Value<Quaternion>(target, attr);
            if (EditRotation(label, value))
                document.SetAttribute(target, attr, &value);
        }
        break;

    case ATTR_COLOR:
        {
            Color value = Value<Color>(target, attr);
            if (ImGui::ColorEdit4(label, &value.r, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR))
                document.SetAttribute(target, attr, &value);
        }
        break;

    case ATTR_BOUNDINGBOX:
        {
            BoundingBox value = Value<BoundingBox>(target, attr);
            bool changed = EditFloats("##min", &value.min.x, 3);
            ImGui::SetNextItemWidth(-1.0f);
            changed |= EditFloats("##max", &value.max.x, 3);
            if (changed)
                document.SetAttribute(target, attr, &value);
        }
        break;

    case ATTR_STRING:
        {
            std::string value = Value<std::string>(target, attr);
            if (EditString(label, value))
                document.SetAttribute(target, attr, &value);
        }
        break;

    case ATTR_RESOURCEREF:
        {
            ResourceRef value = Value<ResourceRef>(target, attr);
            EditResource(label, target, value.typeId, value.name, [this, target, attr, value](const std::string& newName)
            {
                ResourceRef newValue(value.typeId, newName);
                document.SetAttribute(target, attr, &newValue);
            });
        }
        break;

    case ATTR_RESOURCEREFLIST:
        {
            ResourceRefList value = Value<ResourceRefList>(target, attr);
            for (size_t i = 0; i < value.names.size(); ++i)
            {
                ImGui::PushID((int)i);
                ImGui::SetNextItemWidth(-1.0f);
                EditResource(label, target, value.typeId, value.names[i], [this, target, attr, value, i](const std::string& newName)
                {
                    ResourceRefList newValue(value);
                    newValue.names[i] = newName;
                    document.SetAttribute(target, attr, &newValue);
                });
                ImGui::PopID();
            }
        }
        break;

    case ATTR_JSONVALUE:
        {
            JSONValue value = Value<JSONValue>(target, attr);
            std::string text = value.ToString();
            if (EditString(label, text, true))
            {
                JSONValue newValue;
                if (newValue.FromString(text))
                    document.SetAttribute(target, attr, &newValue);
            }
        }
        break;

    default:
        {
            // Show types without an editing widget as text
            JSONValue value;
            attr->ToJSON(target, value);
            ImGui::TextWrapped("%s", value.GetString().c_str());
        }
        break;
    }
}

bool Inspector::IsShown(const Serializable* target) const
{
    Node* node = document.Selection();

    if (!node)
    {
        Scene* scene = document.GetScene();
        return target == scene->GetOctree() || target == scene->GetPhysicsWorld() || target == scene->GetLightEnvironment();
    }

    if (target == node)
        return true;

    for (const Component* component : node->Components())
    {
        if (target == component)
            return true;
    }

    return false;
}

void Inspector::EditResource(const char* label, Serializable* target, uint32_t typeId, const std::string& name, const std::function<void(const std::string&)>& setFunction)
{
    float buttonWidth = ImGui::CalcTextSize("...").x + 2.0f * ImGui::GetStyle().FramePadding.x;
    ImGui::SetNextItemWidth(Max(ImGui::GetContentRegionAvail().x - buttonWidth - ImGui::GetStyle().ItemInnerSpacing.x, 1.0f));

    std::string newName = name;
    if (EditString(label, newName))
        setFunction(newName);

    ResourceRef dragged = DraggedAsset();
    if (dragged.typeId == typeId && typeId && AcceptAssetDrop())
        setFunction(dragged.name);

    ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
    ImGui::PushID(label);
    ImGui::BeginDisabled(!ResourcePicker::IsSupported(typeId));
    if (ImGui::Button("...", ImVec2(buttonWidth, 0.0f)))
    {
        // The game can remove the object while the picker is open
        picker.Open(typeId, [this, target, setFunction](const std::string& chosenName)
        {
            if (IsShown(target))
                setFunction(chosenName);
        });
    }
    ImGui::EndDisabled();
    ImGui::PopID();
}
