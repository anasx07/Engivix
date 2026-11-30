#pragma once

#include "EngivixUI/Runtime/Data/Event.h"
#include "EngivixUI/Runtime/Input/DragDrop.h"
#include "EngivixUI/Runtime/Core/Geometry/Geometry.h"
#include <memory>
#include <glm/glm.hpp>

namespace Engivix {

    class SViewportWidget;

    class IViewportClient {
    public:
        virtual ~IViewportClient() = default;

        virtual void SetViewportWidget(WeakRef<SViewportWidget> widget) {}

        // Called when the viewport widget is resized
        virtual void OnViewportResized(uint32_t width, uint32_t height) {}

        // Ticking and Rendering
        virtual void OnTick(float deltaTime) {}
        virtual void OnRender() {}

        // Input handling
        virtual bool CanAcceptDrop(const Engivix::UI::FDragDropEvent& event) const { return false; }
        virtual bool OnDrop(const Engivix::UI::FDragDropEvent& event) { return false; }
        
        virtual Engivix::UI::FReply OnMouseButtonDown(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) { return Engivix::UI::FReply::Unhandled(); }
        virtual Engivix::UI::FReply OnMouseButtonUp(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) { return Engivix::UI::FReply::Unhandled(); }
        virtual void OnMouseMove(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) {}
        virtual void OnMouseCaptureLost() {}
        virtual Engivix::UI::FReply OnKeyDown(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FKeyEvent& keyEvent) { return Engivix::UI::FReply::Unhandled(); }
        virtual Engivix::UI::FReply OnMouseWheel(float delta) { return Engivix::UI::FReply::Unhandled(); }
        virtual bool IsDraggingGizmo() const { return false; }


        // Give the client access to its owning widget's rect if needed
        virtual void SetViewportRect(const glm::vec4& rect) { m_ViewportRect = rect; }
        const glm::vec4& GetViewportRect() const { return m_ViewportRect; }

    protected:
        glm::vec4 m_ViewportRect{0, 0, 0, 0};
    };

}
