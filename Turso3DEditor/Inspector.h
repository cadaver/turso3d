// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

class Attribute;
class ResourcePicker;
class SceneDocument;
class Serializable;

/// Panel for editing the attributes of the selected node and its components, or of the scene when nothing is selected. How they are drawn can be customized by object type and by attribute.
class Inspector
{
public:
    /// Function that draws the contents of an object.
    typedef std::function<void(Serializable* target)> ObjectEditor;
    /// Function that draws an attribute's value.
    typedef std::function<void(Serializable* target, Attribute* attr)> AttributeEditor;

    Inspector(SceneDocument& document, ResourcePicker& picker);

    /// Register the editors for the engine's own types. Call after the types have been registered.
    void Init();

    /// Set function for drawing objects of a type instead of listing the attributes. It can call DrawAttributes() to show also them. Does not apply to subclasses.
    void SetObjectEditor(uint32_t typeId, const ObjectEditor& editor);
    /// Set function for drawing an attribute's value, or restore the default if null. Applies also to subclasses that have copied the attribute. If section is true, it is drawn in the panel's full width under its own heading, instead of next to the attribute's name.
    void SetAttributeEditor(uint32_t typeId, const std::string& attrName, const AttributeEditor& editor, bool section = false);
    /// Show an integer attribute as a combination of bits, starting from the lowest. Bits without a name are shown by their number.
    void SetFlagNames(uint32_t typeId, const std::string& attrName, const std::vector<std::string>& names);
    /// Show a component's integer attribute as a reference to another node. If a component type is specified, only nodes that have the component can be chosen.
    void SetNodeReference(uint32_t typeId, const std::string& attrName, uint32_t componentTypeId = 0);

    /// Draw contents to the current window.
    void Draw();
    /// Draw all visible attributes of an object.
    void DrawAttributes(Serializable* target);
    /// Draw only the named attributes of an object, in the given order.
    void DrawAttributes(Serializable* target, const std::vector<std::string>& attrNames);
    /// Draw a resource name field. The function is called when a name is typed in, or a resource is dropped on the field or chosen from the picker. The last can happen later, but only if the target object is still shown.
    void EditResource(const char* label, Serializable* target, uint32_t typeId, const std::string& name, const std::function<void(const std::string&)>& setFunction);

    /// Return the document, through which the editor functions should make all modifications.
    SceneDocument& Document() const { return document; }

private:
    /// Customized attribute.
    struct CustomAttribute
    {
        AttributeEditor editor;
        bool section;
    };

    void DrawScene();
    void DrawNode();
    void DrawAddComponent();
    void DrawObject(Serializable* target);
    void DrawAttributes(Serializable* target, const std::vector<Attribute*>& attributes);
    void DrawAttribute(Serializable* target, Attribute* attr);
    /// Return whether an object still exists and is being shown.
    bool IsShown(const Serializable* target) const;

    SceneDocument& document;
    ResourcePicker& picker;
    std::map<uint32_t, ObjectEditor> objectEditors;
    /// Subclasses share the attribute descriptions, so use them as the key.
    std::map<const Attribute*, CustomAttribute> customAttributes;
    /// Attributes whose section is open. Stays the same when selecting another object.
    std::set<const Attribute*> openSections;
};
