#pragma once
#include "Engivix/Core.h"
#include <cstdint>
#include <memory>
#include <vector>
#include <mutex>
#include <glm/glm.hpp>

namespace Engivix {

    enum class FramebufferTextureFormat {
        None = 0,
        RGBA8,
        RGBA16F, // HDR floating-point
        RG16F,   // 2-channel 16-bit float (for velocity maps, etc.)
        R16F,    // Single-channel 16-bit float (for SSAO, shadow masks, etc.)
        RED_INTEGER,
        Depth,
        Depth24Stencil8 = Depth,
        ShadowDepth
    };

    struct FramebufferTextureSpecification {
        FramebufferTextureSpecification() = default;
        FramebufferTextureSpecification(FramebufferTextureFormat format) : TextureFormat(format) {}
        FramebufferTextureFormat TextureFormat = FramebufferTextureFormat::None;
    };

    struct FramebufferAttachmentSpecification {
        FramebufferAttachmentSpecification() = default;
        FramebufferAttachmentSpecification(std::initializer_list<FramebufferTextureSpecification> attachments) : Attachments(attachments) {}
        std::vector<FramebufferTextureSpecification> Attachments;
    };

    struct FramebufferSpecification {
        uint32_t Width = 0, Height = 0;
        FramebufferAttachmentSpecification Attachments;
        uint32_t Samples = 1;
        bool SwapChainTarget = false;
    };

    class ENGIVIX_API Framebuffer {
    public:
        Framebuffer(const FramebufferSpecification& spec);
        ~Framebuffer();

        void Invalidate();
        void Bind();
        void Unbind();

        void Resize(uint32_t width, uint32_t height);
        void CheckAndApplyResize();
        int ReadPixel(uint32_t attachmentIndex, int x, int y);
        void ClearAttachment(uint32_t attachmentIndex, int value);
        void ClearAttachment(uint32_t attachmentIndex, float value);
        void ClearAttachment(uint32_t attachmentIndex, const glm::vec4& value);

        uint32_t GetColorAttachmentRendererID(uint32_t index = 0) const { 
            if (index >= m_ColorAttachments.size()) return 0;
            return m_ColorAttachments[index]; 
        }
        uint32_t GetDepthAttachmentRendererID() const { return m_DepthAttachment; }
        uint32_t GetRendererID() const { return m_RendererID; }
        const FramebufferSpecification& GetSpecification() const { return m_Specification; }

        static std::shared_ptr<Framebuffer> Create(const FramebufferSpecification& spec);

    private:
        uint32_t m_RendererID = 0;
        FramebufferSpecification m_Specification;
        std::vector<FramebufferTextureSpecification> m_ColorAttachmentSpecifications;
        FramebufferTextureSpecification m_DepthAttachmentSpecification = FramebufferTextureFormat::None;
        std::vector<uint32_t> m_ColorAttachments;
        uint32_t m_DepthAttachment = 0;

        bool m_PendingResize = false;
        uint32_t m_PendingWidth = 0;
        uint32_t m_PendingHeight = 0;
        mutable std::mutex m_ResizeMutex;
    };

}
