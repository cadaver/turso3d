// For conditions of distribution and use, see copyright notice in License.txt

#include "../IO/JSONValue.h"
#include "Serializable.h"

static std::map<uint32_t, std::vector<RefPtr<Attribute> > > classAttributes;

void Serializable::Load(Stream& source, ObjectResolver& resolver)
{
    const std::vector<RefPtr<Attribute> >* attributes = Attributes();
    if (!attributes)
    {
        Skip(source);
        return;
    }
    
    size_t numAttrs = source.ReadVLE();
    for (size_t i = 0; i < numAttrs; ++i)
    {
        // Skip attribute if wrong type or extra data
        AttributeType type = (AttributeType)source.Read<uint8_t>();
        bool skip = true;
        
        if (i < attributes->size())
        {
            Attribute* attr = attributes->at(i);
            if (attr->Type() == type)
            {
                // Store object refs to the resolver instead of immediately setting
                if (type != ATTR_OBJECTREF)
                    attr->FromBinary(this, source);
                else
                    resolver[source.Read<ObjectRef>().id] = this;
                
                skip = false;
            }
        }
        
        if (skip)
            Attribute::Skip(type, source);
    }
}

void Serializable::Save(Stream& dest)
{
    const std::vector<RefPtr<Attribute> >* attributes = Attributes();
    if (!attributes)
    {
        // Write zero count so that the object can be skipped if its type is unknown on load
        dest.WriteVLE(0);
        return;
    }
    
    dest.WriteVLE((uint32_t)attributes->size());
    for (auto it = attributes->begin(); it != attributes->end(); ++it)
    {
        Attribute* attr = *it;
        dest.Write<uint8_t>((uint8_t)attr->Type());
        attr->ToBinary(this, dest);
    }
}

void Serializable::LoadJSON(const JSONValue& source, ObjectResolver& resolver)
{
    const std::vector<RefPtr<Attribute> >* attributes = Attributes();
    if (!attributes || !source.IsObject() || !source.Size())
        return;
    
    const JSONObject& object = source.GetObject();
    
    for (auto it = attributes->begin(); it != attributes->end(); ++it)
    {
        Attribute* attr = *it;
        auto jsonIt = object.find(attr->Name());
        if (jsonIt != object.end())
        {
            // Store object refs to the resolver instead of immediately setting
            if (attr->Type() != ATTR_OBJECTREF)
                attr->FromJSON(this, jsonIt->second);
            else
                resolver[(uint32_t)jsonIt->second.GetNumber()] = this;
        }
    }
}

void Serializable::SaveJSON(JSONValue& dest)
{
    const std::vector<RefPtr<Attribute> >* attributes = Attributes();
    if (!attributes)
        return;
    
    for (size_t i = 0; i < attributes->size(); ++i)
    {
        Attribute* attr = attributes->at(i);
        // For better readability, do not save default-valued attributes to JSON
        if (!attr->IsDefault(this))
            attr->ToJSON(this, dest[attr->Name()]);
    }
}

void Serializable::SetAttributeValue(Attribute* attr, const void* source)
{
    if (attr)
        attr->FromValue(this, source);
}

void Serializable::AttributeValue(Attribute* attr, void* dest)
{
    if (attr)
        attr->ToValue(this, dest);
}

const std::vector<RefPtr<Attribute> >* Serializable::Attributes() const
{
    return Attributes(TypeId());
}

Attribute* Serializable::FindAttribute(const std::string& name) const
{
    return FindAttribute(name.c_str());
}

Attribute* Serializable::FindAttribute(const char* name) const
{
    const std::vector<RefPtr<Attribute> >* attributes = Attributes();
    if (!attributes)
        return nullptr;
    
    for (size_t i = 0; i < attributes->size(); ++i)
    {
        Attribute* attr = attributes->at(i);
        if (attr->Name() == name)
            return attr;
    }
    
    return nullptr;
}

const std::vector<RefPtr<Attribute> >* Serializable::Attributes(uint32_t typeId)
{
    auto it = classAttributes.find(typeId);
    return it != classAttributes.end() ? &it->second : nullptr;
}

Attribute* Serializable::FindAttribute(uint32_t typeId, const std::string& name)
{
    const std::vector<RefPtr<Attribute> >* attributes = Attributes(typeId);
    if (!attributes)
        return nullptr;

    for (Attribute* attr : *attributes)
    {
        if (attr->Name() == name)
            return attr;
    }

    return nullptr;
}

void Serializable::RegisterAttribute(uint32_t typeId, Attribute* attr)
{
    std::vector<RefPtr<Attribute> >& attributes = classAttributes[typeId];
    for (size_t i = 0; i < attributes.size(); ++i)
    {
        if (attributes[i]->Name() == attr->Name())
        {
            // Replace existing attribute with same name
            attributes[i] = attr;
            return;
        }
    }
    
    attributes.push_back(attr);
}

void Serializable::CopyBaseAttributes(uint32_t typeId, uint32_t baseTypeId)
{
    // Make sure the types are different, which may not be true if the OBJECT macro was omitted
    if (typeId != baseTypeId)
    {
        Object::RegisterDerivedType(typeId, baseTypeId);

        std::vector<RefPtr<Attribute> >& attributes = classAttributes[baseTypeId];
        for (size_t i = 0; i < attributes.size(); ++i)
            RegisterAttribute(typeId, attributes[i]);
    }
}

void Serializable::CopyBaseAttribute(uint32_t typeId, uint32_t baseTypeId, const std::string& name)
{
    // Make sure the types are different, which may not be true if the OBJECT macro has been omitted
    if (typeId != baseTypeId)
    {
        Object::RegisterDerivedType(typeId, baseTypeId);

        std::vector<RefPtr<Attribute> >& attributes = classAttributes[baseTypeId];
        for (size_t i = 0; i < attributes.size(); ++i)
        {
            if (attributes[i]->Name() == name)
            {
                RegisterAttribute(typeId, attributes[i]);
                break;
            }
        }
    }
}

void Serializable::Skip(Stream& source)
{
    size_t numAttrs = source.ReadVLE();
    for (size_t i = 0; i < numAttrs; ++i)
    {
        AttributeType type = (AttributeType)source.Read<uint8_t>();
        Attribute::Skip(type, source);
    }
}
