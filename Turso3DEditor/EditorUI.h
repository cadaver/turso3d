// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include <cstdint>
#include <imgui.h>
#include <string>
#include <vector>

struct Quaternion;
class Scene;

// The edit functions return true when the value was changed. The label is also used as the ImGui id, and can be hidden by beginning it with ##

/// Begin drawing a list of properties with names on the left and values on the right. Return false if not visible, in which case EndProperties() should not be called.
bool BeginProperties(const char* id);
/// Begin the next property in the list. Draw the value after calling this. It will be as wide as possible.
void NextProperty(const char* name, const char* description = nullptr);
void EndProperties();

/// Draggable fields for up to 4 numbers. The dragging speed depends on the magnitude of the values.
bool EditFloats(const char* label, float* values, int count);
/// Rotation as Euler angles.
bool EditRotation(const char* label, Quaternion& value);
/// Combo box for choosing any combination of bits. Bits without a name are shown by their number.
bool EditFlags(const char* label, uint32_t& value, uint32_t numBits, const std::vector<std::string>& names);
/// Combo box for choosing a scene node by id, where 0 is none. A node can also be dragged to it from the hierarchy. If a component type is specified, only nodes that have the component can be chosen.
bool EditNode(const char* label, Scene* scene, uint32_t& nodeId, uint32_t componentTypeId = 0, const char* noneText = "None");
/// Text field that returns true, and stores the new value, only once editing has been finished.
bool EditString(const char* label, std::string& value, bool multiLine = false);
/// Combo box from a null-terminated list of names. Return true if changed.
bool EditEnum(const char* label, int& value, const char* const* names);
/// Make the last UI item draggable as a scene node.
void DragNode(uint32_t nodeId, const char* name);
/// Receive a dragged scene node on the last UI item. Return its id if was dropped, or 0 if not.
uint32_t AcceptNodeDrop();
/// Return true if the keyboard is free for shortcuts and the key combination was pressed.
bool ShortcutPressed(ImGuiKeyChord keyChord);
