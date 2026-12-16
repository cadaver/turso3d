// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Base/AutoPtr.h"
#include "Gfx/FrameBuffer.h"
#include "Math/Vector4.h"

class ShaderProgram;
class Texture;
class View;

enum ViewBufferSSAOMode
{
    SSAO_PERSPECTIVE = 0,
    SSAO_ORTHOGRAPHIC,
    SSAO_MAX_PROGRAMS
};

/// Helper class for rendering to a window-sized framebuffer with optional multisampling and SSAO, and blitting the final result to the backbuffer.
class ViewBuffer
{
public:
    ViewBuffer();
    ~ViewBuffer();

    /// Set SSAO parameters: sample radius (x), depth difference falloff (y), strength (z) and max screen-space radius (w).
    void SetSSAOParameters(const Vector4& parameters);
    /// Update buffers to current config and window render size. Call before rendering.
    void UpdateBuffers(bool ssao, uint8_t multisample);
    /// Render a view to intermediate buffers as necessary. Leave the destination framebuffer bound for debug rendering.
    void Render(View* view);
    /// Blit to backbuffer and leave it bound.
    void Blit();

private:
    FrameBuffer viewFbo;
    FrameBuffer viewMRTFbo;
    FrameBuffer ssaoFbo;
    FrameBuffer colorOnlyFbo;
    FrameBuffer msaaResolveSrcFbo;
    FrameBuffer msaaResolveDestFbo;

    AutoPtr<Texture> colorBuffer;
    AutoPtr<Texture> normalBuffer;
    AutoPtr<Texture> depthStencilBuffer;
    AutoPtr<Texture> noiseTexture;
    AutoPtr<Texture> normalResolveBuffer;
    AutoPtr<Texture> depthResolveBuffer;
    AutoPtr<Texture> ssaoTexture;

    RefPtr<ShaderProgram> ssaoPrograms[SSAO_MAX_PROGRAMS];
    RefPtr<ShaderProgram> ssaoBlurPrograms[SSAO_MAX_PROGRAMS];

    bool ssao;
    uint8_t multisample;
    Vector4 ssaoParameters;
};