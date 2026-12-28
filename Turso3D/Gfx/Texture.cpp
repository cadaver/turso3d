// For conditions of distribution and use, see copyright notice in License.txt

#include "GLHeaders.h"
#include "Gfx.h"
#include "Texture.h"
#include "../Base/ThreadUtils.h"
#include "../IO/Log.h"
#include "../Resource/Image.h"

#include <tracy/Tracy.hpp>

static size_t activeTextureUnit = M_MAX_UINT;
static uint8_t updateTextureUnit = 0;
static uint32_t activeTargets[MAX_TEXTURE_UNITS];
static Texture* boundTextures[MAX_TEXTURE_UNITS];

static const GLenum glTargets[] = 
{
    GL_TEXTURE_2D,
    GL_TEXTURE_3D,
    GL_TEXTURE_CUBE_MAP
};

const uint32_t Texture::glInternalFormats[] =
{
    0,
    GL_R8,
    GL_RG8,
    GL_RGBA8,
#ifndef GL_ES_VERSION_3_0
    GL_R16,
    GL_RG16,
    GL_RGBA16,
#else
    0,
    0,
    0,
#endif
    GL_R16F,
    GL_RG16F,
    GL_RGBA16F,
    GL_R32F,
    GL_RG32F,
    GL_RGB32F,
    GL_RGBA32F,
    GL_R8UI,
    GL_R16UI,
    GL_R32UI,
    GL_RG32UI,
    GL_RGBA32UI,
    GL_DEPTH_COMPONENT16,
#ifndef GL_ES_VERSION_3_0
    GL_DEPTH_COMPONENT32,
#else
    GL_DEPTH_COMPONENT32F,
#endif
    GL_DEPTH24_STENCIL8,
#ifndef GL_ES_VERSION_3_0
    GL_COMPRESSED_RGBA_S3TC_DXT1_EXT,
    GL_COMPRESSED_RGBA_S3TC_DXT3_EXT,
    GL_COMPRESSED_RGBA_S3TC_DXT5_EXT,
    0,
#else
    0,
    0,
    0,
    GL_COMPRESSED_RGB8_ETC2,
#endif
    0,
    0,
    0,
    0
};

static const uint32_t glFormats[] =
{
    0,
    GL_RED,
    GL_RG,
    GL_RGBA,
    GL_RED,
    GL_RG,
    GL_RGBA,
    GL_RED,
    GL_RG,
    GL_RGBA,
    GL_RED,
    GL_RG,
    GL_RGB,
    GL_RGBA,
    GL_RED_INTEGER,
    GL_RED_INTEGER,
    GL_RED_INTEGER,
    GL_RG_INTEGER,
    GL_RGBA_INTEGER,
    GL_DEPTH_COMPONENT,
    GL_DEPTH_COMPONENT,
    GL_DEPTH_STENCIL,
#ifndef GL_ES_VERSION_3_0
    GL_COMPRESSED_RGBA_S3TC_DXT1_EXT,
    GL_COMPRESSED_RGBA_S3TC_DXT3_EXT,
    GL_COMPRESSED_RGBA_S3TC_DXT5_EXT,
    0,
#else
    0,
    0,
    0,
    GL_COMPRESSED_RGB8_ETC2,
#endif
    0,
    0,
    0,
    0
};

static const uint32_t glDataTypes[] =
{
    0,
    GL_UNSIGNED_BYTE,
    GL_UNSIGNED_BYTE,
    GL_UNSIGNED_BYTE,
    GL_UNSIGNED_SHORT,
    GL_UNSIGNED_SHORT,
    GL_UNSIGNED_SHORT,
    GL_FLOAT,
    GL_FLOAT,
    GL_FLOAT,
    GL_FLOAT,
    GL_FLOAT,
    GL_FLOAT,
    GL_FLOAT,
    GL_UNSIGNED_BYTE,
    GL_UNSIGNED_SHORT,
    GL_UNSIGNED_INT,
    GL_UNSIGNED_INT,
    GL_UNSIGNED_INT,
    GL_UNSIGNED_SHORT,
#ifndef GL_ES_VERSION_3_0
    GL_UNSIGNED_INT,
#else
    GL_FLOAT,
#endif
    GL_UNSIGNED_INT_24_8,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0
};

static const uint32_t glWrapModes[] =
{
    GL_REPEAT,
    GL_MIRRORED_REPEAT,
    GL_CLAMP_TO_EDGE,
#ifndef GL_ES_VERSION_3_0
    GL_CLAMP_TO_BORDER,
    GL_MIRROR_CLAMP_EXT
#else
    // GLES3 fallbacks
    GL_CLAMP_TO_EDGE,
    GL_MIRRORED_REPEAT
#endif
};

Texture::Texture() :
    texture(0),
    target(0),
    type(TEX_2D),
    size(IntVector3::ZERO),
    format(FMT_NONE),
    multisample(0),
    numLevels(0),
    samplerDirty(false),
    filter(FILTER_TRILINEAR),
    address(ADDRESS_WRAP),
    maxAnisotropy(16),
    minLod(-M_MAX_FLOAT),
    maxLod(M_MAX_FLOAT),
    borderColor(Color::BLACK)
{
}

Texture::~Texture()
{
    // Context may be gone at destruction time. In this case just no-op the cleanup
    if (Gfx::IsInitialized())
        FreeGPU();
}

void Texture::Register()
{
    RegisterType<Texture>();
}

bool Texture::Load(Stream& source)
{
    ZoneScoped;

    AutoPtr<Image> loadImage = Image::Allocate();
    if (!loadImage->Load(source))
        return false;

    // If image uses unsupported format, decompress to RGBA now
    if (!FormatSupported(loadImage->Format()))
    {
        Image* rgbaImage = Image::Allocate();
        rgbaImage->SetSize(loadImage->Size(), FMT_RGBA8);
        loadImage->DecompressLevel(rgbaImage->Data(), 0);
        loadImage = rgbaImage; // This destroys the original compressed image
    }

    DefineSampler(FILTER_TRILINEAR, ADDRESS_WRAP);

    QueuedGfxData data;
    data.dataObject = loadImage.Detach();

    // Perform either immediate or queued GPU upload
    if (IsMainThread())
        SetQueuedData(data);
    else
        QueueData(data);

    // TODO: texture creation failure not tracked if image loaded successfully
    return true;
}

bool Texture::Define(TextureType type_, const IntVector2& size_, TextureFormat format_, uint8_t multisample_, uint8_t numLevels_, const ImageLevel* initialData)
{
    return Define(type_, IntVector3(size_.x, size_.y, 1), format_, multisample_, numLevels_, initialData);
}

bool Texture::Define(TextureType type_, const IntVector3& size_, TextureFormat format_, uint8_t multisample_, uint8_t numLevels_, const ImageLevel* initialData)
{
    ZoneScoped;

    assert(IsMainThread());

    // If texture type or number of levels changes, destroy and recreate
    // TODO could also null out the levels that are no longer needed
    if (type_ != type || numLevels_ < 1 || numLevels_ != numLevels)
        FreeGPU();

    if (!FormatSupported(format_))
    {
        LOGERRORF("Unsupported texture format %d", format_);
        return false;
    }
    if (size_.x < 1 || size_.y < 1 || size_.z < 1)
    {
        LOGERROR("Texture must not have zero or negative size");
        return false;
    }
    if (type_ == TEX_2D && size_.z != 1)
    {
        LOGERROR("2D texture must have depth of 1");
        return false;
    }
    if (type_ == TEX_CUBE && (size_.x != size_.y || size_.z != MAX_CUBE_FACES))
    {
        LOGERROR("Cube map must have square dimensions and 6 faces");
        return false;
    }

    bool generateMipmap = false;

    if (numLevels_ < 1)
    {
        numLevels_ = 1;
        generateMipmap = true;
    }
    if (multisample_ < 1)
        multisample_ = 1;
#ifdef GL_ES_VERSION_3_0
    if (multisample_ > 1)
    {
        LOGWARNING("Multisampled texture not supported on GLES3, falling back to non-multisampled");
        multisample_ = 1;
    }
#endif

    type = type_;

    glGenTextures(1, &texture);
    if (!texture)
    {
        size = IntVector3::ZERO;
        format = FMT_NONE;
        numLevels = 0;
        multisample = 0;

        LOGERROR("Failed to create texture");
        return false;
    }

    size = size_;
    format = format_;
    numLevels = numLevels_;
    multisample = multisample_;

    target = glTargets[type];
#ifndef GL_ES_VERSION_3_0
    if (target == GL_TEXTURE_2D && multisample > 1)
        target = GL_TEXTURE_2D_MULTISAMPLE;
#endif

    ForceBind();

    // If not compressed and no initial data, create the initial level 0 texture with null data
    // Clear previous error first to be able to check whether the data was successfully set
    glGetError();
    if (!IsCompressed() && !initialData)
    {
        if (multisample == 1)
        {
            if (type == TEX_2D)
                glTexImage2D(target, 0, glInternalFormats[format], size.x, size.y, 0, glFormats[format], glDataTypes[format], nullptr);
            else if (type == TEX_3D)
                glTexImage3D(target, 0, glInternalFormats[format], size.x, size.y, size.z, 0, glFormats[format], glDataTypes[format], nullptr);
            else if (type == TEX_CUBE)
            {
                for (uint32_t i = 0; i < MAX_CUBE_FACES; ++i)
                    glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + (GLenum)i, 0, glInternalFormats[format], size.x, size.y, 0, glFormats[format], glDataTypes[format], nullptr);
            }
        }
#ifndef GL_ES_VERSION_3_0
        else
        {
            if (type == TEX_2D)
                glTexImage2DMultisample(target, multisample, glInternalFormats[format], size.x, size.y, GL_TRUE);
            else if (type == TEX_3D)
                glTexImage3DMultisample(target, multisample, glInternalFormats[format], size.x, size.y, size.z, GL_TRUE);
            else if (type == TEX_CUBE)
            {
                for (uint32_t i = 0; i < MAX_CUBE_FACES; ++i)
                    glTexImage2DMultisample(GL_TEXTURE_CUBE_MAP_POSITIVE_X + (GLenum)i, multisample, glInternalFormats[format], size.x, size.y, GL_TRUE);
            }
        }
#endif
    }

    if (initialData)
    {
        for (uint32_t i = 0; i < numLevels; ++i)
        {
            if (type != TEX_3D)
            {
                for (int j = 0; j < size.z; ++j)
                    SetData(i, IntBox(0, 0, j, Max(size.x >> i, 1), Max(size.y >> i, 1), j+1), initialData[i * size.z + j]);
            }
            else
                SetData(i, IntBox(0, 0, 0, Max(size.x >> i, 1), Max(size.y >> i, 1), Max(size.z >> i, 1)), initialData[i]);
        }

        if (generateMipmap)
        {
            int maxSide = Max(Max(size.x, size.y), size.z);
            while (maxSide > 1)
            {
                maxSide /= 2;
                ++numLevels;
            }

            glGenerateMipmap(target);
        }
    }

    // If we have an error now, the texture was not created correctly
    if (glGetError() != GL_NO_ERROR)
    {
        FreeGPU();
        LOGERROR("Failed to create texture");
        return false;
    }

    glTexParameteri(target, GL_TEXTURE_BASE_LEVEL, 0);
    glTexParameteri(target, GL_TEXTURE_MAX_LEVEL, type != TEX_3D ? (uint32_t)numLevels - 1 : 0);
    LOGDEBUGF("Created texture width %d height %d depth %d format %d numLevels %d", size.x, size.y, size.z, (int)format, numLevels);

    return true;
}

void Texture::DefineSampler(TextureFilterMode filter_, TextureAddressMode address_, uint32_t maxAnisotropy_, float minLod_, float maxLod_, const Color& borderColor_)
{
    filter = filter_;
    address = address_;
    maxAnisotropy = maxAnisotropy_;
    minLod = minLod_;
    maxLod = maxLod_;
    borderColor = borderColor_;
    samplerDirty = true;
}

bool Texture::SetData(size_t level, const IntRect& rect, const ImageLevel& data)
{
    return SetData(level, IntBox(rect.left, rect.top, 0, rect.right, rect.bottom, 1), data);
}

bool Texture::SetData(size_t level, const IntBox& box, const ImageLevel& data)
{
    if (!texture)
        return true;

    assert(IsMainThread());

    if (multisample > 1)
    {
        LOGERROR("Can not set data on multisampled texture");
        return false;
    }

    if (level >= numLevels)
    {
        LOGERROR("Mipmap level to update out of bounds");
        return false;
    }

    GLenum glTarget = (type == TEX_CUBE) ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + box.front : target;

    IntBox levelBox(0, 0, 0, Max(size.x >> level, 1), Max(size.y >> level, 1), Max(size.z >> level, 1));
    if (type == TEX_CUBE)
    {
        if (box.Depth() != 1)
        {
            LOGERROR("Cube map must update one face at a time");
            return false;
        }

        levelBox.front = box.front;
        levelBox.back = box.back;
    }

    if (levelBox.IsInside(box) != INSIDE)
    {
        LOGERRORF("Texture update region %s is outside level %s", box.ToString().c_str(), levelBox.ToString().c_str());
        return false;
    }

    ForceBind();

    bool wholeLevel = box == levelBox;

    if (type != TEX_3D)
    {
        if (!IsCompressed())
        {
            if (wholeLevel)
                glTexImage2D(glTarget, (int)level, glInternalFormats[format], box.Width(), box.Height(), 0, glFormats[format], glDataTypes[format], data.data);
            else
                glTexSubImage2D(glTarget, (int)level, box.left, box.top, box.Width(), box.Height(), glFormats[format], glDataTypes[format], data.data);
        }
        else
        {
            if (wholeLevel)
                glCompressedTexImage2D(glTarget, (int)level, glInternalFormats[format], box.Width(), box.Height(), 0, (GLsizei)data.dataSize, data.data);
            else
                glCompressedTexSubImage2D(glTarget, (int)level, box.left, box.top, box.Width(), box.Height(), glFormats[format], (GLsizei)data.dataSize, data.data);
        }
    }
    else
    {
        if (wholeLevel)
            glTexImage3D(glTarget, (int)level, glInternalFormats[format], box.Width(), box.Height(), box.Depth(), 0, glFormats[format], glDataTypes[format], data.data);
        else
            glTexSubImage3D(glTarget, (int)level, box.left, box.top, box.front, box.Width(), box.Height(), box.Depth(), glFormats[format], glDataTypes[format], data.data);
    }

    return true;
}

void Texture::GenerateMipmap()
{
    if (!texture)
        return;

    assert(IsMainThread());

    ForceBind();
    glGenerateMipmap(target);
}

void Texture::Bind(uint8_t unit)
{
    if (unit >= MAX_TEXTURE_UNITS)
        return;

    // Perform pending updates using the same texture unit, so that a texture that was already bound to another unit for rendering stays bound
    updateTextureUnit = unit;
    if (HasQueuedData())
        Gfx::FlushQueuedData(this);
    if (samplerDirty)
        ApplySampler();
    updateTextureUnit = 0;

    if (!texture || boundTextures[unit] == this)
        return;

    if (activeTextureUnit != unit)
    {
        glActiveTexture(GL_TEXTURE0 + (GLenum)unit);
        activeTextureUnit = unit;
    }

    if (activeTargets[unit] && activeTargets[unit] != target)
        glBindTexture(activeTargets[unit], 0);

    glBindTexture(target, texture);
    activeTargets[unit] = target;
    boundTextures[unit] = this;
}

void Texture::FreeGPU()
{
    if (texture)
    {
        assert(IsMainThread());

        glDeleteTextures(1, &texture);
        texture = 0;
        size = IntVector3::ZERO;
        format = FMT_NONE;
        numLevels = 0;

        for (uint8_t i = 0; i < MAX_TEXTURE_UNITS; ++i)
        {
            if (boundTextures[i] == this)
                boundTextures[i] = nullptr;
        }
    }
}

void Texture::Unbind(uint8_t unit)
{
    if (boundTextures[unit])
    {
        if (activeTextureUnit != unit)
        {
            glActiveTexture(GL_TEXTURE0 + (GLenum)unit);
            activeTextureUnit = unit;
        }
        glBindTexture(activeTargets[unit], 0);
        activeTargets[unit] = 0;
        boundTextures[unit] = nullptr;
    }
}

bool Texture::FormatSupported(TextureFormat format)
{
    return glInternalFormats[format] != 0;
}

uint32_t Texture::GPUTarget() const
{
    return target;
}

void Texture::ForceBind()
{
    uint8_t unit = updateTextureUnit;

    if (activeTextureUnit != unit)
    {
        glActiveTexture(GL_TEXTURE0 + (GLenum)unit);
        activeTextureUnit = unit;
    }

    if (activeTargets[unit] && activeTargets[unit] != target)
        glBindTexture(activeTargets[unit], 0);

    glBindTexture(target, texture);
    activeTargets[unit] = target;
    boundTextures[unit] = this;
}

void Texture::SetQueuedData(const QueuedGfxData& data)
{
    Image* loadImage = static_cast<Image*>(data.dataObject.Get());
    assert(loadImage);

    std::vector<ImageLevel> initialData;

    for (uint8_t j = 0; j < loadImage->NumLevels(); ++j)
        initialData.push_back(loadImage->Level(j));

    uint8_t numLevels_ = (uint8_t)initialData.size();
    if (!loadImage->IsCompressed())
        numLevels_ = 0; // Request mip generation

    Define(TEX_2D, loadImage->Size(), loadImage->Format(), 1, numLevels_, initialData.data());
    // The load image will go out of scope and be deleted now
}

void Texture::ApplySampler()
{
    samplerDirty = false;

    if (!texture)
        return;

    ForceBind();

    switch (filter)
    {
    case FILTER_POINT:
    case COMPARE_POINT:
        glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        break;

    case FILTER_BILINEAR:
    case COMPARE_BILINEAR:
        if (numLevels < 2)
            glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        else
            glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_NEAREST);
        glTexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        break;

    case FILTER_ANISOTROPIC:
    case FILTER_TRILINEAR:
    case COMPARE_ANISOTROPIC:
    case COMPARE_TRILINEAR:
        if (numLevels < 2)
            glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        else
            glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        break;

    default:
        break;
    }

    glTexParameteri(target, GL_TEXTURE_WRAP_S, glWrapModes[address]);
    glTexParameteri(target, GL_TEXTURE_WRAP_T, glWrapModes[address]);
    glTexParameteri(target, GL_TEXTURE_WRAP_R, glWrapModes[address]);

    glTexParameterf(target, GL_TEXTURE_MIN_LOD, minLod);
    glTexParameterf(target, GL_TEXTURE_MAX_LOD, maxLod);

#ifndef GL_ES_VERSION_3_0
    glTexParameterf(target, GL_TEXTURE_MAX_ANISOTROPY_EXT, filter == FILTER_ANISOTROPIC ? maxAnisotropy : 1.0f);
    glTexParameterfv(target, GL_TEXTURE_BORDER_COLOR, borderColor.Data());
#endif

    if (filter >= COMPARE_POINT)
    {
        glTexParameteri(target, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
        glTexParameteri(target, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    }
    else
        glTexParameteri(target, GL_TEXTURE_COMPARE_MODE, GL_NONE);
}

void Texture::BindExternal(uint8_t unit, uint32_t target, uint32_t texture)
{
    if (unit >= MAX_TEXTURE_UNITS)
        return;

    if (activeTextureUnit != unit)
    {
        glActiveTexture(GL_TEXTURE0 + (GLenum)unit);
        activeTextureUnit = unit;
    }

    if (activeTargets[unit] && activeTargets[unit] != target)
        glBindTexture(activeTargets[unit], 0);

    glBindTexture(target, texture);
    activeTargets[unit] = texture ? target : 0;
    boundTextures[unit] = nullptr;
}
