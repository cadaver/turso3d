// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "../Base/AutoPtr.h"
#include "../Base/RefPtr.h"
#include "../IO/Stream.h"

class JSONValue;
class Serializable;
class Stream;

enum AttributeType
{
    ATTR_BOOL = 0,
    ATTR_BYTE,
    ATTR_USHORT,
    ATTR_UINT,
    ATTR_INT,
    ATTR_INTVECTOR2,
    ATTR_INTVECTOR3,
    ATTR_INTRECT,
    ATTR_INTBOX,
    ATTR_FLOAT,
    ATTR_VECTOR2,
    ATTR_VECTOR3,
    ATTR_VECTOR4,
    ATTR_QUATERNION,
    ATTR_COLOR,
    ATTR_BOUNDINGBOX,
    ATTR_MATRIX3,
    ATTR_MATRIX3X4,
    ATTR_MATRIX4,
    ATTR_STRING,
    ATTR_OBJECTREF,
    ATTR_RESOURCEREF,
    ATTR_RESOURCEREFLIST,
    ATTR_JSONVALUE,
    MAX_ATTR_TYPES
};

/// Helper for attribute get and set access from within a serializable object.
class AttributeAccessor
{
public:
    virtual ~AttributeAccessor();
    
    virtual void Get(const Serializable* instance, void* dest) = 0;
    virtual void Set(Serializable* instance, const void* source) = 0;
};

/// Description of an attribute with get and set accessors for serialization.
class Attribute : public RefCounted
{
public:
    Attribute(const char* name, AttributeAccessor* accessor, const char** enumNames = 0);
    
    virtual void FromBinary(Serializable* instance, Stream& source) = 0;
    virtual void ToBinary(Serializable* instance, Stream& dest) = 0;
    virtual void FromJSON(Serializable* instance, const JSONValue& source) = 0;
    virtual void ToJSON(Serializable* instance, JSONValue& dest) = 0;
    virtual AttributeType Type() const = 0;
    /// Return whether the instance's value equals the registered default value.
    virtual bool IsDefault(Serializable* instance) = 0;

    /// Set value from untyped memory, which must hold a value of the attribute's type.
    void FromValue(Serializable* instance, const void* source);
    /// Get value to untyped memory, which must be able to hold a value of the attribute's type.
    void ToValue(Serializable* instance, void* dest);

    /// Set the sensible value range for editing numeric attributes. Not enforced when setting values.
    Attribute* SetRange(float min, float max) { minValue = min; maxValue = max; return this; }
    /// Set description to show in an editor. The string is not copied, and is intended to be a literal.
    Attribute* SetDescription(const char* desc) { description = desc; return this; }
    /// Set whether to hide from an editor, for example when the attribute is internal runtime state. Does not affect serialization.
    Attribute* SetHidden(bool enable) { hidden = enable; return this; }

    bool HasRange() const { return maxValue > minValue; }
    float MinValue() const { return minValue; }
    float MaxValue() const { return maxValue; }
    /// Return the optional description, or null.
    const char* Description() const { return description; }
    bool IsHidden() const { return hidden; }
    const std::string& Name() const { return name; }
    /// Return the optional null-terminated list of enum value names, or null.
    const char** EnumNames() const { return enumNames; }
    const std::string& TypeName() const;
    /// Return size of the value type in bytes.
    size_t ByteSize() const;

    /// Skip a value of a type in the binary format.
    static void Skip(AttributeType type, Stream& source);
    /// Convert a value of a type from untyped memory to JSON.
    static void ToJSON(AttributeType type, JSONValue& dest, const void* source);
    /// Convert a value of a type from JSON to untyped memory.
    static void FromJSON(AttributeType type, void* dest, const JSONValue& source);
    /// Return attribute type from its name, or MAX_ATTR_TYPES if not found.
    static AttributeType TypeFromName(const std::string& name);
    /// Return attribute type from its name, or MAX_ATTR_TYPES if not found.
    static AttributeType TypeFromName(const char* name);
    
    static const std::string typeNames[];
    static const size_t byteSizes[];

protected:
    std::string name;
    AutoPtr<AttributeAccessor> accessor;
    const char** enumNames;
    const char* description;
    float minValue;
    float maxValue;
    bool hidden;

private:
    Attribute(const Attribute& rhs);
    Attribute& operator = (const Attribute& rhs);
};

/// Template attribute implementation.
template <class T> class AttributeImpl : public Attribute
{
public:
    AttributeImpl(const char* name, AttributeAccessor* accessor, const T& defaultValue_, const char** enumNames = 0) :
        Attribute(name, accessor, enumNames),
        defaultValue(defaultValue_)
    {
    }
    
    void FromBinary(Serializable* instance, Stream& source) override
    {
        T value = source.Read<T>();
        accessor->Set(instance, &value);
    }
    
    void ToBinary(Serializable* instance, Stream& dest) override
    {
        T value;
        accessor->Get(instance, &value);
        dest.Write<T>(value);
    }
    
    bool IsDefault(Serializable* instance) override { return Value(instance) == defaultValue; }
    
    void FromJSON(Serializable* instance, const JSONValue& source) override
    {
        T value;
        Attribute::FromJSON(Type(), &value, source);
        accessor->Set(instance, &value);
    }

    void ToJSON(Serializable* instance, JSONValue& dest) override
    {
        T value;
        accessor->Get(instance, &value);
        Attribute::ToJSON(Type(), dest, &value);
    }

    AttributeType Type() const override;
    
    void SetValue(Serializable* instance, const T& source) { accessor->Set(instance, &source); }
    void Value(Serializable* instance, T& dest) { accessor->Get(instance, &dest); }
    
    T Value(Serializable* instance)
    {
        T ret;
        accessor->Get(instance, &ret);
        return ret;
    }
    
    const T& DefaultValue() const { return defaultValue; }
    
private:
    T defaultValue;
};

/// Template implementation of attribute access to a serializable object.
template <class T, class U> class AttributeAccessorImpl : public AttributeAccessor
{
public:
    typedef U (T::*GetFunctionPtr)() const;
    typedef void (T::*SetFunctionPtr)(U);

    AttributeAccessorImpl(GetFunctionPtr getPtr, SetFunctionPtr setPtr) :
        get(getPtr),
        set(setPtr)
    {
        assert(get);
        assert(set);
    }

    void Get(const Serializable* instance, void* dest) override
    {
        assert(instance);

        U& value = *(reinterpret_cast<U*>(dest));
        const T* classInstance = static_cast<const T*>(instance);
        value = (classInstance->*get)();
    }

    void Set(Serializable* instance, const void* source) override
    {
        assert(instance);

        const U& value = *(reinterpret_cast<const U*>(source));
        T* classInstance = static_cast<T*>(instance);
        (classInstance->*set)(value);
    }

private:
    GetFunctionPtr get;
    SetFunctionPtr set;
};

/// Template implementation of attribute access to a serializable object using references in the get and set functions.
template <class T, class U> class RefAttributeAccessorImpl : public AttributeAccessor
{
public:
    typedef const U& (T::*GetFunctionPtr)() const;
    typedef void (T::*SetFunctionPtr)(const U&);

    RefAttributeAccessorImpl(GetFunctionPtr getPtr, SetFunctionPtr setPtr) :
        get(getPtr),
        set(setPtr)
    {
        assert(get);
        assert(set);
    }

    void Get(const Serializable* instance, void* dest) override
    {
        assert(instance);

        U& value = *(reinterpret_cast<U*>(dest));
        const T* classPtr = static_cast<const T*>(instance);
        value = (classPtr->*get)();
    }

    void Set(Serializable* instance, const void* source) override
    {
        assert(instance);

        const U& value = *(reinterpret_cast<const U*>(source));
        T* classPtr = static_cast<T*>(instance);
        (classPtr->*set)(value);
    }

private:
    GetFunctionPtr get;
    SetFunctionPtr set;
};

/// Template implementation of attribute access to a serializable object using reference in the set function only.
template <class T, class U> class MixedRefAttributeAccessorImpl : public AttributeAccessor
{
public:
    typedef U (T::*GetFunctionPtr)() const;
    typedef void (T::*SetFunctionPtr)(const U&);

    MixedRefAttributeAccessorImpl(GetFunctionPtr getPtr, SetFunctionPtr setPtr) :
        get(getPtr),
        set(setPtr)
    {
        assert(get);
        assert(set);
    }

    void Get(const Serializable* instance, void* dest) override
    {
        assert(instance);

        U& value = *(reinterpret_cast<U*>(dest));
        const T* classPtr = static_cast<const T*>(instance);
        value = (classPtr->*get)();
    }

    void Set(Serializable* instance, const void* source) override
    {
        assert(instance);

        const U& value = *(reinterpret_cast<const U*>(source));
        T* classPtr = static_cast<T*>(instance);
        (classPtr->*set)(value);
    }

private:
    GetFunctionPtr get;
    SetFunctionPtr set;
};

