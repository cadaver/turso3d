// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include <cstdint>
#include <string>
#include <vector>

class Stream;

/// Reference to a resource with type and name for serialization.
struct ResourceRef
{
    uint32_t typeId;
    std::string name;

    ResourceRef() :
        typeId(0)
    {
    }

    ResourceRef(const std::string& str) :
        typeId(0)
    {
        FromString(str);
    }

    ResourceRef(const char* str) :
        typeId(0)
    {
        FromString(str);
    }
    
    ResourceRef(uint32_t typeId_, const std::string& name_ = std::string()) :
        typeId(typeId_),
        name(name_)
    {
    }

    /// Parse from "TypeName;name" format. Return true on success.
    bool FromString(const std::string& str);
    /// Parse from "TypeName;name" format. Return true on success.
    bool FromString(const char* string);
    void FromBinary(Stream& source);

    /// Return in "TypeName;name" format.
    std::string ToString() const;
    void ToBinary(Stream& dest) const;

    bool operator == (const ResourceRef& rhs) const { return typeId == rhs.typeId && name == rhs.name; }
    bool operator != (const ResourceRef& rhs) const { return !(*this == rhs); }
};

/// Reference to several resources with same type for serialization.
struct ResourceRefList
{
    uint32_t typeId;
    std::vector<std::string> names;

    ResourceRefList() :
        typeId(0)
    {
    }

    ResourceRefList(const std::string& str) :
        typeId(0)
    {
        FromString(str);
    }
    
    ResourceRefList(const char* str) :
        typeId(0)
    {
        FromString(str);
    }

    ResourceRefList(uint32_t typeId_, const std::vector<std::string>& names_ = std::vector<std::string>()) :
        typeId(typeId_),
        names(names_)
    {
    }

    /// Parse from "TypeName;name1;name2;..." format. Return true on success.
    bool FromString(const std::string& str);
    /// Parse from "TypeName;name1;name2;..." format. Return true on success.
    bool FromString(const char* string);
    void FromBinary(Stream& source);

    /// Return in "TypeName;name1;name2;..." format.
    std::string ToString() const;
    void ToBinary(Stream& dest) const;

    bool operator == (const ResourceRefList& rhs) const { return typeId == rhs.typeId && names == rhs.names; }
    bool operator != (const ResourceRefList& rhs) const { return !(*this == rhs); }
};
