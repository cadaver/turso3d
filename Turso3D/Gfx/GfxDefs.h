// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "../Base/AutoPtr.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

static const uint8_t MAX_VERTEX_STREAMS = 4;
static const uint8_t MAX_MATERIAL_TEXTURE_UNITS = 8;
static const uint8_t MAX_TEXTURE_UNITS = 16;
static const uint8_t MAX_CONSTANT_BUFFER_SLOTS = 8;
static const uint8_t MAX_RENDERTARGETS = 4;
static const uint8_t MAX_CUBE_FACES = 6;

// Material texture units
static const uint8_t TU_BASECOLOR = 0;
static const uint8_t TU_NORMAL = 1;
static const uint8_t TU_METALLIC_ROUGHNESS = 2;
static const uint8_t TU_OCCLUSION = 3;
static const uint8_t TU_EMISSIVE = 4;

// Shader program variations, which determine world position / normal calculation in the vertex shader. Selected per batch. Ordered instancing first assuming they are smaller objects drawn near the camera to reduce lit overdraw.
static const uint8_t SP_STATIC = 0x0;
static const uint8_t SP_INSTANCED = 0x1;
static const uint8_t SP_SKINNED = 0x2;
// Skinned instancing is not available on WebGL2; regular skinning will be used
static const uint8_t SP_SKINNED_INSTANCED = 0x3;
static const uint8_t SP_BILLBOARD = 0x4;
static const uint8_t MAX_SHADER_VARIATIONS = 5;

enum PrimitiveType
{
    PT_LINE_LIST = 0,
    PT_TRIANGLE_LIST
};

enum ElementType
{
    ELEM_INT = 0,
    ELEM_FLOAT,
    ELEM_VECTOR2,
    ELEM_VECTOR3,
    ELEM_VECTOR4,
    ELEM_UBYTE4,
    MAX_ELEMENT_TYPES
};

enum ElementSemantic
{
    SEM_POSITION = 0,
    SEM_NORMAL,
    SEM_TANGENT,
    SEM_COLOR,
    SEM_TEXCOORD,
    SEM_BLENDWEIGHTS,
    SEM_BLENDINDICES,
    MAX_ELEMENT_SEMANTICS
};

enum VertexAttribute
{
    ATTR_POSITION = 0,
    ATTR_NORMAL,
    ATTR_TANGENT,
    ATTR_VERTEXCOLOR,
    ATTR_TEXCOORD,
    ATTR_TEXCOORD1,
    ATTR_TEXCOORD2,
    ATTR_TEXCOORD3,
    ATTR_TEXCOORD4,
    ATTR_TEXCOORD5,
    ATTR_BLENDWEIGHTS,
    ATTR_BLENDINDICES,
    MAX_VERTEX_ATTRIBUTES
};

enum AttributeMask
{
    MASK_POSITION = 1 << ATTR_POSITION,
    MASK_NORMAL = 1 << ATTR_NORMAL,
    MASK_TANGENT = 1 << ATTR_TANGENT,
    MASK_VERTEXCOLOR = 1 << ATTR_VERTEXCOLOR,
    MASK_TEXCOORD = 1 << ATTR_TEXCOORD,
    MASK_TEXCOORD1 = 1 << ATTR_TEXCOORD1,
    MASK_TEXCOORD2 = 1 << ATTR_TEXCOORD2,
    MASK_TEXCOORD3 = 1 << ATTR_TEXCOORD3,
    MASK_TEXCOORD4 = 1 << ATTR_TEXCOORD4,
    MASK_TEXCOORD5 = 1 << ATTR_TEXCOORD5,
    MASK_BLENDWEIGHTS = 1 << ATTR_BLENDWEIGHTS,
    MASK_BLENDINDICES = 1 << ATTR_BLENDINDICES
};

/// Blend modes. Alpha modes multiply the source by its alpha, PREMULALPHA expects premultiplied source color, INVDESTALPHA blends by inverse destination alpha, and SUBTRACT modes subtract the source from the destination.
enum BlendMode
{
    BLEND_REPLACE = 0,
    BLEND_ADD,
    BLEND_MULTIPLY,
    BLEND_ALPHA,
    BLEND_ADDALPHA,
    BLEND_PREMULALPHA,
    BLEND_INVDESTALPHA,
    BLEND_SUBTRACT,
    BLEND_SUBTRACTALPHA,
    MAX_BLEND_MODES
};

enum CullMode
{
    CULL_NONE = 0,
    CULL_FRONT,
    CULL_BACK,
    MAX_CULL_MODES
};

enum CompareMode
{
    CMP_NEVER = 0,
    CMP_LESS,
    CMP_EQUAL,
    CMP_LESS_EQUAL,
    CMP_GREATER,
    CMP_NOT_EQUAL,
    CMP_GREATER_EQUAL,
    CMP_ALWAYS,
    MAX_COMPARE_MODES
};

enum TextureType
{
    TEX_2D = 0,
    TEX_3D,
    TEX_CUBE,
};

/// GPU buffer usage hint. Dynamic buffers are intended to be updated frequently.
enum ResourceUsage
{
    USAGE_DEFAULT = 0,
    USAGE_DYNAMIC
};

/// Image formats.
enum TextureFormat
{
    FMT_NONE = 0,
    FMT_R8,
    FMT_RG8,
    FMT_RGBA8,
    FMT_R16,
    FMT_RG16,
    FMT_RGBA16,
    FMT_R16F,
    FMT_RG16F,
    FMT_RGBA16F,
    FMT_R32F,
    FMT_RG32F,
    FMT_RGB32F,
    FMT_RGBA32F,
    FMT_R8U,
    FMT_R16U,
    FMT_R32U,
    FMT_RG32U,
    FMT_RGBA32U,
    FMT_D16,
    FMT_D32,
    FMT_D24S8,
    FMT_DXT1,
    FMT_DXT3,
    FMT_DXT5,
    FMT_ETC1,
    FMT_PVRTC_RGB_2BPP,
    FMT_PVRTC_RGBA_2BPP,
    FMT_PVRTC_RGB_4BPP,
    FMT_PVRTC_RGBA_4BPP
};

/// Texture filtering modes. COMPARE modes enable depth comparison for shadow map sampling.
enum TextureFilterMode
{
    FILTER_POINT = 0,
    FILTER_BILINEAR,
    FILTER_TRILINEAR,
    FILTER_ANISOTROPIC,
    COMPARE_POINT,
    COMPARE_BILINEAR,
    COMPARE_TRILINEAR,
    COMPARE_ANISOTROPIC
};

enum TextureAddressMode
{
    ADDRESS_WRAP = 0,
    ADDRESS_MIRROR,
    ADDRESS_CLAMP,
    /// Use the border color outside the texture. Falls back to clamp on OpenGL ES.
    ADDRESS_BORDER,
    /// Mirror once, then clamp. Falls back to mirror on OpenGL ES.
    ADDRESS_MIRROR_ONCE
};

/// Uniforms whose locations are looked up on program link, for setting without name lookup.
enum PresetUniform
{
    U_WORLDMATRIX,
    MAX_PRESET_UNIFORMS
};

/// Uniform buffer binding slots used by the renderer.
enum UniformBufferBindings
{
    UB_PERVIEWDATA = 0,
    UB_LIGHTDATA,
    UB_OBJECTDATA,
    UB_MATERIALDATA
};

/// Description of a vertex's element with format and semantic.
struct VertexElement
{
    VertexElement() :
        type(ELEM_VECTOR3),
        semantic(SEM_POSITION),
        index(0),
        offset(0)
    {
    }

    VertexElement(ElementType type_, ElementSemantic semantic_, uint8_t index_ = 0) :
        type(type_),
        semantic(semantic_),
        index(index_),
        offset(0)
    {
    }

    ElementType type;
    ElementSemantic semantic;
    uint8_t index;
    size_t offset;
};

class GfxDataTarget;

/// Queued data to be copied to GPU in the main thread. Data can either be an array or an object like Image.
struct QueuedGfxData
{
    QueuedGfxData() :
        target(nullptr)
    {
    }

    GfxDataTarget* target;
    size_t start;
    size_t count;
    AutoArrayPtr<uint8_t> data;
    AutoPtr<Object> dataObject;
};

/// Interface class for objects that need to queue main thread operations for setting up their GPU data.
class GfxDataTarget
{
public:
    GfxDataTarget();
    /// If object is destroyed early, remove all queued data related to it.
    virtual ~GfxDataTarget();

    /// Sets target and calls Gfx::QueueData().
    void QueueData(QueuedGfxData& data);
    bool HasQueuedData() const { return numPendingData.load() > 0; }

    /// Finish the data operation on the main thread.
    virtual void SetQueuedData(const QueuedGfxData& data) = 0;

    /// Data counter managed by Gfx functions.
    std::atomic<uint32_t> numPendingData;
};

extern const uint32_t elementSizes[];
extern const char* elementSemanticNames[];
extern const char* presetUniformNames[];
extern const char* blendModeNames[];
extern const char* cullModeNames[];
extern const char* compareModeNames[];

/// Required alignment in bytes for uniform buffer range binding offsets. Queried on Gfx initialization.
extern uint32_t uniformOffsetAlignment;

inline bool IsCompressed(TextureFormat format) { return format >= FMT_DXT1; }
/// Return whether a frame number is newer than another, taking wraparound into account.
inline bool IsFrameNewer(uint32_t lhsFrame, uint32_t rhsFrame) { return (int)(lhsFrame - rhsFrame) > 0; }
/// Return whether a frame number is older than another, taking wraparound into account.
inline bool IsFrameOlder(uint32_t lhsFrame, uint32_t rhsFrame) { return (int)(lhsFrame - rhsFrame) < 0; }
