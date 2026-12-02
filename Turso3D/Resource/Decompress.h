// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Image.h"

/// Helper function, decompress DXT image data.
void DecompressImageDXT(uint8_t* dest, const void* blocks, int width, int height, TextureFormat format);
/// Helper function, decompress ETC image data.
void DecompressImageETC(uint8_t* dest, const void* blocks, int width, int height);
/// Helper function, decompress PVRTC image data.
void DecompressImagePVRTC(uint8_t* dest, const void* blocks, int width, int height, TextureFormat format);
