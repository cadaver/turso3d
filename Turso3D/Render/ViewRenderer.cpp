// For conditions of distribution and use, see copyright notice in License.txt

#include "ViewRenderer.h"
#include "../Gfx/FrameBuffer.h"
#include "../Gfx/Gfx.h"
#include "../Gfx/Shader.h"
#include "../Gfx/ShaderProgram.h"
#include "../Gfx/Texture.h"
#include "../Math/Random.h"
#include "../Render/Camera.h"
#include "../Render/DebugRenderer.h"
#include "../Render/LightEnvironment.h"
#include "../Render/View.h"
#include "../Resource/Cache.h"
#include "../Resource/Image.h"
#include "../Scene/Scene.h"

static const char* ssaoFSDefines[] = {
    "",
    "ORTHOGRAPHIC",
    nullptr
};

ViewRenderer::ViewRenderer()
{
}

ViewRenderer::~ViewRenderer()
{
}

void ViewRenderer::Render(FrameBuffer* dest, View* view, DebugRenderer* debug, uint8_t multisample, float depthBiasMul, float slopeScaleBiasMul)
{
    Scene* scene = view ? view->GetScene() : nullptr;
    if (!scene)
        return;

    view->RenderShadowMaps(depthBiasMul, slopeScaleBiasMul);
    view->RenderLinkedViews();

    // If destination specified, use its multisample setting. Destination with no color texture can not be rendered to
    if (dest)
    {
        if (!dest->ColorTexture())
            return;
        else
            multisample = dest->ColorTexture()->Multisample();
    }

    // One-time init
    if (!colorTexture)
        InitGfxObjects();

    LightEnvironment* lightEnvironment = scene->GetLightEnvironment();
    Camera* camera = view->GetCamera();

    IntVector2 size = dest ? dest->Size() : Gfx::RenderSize();
    IntVector2 halfSize(size.x / 2, size.y / 2);

    bool ssao = lightEnvironment->SSAO();
    ViewRendererSSAOMode ssaoMode = camera->IsOrthographic() ? SSAO_ORTHOGRAPHIC : SSAO_PERSPECTIVE;
    ShaderProgram* ssaoProgram = ssaoPrograms[ssaoMode];
    ShaderProgram* ssaoBlurProgram = ssaoBlurPrograms[ssaoMode];
    if (ssao && (!ssaoProgram || !ssaoBlurProgram))
        ssao = false;

    Texture* destDepthStencil = dest ? dest->DepthStencilTexture() : nullptr;
    Texture* effectiveDepthStencil = destDepthStencil ? destDepthStencil : depthTexture.Get();

    bool needBlit = (ssao && (!dest || !destDepthStencil)) || (!dest && multisample > 1);
    bool viewFbosChanged = false;

    if (needBlit)
    {
        if (colorTexture->Size2D() != size || colorTexture->Multisample() != multisample)
        {
            colorTexture->Define(TEX_2D, size, FMT_RGBA8, multisample);
            colorTexture->DefineSampler(FILTER_BILINEAR, ADDRESS_CLAMP);
            depthTexture->Define(TEX_2D, size, FMT_D32, multisample);
            depthTexture->DefineSampler(FILTER_BILINEAR, ADDRESS_CLAMP);
            viewFbo.Define(colorTexture, depthTexture);
            viewFbosChanged = true;
        }
    }

    if (ssao)
    {
        if (ssaoTexture->Size2D() != halfSize)
        {
            ssaoTexture->Define(TEX_2D, halfSize, FMT_RG32F, 1, 1);
            ssaoTexture->DefineSampler(FILTER_POINT, ADDRESS_CLAMP);
            ssaoFbo.Define(ssaoTexture, nullptr);
        }
        if (normalTexture->Size2D() != size || normalTexture->Multisample() != multisample)
        {
            normalTexture->Define(TEX_2D, size, FMT_RGBA8, multisample);
            normalTexture->DefineSampler(FILTER_BILINEAR, ADDRESS_CLAMP);
            viewFbosChanged = true;
        }

        // If using multisampling, resolve depth and normals into non-multisampled textures for SSAO
        if (multisample > 1)
        {
            if (normalResolveTexture->Size2D() != size)
            {
                normalResolveTexture->Define(TEX_2D, size, FMT_RGBA8);
                normalResolveTexture->DefineSampler(FILTER_BILINEAR, ADDRESS_CLAMP);
                depthResolveTexture->Define(TEX_2D, size, FMT_D32);
                depthResolveTexture->DefineSampler(FILTER_BILINEAR, ADDRESS_CLAMP);
                msaaResolveSrcFbo.Define(normalTexture, effectiveDepthStencil);
                msaaResolveDestFbo.Define(normalResolveTexture, depthResolveTexture);
            }
        }
        else
        {
            // When multisampling is switched off, destroy GPU-side resolve textures and framebuffer objects to free memory
            msaaResolveSrcFbo.FreeGPU();
            msaaResolveDestFbo.FreeGPU();
            depthResolveTexture->FreeGPU();
            normalResolveTexture->FreeGPU();
        }

        Texture* effectiveColor = dest ? dest->ColorTexture() : colorTexture.Get();

        if (viewFbosChanged || viewMRTFbo.ColorTexture() != effectiveColor)
        {
            // Redefine MRT framebuffer (simultaneous color and normal rendering) if destination changed
            std::vector<Texture*> mrt;
            mrt.push_back(effectiveColor);
            mrt.push_back(normalTexture);
            viewMRTFbo.Define(mrt, effectiveDepthStencil);

            // Color-only framebuffer for applying SSAO, as the SSAO blur samples the depth buffer
            colorOnlyFbo.Define(effectiveColor, nullptr);
        }
    }

    // The default opaque shaders can write both color (first RT) and view-space normals (second RT).
    // If going to render SSAO, bind both rendertargets, else just the color RT
    if (ssao)
        Gfx::SetFrameBuffer(&viewMRTFbo);
    else if (needBlit)
        Gfx::SetFrameBuffer(&viewFbo);
    else
        Gfx::SetFrameBuffer(dest);

    IntRect viewRect = IntRect(0, 0, size.x, size.y);
    Gfx::SetViewport(viewRect);
    view->RenderOpaque();

    // For SSAO, first sample the normals and depth buffer, then apply a blurred SSAO result that darkens the opaque geometry
    if (ssao)
    {
        float farClip = camera->FarClip();
        float nearClip = camera->NearClip();
        Vector3 nearVec, farVec;
        camera->FrustumSize(nearVec, farVec);

        // Resolve multisampled depth and normals before rendering and use the resolved textures for SSAO sampling
        if (multisample > 1)
            Gfx::Blit(&msaaResolveDestFbo, viewRect, &msaaResolveSrcFbo, viewRect, true, true, FILTER_POINT);

        Gfx::SetFrameBuffer(&ssaoFbo);
        Gfx::SetViewport(IntRect(0, 0, ssaoTexture->Width(), ssaoTexture->Height()));
        Gfx::SetProgram(ssaoProgram);
        Gfx::SetUniform(ssaoProgram, "noiseInvSize", Vector2(ssaoTexture->Width() / 4.0f, ssaoTexture->Height() / 4.0f));
        Gfx::SetUniform(ssaoProgram, "screenInvSize", Vector2(1.0f / normalTexture->Width(), 1.0f / normalTexture->Height()));
        Gfx::SetUniform(ssaoProgram, "frustumSize", Vector4(farVec, (float)size.y / (float)size.x));
        Gfx::SetUniform(ssaoProgram, "aoParameters", lightEnvironment->SSAOParameters());
        Gfx::SetUniform(ssaoProgram, "depthReconstruct", Vector2(farClip / (farClip - nearClip), -nearClip / (farClip - nearClip)));
        Gfx::SetTexture(0, multisample > 1 ? depthResolveTexture.Get() : effectiveDepthStencil);
        Gfx::SetTexture(1, multisample > 1 ? normalResolveTexture.Get() : normalTexture.Get());
        Gfx::SetTexture(2, noiseTexture);
        Gfx::SetRenderState(BLEND_REPLACE, CULL_NONE, CMP_ALWAYS, true, false);
        Gfx::DrawQuad();
        Gfx::SetTexture(1, nullptr);
        Gfx::SetTexture(2, nullptr);

        Gfx::SetFrameBuffer(&colorOnlyFbo);
        Gfx::SetViewport(viewRect);
        Gfx::SetProgram(ssaoBlurProgram);
        Gfx::SetUniform(ssaoBlurProgram, "depthReconstruct", Vector2(farClip / (farClip - nearClip), -nearClip / (farClip - nearClip)));
        Gfx::SetTexture(0, ssaoTexture);
        Gfx::SetTexture(1, multisample > 1 ? depthResolveTexture.Get() : effectiveDepthStencil);
        Gfx::SetRenderState(BLEND_MULTIPLY, CULL_NONE, CMP_ALWAYS, true, false);
        Gfx::DrawQuad();
        Gfx::SetTexture(0, nullptr);
        Gfx::SetTexture(1, nullptr);
    }

    // Render alpha geometry. Now only the color rendertarget is needed
    Gfx::SetFrameBuffer(needBlit ? &viewFbo : dest);
    Gfx::SetViewport(viewRect);
    view->RenderAlpha();

    // Render debug geometry before blit so that depth test can be used
    if (debug)
        debug->Render();

    if (needBlit)
        Gfx::Blit(dest, viewRect, &viewFbo, viewRect, true, false, FILTER_POINT);
}

void ViewRenderer::InitGfxObjects()
{
    // Rendering result framebuffers and textures
    colorTexture = Texture::Allocate();
    normalTexture = Texture::Allocate();
    depthTexture = Texture::Allocate();

    // Extra buffers needed for SSAO and multisampling resolve when using SSAO with multisampling
    normalResolveTexture = Texture::Allocate();
    depthResolveTexture = Texture::Allocate();
    ssaoTexture = Texture::Allocate();

    // Random noise texture for SSAO
    unsigned char noiseData[4 * 4 * 4];
    for (int i = 0; i < 4 * 4; ++i)
    {
        Vector3 noiseVec(Random() * 2.0f - 1.0f, Random() * 2.0f - 1.0f, Random() * 2.0f - 1.0f);
        noiseVec.Normalize();

        noiseData[i * 4 + 0] = (unsigned char)(noiseVec.x * 127.0f + 128.0f);
        noiseData[i * 4 + 1] = (unsigned char)(noiseVec.y * 127.0f + 128.0f);
        noiseData[i * 4 + 2] = (unsigned char)(noiseVec.z * 127.0f + 128.0f);
        noiseData[i * 4 + 3] = 0;
    }

    ImageLevel noiseDataLevel(IntVector2(4, 4), FMT_RGBA8, &noiseData[0]);
    noiseTexture = Texture::Allocate();
    noiseTexture->Define(TEX_2D, IntVector2(4, 4), FMT_RGBA8, 1, 1, &noiseDataLevel);
    noiseTexture->DefineSampler(FILTER_POINT);

    Shader* ssaoShader = Cache::Load<Shader>("Shaders/SSAO.glsl");
    Shader* ssaoBlurShader = Cache::Load<Shader>("Shaders/SSAOBlur.glsl");

    if (ssaoShader && ssaoBlurShader)
    {
        for (uint8_t i = 0; i < (uint8_t)SSAO_MAX_PROGRAMS; ++i)
        {
            ssaoPrograms[i] = ssaoShader->CreateProgram("", ssaoFSDefines[i]);
            ssaoBlurPrograms[i] = ssaoBlurShader->CreateProgram("", ssaoFSDefines[i]);
        }
    }
}