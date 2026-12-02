// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Base/AutoPtr.h"
#include "Math/Vector4.h"

class FrameBuffer;
class Shader;
class Texture;
class View;

/// Helper class for rendering to a window-sized framebuffer with optional multisampling and SSAO, while the backbuffer stays unchanged.
class ViewBuffer
{
public:
    ViewBuffer();
    ~ViewBuffer();

    /// Set SSAO parameters: sample radius (x), depth difference falloff (y), strength (z) and max screen-space radius (w).
    void SetSSAOParameters(const Vector4& parameters);
    /// Update buffers to current config and window render size. Call before rendering.
    void UpdateBuffers(bool ssao, int multisample);
    /// Render a view and blit to backbuffer, and leave the backbuffer bound for UI and debug rendering.
    void Render(View* view);

private:
    AutoPtr<FrameBuffer> viewFbo;
    AutoPtr<FrameBuffer> viewMRTFbo;
    AutoPtr<Texture> colorBuffer;
    AutoPtr<Texture> normalBuffer;
    AutoPtr<Texture> depthStencilBuffer;
    AutoPtr<Texture> noiseTexture;

    AutoPtr<FrameBuffer> ssaoFbo;
    AutoPtr<FrameBuffer> msaaResolveSrcFbo;
    AutoPtr<FrameBuffer> msaaResolveDestFbo;
    AutoPtr<Texture> normalResolveBuffer;
    AutoPtr<Texture> depthResolveBuffer;
    AutoPtr<Texture> ssaoTexture;

    RefPtr<Shader> ssaoShader;
    RefPtr<Shader> ssaoBlurShader;

    bool ssao;
    int multisample;
    Vector4 ssaoParameters;
};