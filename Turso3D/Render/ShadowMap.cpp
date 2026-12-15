// For conditions of distribution and use, see copyright notice in License.txt

#include "ShadowMap.h"
#include "../Gfx/FrameBuffer.h"
#include "../Gfx/Gfx.h"
#include "../Gfx/Shader.h"
#include "../Gfx/ShaderProgram.h"
#include "../Gfx/Texture.h"
#include "../Resource/Cache.h"

ShadowMap::ShadowMap()
{
}

ShadowMap::~ShadowMap()
{
}

void ShadowMap::Init(int cascadeSize, int atlasSize, TextureFormat format)
{
    for (uint32_t i = 0; i < 2; ++i)
    {
        if (!textures[i])
            textures[i] = Texture::Allocate();

        textures[i]->Define(TEX_2D, i == SM_CASCADE ? IntVector2(cascadeSize * 2, cascadeSize) : IntVector2(atlasSize, atlasSize), format);
        textures[i]->DefineSampler(COMPARE_BILINEAR, ADDRESS_CLAMP);
        buffers[i].Define(nullptr, textures[i]);
    }
}

void ShadowMap::Reset()
{
    allocator.Reset(textures[SM_ATLAS]->Width(), textures[SM_ATLAS]->Height(), 0, 0, false);
}

bool ShadowMap::Reallocate(const IntRect& shadowRect)
{
    return allocator.AllocateSpecific(shadowRect);
}

bool ShadowMap::Allocate(IntRect& shadowRect, IntVector2 size)
{
    int retries = 3;

    while (retries--)
    {
        if (allocator.Allocate(size.x, size.y, shadowRect.left, shadowRect.top))
        {
            shadowRect.right = shadowRect.left + size.x;
            shadowRect.bottom = shadowRect.top + size.y;
            return true;
        }

        size /= 2;
    }

    return false;
}

void ShadowMap::RenderDebug(const IntRect& viewport)
{
    if (!debugProgram)
    {
        Shader* shader = Cache::Load<Shader>("Shaders/DebugShadow.glsl");
        if (!shader)
            return;
        debugProgram = shader->CreateProgram();
    }

    IntRect savedViewport = Gfx::Viewport();

    IntRect cascadeViewport(viewport.left, viewport.top, viewport.right - viewport.Width() / 3, viewport.bottom);
    IntRect atlasViewport(cascadeViewport.right, viewport.top, viewport.right, viewport.bottom);

    Gfx::SetViewport(cascadeViewport);
    Gfx::SetRenderState(BLEND_REPLACE, CULL_NONE, CMP_ALWAYS, true, false);
    Gfx::SetProgram(debugProgram);
    Gfx::SetTexture(0, textures[0]);
    Gfx::DrawQuad();
    Gfx::SetViewport(atlasViewport);
    Gfx::SetTexture(0, textures[1]);
    Gfx::DrawQuad();
    Gfx::SetTexture(0, nullptr);

    Gfx::SetViewport(savedViewport);
}

bool ShadowMap::IsInitialized() const
{
    return textures[SM_CASCADE].Get() && textures[SM_ATLAS].Get();
}
