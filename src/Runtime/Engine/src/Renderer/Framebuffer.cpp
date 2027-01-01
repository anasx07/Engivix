#include "Engivix/Renderer/Framebuffer.h"
#include "Engivix/Renderer/GraphicsAPI.h"
#include "Engivix/Core/Log.h"
#include <algorithm>
#include <array>

namespace Engivix {

    static const uint32_t s_MaxFramebufferSize = 8192;

    namespace Utils {
        static GLenum TextureTarget(bool multisampled) {
            return multisampled ? GL_TEXTURE_2D_MULTISAMPLE : GL_TEXTURE_2D;
        }

        static void CreateTextures(bool multisampled, uint32_t* outID, uint32_t count) {
            GraphicsAPI::CreateTextures(TextureTarget(multisampled), count, outID);
        }

        static void BindTexture(bool multisampled, uint32_t id) {
            GraphicsAPI::BindTexture(TextureTarget(multisampled), id);
        }

        static void AttachColorTexture(uint32_t id, int samples, GLenum internalFormat, GLenum format, uint32_t width, uint32_t height, int index) {
            bool multisampled = samples > 1;
            if (multisampled) {
                GraphicsAPI::TexImage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, samples, internalFormat, width, height, GL_FALSE);
            } else {
                GraphicsAPI::TexImage2D(GL_TEXTURE_2D, 0, internalFormat, width, height, 0, format, GL_UNSIGNED_BYTE, nullptr);
                GLenum filter = (format == GL_RED_INTEGER) ? GL_NEAREST : GL_LINEAR;
                GraphicsAPI::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
                GraphicsAPI::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
                GraphicsAPI::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
                GraphicsAPI::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                GraphicsAPI::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            }
            GraphicsAPI::FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + index, TextureTarget(multisampled), id, 0);
        }

        static void AttachDepthTexture(uint32_t id, int samples, GLenum format, GLenum attachmentType, uint32_t width, uint32_t height) {
            bool multisampled = samples > 1;
            if (multisampled) {
                GraphicsAPI::TexImage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, samples, format, width, height, GL_FALSE);
            } else {
                GraphicsAPI::TexStorage2D(GL_TEXTURE_2D, 1, format, width, height);
                GraphicsAPI::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
                GraphicsAPI::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
                GraphicsAPI::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
                GraphicsAPI::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
                float borderColor[] = { 1.0f, 1.0f, 1.0f, 1.0f };
                GraphicsAPI::TexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, borderColor);
            }
            GraphicsAPI::FramebufferTexture2D(GL_FRAMEBUFFER, attachmentType, TextureTarget(multisampled), id, 0);
        }

        static bool IsDepthFormat(FramebufferTextureFormat format) {
            switch (format) {
                case FramebufferTextureFormat::Depth: return true;
                case FramebufferTextureFormat::ShadowDepth: return true;
            }
            return false;
        }

        static GLenum EngivixFBTextureFormatToGL(FramebufferTextureFormat format) {
            switch (format) {
                case FramebufferTextureFormat::RGBA8:       return GL_RGBA8;
                case FramebufferTextureFormat::RGBA16F:     return GL_RGBA16F;
                case FramebufferTextureFormat::RG16F:      return GL_RG16F;
                case FramebufferTextureFormat::R16F:        return GL_R16F;
                case FramebufferTextureFormat::RED_INTEGER: return GL_R32I;
            }
            return 0;
        }
    }

    Framebuffer::Framebuffer(const FramebufferSpecification& spec)
        : m_Specification(spec)
    {
        if (m_Specification.Width < 1) m_Specification.Width = 1;
        if (m_Specification.Height < 1) m_Specification.Height = 1;

        for (auto format : m_Specification.Attachments.Attachments) {
            if (!Utils::IsDepthFormat(format.TextureFormat)) m_ColorAttachmentSpecifications.emplace_back(format);
            else m_DepthAttachmentSpecification = format;
        }
        Invalidate();
    }

    Framebuffer::~Framebuffer() {
        if (GraphicsAPI::GetImpl()) {
            if (m_RendererID) {
                GraphicsAPI::DeleteFramebuffers(1, &m_RendererID);
                m_RendererID = 0;
            }
            if (!m_ColorAttachments.empty()) {
                GraphicsAPI::DeleteTextures((GLsizei)m_ColorAttachments.size(), m_ColorAttachments.data());
                m_ColorAttachments.clear();
            }
            if (m_DepthAttachment) {
                GraphicsAPI::DeleteTextures(1, &m_DepthAttachment);
                m_DepthAttachment = 0;
            }
        }
    }

    void Framebuffer::Invalidate() {
        if (!GraphicsAPI::GetImpl()) return;

        if (m_RendererID) {
            GraphicsAPI::DeleteFramebuffers(1, &m_RendererID);
            m_RendererID = 0;
            if (!m_ColorAttachments.empty()) {
                GraphicsAPI::DeleteTextures(static_cast<GLsizei>(m_ColorAttachments.size()), m_ColorAttachments.data());
                m_ColorAttachments.clear();
            }
            if (m_DepthAttachment) {
                GraphicsAPI::DeleteTextures(1, &m_DepthAttachment);
                m_DepthAttachment = 0;
            }
        }

        GraphicsAPI::CreateFramebuffers(1, &m_RendererID);
        GraphicsAPI::BindFramebuffer(GL_FRAMEBUFFER, m_RendererID);

        bool multisampled = m_Specification.Samples > 1;

        if (m_ColorAttachmentSpecifications.size()) {
            m_ColorAttachments.resize(m_ColorAttachmentSpecifications.size());
            Utils::CreateTextures(multisampled, m_ColorAttachments.data(), (uint32_t)m_ColorAttachments.size());

            for (size_t i = 0; i < m_ColorAttachments.size(); i++) {
                Utils::BindTexture(multisampled, m_ColorAttachments[i]);
                switch (m_ColorAttachmentSpecifications[i].TextureFormat) {
                    case FramebufferTextureFormat::RGBA8:
                        Utils::AttachColorTexture(m_ColorAttachments[i], m_Specification.Samples, GL_RGBA8, GL_RGBA, m_Specification.Width, m_Specification.Height, (int)i);
                        break;
                    case FramebufferTextureFormat::RGBA16F:
                        // HDR: use immutable storage with TexStorage2D for floating-point
                        GraphicsAPI::TexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA16F, m_Specification.Width, m_Specification.Height);
                        GraphicsAPI::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
                        GraphicsAPI::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                        GraphicsAPI::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                        GraphicsAPI::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                        GraphicsAPI::FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + (int)i, GL_TEXTURE_2D, m_ColorAttachments[i], 0);
                        break;
                    case FramebufferTextureFormat::RG16F:
                        GraphicsAPI::TexStorage2D(GL_TEXTURE_2D, 1, GL_RG16F, m_Specification.Width, m_Specification.Height);
                        GraphicsAPI::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
                        GraphicsAPI::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                        GraphicsAPI::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                        GraphicsAPI::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                        GraphicsAPI::FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + (int)i, GL_TEXTURE_2D, m_ColorAttachments[i], 0);
                        break;
                    case FramebufferTextureFormat::R16F:
                        GraphicsAPI::TexStorage2D(GL_TEXTURE_2D, 1, GL_R16F, m_Specification.Width, m_Specification.Height);
                        GraphicsAPI::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
                        GraphicsAPI::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                        GraphicsAPI::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                        GraphicsAPI::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                        GraphicsAPI::FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + (int)i, GL_TEXTURE_2D, m_ColorAttachments[i], 0);
                        break;
                    case FramebufferTextureFormat::RED_INTEGER:
                        Utils::AttachColorTexture(m_ColorAttachments[i], m_Specification.Samples, GL_R32I, GL_RED_INTEGER, m_Specification.Width, m_Specification.Height, (int)i);
                        break;
                }
            }
        }

        if (m_DepthAttachmentSpecification.TextureFormat != FramebufferTextureFormat::None) {
            Utils::CreateTextures(multisampled, &m_DepthAttachment, 1);
            Utils::BindTexture(multisampled, m_DepthAttachment);
            switch (m_DepthAttachmentSpecification.TextureFormat) {
                case FramebufferTextureFormat::Depth:
                    Utils::AttachDepthTexture(m_DepthAttachment, m_Specification.Samples, GL_DEPTH24_STENCIL8, GL_DEPTH_STENCIL_ATTACHMENT, m_Specification.Width, m_Specification.Height);
                    break;
                case FramebufferTextureFormat::ShadowDepth:
                    Utils::AttachDepthTexture(m_DepthAttachment, m_Specification.Samples, GL_DEPTH_COMPONENT32F, GL_DEPTH_ATTACHMENT, m_Specification.Width, m_Specification.Height);
                    break;
            }
        }

        if (m_ColorAttachments.size() > 1) {
            static constexpr std::array<GLenum, 8> buffers = {
                GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT2, GL_COLOR_ATTACHMENT3,
                GL_COLOR_ATTACHMENT4, GL_COLOR_ATTACHMENT5, GL_COLOR_ATTACHMENT6, GL_COLOR_ATTACHMENT7
            };
            ENG_CHECK(m_ColorAttachments.size() <= buffers.size(), "Framebuffer exceeds 8 color attachments");
            const GLsizei drawCount = static_cast<GLsizei>(std::min(m_ColorAttachments.size(), buffers.size()));
            GraphicsAPI::DrawBuffers(drawCount, buffers.data());
        } else if (m_ColorAttachments.size() == 1) {
            GraphicsAPI::DrawBuffer(GL_COLOR_ATTACHMENT0);
        } else if (m_ColorAttachments.empty()) {
            // Depth-only FBO: must disable both draw and read buffers
            GraphicsAPI::DrawBuffer(GL_NONE);
            GraphicsAPI::ReadBuffer(GL_NONE);
        }

#if defined(_DEBUG) || !defined(NDEBUG)
        GLenum status = GraphicsAPI::CheckFramebufferStatus(GL_FRAMEBUFFER);
        if (status != GL_FRAMEBUFFER_COMPLETE)
            ENG_CORE_ERROR("Framebuffer is incomplete! (Status: 0x{0:x})", (uint32_t)status);
#endif

        GraphicsAPI::BindFramebuffer(GL_FRAMEBUFFER, 0);
    }

    void Framebuffer::Bind() {
        CheckAndApplyResize();
        GraphicsAPI::BindFramebuffer(GL_FRAMEBUFFER, m_RendererID);
        GraphicsAPI::Viewport(0, 0, m_Specification.Width, m_Specification.Height);
    }

    void Framebuffer::Unbind() {
        GraphicsAPI::BindFramebuffer(GL_FRAMEBUFFER, 0);
    }

    void Framebuffer::Resize(uint32_t width, uint32_t height) {
        if (width > s_MaxFramebufferSize || height > s_MaxFramebufferSize) return;

        if (width < 1) width = 1;
        if (height < 1) height = 1;

        std::lock_guard<std::mutex> lock(m_ResizeMutex);
        if (m_Specification.Width == width && m_Specification.Height == height && !m_PendingResize) {
            return;
        }

        m_PendingWidth = width;
        m_PendingHeight = height;
        m_PendingResize = true;
    }

    void Framebuffer::CheckAndApplyResize() {
        uint32_t width = 0;
        uint32_t height = 0;
        bool shouldResize = false;

        {
            std::lock_guard<std::mutex> lock(m_ResizeMutex);
            if (m_PendingResize) {
                width = m_PendingWidth;
                height = m_PendingHeight;
                shouldResize = true;
                m_PendingResize = false;
            }
        }

        if (shouldResize) {
            m_Specification.Width = width;
            m_Specification.Height = height;
            Invalidate();
        }
    }

    int Framebuffer::ReadPixel(uint32_t attachmentIndex, int x, int y) {
        if (attachmentIndex >= m_ColorAttachments.size()) return -1;
        Bind();
        GraphicsAPI::BindBuffer(GL_PIXEL_PACK_BUFFER, 0);
        GraphicsAPI::ReadBuffer(GL_COLOR_ATTACHMENT0 + attachmentIndex);
        int pixelData = -1;
        GraphicsAPI::ReadPixels(x, y, 1, 1, GL_RED_INTEGER, GL_INT, &pixelData);
        Unbind();
        return pixelData;
    }

    void Framebuffer::ClearAttachment(uint32_t attachmentIndex, int value) {
        GraphicsAPI::ClearBufferiv(GL_COLOR, attachmentIndex, &value);
    }

    void Framebuffer::ClearAttachment(uint32_t attachmentIndex, float value) {
        float values[4] = { value, value, value, value };
        GraphicsAPI::ClearBufferfv(GL_COLOR, attachmentIndex, values);
    }

    void Framebuffer::ClearAttachment(uint32_t attachmentIndex, const glm::vec4& value) {
        float values[4] = { value.x, value.y, value.z, value.w };
        GraphicsAPI::ClearBufferfv(GL_COLOR, attachmentIndex, values);
    }

    std::shared_ptr<Framebuffer> Framebuffer::Create(const FramebufferSpecification& spec) {
        return std::make_shared<Framebuffer>(spec);
    }

}
