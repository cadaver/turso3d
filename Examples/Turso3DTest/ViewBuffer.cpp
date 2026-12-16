// For conditions of distribution and use, see copyright notice in License.txt

#include "ViewBuffer.h"
#include "Gfx/FrameBuffer.h"
#include "Gfx/Gfx.h"
#include "Gfx/Shader.h"
#include "Gfx/ShaderProgram.h"
#include "Gfx/Texture.h"
#include "Math/Random.h"
#include "Render/Camera.h"
#include "Render/View.h"
#include "Resource/Cache.h"
#include "Resource/Image.h"

static const char* ssaoFSDefines[] = {
    "",
    "ORTHOGRAPHIC",
    nullptr
};

ViewBuffer::ViewBuffer() :
    ssao(false),
    multisample(1),
    ssaoParameters(Vector4(0.15f, 1.0f, 0.2f, 0.15f))
{
    // Rendering result framebuffers and textures
    colorBuffer = Texture::Allocate();
    normalBuffer = Texture::Allocate();
    depthStencilBuffer = Texture::Allocate();

    // Extra buffers needed for SSAO and multisampling resolve when using SSAO with multisampling
    normalResolveBuffer = Texture::Allocate();
    depthResolveBuffer = Texture::Allocate();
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

ViewBuffer::~ViewBuffer()
{
}

void ViewBuffer::SetSSAOParameters(const Vector4& parameters)
{
    ssaoParameters = parameters;
}

void ViewBuffer::UpdateBuffers(bool ssao_, uint8_t multisample_)
{
    // Recreate rendertarget textures if window resolution changed
    int width = Gfx::RenderWidth();
    int height = Gfx::RenderHeight();

    ssao = ssao_;
    multisample = multisample_ ? multisample_ : 1;

    for (uint8_t i = 0; i < (uint8_t)SSAO_MAX_PROGRAMS; ++i)
    {
        if (!ssaoPrograms[i] || !ssaoBlurPrograms[i])
        {
            ssao = false;
            break;
        }
    }

    if (colorBuffer->Width() != width || colorBuffer->Height() != height || colorBuffer->Multisample() != multisample)
    {
        colorBuffer->Define(TEX_2D, IntVector2(width, height), FMT_RGBA8, multisample);
        colorBuffer->DefineSampler(FILTER_BILINEAR, ADDRESS_CLAMP);
        depthStencilBuffer->Define(TEX_2D, IntVector2(width, height), FMT_D32, multisample);
        depthStencilBuffer->DefineSampler(FILTER_BILINEAR, ADDRESS_CLAMP);
        normalBuffer->Define(TEX_2D, IntVector2(width, height), FMT_RGBA8, multisample);
        normalBuffer->DefineSampler(FILTER_BILINEAR, ADDRESS_CLAMP);
        viewFbo.Define(colorBuffer, depthStencilBuffer);
        // Color-only framebuffer for applying SSAO, as the SSAO blur samples the depth buffer
        colorOnlyFbo.Define(colorBuffer, nullptr);

        std::vector<Texture*> mrt;
        mrt.push_back(colorBuffer.Get());
        mrt.push_back(normalBuffer.Get());
        viewMRTFbo.Define(mrt, depthStencilBuffer);

        if (multisample > 1)
        {
            // If using multisampling, resolve depth and normals into non-multisampled textures for screen effects like SSAO
            normalResolveBuffer->Define(TEX_2D, IntVector2(width, height), FMT_RGBA8);
            normalResolveBuffer->DefineSampler(FILTER_BILINEAR, ADDRESS_CLAMP);
            depthResolveBuffer->Define(TEX_2D, IntVector2(width, height), FMT_D32);
            depthResolveBuffer->DefineSampler(FILTER_BILINEAR, ADDRESS_CLAMP);
            msaaResolveSrcFbo.Define(normalBuffer, depthStencilBuffer);
            msaaResolveDestFbo.Define(normalResolveBuffer, depthResolveBuffer);
        }
        else
        {
            // When multisampling switched off, destroy the GPU-side resolve textures and framebuffer objects to free up memory
            msaaResolveSrcFbo.FreeGPU();
            msaaResolveDestFbo.FreeGPU();
            depthResolveBuffer->FreeGPU();
            normalResolveBuffer->FreeGPU();
        }
    }

    // Similarly recreate SSAO texture if needed
    if (ssao && (ssaoTexture->Width() != colorBuffer->Width() / 2 || ssaoTexture->Height() != colorBuffer->Height() / 2))
    {
        // Red channel stores occlusion, green channel the linear depth it was calculated for (used in bilateral blur)
        ssaoTexture->Define(TEX_2D, IntVector2(colorBuffer->Width() / 2, colorBuffer->Height() / 2), FMT_RG32F, 1, 1);
        ssaoTexture->DefineSampler(FILTER_POINT, ADDRESS_CLAMP);
        ssaoFbo.Define(ssaoTexture, nullptr);
    }
}

void ViewBuffer::Render(View* view)
{
    // The default opaque shaders can write both color (first RT) and view-space normals (second RT).
    // If going to render SSAO, bind both rendertargets, else just the color RT
    if (ssao)
        Gfx::SetFrameBuffer(&viewMRTFbo);
    else
        Gfx::SetFrameBuffer(&viewFbo);

    int width = Gfx::RenderWidth();
    int height = Gfx::RenderHeight();
    IntRect fullRect = IntRect(0, 0, width, height);
    Gfx::SetViewport(fullRect);
    view->RenderOpaque();

    // For SSAO, first sample the normals and depth buffer, then apply a blurred SSAO result that darkens the opaque geometry
    if (ssao)
    {
        Camera* camera = view->GetCamera();

        float farClip = camera->FarClip();
        float nearClip = camera->NearClip();
        Vector3 nearVec, farVec;
        camera->FrustumSize(nearVec, farVec);

        ShaderProgram* ssaoProgram = ssaoPrograms[!camera->IsOrthographic() ? SSAO_PERSPECTIVE : SSAO_ORTHOGRAPHIC];
        ShaderProgram* ssaoBlurProgram = ssaoBlurPrograms[!camera->IsOrthographic() ? SSAO_PERSPECTIVE : SSAO_ORTHOGRAPHIC];

        // Resolve multisampled depth and normals before rendering and use the resolved textures for SSAO sampling
        if (multisample > 1)
            Gfx::Blit(&msaaResolveDestFbo, IntRect(0, 0, width, height), &msaaResolveSrcFbo, IntRect(0, 0, width, height), true, true, FILTER_POINT);

        Gfx::SetFrameBuffer(&ssaoFbo);
        Gfx::SetViewport(IntRect(0, 0, ssaoTexture->Width(), ssaoTexture->Height()));
        Gfx::SetProgram(ssaoProgram);
        Gfx::SetUniform(ssaoProgram, "noiseInvSize", Vector2(ssaoTexture->Width() / 4.0f, ssaoTexture->Height() / 4.0f));
        Gfx::SetUniform(ssaoProgram, "screenInvSize", Vector2(1.0f / colorBuffer->Width(), 1.0f / colorBuffer->Height()));
        Gfx::SetUniform(ssaoProgram, "frustumSize", Vector4(farVec, (float)height / (float)width));
        Gfx::SetUniform(ssaoProgram, "aoParameters", ssaoParameters);
        Gfx::SetUniform(ssaoProgram, "depthReconstruct", Vector2(farClip / (farClip - nearClip), -nearClip / (farClip - nearClip)));
        Gfx::SetTexture(0, multisample > 1 ? depthResolveBuffer : depthStencilBuffer);
        Gfx::SetTexture(1, multisample > 1 ? normalResolveBuffer : normalBuffer);
        Gfx::SetTexture(2, noiseTexture);
        Gfx::SetRenderState(BLEND_REPLACE, CULL_NONE, CMP_ALWAYS, true, false);
        Gfx::DrawQuad();
        Gfx::SetTexture(1, nullptr);
        Gfx::SetTexture(2, nullptr);

        Gfx::SetFrameBuffer(&colorOnlyFbo);
        Gfx::SetViewport(fullRect);
        Gfx::SetProgram(ssaoBlurProgram);
        Gfx::SetUniform(ssaoBlurProgram, "depthReconstruct", Vector2(farClip / (farClip - nearClip), -nearClip / (farClip - nearClip)));
        Gfx::SetTexture(0, ssaoTexture);
        Gfx::SetTexture(1, multisample > 1 ? depthResolveBuffer : depthStencilBuffer);
        Gfx::SetRenderState(BLEND_MULTIPLY, CULL_NONE, CMP_ALWAYS, true, false);
        Gfx::DrawQuad();
        Gfx::SetTexture(0, nullptr);
        Gfx::SetTexture(1, nullptr);
    }

    // Render alpha geometry. Now only the color rendertarget is needed
    Gfx::SetFrameBuffer(&viewFbo);
    Gfx::SetViewport(fullRect);
    view->RenderAlpha();
}

void ViewBuffer::Blit()
{
    int width = Gfx::RenderWidth();
    int height = Gfx::RenderHeight();
    IntRect fullRect = IntRect(0, 0, width, height);

    Gfx::Blit(nullptr, IntRect(0, 0, width, height), &viewFbo, IntRect(0, 0, width, height), true, false, FILTER_POINT);
    Gfx::SetFrameBuffer(nullptr);
    Gfx::SetViewport(fullRect);
}
