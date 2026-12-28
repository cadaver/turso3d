// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "../Gfx/FrameBuffer.h"
#include "../Math/AreaAllocator.h"

static const uint32_t SM_CASCADE = 0;
static const uint32_t SM_ATLAS = 1;

static const uint32_t TU_SHADOWCASCADE = 8;
static const uint32_t TU_SHADOWATLAS = 9;
static const uint32_t TU_FACESELECTION1 = 10;
static const uint32_t TU_FACESELECTION2 = 11;

class ShaderProgram;
class Texture;
struct ShadowView;

/// Shadow texture collection (one for directional light, another for the rest). Supply to View::Update() to enable shadow rendering.
struct ShadowMap
{
public:
    ShadowMap();
    ~ShadowMap();

    /// Initialize with directional cascade size and atlas size for the rest of the shadowed lights. Format should be a depth format.
    void Init(int cascadeSize, int atlasSize, TextureFormat format);
    /// Clear the atlas allocations and shadow view list. Called by a non-temporary View each frame before shadow allocation.
    void Reset();
    /// Try reallocating a light's previous shadow rect from the atlas. This allows showing previously cached shadows.
    bool Reallocate(const IntRect& shadowRect);
    /// Allocate a shadow rect for a light from the atlas, retrying twice with halved size. If returns false, should render without shadows.
    bool Allocate(IntRect& shadowRect, IntVector2 size);
    /// Bind the shadow textures and the point light face selection textures for sampling in lighting shaders. Called by View.
    void BindTextures();
    /// Render a debug view of the shadow textures to a viewport in the current framebuffer. The viewport's width should be 3x the height (2 cascades, 1 atlas.)
    void RenderDebug(const IntRect& viewport);

    bool IsInitialized() const;

    FrameBuffer fbos[2];
    AutoPtr<Texture> textures[2];
    /// Cube textures for selecting the point light face and its position in the shadow atlas from the sampling direction.
    AutoPtr<Texture> faceSelectionTextures[2];
    AreaAllocator allocator;
    RefPtr<ShaderProgram> debugProgram;
    /// Final list of shadow views collected by all views using this shadow map.
    std::vector<ShadowView*> shadowViews;
};
