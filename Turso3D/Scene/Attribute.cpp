// For conditions of distribution and use, see copyright notice in License.txt

#include "Attribute.h"
#include "Serializable.h"
#include "../IO/JSONValue.h"
#include "../IO/StringUtils.h"
#include "../Math/BoundingBox.h"
#include "../Math/Color.h"
#include "../Math/IntRect.h"
#include "../Math/IntBox.h"
#include "../Math/Matrix3x4.h"
#include "../Resource/ResourceRef.h"

const std::string Attribute::typeNames[] =
{
    "bool",
    "byte",
    "ushort",
    "uint",
    "int",
    "IntVector2",
    "IntVector3",
    "IntRect",
    "IntBox",
    "float",
    "Vector2",
    "Vector3",
    "Vector4",
    "Quaternion",
    "Color",
    "BoundingBox",
    "Matrix3",
    "Matrix3x4",
    "Matrix4",
    "String",
    "ObjectRef",
    "ResourceRef",
    "ResourceRefList",
    "JSONValue",
    ""
};

const size_t Attribute::byteSizes[] =
{
    sizeof(bool),
    sizeof(uint8_t),
    sizeof(uint16_t),
    sizeof(uint32_t),
    sizeof(int),
    sizeof(IntVector2),
    sizeof(IntVector3),
    sizeof(IntRect),
    sizeof(IntBox),
    sizeof(float),
    sizeof(Vector2),
    sizeof(Vector3),
    sizeof(Vector4),
    sizeof(Quaternion),
    sizeof(Color),
    sizeof(BoundingBox),
    sizeof(Matrix3),
    sizeof(Matrix3x4),
    sizeof(Matrix4),
    0,
    sizeof(uint32_t),
    0,
    0,
    0,
    0
};

static_assert(sizeof(Attribute::typeNames) / sizeof(Attribute::typeNames[0]) == MAX_ATTR_TYPES + 1, "Attribute type name table size mismatch");
static_assert(sizeof(Attribute::byteSizes) / sizeof(Attribute::byteSizes[0]) == MAX_ATTR_TYPES + 1, "Attribute byte size table size mismatch");

AttributeAccessor::~AttributeAccessor()
{
}

Attribute::Attribute(const char* name_, AttributeAccessor* accessor_, const char** enumNames_) :
    name(name_),
    accessor(accessor_),
    enumNames(enumNames_),
    description(nullptr),
    minValue(0.0f),
    maxValue(0.0f),
    hidden(false)
{
}

void Attribute::FromValue(Serializable* instance, const void* source)
{
    accessor->Set(instance, source);
}

void Attribute::ToValue(Serializable* instance, void* dest)
{
    accessor->Get(instance, dest);
}

void Attribute::Skip(AttributeType type, Stream& source)
{
    // Type may come from corrupt data
    if (type >= MAX_ATTR_TYPES)
        return;

    if (byteSizes[type])
    {
        source.Seek(source.Position() + byteSizes[type]);
        return;
    }

    switch (type)
    {
    case ATTR_STRING:
        source.Read<std::string>();
        break;

    case ATTR_RESOURCEREF:
        source.Read<ResourceRef>();
        break;

    case ATTR_RESOURCEREFLIST:
        source.Read<ResourceRefList>();
        break;

    case ATTR_OBJECTREF:
        source.Read<ObjectRef>();
        break;

    case ATTR_JSONVALUE:
        source.Read<JSONValue>();
        break;

    default:
        break;
    }
}

const std::string& Attribute::TypeName() const
{
    return typeNames[Type()];
}

size_t Attribute::ByteSize() const
{
    return byteSizes[Type()];
}

void Attribute::FromJSON(AttributeType type, void* dest, const JSONValue& source)
{
    switch (type)
    {
    case ATTR_BOOL:
        *(reinterpret_cast<bool*>(dest)) = source.GetBool();
        break;

    case ATTR_BYTE:
        *(reinterpret_cast<uint8_t*>(dest)) = (uint8_t)source.GetNumber();
        break;

    case ATTR_USHORT:
        *(reinterpret_cast<uint16_t*>(dest)) = (uint16_t)source.GetNumber();
        break;

    case ATTR_UINT:
        *(reinterpret_cast<uint32_t*>(dest)) = (uint32_t)source.GetNumber();
        break;

    case ATTR_INT:
        *(reinterpret_cast<int*>(dest)) = (int)source.GetNumber();
        break;

    case ATTR_INTVECTOR2:
        reinterpret_cast<IntVector2*>(dest)->FromString(source.GetString());
        break;

    case ATTR_INTVECTOR3:
        reinterpret_cast<IntVector3*>(dest)->FromString(source.GetString());
        break;

    case ATTR_INTRECT:
        reinterpret_cast<IntRect*>(dest)->FromString(source.GetString());
        break;

    case ATTR_INTBOX:
        reinterpret_cast<IntBox*>(dest)->FromString(source.GetString());
        break;

    case ATTR_FLOAT:
        *(reinterpret_cast<float*>(dest)) = (float)source.GetNumber();
        break;

    case ATTR_VECTOR2:
        reinterpret_cast<Vector2*>(dest)->FromString(source.GetString());
        break;

    case ATTR_VECTOR3:
        reinterpret_cast<Vector3*>(dest)->FromString(source.GetString());
        break;

    case ATTR_VECTOR4:
        reinterpret_cast<Vector4*>(dest)->FromString(source.GetString());
        break;

    case ATTR_QUATERNION:
        reinterpret_cast<Quaternion*>(dest)->FromString(source.GetString());
        break;

    case ATTR_COLOR:
        reinterpret_cast<Color*>(dest)->FromString(source.GetString());
        break;

    case ATTR_BOUNDINGBOX:
        reinterpret_cast<BoundingBox*>(dest)->FromString(source.GetString());
        break;

    case ATTR_MATRIX3:
        reinterpret_cast<Matrix3*>(dest)->FromString(source.GetString());
        break;

    case ATTR_MATRIX3X4:
        reinterpret_cast<Matrix3x4*>(dest)->FromString(source.GetString());
        break;

    case ATTR_MATRIX4:
        reinterpret_cast<Matrix4*>(dest)->FromString(source.GetString());
        break;

    case ATTR_STRING:
        *(reinterpret_cast<std::string*>(dest)) = source.GetString();
        break;

    case ATTR_RESOURCEREF:
        reinterpret_cast<ResourceRef*>(dest)->FromString(source.GetString());
        break;

    case ATTR_RESOURCEREFLIST:
        reinterpret_cast<ResourceRefList*>(dest)->FromString(source.GetString());
        break;

    case ATTR_OBJECTREF:
        reinterpret_cast<ObjectRef*>(dest)->id = (uint32_t)source.GetNumber();
        break;

    case ATTR_JSONVALUE:
        *(reinterpret_cast<JSONValue*>(dest)) = source;
        break;

    default:
        break;
    }
}

void Attribute::ToJSON(AttributeType type, JSONValue& dest, const void* source)
{
    switch (type)
    {
    case ATTR_BOOL:
        dest = *(reinterpret_cast<const bool*>(source));
        break;

    case ATTR_BYTE:
        dest = *(reinterpret_cast<const uint8_t*>(source));
        break;

    case ATTR_USHORT:
        dest = *(reinterpret_cast<const uint16_t*>(source));
        break;

    case ATTR_UINT:
        dest = *(reinterpret_cast<const uint32_t*>(source));
        break;

    case ATTR_INT:
        dest = *(reinterpret_cast<const int*>(source));
        break;

    case ATTR_INTVECTOR2:
        dest = reinterpret_cast<const IntVector2*>(source)->ToString();
        break;

    case ATTR_INTVECTOR3:
        dest = reinterpret_cast<const IntVector3*>(source)->ToString();
        break;

    case ATTR_INTRECT:
        dest = reinterpret_cast<const IntRect*>(source)->ToString();
        break;

    case ATTR_INTBOX:
        dest = reinterpret_cast<const IntBox*>(source)->ToString();
        break;

    case ATTR_FLOAT:
        dest = *(reinterpret_cast<const float*>(source));
        break;

    case ATTR_VECTOR2:
        dest = reinterpret_cast<const Vector2*>(source)->ToString();
        break;

    case ATTR_VECTOR3:
        dest = reinterpret_cast<const Vector3*>(source)->ToString();
        break;

    case ATTR_VECTOR4:
        dest = reinterpret_cast<const Vector4*>(source)->ToString();
        break;

    case ATTR_QUATERNION:
        dest = reinterpret_cast<const Quaternion*>(source)->ToString();
        break;

    case ATTR_COLOR:
        dest = reinterpret_cast<const Color*>(source)->ToString();
        break;

    case ATTR_BOUNDINGBOX:
        dest = reinterpret_cast<const BoundingBox*>(source)->ToString();
        break;

    case ATTR_MATRIX3:
        dest = reinterpret_cast<const Matrix3*>(source)->ToString();
        break;

    case ATTR_MATRIX3X4:
        dest = reinterpret_cast<const Matrix3x4*>(source)->ToString();
        break;

    case ATTR_MATRIX4:
        dest = reinterpret_cast<const Matrix4*>(source)->ToString();
        break;

    case ATTR_STRING:
        dest = *(reinterpret_cast<const std::string*>(source));
        break;

    case ATTR_RESOURCEREF:
        dest = reinterpret_cast<const ResourceRef*>(source)->ToString();
        break;

    case ATTR_RESOURCEREFLIST:
        dest = reinterpret_cast<const ResourceRefList*>(source)->ToString();
        break;

    case ATTR_OBJECTREF:
        dest = reinterpret_cast<const ObjectRef*>(source)->id;
        break;

    case ATTR_JSONVALUE:
        dest = *(reinterpret_cast<const JSONValue*>(source));
        break;

    default:
        break;
    }
}

AttributeType Attribute::TypeFromName(const std::string& name)
{
    return (AttributeType)ListIndex(name, typeNames, MAX_ATTR_TYPES);
}

AttributeType Attribute::TypeFromName(const char* name)
{
    return (AttributeType)ListIndex(name, typeNames, MAX_ATTR_TYPES);
}

template<> AttributeType AttributeImpl<bool>::Type() const
{
    return ATTR_BOOL;
}

template<> AttributeType AttributeImpl<uint8_t>::Type() const
{
    return ATTR_BYTE;
}

template<> AttributeType AttributeImpl<uint16_t>::Type() const
{
    return ATTR_USHORT;
}

template<> AttributeType AttributeImpl<uint32_t>::Type() const
{
    return ATTR_UINT;
}

template<> AttributeType AttributeImpl<int>::Type() const
{
    return ATTR_INT;
}

template<> AttributeType AttributeImpl<IntVector2>::Type() const
{
    return ATTR_INTVECTOR2;
}

template<> AttributeType AttributeImpl<IntVector3>::Type() const
{
    return ATTR_INTVECTOR3;
}

template<> AttributeType AttributeImpl<IntRect>::Type() const
{
    return ATTR_INTRECT;
}

template<> AttributeType AttributeImpl<IntBox>::Type() const
{
    return ATTR_INTBOX;
}

template<> AttributeType AttributeImpl<float>::Type() const
{
    return ATTR_FLOAT;
}

template<> AttributeType AttributeImpl<std::string>::Type() const
{
    return ATTR_STRING;
}

template<> AttributeType AttributeImpl<Vector2>::Type() const
{
    return ATTR_VECTOR2;
}

template<> AttributeType AttributeImpl<Vector3>::Type() const
{
    return ATTR_VECTOR3;
}

template<> AttributeType AttributeImpl<Vector4>::Type() const
{
    return ATTR_VECTOR4;
}

template<> AttributeType AttributeImpl<Quaternion>::Type() const
{
    return ATTR_QUATERNION;
}

template<> AttributeType AttributeImpl<Color>::Type() const
{
    return ATTR_COLOR;
}

template<> AttributeType AttributeImpl<BoundingBox>::Type() const
{
    return ATTR_BOUNDINGBOX;
}

template<> AttributeType AttributeImpl<Matrix3>::Type() const
{
    return ATTR_MATRIX3;
}

template<> AttributeType AttributeImpl<Matrix3x4>::Type() const
{
    return ATTR_MATRIX3X4;
}

template<> AttributeType AttributeImpl<Matrix4>::Type() const
{
    return ATTR_MATRIX4;
}

template<> AttributeType AttributeImpl<ResourceRef>::Type() const
{
    return ATTR_RESOURCEREF;
}

template<> AttributeType AttributeImpl<ResourceRefList>::Type() const
{
    return ATTR_RESOURCEREFLIST;
}

template<> AttributeType AttributeImpl<ObjectRef>::Type() const
{
    return ATTR_OBJECTREF;
}

template<> AttributeType AttributeImpl<JSONValue>::Type() const
{
    return ATTR_JSONVALUE;
}
