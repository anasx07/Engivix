#include "SViewportWidget.h"
#include "EditorApp.h"
#include "LevelViewportClient.h"
#include "EngivixUI/Runtime/Widgets/Visual/SImage.h"
#include "EngivixUI/Runtime/Input/CursorManager.h"
#include "Engivix/Application.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Renderer/Renderer2D.h"
#include <cmath>
#include <algorithm>

namespace Engivix {

    void SViewportWidget::construct(std::shared_ptr<IViewportClient> client, std::shared_ptr<Engivix::Framebuffer> framebuffer) {
        m_Client = client;
        m_Framebuffer = framebuffer;

        setFocusable(true);
        setCursor(Engivix::UI::ECursorType::Crosshair);

        auto imgBuilder = SNew(Engivix::UI::SImage);
        m_Image = imgBuilder.widget;
        if (m_Image) {
            m_Image->allowNullTexture(true);
        }
        if (m_Framebuffer) {
            m_Image->texture(m_Framebuffer->GetColorAttachmentRendererID());
            m_Image->uvRect({0.0f, 1.0f, 1.0f, -1.0f});
        }
        m_Image->setCursor(Engivix::UI::ECursorType::Crosshair);

        m_UiOverlay = SNew(Engivix::UI::SBox).hFill().vFill().widget;
        m_UiOverlay->setCursor(Engivix::UI::ECursorType::Arrow);

        m_MsgOverlay = SNew(Engivix::UI::SVerticalBox).widget;

        (*this)[
            SNew(Engivix::UI::SOverlay)
            + Engivix::UI::oSlot().content(imgBuilder.widget)
            + Engivix::UI::oSlot().content(m_UiOverlay)
            + Engivix::UI::oSlot().content(m_MsgOverlay).hAlign(Engivix::UI::HAlign::Left).vAlign(Engivix::UI::VAlign::Top).setPadding(10.0f)
        ];
    }

    void SViewportWidget::SetCustomTexture(Engivix::UI::TextureHandle texture, const glm::vec4& uvRect) {
        m_CustomTexture = texture;
        m_CustomUVRect = uvRect;
        m_UseCustomTexture = (texture != nullptr);
        if (m_Image && m_UseCustomTexture) {
            m_Image->texture(texture);
            m_Image->uvRect(uvRect);
        }
    }

    void SViewportWidget::ClearCustomTexture() {
        m_UseCustomTexture = false;
        m_CustomTexture = nullptr;
        if (m_Image && m_Framebuffer) {
            m_Image->texture(m_Framebuffer->GetColorAttachmentRendererID());
            m_Image->uvRect({0.0f, 1.0f, 1.0f, -1.0f});
        }
    }

    void SViewportWidget::onArrangeChildren(const Engivix::UI::Geometry& allottedGeometry) {
        SCompoundWidget::onArrangeChildren(allottedGeometry);

        uint32_t targetWidth = static_cast<uint32_t>(std::max(1.0f, std::round(allottedGeometry.size().x)));
        uint32_t targetHeight = static_cast<uint32_t>(std::max(1.0f, std::round(allottedGeometry.size().y)));

        if (targetWidth > 16 && targetHeight > 16 && m_Framebuffer) {
            uint32_t curW = m_Framebuffer->GetSpecification().Width;
            uint32_t curH = m_Framebuffer->GetSpecification().Height;
            if (std::abs((int)curW - (int)targetWidth) > 1 ||
                std::abs((int)curH - (int)targetHeight) > 1)
            {
                m_Framebuffer->Resize(targetWidth, targetHeight);
                m_Framebuffer->CheckAndApplyResize();
                
                if (m_Client) {
                    m_Client->OnViewportResized(targetWidth, targetHeight);
                }
            }
            if (!m_UseCustomTexture) {
                m_Image->texture(m_Framebuffer->GetColorAttachmentRendererID());
            }
        }

        if (m_Client) {
            float posX = std::round(allottedGeometry.absolutePosition().x);
            float posY = std::round(allottedGeometry.absolutePosition().y);
            m_Client->SetViewportRect({posX, posY, static_cast<float>(targetWidth), static_cast<float>(targetHeight)});
        }
    }

    void SViewportWidget::onTick(float deltaTime) {
        SCompoundWidget::onTick(deltaTime);

        const bool isPlaying = Application::HasInstance() && Application::Get().GetSceneState() == SceneState::Play;
        const auto vpCursor = isPlaying ? Engivix::UI::ECursorType::Arrow : Engivix::UI::ECursorType::Crosshair;
        setCursor(vpCursor);
        if (m_Image) m_Image->setCursor(vpCursor);
        if (m_UiOverlay) m_UiOverlay->setCursor(Engivix::UI::ECursorType::Arrow);
        if (isPlaying && Engivix::UI::CursorManager::get().getRequestedCursor() == Engivix::UI::ECursorType::Crosshair) {
            Engivix::UI::CursorManager::get().requestCursor(Engivix::UI::ECursorType::Arrow);
        }

        if (m_Client) {
            m_Client->SetViewportWidget(static_pointer_cast<SViewportWidget>(shared_from_this()));
            m_Client->OnTick(deltaTime);
        }

        invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
    }

    void SViewportWidget::onPaint(const Engivix::UI::PaintContext& context) const {
        if (!m_Framebuffer && !m_UseCustomTexture) return;
        if (m_Client) {
            glm::vec4 vpRect{
                std::round(m_geometry.absolutePosition().x),
                std::round(m_geometry.absolutePosition().y),
                std::round(m_geometry.size().x),
                std::round(m_geometry.size().y)
            };

            context.renderer.beginViewportRenderPass(vpRect);

            m_Client->OnRender();

            context.renderer.endViewportRenderPass();
        }
        
        if (m_Image) {
            if (m_UseCustomTexture && m_CustomTexture) {
                m_Image->texture(m_CustomTexture);
                m_Image->uvRect(m_CustomUVRect);
            } else if (m_Framebuffer) {
                m_Image->texture(m_Framebuffer->GetColorAttachmentRendererID());
            }
        }

        SCompoundWidget::onPaint(context);
    }

    bool SViewportWidget::canAcceptDrop(const Engivix::UI::FDragDropEvent& event) const {
        if (m_Client) return m_Client->CanAcceptDrop(event);
        return false;
    }

    bool SViewportWidget::onDrop(const Engivix::UI::FDragDropEvent& event) {
        if (m_Client) {
            bool handled = m_Client->OnDrop(event);
            if (handled) {
                invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
            }
            return handled;
        }
        return false;
    }

    Engivix::UI::FReply SViewportWidget::onMouseButtonDown(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) {
        if (m_Client) {
            auto reply = m_Client->OnMouseButtonDown(myGeometry, mouseEvent);
            if (reply.isHandled) {
                invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
            }
            if (!reply.releaseFocus) {
                reply.setFocus();
            }
            return reply;
        }
        return Engivix::UI::FReply::Handled().setFocus();
    }

    Engivix::UI::FReply SViewportWidget::onMouseButtonUp(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) {
        if (m_Client) {
            auto reply = m_Client->OnMouseButtonUp(myGeometry, mouseEvent);
            if (reply.isHandled) {
                invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
            }
            return reply;
        }
        return Engivix::UI::FReply::Unhandled();
    }

    void SViewportWidget::onMouseMove(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) {
        if (m_Client) {
            m_Client->OnMouseMove(myGeometry, mouseEvent);
            invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
        }
    }

    void SViewportWidget::onMouseCaptureLost() {
        SCompoundWidget::onMouseCaptureLost();
        if (m_Client) {
            m_Client->OnMouseCaptureLost();
        }
    }

    void SViewportWidget::onMouseEnter(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) {
        SCompoundWidget::onMouseEnter(myGeometry, mouseEvent);
        if (Application::HasInstance()) {
            auto& app = static_cast<EditorApp&>(Application::Get());
            if (auto levelClient = std::dynamic_pointer_cast<LevelViewportClient>(m_Client)) {
                app.GetEditorUI().SetViewportHovered(true);
                auto& state = app.GetEditorUI().GetState();
                // Do not overwrite state.Viewport (the main perspective viewport) if hovering an auxiliary orthographic viewport
                bool isAuxiliary = (state.TopViewport.lock().get() == this ||
                                    state.FrontViewport.lock().get() == this ||
                                    state.SideViewport.lock().get() == this);
                if (levelClient->GetType() != ViewportType::Perspective) {
                    isAuxiliary = true;
                }
                if (!isAuxiliary) {
                    state.Viewport = AsShared<SViewportWidget>();
                }
            }
        }
    }

    void SViewportWidget::onMouseLeave(const Engivix::UI::FMouseEvent& mouseEvent) {
        SCompoundWidget::onMouseLeave(mouseEvent);
        if (Application::HasInstance()) {
            if (auto levelClient = std::dynamic_pointer_cast<LevelViewportClient>(m_Client)) {
                auto& app = static_cast<EditorApp&>(Application::Get());
                app.GetEditorUI().SetViewportHovered(false);
            }
        }
    }

    Engivix::UI::FReply SViewportWidget::onKeyDown(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FKeyEvent& keyEvent) {
        if (m_Client) {
            auto reply = m_Client->OnKeyDown(myGeometry, keyEvent);
            if (reply.isHandled) {
                invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
            }
            return reply;
        }
        return Engivix::UI::FReply::Unhandled();
    }

    Engivix::UI::FReply SViewportWidget::onMouseScroll(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FScrollEvent& scrollEvent) {
        if (m_Client) {
            auto reply = m_Client->OnMouseWheel(scrollEvent.deltaY);
            if (reply.isHandled) {
                invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
            }
            return reply;
        }
        return Engivix::UI::FReply::Unhandled();
    }

}
