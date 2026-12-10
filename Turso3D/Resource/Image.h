// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Resource.h"
#include "../Base/AutoPtr.h"
#include "../Gfx/GfxDefs.h"
#include "../Math/IntVector2.h"
#include "../Math/IntVector3.h"

class Stream;

/// Description of an image's mip level data.
struct ImageLevel
{
    ImageLevel() :
        data(nullptr),
        size(IntVector3::ZERO),
        dataSize(0),
        sliceSize(0),
        rowSize(0),
        rows(0)
    {
    }

    /// Construct pointing to existing data, calculating the data sizes from the size and format.
    ImageLevel(const IntVector2& size, TextureFormat format, const void* data);
    /// Construct pointing to existing data, calculating the data sizes from the size and format.
    ImageLevel(const IntVector3& size, TextureFormat format, const void* data);

    /// Pointer to the data. Not owned.
    const uint8_t* data;
    IntVector3 size;
    /// Total data size in bytes.
    size_t dataSize;
    /// Size of one depth slice in bytes.
    size_t sliceSize;
    /// Size of one row in bytes. For compressed formats, a row of blocks.
    size_t rowSize;
    /// Number of rows. For compressed formats, rows of blocks.
    size_t rows;
};

/// CPU-based image resource, used during texture loading.
class Image : public Resource
{
    OBJECT(TYPEID_IMAGE, Image);

public:
    Image();

    static void Register();

    /// Load from a DDS, KTX or PVR file (compressed, with mip levels) or any format supported by stb_image (uncompressed, RGB converted to RGBA).
    bool Load(Stream& src) override;
    /// Save as PNG. Compressed images are not supported.
    bool Save(Stream& dest) override;

    /// Allocate uninitialized pixel data for one mip level. Compressed formats are not supported.
    void SetSize(const IntVector2& newSize, TextureFormat newFormat);
    /// Allocate uninitialized pixel data for one mip level. Compressed formats are not supported.
    void SetSize(const IntVector3& newSize, TextureFormat newFormat);
    /// Copy pixel data matching the current size and format.
    void SetData(const uint8_t* pixelData);

    IntVector3 Size() const { return size; }
    IntVector2 Size2D() const { return IntVector2(size.x, size.y); }
    int Width() const { return size.x; }
    int Height() const { return size.y; }
    int Depth() const { return size.z; }
    /// Return number of 8-bit color components, or 0 for other formats.
    size_t Components() const { return components[format]; }
    uint8_t NumLevels() const { return numLevels; }
    /// Return bytes per pixel. 0 for compressed formats.
    size_t PixelByteSize() const { return pixelByteSizes[format]; }
    bool IsCompressed() const { return ::IsCompressed(format); }
    TextureFormat Format() const { return format; }
    /// Return pixel data of all mip levels, stored consecutively.
    uint8_t* Data() const { return data; }

    /// Return size and data pointer of a mip level.
    ImageLevel Level(uint8_t index) const;
    /// Generate a half-size image from this image's first level, using a box filter. Supports uncompressed 8-bit formats only.
    bool GenerateMipImage(Image& dest) const;
    /// Decompress a mip level of a compressed image to RGBA8 into the destination buffer, which must be large enough. Return false if not compressed.
    bool DecompressLevel(uint8_t* dest, uint8_t levelIndex) const;

    /// Calculate data, slice and row sizes for a mip level.
    static void CalculateDataSize(const IntVector3& size, TextureFormat format, ImageLevel& dest);

    static const uint8_t components[];
    static const uint8_t pixelByteSizes[];

private:
    IntVector3 size;
    TextureFormat format;
    uint8_t numLevels;
    AutoArrayPtr<uint8_t> data;

    static uint8_t* DecodePixelData(Stream& src, int& width, int& height, int& depth, int& components);
    static void FreePixelData(uint8_t* pixelData);
};

