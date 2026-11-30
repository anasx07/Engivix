#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Data/Event.h"
#include "EngivixUI/Runtime/Input/DragDrop.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "Engivix/Renderer/Framebuffer.h"
#include "IViewportClient.h"

namespace Engivix::UI {
    class SImage;
}

namespace Engivix {

    class ENG_EDITOR_CORE_API SViewportWidget : public Engivix::UI::SCompoundWidget {
    public:
        SViewportWidget() = default;

        void construct(std::shared_ptr<IViewportClient> client, std::shared_ptr<Engivix::Framebuffer> framebuffer);

        std::shared_ptr<IViewportClient> GetClient() const { return m_Client; }
        std::shared_ptr<Engivix::Framebuffer> GetFramebuffer() const { return m_Framebuffer; }
        Ref<Engivix::UI::SBox> GetUIOverlay() const { return m_UiOverlay; }
        Ref<Engivix::UI::SVerticalBox> GetMsgOverlay() const { return m_MsgOverlay; }
        Ref<Engivix::UI::SImage> GetImage() const { return m_Image; }

        void SetCustomTexture(Engivix::UI::TextureHandle texture, const glm::vec4& uvRect = glm::vec4(0.0f, 0.0f, 1.0f, 1.0f));
        void ClearCustomTexture();
        bool HasCustomTexture() const { return m_UseCustomTexture; }

        virtual bool needsTick() const override { return true; }
        virtual bool isLayoutIsolated() const override { return true; }
        virtual bool isFocusable() const override { return true; }

        virtual void onPaint(const Engivix::UI::PaintContext& context) const override;
        
        virtual bool canAcceptDrop(const Engivix::UI::FDragDropEvent& event) const override;
        virtual bool onDrop(const Engivix::UI::FDragDropEvent& event) override;

        virtual Engivix::UI::FReply onMouseButtonDown(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) override;
        virtual Engivix::UI::FReply onMouseButtonUp(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) override;
        virtual void onMouseMove(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) override;
        virtual void onMouseCaptureLost() override;
        virtual void onMouseEnter(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) override;
        virtual void onMouseLeave(const Engivix::UI::FMouseEvent& mouseEvent) override;
        virtual Engivix::UI::FReply onKeyDown(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FKeyEvent& keyEvent) override;
        virtual Engivix::UI::FReply onMouseScroll(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FScrollEvent& scrollEvent) override;

    protected:
        virtual void onArrangeChildren(const Engivix::UI::Geometry& allottedGeometry) override;
        virtual void onTick(float deltaTime) override;

    private:
        std::shared_ptr<IViewportClient> m_Client;
        std::shared_ptr<Engivix::Framebuffer> m_Framebuffer;
        Ref<Engivix::UI::SImage> m_Image;
        Ref<Engivix::UI::SBox> m_UiOverlay;
        Ref<Engivix::UI::SVerticalBox> m_MsgOverlay;
        bool m_UseCustomTexture = false;
        Engivix::UI::TextureHandle m_CustomTexture = nullptr;
        glm::vec4 m_CustomUVRect = glm::vec4(0.0f, 0.0f, 1.0f, 1.0f);
    };

}
