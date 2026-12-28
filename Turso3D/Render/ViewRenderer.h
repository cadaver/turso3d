// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "../Base/AutoPtr.h"
#include "../Gfx/FrameBuffer.h"
#include "../Math/Vector4.h"

class DebugRenderer;
class ShaderProgram;
class Texture;
class View;

enum ViewRendererSSAOMode
{
    SSAO_PERSPECTIVE = 0,
    SSAO_ORTHOGRAPHIC,
    SSAO_MAX_PROGRAMS
};

/// Helper class for rendering a View to a destination framebuffer with post-processing (from the scene's LightEnvironment) and optional multisampling.
class ViewRenderer
{
public:
    ViewRenderer();
    ~ViewRenderer();

    /// Render an updated view, including its shadow maps and linked views. Null destination uses the backbuffer. Supply the debug renderer to draw debug geometry before blitting. Multisample parameter only applies with the backbuffer, otherwise the destination's multisample setting is respected.
    void Render(FrameBuffer* dest, View* view, DebugRenderer* debug = nullptr, uint8_t multisample = 1, float depthBiasMul = 1.0f, float slopeScaleBiasMul = 1.0f);

private:
    void InitGfxObjects();

    FrameBuffer viewFbo;
    FrameBuffer viewMRTFbo;
    FrameBuffer ssaoFbo;
    FrameBuffer colorOnlyFbo;
    FrameBuffer msaaResolveSrcFbo;
    FrameBuffer msaaResolveDestFbo;

    AutoPtr<Texture> colorTexture;
    AutoPtr<Texture> normalTexture;
    AutoPtr<Texture> depthTexture;
    AutoPtr<Texture> noiseTexture;
    AutoPtr<Texture> normalResolveTexture;
    AutoPtr<Texture> depthResolveTexture;
    AutoPtr<Texture> ssaoTexture;

    RefPtr<ShaderProgram> ssaoPrograms[SSAO_MAX_PROGRAMS];
    RefPtr<ShaderProgram> ssaoBlurPrograms[SSAO_MAX_PROGRAMS];
};