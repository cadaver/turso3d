// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "../Base/Object.h"
#include "../IO/JSONValue.h"

class Stream;

/// Base class for resources (textures, audio, JSON data etc.) that can loaded via the Cache subsystem for access by scene objects.
class Resource : public RefCountedObject, public WeakRefCounted
{
    OBJECT(TYPEID_RESOURCE, Resource);

public:
    /// Load from a stream. Return true on success. Resource load operations should be threadsafe.
    virtual bool Load(Stream& src);
    /// Save to a stream. Return true on success. Default implementation is not supported and returns false.
    virtual bool Save(Stream& dest);

    /// Set name, which is normally the file name relative to the resource search directory.
    void SetName(const std::string& name);
    const std::string& Name() const { return name; }

protected:
    std::string name;
};

/// Return resource name, or empty if null.
inline const std::string& ResourceName(Resource* resource) { return resource ? resource->Name() : JSONValue::emptyString; }
/// Return resource typeid, or the default typeid if null.
inline uint32_t ResourceTypeId(Resource* resource, uint32_t defaultTypeId) { return resource ? resource->TypeId() : defaultTypeId; }
