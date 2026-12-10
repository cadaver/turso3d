// For conditions of distribution and use, see copyright notice in License.txt

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_WRITE_IMPLEMENTATION

#include "../Base/ThreadSafeAllocator.h"
#include "../IO/Log.h"
#include "../IO/Stream.h"
#include "Decompress.h"

#include <stb_image.h>
#include <stb_image_write.h>
#include <cstring>

#ifndef MAKEFOURCC
#define MAKEFOURCC(ch0, ch1, ch2, ch3) ((uint32_t)(ch0) | ((uint32_t)(ch1) << 8) | ((uint32_t)(ch2) << 16) | ((uint32_t)(ch3) << 24))
#endif

#define FOURCC_DXT1 (MAKEFOURCC('D','X','T','1'))
#define FOURCC_DXT2 (MAKEFOURCC('D','X','T','2'))
#define FOURCC_DXT3 (MAKEFOURCC('D','X','T','3'))
#define FOURCC_DXT4 (MAKEFOURCC('D','X','T','4'))
#define FOURCC_DXT5 (MAKEFOURCC('D','X','T','5'))

const uint8_t Image::components[] =
{
    0,      // FMT_NONE
    1,      // FMT_R8
    2,      // FMT_RG8
    4,      // FMT_RGBA8
    0,      // FMT_R16
    0,      // FMT_RG16
    0,      // FMT_RGBA16
    0,      // FMT_R16F
    0,      // FMT_RG16F
    0,      // FMT_RGBA16F
    0,      // FMT_R32F
    0,      // FMT_RG32F
    0,      // FMT_RGB32F
    0,      // FMT_RGBA32F
    0,      // FMT_R8U,
    0,      // FMT_R16U,
    0,      // FMT_R32U,
    0,      // FMT_RG32U
    0,      // FMT_RGBA32U
    0,      // FMT_D16
    0,      // FMT_D32
    0,      // FMT_D24S8
    0,      // FMT_DXT1
    0,      // FMT_DXT3
    0,      // FMT_DXT5
    0,      // FMT_ETC1
    0,      // FMT_PVRTC_RGB_2BPP
    0,      // FMT_PVRTC_RGBA_2BPP
    0,      // FMT_PVRTC_RGB_4BPP
    0       // FMT_PVRTC_RGBA_4BPP
};

const uint8_t Image::pixelByteSizes[] =
{
    0,      // FMT_NONE
    1,      // FMT_R8
    2,      // FMT_RG8
    4,      // FMT_RGBA8
    2,      // FMT_R16
    4,      // FMT_RG16
    8,      // FMT_RGBA16
    2,      // FMT_R16F
    4,      // FMT_RG16F
    8,      // FMT_RGBA16F
    4,      // FMT_R32F
    8,      // FMT_RG32F
    12,     // FMT_RGB32F
    16,     // FMT_RGBA32F
    1,      // FMT_R8U,
    2,      // FMT_R16U,
    4,      // FMT_R32U,
    8,      // FMT_RG32U,
    16,     // FMT_RGBA32U
    2,      // FMT_D16
    4,      // FMT_D32
    4,      // FMT_D24S8
    0,      // FMT_DXT1
    0,      // FMT_DXT3
    0,      // FMT_DXT5
    0,      // FMT_ETC1
    0,      // FMT_PVRTC_RGB_2BPP
    0,      // FMT_PVRTC_RGBA_2BPP
    0,      // FMT_PVRTC_RGB_4BPP
    0       // FMT_PVRTC_RGBA_4BPP
};

static_assert(sizeof(Image::components) == FMT_PVRTC_RGBA_4BPP + 1, "Image components table size mismatch");
static_assert(sizeof(Image::pixelByteSizes) == FMT_PVRTC_RGBA_4BPP + 1, "Image pixel byte size table size mismatch");

static const TextureFormat componentsToFormat[] =
{
    FMT_NONE,
    FMT_R8,
    FMT_RG8,
    FMT_RGBA8,
    FMT_RGBA8
};

/// \cond PRIVATE
struct DDColorKey
{
    uint32_t dwColorSpaceLowValue;
    uint32_t dwColorSpaceHighValue;
};
/// \endcond

/// \cond PRIVATE
struct DDPixelFormat
{
    uint32_t dwSize;
    uint32_t dwFlags;
    uint32_t dwFourCC;
    union
    {
        uint32_t dwRGBBitCount;
        uint32_t dwYUVBitCount;
        uint32_t dwZBufferBitDepth;
        uint32_t dwAlphaBitDepth;
        uint32_t dwLuminanceBitCount;
        uint32_t dwBumpBitCount;
        uint32_t dwPrivateFormatBitCount;
    };
    union
    {
        uint32_t dwRBitMask;
        uint32_t dwYBitMask;
        uint32_t dwStencilBitDepth;
        uint32_t dwLuminanceBitMask;
        uint32_t dwBumpDuBitMask;
        uint32_t dwOperations;
    };
    union
    {
        uint32_t dwGBitMask;
        uint32_t dwUBitMask;
        uint32_t dwZBitMask;
        uint32_t dwBumpDvBitMask;
        struct
        {
            uint16_t wFlipMSTypes;
            uint16_t wBltMSTypes;
        } multiSampleCaps;
    };
    union
    {
        uint32_t dwBBitMask;
        uint32_t dwVBitMask;
        uint32_t dwStencilBitMask;
        uint32_t dwBumpLuminanceBitMask;
    };
    union
    {
        uint32_t dwRGBAlphaBitMask;
        uint32_t dwYUVAlphaBitMask;
        uint32_t dwLuminanceAlphaBitMask;
        uint32_t dwRGBZBitMask;
        uint32_t dwYUVZBitMask;
    };
};
/// \endcond

/// \cond PRIVATE
struct DDSCaps2
{
    uint32_t dwCaps;
    uint32_t dwCaps2;
    uint32_t dwCaps3;
    union
    {
        uint32_t dwCaps4;
        uint32_t dwVolumeDepth;
    };
};
/// \endcond

/// \cond PRIVATE
struct DDSurfaceDesc2
{
    uint32_t dwSize;
    uint32_t dwFlags;
    uint32_t dwHeight;
    uint32_t dwWidth;
    union
    {
        uint32_t lPitch;
        uint32_t dwLinearSize;
    };
    union
    {
        uint32_t dwBackBufferCount;
        uint32_t dwDepth;
    };
    union
    {
        uint32_t dwMipMapCount;
        uint32_t dwRefreshRate;
        uint32_t dwSrcVBHandle;
    };
    uint32_t dwAlphaBitDepth;
    uint32_t dwReserved;
    uint32_t lpSurface; // Do not define as a void pointer, as it is 8 bytes in a 64bit build
    union
    {
        DDColorKey ddckCKDestOverlay;
        uint32_t dwEmptyFaceColor;
    };
    DDColorKey ddckCKDestBlt;
    DDColorKey ddckCKSrcOverlay;
    DDColorKey ddckCKSrcBlt;
    union
    {
        DDPixelFormat ddpfPixelFormat;
        uint32_t dwFVF;
    };
    DDSCaps2 ddsCaps;
    uint32_t dwTextureStage;
};
/// \endcond

ImageLevel::ImageLevel(const IntVector2& size_, TextureFormat format, const void* data_) :
    data((uint8_t*)data_),
    size(IntVector3(size_.x, size_.y, 1)),
    dataSize(Image::pixelByteSizes[format] * size_.x * size_.y),
    sliceSize(Image::pixelByteSizes[format] * size_.x * size_.y),
    rowSize(Image::pixelByteSizes[format] * size_.x),
    rows(size_.y)
{
}

ImageLevel::ImageLevel(const IntVector3& size_, TextureFormat format, const void* data_) :
    data((uint8_t*)data_),
    size(size_),
    dataSize(Image::pixelByteSizes[format] * size_.x * size_.y * size_.z),
    sliceSize(Image::pixelByteSizes[format] * size_.x * size_.y),
    rowSize(Image::pixelByteSizes[format] * size_.x),
    rows(size_.y) 
{
}

Image::Image() :
    size(IntVector3::ZERO),
    format(FMT_NONE),
    numLevels(1)
{
}

void Image::Register()
{
    RegisterType(TypeIdStatic(), TypeNameStatic(), new ThreadSafeAllocator<Image>());
}

bool Image::Load(Stream& src)
{
    // Check for DDS, KTX or PVR compressed format
    std::string fileID = src.ReadFileID();

    if (fileID == "DDS ")
    {
        // DDS compressed format
        DDSurfaceDesc2 ddsd;
        src.Read(&ddsd, sizeof(ddsd));

        switch (ddsd.ddpfPixelFormat.dwFourCC)
        {
        case FOURCC_DXT1:
            format = FMT_DXT1;
            break;

        case FOURCC_DXT3:
            format = FMT_DXT3;
            break;

        case FOURCC_DXT5:
            format = FMT_DXT5;
            break;

        default:
            LOGERROR("Unsupported DDS format");
            return false;
        }

        size_t dataSize = src.Size() - src.Position();
        data = new uint8_t[dataSize];
        size = IntVector3(ddsd.dwWidth, ddsd.dwHeight, Max((int)ddsd.dwDepth, 1));
        numLevels = (uint8_t)(ddsd.dwMipMapCount ? ddsd.dwMipMapCount : 1);
        src.Read(data, dataSize);
    }
    else if (fileID == "\253KTX")
    {
        src.Seek(12);

        uint32_t endianness = src.Read<uint32_t>();
        uint32_t type = src.Read<uint32_t>();
        /* uint32_t typeSize = */ src.Read<uint32_t>();
        uint32_t imageFormat = src.Read<uint32_t>();
        uint32_t internalFormat = src.Read<uint32_t>();
        /* uint32_t baseInternalFormat = */ src.Read<uint32_t>();
        uint32_t imageWidth = src.Read<uint32_t>();
        uint32_t imageHeight = src.Read<uint32_t>();
        uint32_t depth = src.Read<uint32_t>();
        /* uint32_t arrayElements = */ src.Read<uint32_t>();
        uint32_t faces = src.Read<uint32_t>();
        uint32_t mipmaps = src.Read<uint32_t>();
        uint32_t keyValueBytes = src.Read<uint32_t>();

        if (endianness != 0x04030201)
        {
            LOGERROR("Big-endian KTX files not supported");
            return false;
        }

        if (type != 0 || imageFormat != 0)
        {
            LOGERROR("Uncompressed KTX files not supported");
            return false;
        }

        if (faces > 1 || depth > 1)
        {
            LOGERROR("3D or cube KTX files not supported");
            return false;
        }

        if (mipmaps == 0)
        {
            LOGERROR("KTX files without explicitly specified mipmap count not supported");
            return false;
        }

        format = FMT_NONE;
        switch (internalFormat)
        {
        case 0x83f1:
            format = FMT_DXT1;
            break;

        case 0x83f2:
            format = FMT_DXT3;
            break;

        case 0x83f3:
            format = FMT_DXT5;
            break;

        case 0x8d64:
            format = FMT_ETC1;
            break;

        case 0x8c00:
            format = FMT_PVRTC_RGB_4BPP;
            break;

        case 0x8c01:
            format = FMT_PVRTC_RGB_2BPP;
            break;

        case 0x8c02:
            format = FMT_PVRTC_RGBA_4BPP;
            break;

        case 0x8c03:
            format = FMT_PVRTC_RGBA_2BPP;
            break;
        }

        if (format == FMT_NONE)
        {
            LOGERROR("Unsupported texture format in KTX file");
            return false;
        }

        src.Seek(src.Position() + keyValueBytes);
        if (src.Size() - src.Position() < mipmaps * sizeof(uint32_t))
        {
            LOGERROR("KTX mipmap level data size exceeds file size");
            return false;
        }
        size_t dataSize = src.Size() - src.Position() - mipmaps * sizeof(uint32_t);

        data = new uint8_t[dataSize];
        size = IntVector3(imageWidth, imageHeight, 1);
        numLevels = (uint8_t)mipmaps;

        size_t dataOffset = 0;
        for (size_t i = 0; i < mipmaps; ++i)
        {
            size_t levelSize = src.Read<uint32_t>();
            if (levelSize + dataOffset > dataSize)
            {
                LOGERROR("KTX mipmap level data size exceeds file size");
                return false;
            }

            src.Read(&data[dataOffset], levelSize);
            dataOffset += levelSize;
            if (src.Position() & 3)
                src.Seek((src.Position() + 3) & ~(size_t)3);
        }
    }
    else if (fileID == "PVR\3")
    {
        /* uint32_t flags = */ src.Read<uint32_t>();
        uint32_t pixelFormatLo = src.Read<uint32_t>();
        /* uint32_t pixelFormatHi = */ src.Read<uint32_t>();
        /* uint32_t colourSpace = */ src.Read<uint32_t>();
        /* uint32_t channelType = */ src.Read<uint32_t>();
        uint32_t imageHeight = src.Read<uint32_t>();
        uint32_t imageWidth = src.Read<uint32_t>();
        uint32_t depth = src.Read<uint32_t>();
        /* uint32_t numSurfaces = */ src.Read<uint32_t>();
        uint32_t numFaces = src.Read<uint32_t>();
        uint32_t mipmapCount = src.Read<uint32_t>();
        uint32_t metaDataSize = src.Read<uint32_t>();

        if (depth > 1 || numFaces > 1)
        {
            LOGERROR("3D or cube PVR files not supported");
            return false;
        }

        if (mipmapCount == 0)
        {
            LOGERROR("PVR files without explicitly specified mipmap count not supported");
            return false;
        }

        format = FMT_NONE;
        switch (pixelFormatLo)
        {
        case 0:
            format = FMT_PVRTC_RGB_2BPP;
            break;

        case 1:
            format = FMT_PVRTC_RGBA_2BPP;
            break;

        case 2:
            format = FMT_PVRTC_RGB_4BPP;
            break;

        case 3:
            format = FMT_PVRTC_RGBA_4BPP;
            break;

        case 6:
            format = FMT_ETC1;
            break;

        case 7:
            format = FMT_DXT1;
            break;

        case 9:
            format = FMT_DXT3;
            break;

        case 11:
            format = FMT_DXT5;
            break;
        }

        if (format == FMT_NONE)
        {
            LOGERROR("Unsupported texture format in PVR file");
            return false;
        }

        src.Seek(src.Position() + metaDataSize);
        size_t dataSize = src.Size() - src.Position();

        data = new uint8_t[dataSize];
        size = IntVector3(imageWidth, imageHeight, 1);
        numLevels = (uint8_t)mipmapCount;

        src.Read(data, dataSize);
    }
    else
    {
        // Not DDS, KTX or PVR, use STBImage to load other image formats as uncompressed
        src.Seek(0);
        int imageWidth, imageHeight, imageDepth, imageComponents;
        uint8_t* pixelData = DecodePixelData(src, imageWidth, imageHeight, imageDepth, imageComponents);
        if (!pixelData)
        {
            LOGERROR("Could not load image " + src.Name() + ": " + std::string(stbi_failure_reason()));
            return false;
        }
        
        SetSize(IntVector3(imageWidth, imageHeight, imageDepth), componentsToFormat[imageComponents]);

        if (imageComponents != 3)
            SetData(pixelData);
        else
        {
            // Convert RGB to RGBA as for example Direct3D 11 does not support 24-bit formats
            AutoArrayPtr<uint8_t> rgbaData(new uint8_t[4 * imageWidth * imageHeight]);
            uint8_t* srcPtr = pixelData;
            uint8_t* destPtr = rgbaData;
            for (int i = 0; i < imageWidth * imageHeight; ++i)
            {
                *destPtr++ = *srcPtr++;
                *destPtr++ = *srcPtr++;
                *destPtr++ = *srcPtr++;
                *destPtr++ = 0xff;
            }

            SetData(rgbaData.Get());
        }

        FreePixelData(pixelData);
    }

    return true;
}

bool Image::Save(Stream& dest)
{
    if (IsCompressed())
    {
        LOGERROR("Can not save compressed image");
        return false;
    }

    if (!data)
    {
        LOGERROR("Can not save zero-sized image");
        return false;
    }

    int pixelByteSize = (int)PixelByteSize();
    if (pixelByteSize < 1 || pixelByteSize > 4)
    {
        LOGERROR("Unsupported pixel format for PNG save");
        return false;
    }

    int len;
    uint8_t *png = stbi_write_png_to_mem(data.Get(), 0, size.x, size.y, pixelByteSize, &len);
    bool success = dest.Write(png, len) == (size_t)len;
    free(png);
    return success;
}

void Image::SetSize(const IntVector2& newSize, TextureFormat newFormat)
{
    SetSize(IntVector3(newSize.x, newSize.y, 1), newFormat);
}

void Image::SetSize(const IntVector3& newSize, TextureFormat newFormat)
{
    if (newSize == size && newFormat == format)
        return;

    if (newSize.x <= 0 || newSize.y <= 0 || newSize.z <= 0)
        return;
    if (pixelByteSizes[newFormat] == 0)
        return;

    data = new uint8_t[newSize.x * newSize.y * newSize.z * pixelByteSizes[newFormat]];
    size = newSize;
    format = newFormat;
    numLevels = 1;
}

void Image::SetData(const uint8_t* pixelData)
{
    if (data && pixelData && !IsCompressed())
        memcpy(data.Get(), pixelData, size.x * size.y * size.z * PixelByteSize());
}

uint8_t* Image::DecodePixelData(Stream& src, int& width, int& height, int& depth, int& pixelByteSize)
{
    size_t dataSize = src.Size();

    AutoArrayPtr<uint8_t> buffer(new uint8_t[dataSize]);
    src.Read(buffer, dataSize);
    depth = 1;
    return stbi_load_from_memory(buffer, (int)dataSize, &width, &height, &pixelByteSize, 0);
}

void Image::FreePixelData(uint8_t* pixelData)
{
    if (!pixelData)
        return;

    stbi_image_free(pixelData);
}

bool Image::GenerateMipImage(Image& dest) const
{
    uint8_t pixelByteSize = components[format];
    if (pixelByteSize < 1 || pixelByteSize > 4)
        return false;

    IntVector3 sizeOut(Max(size.x / 2, 1), Max(size.y / 2, 1), Max(size.z / 2, 1));
    dest.SetSize(sizeOut, format);

    const uint8_t* pixelDataIn = data;
    uint8_t* pixelDataOut = dest.data;

    // \todo Actually support 3D images
    // Clamp source coordinates so that odd or 1-pixel dimensions do not read out of bounds
    int inRowSize = size.x * pixelByteSize;
    for (int y = 0; y < sizeOut.y; ++y)
    {
        const uint8_t* inUpper = &pixelDataIn[Min(y * 2, size.y - 1) * inRowSize];
        const uint8_t* inLower = &pixelDataIn[Min(y * 2 + 1, size.y - 1) * inRowSize];
        uint8_t* out = &pixelDataOut[y * sizeOut.x * pixelByteSize];

        for (int x = 0; x < sizeOut.x; ++x)
        {
            int left = Min(x * 2, size.x - 1) * pixelByteSize;
            int right = Min(x * 2 + 1, size.x - 1) * pixelByteSize;

            for (int c = 0; c < pixelByteSize; ++c)
                *out++ = ((uint32_t)inUpper[left + c] + inUpper[right + c] + inLower[left + c] + inLower[right + c]) >> 2;
        }
    }

    return true;
}

ImageLevel Image::Level(uint8_t index) const
{
    ImageLevel level;

    if (index >= numLevels)
        return level;

    size_t i = 0;
    size_t offset = 0;

    for (;;)
    {
        level.size = IntVector3(Max(size.x >> i, 1), Max(size.y >> i, 1), Max(size.z >> i, 1));
        level.data = data.Get() + offset;

        CalculateDataSize(level.size, format, level);
        if (i == index)
            return level;
             
        offset += level.dataSize;
        ++i;
    }
}

bool Image::DecompressLevel(uint8_t* dest, uint8_t index) const
{
    if (!dest)
        return false;
    if (index >= numLevels)
        return false;

    ImageLevel level = Level(index);

    switch (format)
    {
    case FMT_DXT1:
    case FMT_DXT3:
    case FMT_DXT5:
        DecompressImageDXT(dest, level.data, level.size.x, level.size.y, format);
        break;

    case FMT_ETC1:
        DecompressImageETC(dest, level.data, level.size.x, level.size.y);
        break;

    case FMT_PVRTC_RGB_2BPP:
    case FMT_PVRTC_RGBA_2BPP:
    case FMT_PVRTC_RGB_4BPP:
    case FMT_PVRTC_RGBA_4BPP:
        DecompressImagePVRTC(dest, level.data, level.size.x, level.size.y, format);
        break;

    default:
        return false;
    }

    return true;
}

void Image::CalculateDataSize(const IntVector3& size, TextureFormat format, ImageLevel& dest)
{
    if (format < FMT_DXT1)
    {
        dest.rows = size.y;
        dest.rowSize = size.x * pixelByteSizes[format];
        dest.sliceSize = dest.rows * dest.rowSize;
        dest.dataSize = size.z * dest.sliceSize;
    }
    else if (format < FMT_PVRTC_RGB_2BPP)
    {
        uint8_t blockSize = (format == FMT_DXT1 || format == FMT_ETC1) ? 8 : 16;
        dest.rows = (size.y + 3) / 4;
        dest.rowSize = ((size.x + 3) / 4) * blockSize;
        dest.sliceSize = dest.rows * dest.rowSize;
        dest.dataSize = size.z * dest.sliceSize;
    }
    else
    {
        uint8_t blockSize = format < FMT_PVRTC_RGB_4BPP ? 2 : 4;
        uint32_t dataWidth = Max(size.x, blockSize == 2 ? 16 : 8);
        dest.rows = Max(size.y, 8);
        dest.sliceSize = (dataWidth * size.z * dest.rows * blockSize + 7) >> 3;
        dest.rowSize = dest.sliceSize / dest.rows;
        dest.dataSize = size.z * dest.sliceSize;
    }
}
