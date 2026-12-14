// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Attribute.h"
#include "../Base/Object.h"

#include <map>

class Serializable;

/// Map from object ids stored in serialized data to the objects created on load, for resolving object references.
typedef std::map<uint32_t, Serializable*> ObjectResolver;

/// Wrapper for an object id for serialization.
struct ObjectRef
{
    ObjectRef() :
        id(0)
    {
    }

    ObjectRef(uint32_t id_) :
        id(id_)
    {
    }

    bool operator == (const ObjectRef& rhs) const { return id == rhs.id; }
    bool operator != (const ObjectRef& rhs) const { return !(*this == rhs); }

    uint32_t id;
};

/// Base class for scene objects that can load/save themselves via attributes.
class Serializable : public Object
{
public:
    /// Load attributes from the binary format. The resolver collects loaded object ids for resolving references afterward.
    virtual void Load(Stream& source, ObjectResolver& resolver);
    /// Save attributes in the binary format.
    virtual void Save(Stream& dest);
    /// Load attributes from JSON. The resolver collects loaded object ids for resolving references afterward.
    virtual void LoadJSON(const JSONValue& source, ObjectResolver& resolver);
    /// Save attributes as JSON. Attributes with default values are omitted.
    virtual void SaveJSON(JSONValue& dest);

    /// Set attribute value from untyped memory, which must hold a value of the attribute's type.
    void SetAttributeValue(Attribute* attr, const void* source);
    /// Get attribute value to untyped memory, which must be able to hold a value of the attribute's type.
    void AttributeValue(Attribute* attr, void* dest);

    /// Set attribute value. Return false if the attribute's type does not match.
    template <class T> bool SetAttributeValue(Attribute* attr, const T& source)
    {
        AttributeImpl<T>* typedAttr = dynamic_cast<AttributeImpl<T>*>(attr);
        if (typedAttr)
        {
            typedAttr->SetValue(this, source);
            return true;
        }
        else
            return false;
    }
    
    /// Get attribute value. Return false if the attribute's type does not match.
    template <class T> bool AttributeValue(Attribute* attr, T& dest)
    {
        AttributeImpl<T>* typedAttr = dynamic_cast<AttributeImpl<T>*>(attr);
        if (typedAttr)
        {
            typedAttr->Value(this, dest);
            return true;
        }
        else
            return false;
    }
    
    /// Return attribute value, or a default-constructed value if the attribute's type does not match.
    template <class T> T AttributeValue(Attribute* attr)
    {
        AttributeImpl<T>* typedAttr = dynamic_cast<AttributeImpl<T>*>(attr);
        return typedAttr ? typedAttr->Value(this) : T();
    }
    
    /// Return the attribute descriptions of this object's type, or null if none registered.
    const std::vector<RefPtr<Attribute> >* Attributes() const;
    /// Return attribute description by name, or null if not found.
    Attribute* FindAttribute(const std::string& name) const;
    /// Return attribute description by name, or null if not found.
    Attribute* FindAttribute(const char* name) const;

    /// Return the attribute descriptions of a type, or null if none registered.
    static const std::vector<RefPtr<Attribute> >* Attributes(uint32_t typeId);
    /// Return attribute description of a type by name, or null if not found.
    static Attribute* FindAttribute(uint32_t typeId, const std::string& name);

    /// Register an attribute for a type. An existing attribute with the same name is replaced.
    static void RegisterAttribute(uint32_t typeId, Attribute* attr);
    /// Copy all attributes registered for a base type. Call in the subclass's Register() before registering its own attributes. Automatically register the type to be derived from base.
    static void CopyBaseAttributes(uint32_t typeId, uint32_t baseTypeId);
    /// Copy one attribute registered for a base type. Automatically register the type to be derived from base.
    static void CopyBaseAttribute(uint32_t typeId, uint32_t baseTypeId, const std::string& name);
    /// Skip an object's attributes in the binary format, for example when the object type is unknown.
    static void Skip(Stream& source);

    // The register functions below return the attribute description, so that editor metadata can be set, for example RegisterAttribute(...)->SetRange(0.0f, 1.0f). It is shared with subclasses that copy the attribute.

    /// Register an attribute with get and set functions that pass by value. Enum names is an optional null-terminated list of names for integer values; it is stored in the attribute description but not used by serialization.
    template <class T, class U> static Attribute* RegisterAttribute(const char* name, U (T::*getFunction)() const, void (T::*setFunction)(U), const U& defaultValue = U(), const char** enumNames = 0)
    {
        Attribute* attr = new AttributeImpl<U>(name, new AttributeAccessorImpl<T, U>(getFunction, setFunction), defaultValue, enumNames);
        RegisterAttribute(T::TypeIdStatic(), attr);
        return attr;
    }
    
    /// Register an attribute with get and set functions that pass by const reference.
    template <class T, class U> static Attribute* RegisterRefAttribute(const char* name, const U& (T::*getFunction)() const, void (T::*setFunction)(const U&), const U& defaultValue = U(), const char** enumNames = 0)
    {
        Attribute* attr = new AttributeImpl<U>(name, new RefAttributeAccessorImpl<T, U>(getFunction, setFunction), defaultValue, enumNames);
        RegisterAttribute(T::TypeIdStatic(), attr);
        return attr;
    }

    /// Register an attribute with a get function that returns by value and a set function that takes a const reference.
    template <class T, class U> static Attribute* RegisterMixedRefAttribute(const char* name, U (T::*getFunction)() const, void (T::*setFunction)(const U&), const U& defaultValue = U(), const char** enumNames = 0)
    {
        Attribute* attr = new AttributeImpl<U>(name, new MixedRefAttributeAccessorImpl<T, U>(getFunction, setFunction), defaultValue, enumNames);
        RegisterAttribute(T::TypeIdStatic(), attr);
        return attr;
    }

    template <class T, class U> static void CopyBaseAttributes()
    {
        CopyBaseAttributes(T::TypeIdStatic(), U::TypeIdStatic());
    }

    template <class T, class U> static void CopyBaseAttribute(const std::string& name)
    {
        CopyBaseAttribute(T::TypeIdStatic(), U::TypeIdStatic(), name);
    }
};
