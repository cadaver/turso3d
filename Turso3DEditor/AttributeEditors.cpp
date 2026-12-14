// For conditions of distribution and use, see copyright notice in License.txt

#include "AttributeEditors.h"
#include "EditorUI.h"
#include "Inspector.h"
#include "SceneDocument.h"
#include "IO/JSONValue.h"
#include "Math/Color.h"
#include "Math/Math.h"
#include "Math/Matrix3x4.h"
#include "Physics/RigidBody.h"
#include "Render/AnimatedModel.h"
#include "Render/Animation.h"
#include "Render/AnimationState.h"
#include "Render/BillboardSet.h"
#include "Render/Model.h"
#include "Render/ParticleEmitter.h"
#include "Resource/Cache.h"
#include "Resource/ResourceRef.h"
#include "Scene/Node.h"

#include <cmath>

static const size_t MAX_SHOWN_BILLBOARDS = 100;
static const float GRADIENT_HEIGHT = 16.0f;

static const char* shapeNames[] =
{
    "None",
    "Box",
    "Sphere",
    "Capsule",
    "Cylinder",
    "Convex",
    "Triangle mesh",
    nullptr
};

static const char* constraintNames[] =
{
    "Point",
    "Hinge",
    "Slider",
    "Cone",
    "Swing & twist",
    nullptr
};

static const char* motorNames[] =
{
    "Off",
    "Velocity",
    "Position",
    nullptr
};

// Indices to the JSON array that describes a collision shape
static const size_t SHAPEIDX_TYPE = 0;
static const size_t SHAPEIDX_SIZE = 1;
static const size_t SHAPEIDX_MODEL = 4;
static const size_t SHAPEIDX_LOD = 5;
static const size_t SHAPEIDX_POSITION = 6;
static const size_t SHAPEIDX_ROTATION = 9;
static const size_t SHAPEIDX_COUNT = 13;

// Indices to the JSON array that describes a constraint
static const size_t CONSTRAINTIDX_TYPE = 0;
static const size_t CONSTRAINTIDX_OTHER = 1;
static const size_t CONSTRAINTIDX_POSITION1 = 2;
static const size_t CONSTRAINTIDX_AXIS1 = 5;
static const size_t CONSTRAINTIDX_NORMAL1 = 8;
static const size_t CONSTRAINTIDX_POSITION2 = 11;
static const size_t CONSTRAINTIDX_AXIS2 = 14;
static const size_t CONSTRAINTIDX_NORMAL2 = 17;
static const size_t CONSTRAINTIDX_MINLIMIT = 20;
static const size_t CONSTRAINTIDX_MAXLIMIT = 21;
static const size_t CONSTRAINTIDX_CONEANGLE = 22;
static const size_t CONSTRAINTIDX_FRICTION = 23;
static const size_t CONSTRAINTIDX_MOTORMODE = 24;
static const size_t CONSTRAINTIDX_MOTORTARGET = 25;
static const size_t CONSTRAINTIDX_MOTORFORCE = 26;
static const size_t CONSTRAINTIDX_COLLIDE = 27;
static const size_t CONSTRAINTIDX_COUNT = 28;

// Indices to the JSON array that describes an animation state
static const size_t ANIMATIONIDX_NAME = 0;
static const size_t ANIMATIONIDX_STARTNODE = 1;
static const size_t ANIMATIONIDX_LOOPED = 2;
static const size_t ANIMATIONIDX_WEIGHT = 3;
static const size_t ANIMATIONIDX_TIME = 4;
static const size_t ANIMATIONIDX_SPEED = 5;
static const size_t ANIMATIONIDX_COUNT = 6;

// Indices to the JSON array that describes a billboard
static const size_t BILLBOARDIDX_POSITION = 0;
static const size_t BILLBOARDIDX_SIZE = 3;
static const size_t BILLBOARDIDX_UV = 5;
static const size_t BILLBOARDIDX_COLOR = 9;
static const size_t BILLBOARDIDX_ROTATION = 13;
static const size_t BILLBOARDIDX_ENABLED = 14;
static const size_t BILLBOARDIDX_COUNT = 15;

// Indices to the JSON array that describes a color key
static const size_t COLORKEYIDX_TIME = 0;
static const size_t COLORKEYIDX_COLOR = 1;

/// Function that draws an attribute inside the inspector.
typedef void (*DrawFunction)(Inspector& inspector, Serializable* target, Attribute* attr);

static JSONValue GetValue(Serializable* target, Attribute* attr)
{
    JSONValue ret;
    attr->ToValue(target, &ret);
    return ret;
}

static float ReadFloat(const JSONValue& source, size_t index)
{
    return (float)source[index].GetNumber();
}

static void ReadFloats(const JSONValue& source, size_t index, float* dest, size_t count)
{
    for (size_t i = 0; i < count; ++i)
        dest[i] = ReadFloat(source, index + i);
}

static void WriteFloats(JSONValue& dest, size_t index, const float* source, size_t count)
{
    for (size_t i = 0; i < count; ++i)
        dest[index + i] = source[i];
}

static Vector3 ReadVector3(const JSONValue& source, size_t index)
{
    Vector3 ret;
    ReadFloats(source, index, &ret.x, 3);
    return ret;
}

static void WriteVector3(JSONValue& dest, size_t index, const Vector3& value)
{
    WriteFloats(dest, index, &value.x, 3);
}

// The following draw a property for an element, or successive elements, of a JSON array, and return true if it was changed

static bool EditElementFloats(const char* label, JSONValue& value, size_t index, size_t count, const char* description = nullptr)
{
    float values[4];
    ReadFloats(value, index, values, count);

    ImGui::PushID(label);
    NextProperty(label, description);
    bool changed = EditFloats("##value", values, (int)count);
    ImGui::PopID();

    if (changed)
        WriteFloats(value, index, values, count);
    return changed;
}

static bool EditElementSlider(const char* label, JSONValue& value, size_t index, float minValue, float maxValue, const char* description = nullptr)
{
    float number = ReadFloat(value, index);

    ImGui::PushID(label);
    NextProperty(label, description);
    bool changed = ImGui::SliderFloat("##value", &number, minValue, maxValue, "%.3f", ImGuiSliderFlags_AlwaysClamp);
    ImGui::PopID();

    if (changed)
        value[index] = number;
    return changed;
}

/// The number is kept within the range, and can also be unlimited, which is represented by the maximum float value with the same sign as the default value.
static bool EditElementLimit(const char* label, JSONValue& value, size_t index, float minValue, float maxValue, float defaultValue, const char* description = nullptr)
{
    float number = ReadFloat(value, index);
    bool limited = fabsf(number) < M_MAX_FLOAT * 0.5f;

    ImGui::PushID(label);
    NextProperty(label, description);
    bool changed = ImGui::Checkbox("##limited", &limited);
    if (changed)
        number = limited ? defaultValue : (defaultValue < 0.0f ? -M_MAX_FLOAT : M_MAX_FLOAT);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1.0f);
    if (!limited)
    {
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("Unlimited");
    }
    else if (EditFloats("##value", &number, 1))
    {
        number = Clamp(number, minValue, maxValue);
        changed = true;
    }
    ImGui::PopID();

    if (changed)
        value[index] = number;
    return changed;
}

static bool EditElementBool(const char* label, JSONValue& value, size_t index, const char* description = nullptr)
{
    bool flag = value[index].GetBool();

    ImGui::PushID(label);
    NextProperty(label, description);
    bool changed = ImGui::Checkbox("##value", &flag);
    ImGui::PopID();

    if (changed)
        value[index] = flag;
    return changed;
}

static bool EditElementEnum(const char* label, JSONValue& value, size_t index, const char* const* names)
{
    int number = (int)value[index].GetNumber();

    ImGui::PushID(label);
    NextProperty(label);
    bool changed = EditEnum("##value", number, names);
    ImGui::PopID();

    if (changed)
        value[index] = number;
    return changed;
}

/// Draw a button for removing a list item on the right side of the current line. Return true if pressed.
static bool DrawRemoveButton()
{
    float size = ImGui::GetFrameHeight();
    ImGui::SameLine(0.0f, Max(ImGui::GetStyle().ItemInnerSpacing.x, 1.0f));
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + Max(ImGui::GetContentRegionAvail().x - size, 0.0f));
    bool remove = ImGui::Button("x", ImVec2(size, 0.0f));
    ImGui::SetItemTooltip("Remove");
    return remove;
}

/// Return the width that leaves space for the remove button.
static float ItemWidth()
{
    return Max(ImGui::GetContentRegionAvail().x - ImGui::GetFrameHeight() - ImGui::GetStyle().ItemInnerSpacing.x, 1.0f);
}

/// Draw the heading of a numbered list item. Return true if it should be removed.
static bool DrawItemHeading(const char* name, size_t index)
{
    ImGui::AlignTextToFramePadding();
    ImGui::Text("%s %d", name, (int)index + 1);
    return DrawRemoveButton();
}

static bool DrawAddButton(const char* label)
{
    return ImGui::Button(label, ImVec2(-1.0f, 0.0f));
}

static void DrawShape(Inspector& inspector, Serializable* target, Attribute* attr)
{
    JSONValue value = GetValue(target, attr);
    if (value.Size() < SHAPEIDX_POSITION)
        return;

    // The offset is stored only if it has been set
    if (value.Size() < SHAPEIDX_COUNT)
    {
        value.Resize(SHAPEIDX_COUNT);
        WriteVector3(value, SHAPEIDX_POSITION, Vector3::ZERO);
        WriteFloats(value, SHAPEIDX_ROTATION, &Quaternion::IDENTITY.w, 4);
    }

    if (!BeginProperties("Shape"))
        return;

    bool changed = false;

    if (EditElementEnum("Type", value, SHAPEIDX_TYPE, shapeNames))
    {
        // Give a visible default size
        if (ReadVector3(value, SHAPEIDX_SIZE) == Vector3::ZERO)
            WriteVector3(value, SHAPEIDX_SIZE, Vector3::ONE);
        changed = true;
    }

    int type = (int)value[SHAPEIDX_TYPE].GetNumber();
    if (type != SHAPE_NONE)
    {
        if (EditElementFloats("Size", value, SHAPEIDX_SIZE, 3))
        {
            Vector3 size = ReadVector3(value, SHAPEIDX_SIZE);
            WriteVector3(value, SHAPEIDX_SIZE, Vector3(Max(size.x, 0.01f), Max(size.y, 0.01f), Max(size.z, 0.01f)));
            changed = true;
        }

        if (type == SHAPE_CONVEX || type == SHAPE_TRIANGLEMESH)
        {
            NextProperty("Model");
            inspector.EditResource("##model", target, TYPEID_MODEL, ResourceRef(value[SHAPEIDX_MODEL].GetString()).name, [&inspector, target, attr](const std::string& newName)
            {
                JSONValue newValue = GetValue(target, attr);
                newValue[SHAPEIDX_MODEL] = ResourceRef(TYPEID_MODEL, newName).ToString();
                inspector.Document().SetAttribute(target, attr, &newValue);
            });

            int lod = (int)value[SHAPEIDX_LOD].GetNumber();
            NextProperty("Model LOD");
            if (ImGui::InputInt("##lod", &lod))
            {
                value[SHAPEIDX_LOD] = Max(lod, 0);
                changed = true;
            }
        }

        changed |= EditElementFloats("Offset", value, SHAPEIDX_POSITION, 3);

        Quaternion rotation;
        ReadFloats(value, SHAPEIDX_ROTATION, &rotation.w, 4);
        NextProperty("Offset rotation");
        if (EditRotation("##rotation", rotation))
        {
            WriteFloats(value, SHAPEIDX_ROTATION, &rotation.w, 4);
            changed = true;
        }
    }

    EndProperties();

    if (changed)
        inspector.Document().SetAttribute(target, attr, &value);
}

static void DrawAxisMask(Inspector& inspector, Serializable* target, Attribute* attr)
{
    static const char* rowNames[] = { "Move", "Rotate" };
    static const char* axisNames[] = { "X", "Y", "Z" };

    uint8_t value;
    attr->ToValue(target, &value);
    uint8_t oldValue = value;

    for (int i = 0; i < 2; ++i)
    {
        ImGui::PushID(i);
        for (int j = 0; j < 3; ++j)
        {
            int bit = AXIS_TRANSLATION_X << (i * 3 + j);
            bool enabled = (value & bit) != 0;
            if (ImGui::Checkbox(axisNames[j], &enabled))
                value = (uint8_t)(enabled ? value | bit : value & ~bit);
            ImGui::SameLine();
        }
        ImGui::TextDisabled("%s", rowNames[i]);
        ImGui::PopID();
    }

    if (value != oldValue)
        inspector.Document().SetAttribute(target, attr, &value);
}

/// Calculate the rest of the constraint from its position and axis in relation to the body, so that the current pose becomes the rest pose.
static void UpdateConstraintFrames(JSONValue& value, RigidBody* body)
{
    Vector3 axis = ReadVector3(value, CONSTRAINTIDX_AXIS1);
    axis = axis.Length() > M_EPSILON ? axis.Normalized() : Vector3::UP;
    // Choose the world axis least aligned with the constraint axis to get a perpendicular direction
    Vector3 a = axis.Abs();
    Vector3 leastAligned = a.x <= a.y && a.x <= a.z ? Vector3::RIGHT : (a.y <= a.z ? Vector3::UP : Vector3::FORWARD);
    Vector3 normal = axis.CrossProduct(leastAligned).Normalized();

    // Constraint positions do not include the scale
    Vector3 bodyPosition, bodyScale;
    Quaternion bodyRotation;
    body->GetNode()->WorldTransform().Decompose(bodyPosition, bodyRotation, bodyScale);
    Vector3 otherAnchor = bodyPosition + bodyRotation * ReadVector3(value, CONSTRAINTIDX_POSITION1);
    Quaternion toOther = bodyRotation;

    uint32_t otherId = (uint32_t)value[CONSTRAINTIDX_OTHER].GetNumber();
    Node* otherNode = otherId ? body->GetNode()->GetScene()->GetNode(otherId) : nullptr;
    if (otherNode)
    {
        Vector3 otherPosition, otherScale;
        Quaternion otherRotation;
        otherNode->WorldTransform().Decompose(otherPosition, otherRotation, otherScale);
        otherAnchor = otherRotation.Inverse() * (otherAnchor - otherPosition);
        toOther = otherRotation.Inverse() * bodyRotation;
    }

    WriteVector3(value, CONSTRAINTIDX_AXIS1, axis);
    WriteVector3(value, CONSTRAINTIDX_NORMAL1, normal);
    WriteVector3(value, CONSTRAINTIDX_POSITION2, otherAnchor);
    WriteVector3(value, CONSTRAINTIDX_AXIS2, toOther * axis);
    WriteVector3(value, CONSTRAINTIDX_NORMAL2, toOther * normal);
}

static void SetDefaultConstraintLimits(JSONValue& value)
{
    // Same defaults as in the RigidBody constraint creation functions
    float limit = 180.0f;
    int type = (int)value[CONSTRAINTIDX_TYPE].GetNumber();
    if (type == CONSTRAINT_SLIDER)
        limit = M_MAX_FLOAT;
    else if (type == CONSTRAINT_SWINGTWIST)
        limit = 30.0f;

    value[CONSTRAINTIDX_MINLIMIT] = -limit;
    value[CONSTRAINTIDX_MAXLIMIT] = limit;
}

/// Draw properties of one constraint. Return true if changed.
static bool DrawConstraint(Scene* scene, RigidBody* body, JSONValue& value)
{
    if (!BeginProperties("Constraint"))
        return false;

    bool changed = false;
    bool updateFrames = false;

    if (EditElementEnum("Type", value, CONSTRAINTIDX_TYPE, constraintNames))
    {
        SetDefaultConstraintLimits(value);
        changed = true;
    }

    int type = (int)value[CONSTRAINTIDX_TYPE].GetNumber();

    uint32_t otherId = (uint32_t)value[CONSTRAINTIDX_OTHER].GetNumber();
    NextProperty("Other body", "Node whose rigid body to constrain to");
    if (EditNode("##other", scene, otherId, TYPEID_RIGIDBODY, "World") && otherId != body->GetNode()->Id())
    {
        value[CONSTRAINTIDX_OTHER] = otherId;
        updateFrames = true;
    }

    updateFrames |= EditElementFloats("Position", value, CONSTRAINTIDX_POSITION1, 3, "Position of the joint in relation to this body");
    if (type != CONSTRAINT_POINT)
        updateFrames |= EditElementFloats("Axis", value, CONSTRAINTIDX_AXIS1, 3, "Hinge, slide or twist axis in relation to this body");

    if (type == CONSTRAINT_HINGE || type == CONSTRAINT_SWINGTWIST)
    {
        changed |= EditElementSlider("Min angle", value, CONSTRAINTIDX_MINLIMIT, -180.0f, 0.0f);
        changed |= EditElementSlider("Max angle", value, CONSTRAINTIDX_MAXLIMIT, 0.0f, 180.0f);
    }
    else if (type == CONSTRAINT_SLIDER)
    {
        changed |= EditElementLimit("Min distance", value, CONSTRAINTIDX_MINLIMIT, -M_MAX_FLOAT, 0.0f, -1.0f);
        changed |= EditElementLimit("Max distance", value, CONSTRAINTIDX_MAXLIMIT, 0.0f, M_MAX_FLOAT, 1.0f);
    }

    if (type == CONSTRAINT_CONE || type == CONSTRAINT_SWINGTWIST)
        changed |= EditElementSlider("Cone angle", value, CONSTRAINTIDX_CONEANGLE, 0.0f, 180.0f);

    if (type == CONSTRAINT_HINGE || type == CONSTRAINT_SLIDER || type == CONSTRAINT_SWINGTWIST)
    {
        if (EditElementFloats("Friction", value, CONSTRAINTIDX_FRICTION, 1, "Maximum friction torque or force when the motor is off"))
        {
            value[CONSTRAINTIDX_FRICTION] = Max(ReadFloat(value, CONSTRAINTIDX_FRICTION), 0.0f);
            changed = true;
        }
    }

    if (type == CONSTRAINT_HINGE || type == CONSTRAINT_SLIDER)
    {
        changed |= EditElementEnum("Motor", value, CONSTRAINTIDX_MOTORMODE, motorNames);
        if ((int)value[CONSTRAINTIDX_MOTORMODE].GetNumber() != MOTOR_OFF)
        {
            changed |= EditElementFloats("Motor target", value, CONSTRAINTIDX_MOTORTARGET, 1, "Velocity or position to reach, in degrees for a hinge and meters for a slider");
            changed |= EditElementLimit("Motor max force", value, CONSTRAINTIDX_MOTORFORCE, 0.0f, M_MAX_FLOAT, 1000.0f);
        }
    }

    changed |= EditElementBool("Collide", value, CONSTRAINTIDX_COLLIDE, "Whether the constrained bodies collide with each other");

    EndProperties();

    updateFrames |= ImGui::Button("Use current pose", ImVec2(-1.0f, 0.0f));
    ImGui::SetItemTooltip("Make the current pose of the bodies the rest pose. Use after moving or rotating either of them");

    if (updateFrames)
        UpdateConstraintFrames(value, body);

    return changed || updateFrames;
}

static void DrawConstraints(Inspector& inspector, Serializable* target, Attribute* attr)
{
    RigidBody* body = static_cast<RigidBody*>(target);
    JSONValue value = GetValue(target, attr);
    size_t removeIndex = value.Size();
    bool changed = false;

    for (size_t i = 0; i < value.Size(); ++i)
    {
        if (value[i].Size() < CONSTRAINTIDX_COUNT)
            continue;

        ImGui::PushID((int)i);
        if (DrawItemHeading("Constraint", i))
            removeIndex = i;
        changed |= DrawConstraint(inspector.Document().GetScene(), body, value[i]);
        ImGui::PopID();
    }

    if (removeIndex < value.Size())
    {
        value.Erase(removeIndex);
        changed = true;
    }

    if (DrawAddButton("Add constraint"))
    {
        JSONValue constraint;
        for (size_t i = 0; i < CONSTRAINTIDX_COUNT; ++i)
            constraint.Push(0.0f);
        constraint[CONSTRAINTIDX_CONEANGLE] = 45.0f;
        constraint[CONSTRAINTIDX_MOTORFORCE] = M_MAX_FLOAT;
        constraint[CONSTRAINTIDX_COLLIDE] = false;
        SetDefaultConstraintLimits(constraint);
        UpdateConstraintFrames(constraint, body);
        value.Push(constraint);
        changed = true;
    }

    if (changed)
        inspector.Document().SetReference(body, attr, &value);
}

static void DrawAnimationStates(Inspector& inspector, Serializable* target, Attribute* attr)
{
    AnimatedModel* model = static_cast<AnimatedModel*>(target);
    SceneDocument& document = inspector.Document();

    if (!model->GetModel() || model->GetModel()->SkinData().empty())
    {
        ImGui::TextDisabled("The model has no bones");
        return;
    }

    JSONValue value = GetValue(target, attr);
    size_t removeIndex = value.Size();
    bool changed = false;

    for (size_t i = 0; i < value.Size(); ++i)
    {
        JSONValue& state = value[i];
        if (state.Size() < ANIMATIONIDX_COUNT)
            continue;

        ImGui::PushID((int)i);
        if (DrawItemHeading("Animation", i))
            removeIndex = i;

        if (BeginProperties("Animation"))
        {
            Animation* animation = Cache::Get<Animation>(state[ANIMATIONIDX_NAME].GetString());

            NextProperty("Resource");
            inspector.EditResource("##resource", target, TYPEID_ANIMATION, state[ANIMATIONIDX_NAME].GetString(), [&document, target, attr, i](const std::string& newName)
            {
                // The states may have changed while choosing the resource. A state needs an existing animation
                JSONValue newValue = GetValue(target, attr);
                if (i < newValue.Size() && Cache::Load<Animation>(newName))
                {
                    newValue[i][ANIMATIONIDX_NAME] = newName;
                    document.SetAttribute(target, attr, &newValue);
                }
            });

            std::string startNode = state[ANIMATIONIDX_STARTNODE].GetString();
            NextProperty("Start bone", "Only this bone and its children are animated");
            if (EditString("##startNode", startNode) && (startNode.empty() || model->GetNode()->FindChild(startNode)))
            {
                state[ANIMATIONIDX_STARTNODE] = startNode;
                changed = true;
            }

            changed |= EditElementSlider("Weight", state, ANIMATIONIDX_WEIGHT, 0.0f, 1.0f);
            changed |= EditElementSlider("Time", state, ANIMATIONIDX_TIME, 0.0f, animation ? Max(animation->Length(), 0.001f) : 0.001f);
            changed |= EditElementFloats("Speed", state, ANIMATIONIDX_SPEED, 1);
            changed |= EditElementBool("Looped", state, ANIMATIONIDX_LOOPED);
            EndProperties();
        }
        ImGui::PopID();
    }

    if (removeIndex < value.Size())
    {
        value.Erase(removeIndex);
        changed = true;
    }

    if (changed)
        document.SetAttribute(target, attr, &value);

    // An animation state can not exist without an animation, so choose it first
    if (BeginProperties("Add"))
    {
        NextProperty("Add");
        inspector.EditResource("##add", target, TYPEID_ANIMATION, std::string(), [&document, target, attr](const std::string& newName)
        {
            if (!Cache::Load<Animation>(newName))
                return;

            JSONValue state;
            state.Push(newName);
            state.Push("");
            state.Push(true);
            state.Push(1.0f);
            state.Push(0.0f);
            state.Push(1.0f);
            JSONValue newValue = GetValue(target, attr);
            newValue.Push(state);
            document.SetAttribute(target, attr, &newValue);
        });
        EndProperties();
    }
}

static ImU32 GradientColor(const Color& color)
{
    return ImGui::ColorConvertFloat4ToU32(ImVec4(Clamp(color.r, 0.0f, 1.0f), Clamp(color.g, 0.0f, 1.0f), Clamp(color.b, 0.0f, 1.0f), 1.0f));
}

/// Draw the color at each time of the particle's life.
static void DrawGradient(const std::vector<ColorKey>& keys)
{
    ImVec2 position = ImGui::GetCursorScreenPos();
    float width = Max(ImGui::GetContentRegionAvail().x, 1.0f);
    ImGui::Dummy(ImVec2(width, GRADIENT_HEIGHT));

    // The first and last colors continue to the ends
    float startX = 0.0f;
    ImU32 startColor = GradientColor(keys.front().color);

    for (size_t i = 0; i <= keys.size(); ++i)
    {
        float endX = i < keys.size() ? Clamp(keys[i].time, 0.0f, 1.0f) * width : width;
        ImU32 endColor = GradientColor(i < keys.size() ? keys[i].color : keys.back().color);
        if (endX > startX)
        {
            ImGui::GetWindowDrawList()->AddRectFilledMultiColor(ImVec2(position.x + startX, position.y), ImVec2(position.x + endX, position.y + GRADIENT_HEIGHT), startColor, endColor,
                endColor, startColor);
        }
        startX = endX;
        startColor = endColor;
    }
}

static void DrawColorKeys(Inspector& inspector, Serializable* target, Attribute* attr)
{
    JSONValue value = GetValue(target, attr);
    size_t removeIndex = value.Size();
    bool changed = false;

    std::vector<ColorKey> keys;
    for (size_t i = 0; i < value.Size(); ++i)
        keys.push_back(ColorKey(ReadFloat(value[i], COLORKEYIDX_TIME), Color(value[i][COLORKEYIDX_COLOR].GetString())));

    if (!keys.empty())
        DrawGradient(keys);

    for (size_t i = 0; i < keys.size(); ++i)
    {
        // Do not allow passing the other keys, as their order would change during editing
        float minTime = i > 0 ? keys[i - 1].time : 0.0f;
        float maxTime = i + 1 < keys.size() ? keys[i + 1].time : Max(keys[i].time, 1.0f);
        float width = ItemWidth();

        ImGui::PushID((int)i);
        ImGui::SetNextItemWidth(width * 0.2f);
        if (ImGui::DragFloat("##time", &keys[i].time, 0.005f))
        {
            keys[i].time = Clamp(keys[i].time, minTime, maxTime);
            value[i][COLORKEYIDX_TIME] = keys[i].time;
            changed = true;
        }
        ImGui::SetItemTooltip("Time, where 1 is the end of the particle's life");
        ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
        ImGui::SetNextItemWidth(width * 0.8f - ImGui::GetStyle().ItemInnerSpacing.x);
        if (ImGui::ColorEdit4("##color", &keys[i].color.r, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR))
        {
            value[i][COLORKEYIDX_COLOR] = keys[i].color.ToString();
            changed = true;
        }
        if (DrawRemoveButton())
            removeIndex = i;
        ImGui::PopID();
    }

    if (removeIndex < value.Size())
    {
        value.Erase(removeIndex);
        changed = true;
    }

    if (DrawAddButton("Add color"))
    {
        JSONValue key;
        key.Push(keys.empty() ? 0.0f : Max(keys.back().time, 1.0f));
        key.Push((keys.empty() ? Color::WHITE : keys.back().color).ToString());
        value.Push(key);
        changed = true;
    }

    if (changed)
        inspector.Document().SetAttribute(target, attr, &value);
}

static void DrawUVs(Inspector& inspector, Serializable* target, Attribute* attr)
{
    // Columns and rows for dividing the texture evenly
    static int grid[2] = { 4, 4 };

    JSONValue value = GetValue(target, attr);
    size_t removeIndex = value.Size();
    bool changed = false;

    for (size_t i = 0; i < value.Size(); ++i)
    {
        Vector4 uv(value[i].GetString());

        ImGui::PushID((int)i);
        ImGui::SetNextItemWidth(ItemWidth());
        if (EditFloats("##uv", &uv.x, 4))
        {
            value[i] = uv.ToString();
            changed = true;
        }
        ImGui::SetItemTooltip("Left, top, right, bottom");
        if (DrawRemoveButton())
            removeIndex = i;
        ImGui::PopID();
    }

    if (removeIndex < value.Size())
    {
        value.Erase(removeIndex);
        changed = true;
    }

    if (DrawAddButton("Add frame"))
    {
        value.Push(Vector4(0.0f, 0.0f, 1.0f, 1.0f).ToString());
        changed = true;
    }

    float buttonWidth = ImGui::CalcTextSize("Use grid").x + 2.0f * ImGui::GetStyle().FramePadding.x;
    ImGui::SetNextItemWidth(Max(ImGui::GetContentRegionAvail().x - buttonWidth - ImGui::GetStyle().ItemInnerSpacing.x, 1.0f));
    ImGui::DragInt2("##grid", grid, 0.1f, 1, 32, "%d", ImGuiSliderFlags_AlwaysClamp);
    ImGui::SetItemTooltip("Columns and rows in the texture");
    ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
    if (ImGui::Button("Use grid", ImVec2(buttonWidth, 0.0f)))
    {
        value.SetEmptyArray();
        for (int y = 0; y < grid[1]; ++y)
        {
            for (int x = 0; x < grid[0]; ++x)
                value.Push(Vector4((float)x / grid[0], (float)y / grid[1], (float)(x + 1) / grid[0], (float)(y + 1) / grid[1]).ToString());
        }
        changed = true;
    }
    ImGui::SetItemTooltip("Replace all frames by dividing the texture evenly");

    if (changed)
        inspector.Document().SetAttribute(target, attr, &value);
}

static void DrawBillboards(Inspector& inspector, Serializable* target, Attribute* attr)
{
    if (static_cast<BillboardSet*>(target)->BillboardsTemporary())
    {
        ImGui::TextDisabled("Created at runtime");
        return;
    }

    JSONValue value = GetValue(target, attr);
    size_t removeIndex = value.Size();
    bool changed = false;

    for (size_t i = 0; i < value.Size() && i < MAX_SHOWN_BILLBOARDS; ++i)
    {
        JSONValue& billboard = value[i];
        if (billboard.Size() < BILLBOARDIDX_COUNT)
            continue;

        ImGui::PushID((int)i);
        if (DrawItemHeading("Billboard", i))
            removeIndex = i;

        if (BeginProperties("Billboard"))
        {
            changed |= EditElementFloats("Position", billboard, BILLBOARDIDX_POSITION, 3);
            changed |= EditElementFloats("Size", billboard, BILLBOARDIDX_SIZE, 2);
            changed |= EditElementFloats("UV", billboard, BILLBOARDIDX_UV, 4, "Left, top, right, bottom");

            Color color;
            ReadFloats(billboard, BILLBOARDIDX_COLOR, &color.r, 4);
            NextProperty("Color");
            if (ImGui::ColorEdit4("##color", &color.r, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR))
            {
                WriteFloats(billboard, BILLBOARDIDX_COLOR, &color.r, 4);
                changed = true;
            }

            changed |= EditElementFloats("Rotation", billboard, BILLBOARDIDX_ROTATION, 1);
            changed |= EditElementBool("Enabled", billboard, BILLBOARDIDX_ENABLED);
            EndProperties();
        }
        ImGui::PopID();
    }

    if (value.Size() > MAX_SHOWN_BILLBOARDS)
        ImGui::TextDisabled("%d more", (int)(value.Size() - MAX_SHOWN_BILLBOARDS));

    if (removeIndex < value.Size())
    {
        value.Erase(removeIndex);
        changed = true;
    }

    if (DrawAddButton("Add billboard"))
    {
        Billboard defaults;
        JSONValue billboard;
        for (size_t i = 0; i < BILLBOARDIDX_COUNT; ++i)
            billboard.Push(0.0f);
        WriteVector3(billboard, BILLBOARDIDX_POSITION, defaults.position);
        WriteFloats(billboard, BILLBOARDIDX_SIZE, &defaults.size.x, 2);
        WriteFloats(billboard, BILLBOARDIDX_UV, &defaults.uv.x, 4);
        WriteFloats(billboard, BILLBOARDIDX_COLOR, &defaults.color.r, 4);
        billboard[BILLBOARDIDX_ENABLED] = true;
        value.Push(billboard);
        changed = true;
    }

    if (changed)
        inspector.Document().SetAttribute(target, attr, &value);
}

static void RegisterEditor(Inspector& inspector, uint32_t typeId, const char* name, DrawFunction function, bool section)
{
    inspector.SetAttributeEditor(typeId, name, [&inspector, function](Serializable* target, Attribute* attr) { function(inspector, target, attr); }, section);
}

void RegisterAttributeEditors(Inspector& inspector)
{
    RegisterEditor(inspector, TYPEID_RIGIDBODY, "shape", DrawShape, true);
    RegisterEditor(inspector, TYPEID_RIGIDBODY, "axisMask", DrawAxisMask, false);
    RegisterEditor(inspector, TYPEID_RIGIDBODY, "constraints", DrawConstraints, true);
    RegisterEditor(inspector, TYPEID_ANIMATEDMODEL, "animationStates", DrawAnimationStates, true);
    RegisterEditor(inspector, TYPEID_PARTICLEEMITTER, "colorKeys", DrawColorKeys, true);
    RegisterEditor(inspector, TYPEID_PARTICLEEMITTER, "uvs", DrawUVs, true);
    RegisterEditor(inspector, TYPEID_BILLBOARDSET, "billboards", DrawBillboards, true);

    inspector.SetFlagNames(TYPEID_RIGIDBODY, "collisionLayer", {});
    inspector.SetFlagNames(TYPEID_RIGIDBODY, "collisionMask", {});
    inspector.SetFlagNames(TYPEID_DRAWABLE, "viewLayer", {});
}
