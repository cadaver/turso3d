// For conditions of distribution and use, see copyright notice in License.txt

#include "ShadowMap.h"
#include "../Gfx/FrameBuffer.h"
#include "../Gfx/Gfx.h"
#include "../Gfx/Shader.h"
#include "../Gfx/ShaderProgram.h"
#include "../Gfx/Texture.h"
#include "../Resource/Cache.h"
#include "../Resource/Image.h"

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
        fbos[i].Define(nullptr, textures[i]);
    }

    // Face selection textures do not depend on shadow map size, so define only once
    if (faceSelectionTextures[0])
        return;

    static const float faceSelectionData[2][4 * MAX_CUBE_FACES] =
    {
        {
            1.0f, 0.0f, 0.0f, 0.0f,
            1.0f, 0.0f, 0.0f, 0.0f,
            0.0f, 1.0f, 0.0f, 0.0f,
            0.0f, 1.0f, 0.0f, 0.0f,
            0.0f, 0.0f, 1.0f, 0.0f,
            0.0f, 0.0f, 1.0f, 0.0f
        },
        {
            -0.5f, -0.5f, 0.5f, 0.5f,
            0.5f, -0.5f, 0.5f, 1.5f,
            -0.5f, -0.5f, 1.5f, 0.5f,
            -0.5f, 0.5f, 1.5f, 1.5f,
            0.5f, -0.5f, 2.5f, 0.5f,
            -0.5f, -0.5f, 2.5f, 1.5f
        }
    };

    for (uint32_t i = 0; i < 2; ++i)
    {
        std::vector<ImageLevel> faces;
        for (uint32_t j = 0; j < MAX_CUBE_FACES; ++j)
            faces.push_back(ImageLevel(IntVector2(1, 1), FMT_RGBA32F, &faceSelectionData[i][4 * j]));

        faceSelectionTextures[i] = Texture::Allocate();
        faceSelectionTextures[i]->Define(TEX_CUBE, IntVector3(1, 1, MAX_CUBE_FACES), FMT_RGBA32F, 1, 1, &faces[0]);
        faceSelectionTextures[i]->DefineSampler(FILTER_POINT, ADDRESS_CLAMP);
    }
}

void ShadowMap::Reset()
{
    allocator.Reset(textures[SM_ATLAS]->Width(), textures[SM_ATLAS]->Height(), 0, 0, false);
    shadowViews.clear();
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

void ShadowMap::BindTextures()
{
    textures[SM_CASCADE]->Bind(TU_SHADOWCASCADE);
    textures[SM_ATLAS]->Bind(TU_SHADOWATLAS);
    faceSelectionTextures[0]->Bind(TU_FACESELECTION1);
    faceSelectionTextures[1]->Bind(TU_FACESELECTION2);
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
    Gfx::SetTexture(0, textures[SM_CASCADE]);
    Gfx::DrawQuad();
    Gfx::SetViewport(atlasViewport);
    Gfx::SetTexture(0, textures[SM_ATLAS]);
    Gfx::DrawQuad();
    Gfx::SetTexture(0, nullptr);

    Gfx::SetViewport(savedViewport);
}

bool ShadowMap::IsInitialized() const
{
    return textures[SM_CASCADE].Get() && textures[SM_ATLAS].Get();
}
