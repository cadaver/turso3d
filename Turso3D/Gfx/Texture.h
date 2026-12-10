// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "GfxDefs.h"
#include "../Math/Color.h"
#include "../Math/IntBox.h"
#include "../Math/IntRect.h"
#include "../Resource/Resource.h"

class Image;
struct ImageLevel;

/// GPU texture resource.
class Texture : public Resource, public GfxDataTarget
{
    OBJECT(TYPEID_TEXTURE, Texture);

public:
    Texture();
    ~Texture();

    static void Register();

    /// Load from an image file. Uncompressed images get generated mipmaps. Sampling is set to trilinear with wrap addressing. Threadsafe from a single non-main thread also.
    bool Load(Stream& source) override;

    /// Define texture storage, optionally with initial data. Specify zero levels and initial data for level 0 to generate mipmaps on creation. For cube maps, size Z must be 6 and initial data is given per face for each level.
    bool Define(TextureType type, const IntVector2& size, TextureFormat format, uint8_t multisample = 1, uint8_t numLevels = 1, const ImageLevel* initialData = nullptr);
    /// Define texture storage, optionally with initial data. Specify zero levels and initial data for level 0 to generate mipmaps on creation. For cube maps, size Z must be 6 and initial data is given per face for each level.
    bool Define(TextureType type, const IntVector3& size, TextureFormat format, uint8_t multisample = 1, uint8_t numLevels = 1, const ImageLevel* initialData = nullptr);
    /// Define sampling parameters. Anisotropy is used only with FILTER_ANISOTROPIC. Threadsafe.
    void DefineSampler(TextureFilterMode filter = FILTER_ANISOTROPIC, TextureAddressMode address = ADDRESS_WRAP, uint32_t maxAnisotropy = 16, float minLod = -M_MAX_FLOAT, float maxLod = M_MAX_FLOAT, const Color& borderColor = Color::BLACK);
    /// Update a rectangle of a 2D texture mip level.
    bool SetData(size_t level, const IntRect& rect, const ImageLevel& data);
    /// Update a box of a mip level. For cube maps, the box front coordinate selects the face, and depth must be 1.
    bool SetData(size_t level, const IntBox& box, const ImageLevel& data);
    /// Regenerate mip levels from level 0. The texture must have been defined with enough levels.
    void GenerateMipmap();
    void Bind(uint8_t unit);
    /// Destroy the GPU texture.
    void FreeGPU();

    /// Finish loading in the main thread. Only the data stored from a Load() operation is supported, not Define / SetData.
    void SetQueuedData(const QueuedGfxData& data) override;

    TextureType TexType() const { return type; }
    const IntVector3& Size() const { return size; }
    IntVector2 Size2D() const { return IntVector2(size.x, size.y); }
    int Width() const { return size.x; }
    int Height() const { return size.y; }
    int Depth() const { return size.z; }
    TextureFormat Format() const { return format; }
    bool IsCompressed() const { return format >= FMT_DXT1; }
    uint8_t Multisample() const { return multisample; }
    uint8_t NumLevels() const { return numLevels; }
    TextureFilterMode FilterMode() const { return filter; }
    TextureAddressMode AddressMode() const { return address; }
    uint32_t MaxAnisotropy() const { return maxAnisotropy; }
    float MinLod() const { return minLod; }
    float MaxLod() const { return maxLod; }
    const Color& BorderColor() const { return borderColor; }

    /// Return OpenGL texture object name.
    uint32_t GPUTexture() const { return texture; }
    /// Return OpenGL texture target, for example GL_TEXTURE_2D.
    uint32_t GPUTarget() const;

    static void Unbind(uint8_t unit);
    /// Bind a texture object not owned by a Texture (e.g. a buffer texture) to a unit, keeping the bound texture tracking consistent.
    static void BindExternal(uint8_t unit, uint32_t target, uint32_t texture);
    /// Return whether the format can be used for textures on the current platform.
    static bool FormatSupported(TextureFormat format);

    static const uint32_t glInternalFormats[];

private:
    void ForceBind();
    void ApplySampler();

    uint32_t texture;
    uint32_t target;
    TextureType type;
    IntVector3 size;
    TextureFormat format;
    uint8_t multisample;
    uint8_t numLevels;
    bool samplerDirty;
    TextureFilterMode filter;
    TextureAddressMode address;
    uint32_t maxAnisotropy;
    float minLod;
    float maxLod;
    Color borderColor;
};
