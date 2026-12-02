// For conditions of distribution and use, see copyright notice in License.txt

#include "FrameBuffer.h"
#include "Gfx.h"
#include "GLHeaders.h"
#include "RenderBuffer.h"
#include "Texture.h"
#include "../IO/Log.h"

#include <tracy/Tracy.hpp>

static FrameBuffer* boundDrawBuffer = nullptr;
static FrameBuffer* boundReadBuffer = nullptr;

FrameBuffer::FrameBuffer() :
    colorTexture(nullptr),
    depthStencilTexture(nullptr),
    buffer(0)
{
}

FrameBuffer::~FrameBuffer()
{
    // Context may be gone at destruction time. In this case just no-op the cleanup
    if (Gfx::IsInitialized())
        FreeGPU();
}

void FrameBuffer::Register()
{
    RegisterType<FrameBuffer>();
}

bool FrameBuffer::Define(RenderBuffer* colorBuffer, RenderBuffer* depthStencilBuffer)
{
    ZoneScoped;

    size = IntVector2::ZERO;
    colorTexture = nullptr;
    depthStencilTexture = nullptr;

    if (!Create())
        return false;

    GLenum drawBufferId = GL_NONE;

    if (colorBuffer)
    {
        size = colorBuffer->Size();
        drawBufferId = GL_COLOR_ATTACHMENT0;
        glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, colorBuffer->GPUBuffer());

    }
    else
        glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, 0);

    glDrawBuffers(1, &drawBufferId);

    if (depthStencilBuffer)
    {
        if (size != IntVector2::ZERO && size != depthStencilBuffer->Size())
            LOGWARNING("Framebuffer color and depth dimensions don't match");
        else
            size = depthStencilBuffer->Size();

        glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depthStencilBuffer->GPUBuffer());
        glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, depthStencilBuffer->Format() == FMT_D24S8 ? depthStencilBuffer->GPUBuffer() : 0);
    }
    else
    {
        glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, 0);
        glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, 0);
    }

    LOGDEBUGF("Defined framebuffer width %d height %d", size.x, size.y);
    return true;
}

bool FrameBuffer::Define(Texture* colorTexture_, Texture* depthStencilTexture_)
{
    ZoneScoped;

    size = IntVector2::ZERO;
    colorTexture = nullptr;
    depthStencilTexture = nullptr;

    if (!Create())
        return false;

    colorTexture = colorTexture_;
    depthStencilTexture = depthStencilTexture_;

    GLenum drawBufferId = GL_NONE;

    if (colorTexture && colorTexture->TexType() == TEX_2D)
    {
        size = colorTexture->Size2D();
        drawBufferId = GL_COLOR_ATTACHMENT0;
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, colorTexture->GPUTarget(), colorTexture->GPUTexture(), 0);
    }
    else
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);

    glDrawBuffers(1, &drawBufferId);

    if (depthStencilTexture)
    {
        if (size != IntVector2::ZERO && size != depthStencilTexture->Size2D())
            LOGWARNING("Framebuffer color and depth dimensions don't match");
        else
            size = depthStencilTexture->Size2D();

        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, depthStencilTexture->GPUTarget(), depthStencilTexture->GPUTexture(), 0);
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, depthStencilTexture->GPUTarget(), depthStencilTexture->Format() == FMT_D24S8 ? depthStencilTexture->GPUTexture() : 0, 0);
    }
    else
    {
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, 0, 0);
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_TEXTURE_2D, 0, 0);
    }

    LOGDEBUGF("Defined framebuffer width %d height %d", size.x, size.y);
    return true;
}

bool FrameBuffer::Define(Texture* colorTexture_, uint8_t cubeMapFace, Texture* depthStencilTexture_)
{
    ZoneScoped;

    size = IntVector2::ZERO;
    colorTexture = nullptr;
    depthStencilTexture = nullptr;

    if (!Create())
        return false;

    colorTexture = colorTexture_;
    depthStencilTexture = depthStencilTexture_;

    GLenum drawBufferId = GL_NONE;

    if (colorTexture && colorTexture->TexType() == TEX_CUBE)
    {
        size = colorTexture->Size2D();
        drawBufferId = GL_COLOR_ATTACHMENT0;
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_CUBE_MAP_POSITIVE_X + (GLenum)cubeMapFace, colorTexture->GPUTexture(), 0);
    }
    else
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);

    glDrawBuffers(1, &drawBufferId);

    if (depthStencilTexture)
    {
        if (size != IntVector2::ZERO && size != depthStencilTexture->Size2D())
            LOGWARNING("Framebuffer color and depth dimensions don't match");
        else
            size = depthStencilTexture->Size2D();

        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, depthStencilTexture->GPUTarget(), depthStencilTexture->GPUTexture(), 0);
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, depthStencilTexture->GPUTarget(), depthStencilTexture->Format() == FMT_D24S8 ? depthStencilTexture->GPUTexture() : 0, 0);
    }
    else
    {
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, 0, 0);
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_TEXTURE_2D, 0, 0);
    }

    LOGDEBUGF("Defined framebuffer width %d height %d from cube texture", size.x, size.y);
    return true;
}

bool FrameBuffer::Define(const std::vector<Texture*>& colorTextures, Texture* depthStencilTexture_)
{
    ZoneScoped;

    size = IntVector2::ZERO;
    colorTexture = nullptr;
    depthStencilTexture = nullptr;

    if (!Create())
        return false;

    colorTexture = colorTextures.size() ? colorTextures[0] : nullptr;
    depthStencilTexture = depthStencilTexture_;

    std::vector<GLenum> drawBufferIds;

    for (uint32_t i = 0; i < colorTextures.size(); ++i)
    {
        if (colorTextures[i] && colorTextures[i]->TexType() == TEX_2D)
        {
            if (size != IntVector2::ZERO && size != colorTextures[i]->Size2D())
                LOGWARNING("Framebuffer color dimensions don't match");
            else
                size = colorTextures[i]->Size2D();

            drawBufferIds.push_back(GL_COLOR_ATTACHMENT0 + (GLenum)i);
            glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + (GLenum)i, colorTextures[i]->GPUTarget(), colorTextures[i]->GPUTexture(), 0);
        }
        else
            glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + (GLenum)i, GL_TEXTURE_2D, 0, 0);
    }

    if (!drawBufferIds.size())
        drawBufferIds.push_back(GL_NONE);

    glDrawBuffers((GLsizei)drawBufferIds.size(), drawBufferIds.data());

    if (depthStencilTexture)
    {
        if (size != IntVector2::ZERO && size != depthStencilTexture->Size2D())
            LOGWARNING("Framebuffer color and depth dimensions don't match");
        else
            size = depthStencilTexture->Size2D();

        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, depthStencilTexture->GPUTarget(), depthStencilTexture->GPUTexture(), 0);
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, depthStencilTexture->GPUTarget(), depthStencilTexture->Format() == FMT_D24S8 ? depthStencilTexture->GPUTexture() : 0, 0);
    }
    else
    {
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, 0, 0);
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_TEXTURE_2D, 0, 0);
    }

    LOGDEBUGF("Defined MRT framebuffer width %d height %d", size.x, size.y);
    return true;
}

void FrameBuffer::Bind()
{
    if (!buffer || boundDrawBuffer == this)
        return;

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, buffer);
    boundDrawBuffer = this;
}

void FrameBuffer::FreeGPU()
{
    if (buffer)
    {
        if (boundDrawBuffer == this || boundReadBuffer == this)
            FrameBuffer::Unbind();

        glDeleteFramebuffers(1, &buffer);
        buffer = 0;
    }
}

void FrameBuffer::Bind(FrameBuffer* draw, FrameBuffer* read)
{
    if (boundDrawBuffer != draw)
    {
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, draw ? draw->buffer : 0);
        boundDrawBuffer = draw;
    }

    if (boundReadBuffer != read)
    {
        glBindFramebuffer(GL_READ_FRAMEBUFFER, read ? read->buffer : 0);
        boundReadBuffer = read;
    }
}

void FrameBuffer::Unbind()
{
    if (boundDrawBuffer)
    {
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        boundDrawBuffer = nullptr;
    }
    if (boundReadBuffer)
    {
        glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
        boundReadBuffer = nullptr;
    }
}

FrameBuffer* FrameBuffer::BoundDrawBuffer()
{
    return boundDrawBuffer;
}

FrameBuffer* FrameBuffer::BoundReadBuffer()
{
    return boundReadBuffer;
}


bool FrameBuffer::Create()
{
    assert(Gfx::IsInitialized());

    if (!buffer)
    {
        glGenFramebuffers(1, &buffer);
        if (!buffer)
        {
            LOGERROR("Failed to create framebuffer");
            return false;
        }
        else
            LOGDEBUG("Created framebuffer");
    }

    Bind();
    return true;
}