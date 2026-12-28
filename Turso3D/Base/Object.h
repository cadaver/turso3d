// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Allocator.h"
#include "RefPtr.h"

#include <string>
#include <vector>

const uint32_t NO_TYPEID = 0x0;

// Resources
const uint32_t TYPEID_RESOURCE = 0x1;
const uint32_t TYPEID_IMAGE = 0x2;
const uint32_t TYPEID_JSONFILE = 0x3;
const uint32_t TYPEID_TEXTURE = 0x4;
const uint32_t TYPEID_SHADER = 0x5;
const uint32_t TYPEID_MODEL = 0x6;
const uint32_t TYPEID_MATERIAL = 0x7;
const uint32_t TYPEID_ANIMATION = 0x8;
const uint32_t TYPEID_GLTFFILE = 0x9;
const uint32_t TYPEID_AUDIOFILE = 0xa;

// Scene nodes and subsystems
const uint32_t TYPEID_NODE = 0x10;
const uint32_t TYPEID_SCENE = 0x11;
const uint32_t TYPEID_OCTREE = 0x12;
const uint32_t TYPEID_PHYSICSWORLD = 0x13;
const uint32_t TYPEID_LIGHTENVIRONMENT = 0x14;

// Block-allocated render objects
const uint32_t TYPEID_PASS = 0x15;
const uint32_t TYPEID_ANIMATIONSTATE = 0x16;

// Drawable components
const uint32_t TYPEID_DRAWABLE = 0x20;
const uint32_t TYPEID_STATICMODEL = 0x21;
const uint32_t TYPEID_ANIMATEDMODEL = 0x22;
const uint32_t TYPEID_LIGHT = 0x23;
const uint32_t TYPEID_BILLBOARDSET = 0x24;

// Physics components
const uint32_t TYPEID_PHYSICAL = 0x40;
const uint32_t TYPEID_RIGIDBODY = 0x40;

// Logic components
const uint32_t TYPEID_LOGIC = 0x60;
const uint32_t TYPEID_PARTICLEEMITTER = 0x61;
const uint32_t TYPEID_PLANARREFLECTION = 0x62;

// First free user logic component type
const uint32_t TYPEID_APP_LOGIC = 0x63;

/// Base class for objects which can be instantiated by type from fixed-size block allocators.
class Object
{
public:
    virtual ~Object() {}

    virtual uint32_t TypeId() const = 0;
    virtual const std::string& TypeName() const = 0;
    /// Free object instance. For a registered type, should always be used instead of delete.
    void Free();

    /// Register a type with an allocator. Takes ownership of the allocator. A null allocator registers an abstract type, which has a name but can not be allocated.
    static void RegisterType(uint32_t typeId, const std::string& name, AllocatorBase* allocator);
    /// Register type to be derived from another to be able to query for components by the base class.
    static void RegisterDerivedType(uint32_t typeId, uint32_t baseTypeId);
    /// Allocate by typeid. For a registered type, this or the type-specific Allocate() should always be used instead of new. Return null if type not registered or is abstract.
    static Object* Allocate(uint32_t typeId);
    static bool IsRegistered(uint32_t typeId);
    /// Return typeids of all registered types that can be allocated, in ascending order.
    static std::vector<uint32_t> RegisteredTypes();
    /// Return typeid by name, or NO_TYPEID if not registered.
    static uint32_t FindTypeId(const std::string& name);
    /// Return typeid by name, or NO_TYPEID if not registered.
    static uint32_t FindTypeId(const char* name);
    /// Return type name by typeid, or empty if not registered.
    static const std::string& FindTypeName(uint32_t typeId);
    /// Return whether a type has been registered to derive from the base type. Also returns true if the types are the same.
    static bool IsDerivedType(uint32_t typeId, uint32_t baseTypeId);

    /// Register a type with a default capacity allocator.
    template <class T> static void RegisterType()
    {
        RegisterType(T::TypeIdStatic(), T::TypeNameStatic(), new Allocator<T>());
    }

    /// Register a type with an allocator that has initial capacity of N objects.
    template <class T, size_t N> static void RegisterType()
    {
        RegisterType(T::TypeIdStatic(), T::TypeNameStatic(), new Allocator<T>(N));
    }
};

/// Base class for reference counted objects instantiated by type.
class RefCountedObject : public Object, public RefCounted
{
public:
    void ReleaseRef() override
    {
        assert(Refs() > 0);
        if (refs.fetch_sub(1) == 1)
            Free();
    }
};

/// Declare typeid, type name and a type-specific Allocate() function for an Object subclass.
#define OBJECT(typeId, typeName) \
    private: \
        static const uint32_t typeIdStatic; \
        static const std::string typeNameStatic; \
    public: \
        uint32_t TypeId() const override { return TypeIdStatic(); } \
        const std::string& TypeName() const override { return TypeNameStatic(); } \
        static uint32_t TypeIdStatic() { return typeId; } \
        static const std::string& TypeNameStatic() { static const std::string name(#typeName); return name; } \
        static typeName* Allocate() { return static_cast<typeName*>(Object::Allocate(TypeIdStatic())); } \

/// Free an object through its allocator if non-null, and set the pointer to null.
#define SAFE_FREE(objPtr) if (objPtr) { objPtr->Free(); objPtr = nullptr; }
