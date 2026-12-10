// For conditions of distribution and use, see copyright notice in License.txt

#include "Allocator.h"
#include "AutoPtr.h"
#include "../IO/Log.h"

#include <map>
#include <set>

static std::map<uint32_t, AutoPtr<AllocatorBase> > allocators;
static std::map<uint32_t, std::string> typeNames;
static std::map<std::string, uint32_t> typeIds;
static std::string noObjectTypeName;

void Object::Free()
{
    allocators[TypeId()]->FreeUntyped(this);
}

void Object::RegisterType(uint32_t typeId, const std::string& typeName, AllocatorBase* allocator)
{
    allocators[typeId] = allocator;
    typeNames[typeId] = typeName;
    typeIds[typeName] = typeId;

    LOGDEBUGF("Registered object type %u %s", typeId, typeName.c_str());
}

Object* Object::Allocate(uint32_t typeId)
{
    auto it = allocators.find(typeId);
    if (it == allocators.end())
    { 
        static std::set<uint32_t> errorLogged;

        if (errorLogged.find(typeId) == errorLogged.end())
        {
            LOGERRORF("Could not allocate unregistered object type %u", typeId);
            errorLogged.insert(typeId);
        }
        return nullptr;
    }

    return static_cast<Object*>(it->second->AllocateUntyped());
}

bool Object::IsRegistered(uint32_t typeId)
{
    return allocators.find(typeId) != allocators.end();
}

uint32_t Object::FindTypeId(const std::string& name)
{
    auto it = typeIds.find(name);
    return it != typeIds.end() ? it->second : NO_TYPEID;
}

uint32_t Object::FindTypeId(const char* name)
{
    return FindTypeId(std::string(name));
}

const std::string& Object::FindTypeName(uint32_t typeId)
{
    auto it = typeNames.find(typeId);
    return it != typeNames.end() ? it->second : noObjectTypeName;
}
