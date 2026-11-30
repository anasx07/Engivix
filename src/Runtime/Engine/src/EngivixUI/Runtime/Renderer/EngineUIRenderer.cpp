#include "EngineUIRenderer.h"
#include "Engivix/Renderer/RenderCommand.h"
#include "Engivix/Renderer/Renderer2D.h"
#include "EngivixUI/Runtime/Managers/IconLibrary.h"
#include "EngivixUI/Runtime/Core/Base/SWidget.h"
#include "EngivixUI/Runtime/Core/Context/PaintContext.h"
#include <algorithm>

namespace Engivix::UI {

    EngineUIRenderer::EngineUIRenderer() {
    }

    EngineUIRenderer::~EngineUIRenderer() {
    }

    void EngineUIRenderer::beginFrame(const glm::mat4& projection) {
        m_drawCallCount = 0;
        m_clipStack.clear();
        m_clipCornerRadiiStack.clear();
        m_currentClipRect = {-1.0f, -1.0f, -1.0f, -1.0f};
        m_currentClipCornerRadii = glm::vec4(0.0f);
        m_elementList.Clear();
        m_activeElementList = nullptr;
        Renderer2D::ResetStats();
        Renderer2D::BeginScene(projection);
    }

    void EngineUIRenderer::endFrame() {
        if (m_useSlateBatching && !m_elementList.IsEmpty()) {
            BatchAndRender(m_elementList);
            m_elementList.Clear();
        }
        m_activeElementList = nullptr;
        Renderer2D::EndScene();
    }

    void EngineUIRenderer::shutdown() {
    }

    void EngineUIRenderer::setGlobalAlpha(float alpha) {
        m_globalAlpha = alpha;
    }

    void EngineUIRenderer::setRenderLayer(RenderLayer layer) {
        m_currentLayer = layer;
        if (m_useSlateBatching && !m_isDispatchingBatches) {
            GetActiveElementListRef().SetRenderLayer(layer);
        }
    }

    void EngineUIRenderer::setViewport(float width, float height) {
        m_viewportSize = {width, height};
        Renderer::SetViewport(0, 0, static_cast<uint32_t>(width), static_cast<uint32_t>(height));
    }

    void EngineUIRenderer::setClearColor(const glm::vec4& color) {
    }

    int EngineUIRenderer::getDrawCallCount() const {
        return Renderer2D::GetStats().DrawCalls;
    }

    RenderLayer EngineUIRenderer::getRenderLayer() const {
        return m_currentLayer;
    }

    void EngineUIRenderer::setDPIScale(float scale) {
        if (scale > 0.0f) {
            m_dpiScale = scale;
        }
    }

    void EngineUIRenderer::clearTextureCache() {
    }

    uint32_t EngineUIRenderer::GetCurrentEffectiveLayerId() const {
        uint32_t base = (uint32_t)m_currentLayer * 10000;
        if (m_useSlateBatching && m_activeElementList) {
            base += m_activeElementList->GetCurrentLayerId();
        }
        return base;
    }

    float EngineUIRenderer::getCurrentZ() const {
        // Layer sorting
        // Background = 0, Content = 1, Overlay = 2, Popup = 3, Tooltip = 4, Cursor = 5
        // Renderer2D sorts ascending. If UI is drawn orthographic with near=-1, far=1, Z matters.
        // Or actually, Z should be positive to draw correctly based on the projection setup.
        // We will assign a fixed z range per layer. 
        float layerBase = (float)m_currentLayer * 0.1f;
        if (m_useSlateBatching && m_activeElementList) {
            layerBase += (float)m_activeElementList->GetCurrentLayerId() * 0.0001f;
        }
        return layerBase; // In reality we'd need sequential Z for correct overlap
    }

    void EngineUIRenderer::DrawTree(const Ref<SWidget>& root, const Geometry& rootGeometry) {
        if (!root) return;
        if (m_useSlateBatching) {
            m_elementList.Clear();
            m_activeElementList = &m_elementList;
            PaintContext context{ *this, rootGeometry };
            context.elementList = &m_elementList;
            context.layerId = (uint32_t)m_currentLayer;
            root->paint(context);
            BatchAndRender(m_elementList);
            m_elementList.Clear();
            m_activeElementList = nullptr;
        } else {
            PaintContext context{ *this, rootGeometry };
            root->paint(context);
        }
    }

    void EngineUIRenderer::BatchAndRender(const FSlateWindowElementList& elementList) {
        m_slateBatcher.BuildBatches(elementList);
        m_isDispatchingBatches = true;
        m_currentClipRect = { -1.0f, -1.0f, -1.0f, -1.0f };
        m_currentClipCornerRadii = glm::vec4(0.0f);
        m_clipStack.clear();
        m_clipCornerRadiiStack.clear();
        m_slateBatcher.RenderBatches(*this);
        m_isDispatchingBatches = false;
        m_currentClipRect = { -1.0f, -1.0f, -1.0f, -1.0f };
        m_currentClipCornerRadii = glm::vec4(0.0f);
        m_clipStack.clear();
        m_clipCornerRadiiStack.clear();
    }

    void EngineUIRenderer::InvalidateRegion(const glm::vec4& rect) {
        if (rect.z <= 0.0f || rect.w <= 0.0f) return;
        if (m_hasDirtyRegion) {
            float minX = std::min(m_dirtyRegion.x, rect.x);
            float minY = std::min(m_dirtyRegion.y, rect.y);
            float maxX = std::max(m_dirtyRegion.x + m_dirtyRegion.z, rect.x + rect.z);
            float maxY = std::max(m_dirtyRegion.y + m_dirtyRegion.w, rect.y + rect.w);
            m_dirtyRegion = { minX, minY, maxX - minX, maxY - minY };
        } else {
            m_dirtyRegion = rect;
            m_hasDirtyRegion = true;
        }
    }

    void EngineUIRenderer::ClearDirtyRegions() {
        m_dirtyRegion = { 0.0f, 0.0f, 0.0f, 0.0f };
        m_hasDirtyRegion = false;
    }

    void EngineUIRenderer::drawRect(const glm::vec4& rect, const glm::vec4& color) {
        if (m_useSlateBatching && !m_isDispatchingBatches) {
            glm::vec4 c = color;
            c.a *= m_globalAlpha;
            FSlateDrawElement::MakeBox(GetActiveElementListRef(), GetCurrentEffectiveLayerId(), rect, c);
            return;
        }
        Renderer2D::UIQuadParams params;
        params.EffectType = 1.0f; // UI_Rect
        params.ClipRect = m_currentClipRect;
        params.ClipCornerRadii = m_currentClipCornerRadii;
        
        glm::vec3 pos(rect.x + rect.z * 0.5f, rect.y + rect.w * 0.5f, getCurrentZ());
        glm::vec4 c = color;
        c.a *= (m_isDispatchingBatches ? 1.0f : m_globalAlpha);
        
        Renderer2D::DrawUIQuad(pos, {rect.z, rect.w}, c, params);
        m_drawCallCount++;
    }

    void EngineUIRenderer::drawGradientRect(const glm::vec4& rect, const glm::vec4& colorStart, const glm::vec4& colorEnd, EGradientType type, const glm::vec4& cornerRadii) {
        if (m_useSlateBatching && !m_isDispatchingBatches) {
            glm::vec4 cs = colorStart; cs.a *= m_globalAlpha;
            glm::vec4 ce = colorEnd; ce.a *= m_globalAlpha;
            CornerSpec corners;
            corners.topLeft.radius = cornerRadii.x;
            corners.topRight.radius = cornerRadii.y;
            corners.bottomRight.radius = cornerRadii.z;
            corners.bottomLeft.radius = cornerRadii.w;
            FSlateDrawElement::MakeGradient(GetActiveElementListRef(), GetCurrentEffectiveLayerId(), rect, cs, ce, static_cast<int>(type), corners);
            return;
        }

        Renderer2D::UIQuadParams params;
        params.EffectType = 1.0f; // UI_Rect SDF
        params.ClipRect = m_currentClipRect;
        params.ClipCornerRadii = m_currentClipCornerRadii;
        params.CornerRadii = cornerRadii;

        float alpha = (m_isDispatchingBatches ? 1.0f : m_globalAlpha);
        glm::vec4 cs = colorStart; cs.a *= alpha;
        glm::vec4 ce = colorEnd; ce.a *= alpha;

        params.ColorEnd = ce;
        params.GradientType = static_cast<float>(type);

        glm::vec3 pos(rect.x + rect.z * 0.5f, rect.y + rect.w * 0.5f, getCurrentZ());
        Renderer2D::DrawUIQuad(pos, {rect.z, rect.w}, cs, params);
        m_drawCallCount++;
    }

    void EngineUIRenderer::drawRotatedRect(const glm::vec2& center, const glm::vec2& size, float rotation, const glm::vec4& color, float cornerRadius) {
        if (m_useSlateBatching && !m_isDispatchingBatches) {
            glm::vec4 c = color;
            c.a *= m_globalAlpha;
            FSlateDrawElement elem;
            elem.Type = ESlateElementType::Box;
            elem.LayerId = GetCurrentEffectiveLayerId();
            elem.Rect = glm::vec4(center.x - size.x * 0.5f, center.y - size.y * 0.5f, size.x, size.y);
            elem.TintColor = c;
            elem.Rotation = rotation;
            elem.Corners = CornerSpec(cornerRadius);
            elem.ClipRect = GetActiveElementListRef().GetCurrentClipRect();
            elem.ClipCornerRadii = GetActiveElementListRef().GetCurrentClipCorners();
            GetActiveElementListRef().AddElement(std::move(elem));
            return;
        }
        Renderer2D::UIQuadParams params;
        params.EffectType = 1.0f; // UI_Rect
        params.ClipRect = m_currentClipRect;
        params.ClipCornerRadii = m_currentClipCornerRadii;
        params.CornerRadii = glm::vec4(cornerRadius);
        params.Rotation = rotation;

        glm::vec3 pos(center.x, center.y, getCurrentZ());
        glm::vec4 c = color;
        c.a *= (m_isDispatchingBatches ? 1.0f : m_globalAlpha);

        Renderer2D::DrawUIQuad(pos, size, c, params);
        m_drawCallCount++;
    }

    void EngineUIRenderer::drawRoundedRect(const glm::vec4& rect, const glm::vec4& color, float cornerRadius, int segments) {
        if (m_useSlateBatching && !m_isDispatchingBatches) {
            glm::vec4 c = color;
            c.a *= m_globalAlpha;
            FSlateDrawElement::MakeBox(GetActiveElementListRef(), GetCurrentEffectiveLayerId(), rect, c, CornerSpec(cornerRadius));
            return;
        }
        Renderer2D::UIQuadParams params;
        params.EffectType = 1.0f;
        params.ClipRect = m_currentClipRect;
        params.ClipCornerRadii = m_currentClipCornerRadii;
        params.CornerRadii = glm::vec4(cornerRadius);
        
        glm::vec3 pos(rect.x + rect.z * 0.5f, rect.y + rect.w * 0.5f, getCurrentZ());
        glm::vec4 c = color;
        c.a *= (m_isDispatchingBatches ? 1.0f : m_globalAlpha);
        
        Renderer2D::DrawUIQuad(pos, {rect.z, rect.w}, c, params);
        m_drawCallCount++;
    }

    void EngineUIRenderer::drawRoundedRectStroke(const glm::vec4& rect, const glm::vec4& color, float cornerRadius, float lineWidth, int segments) {
        if (m_useSlateBatching && !m_isDispatchingBatches) {
            glm::vec4 c = color;
            c.a *= m_globalAlpha;
            FSlateDrawElement::MakeBox(GetActiveElementListRef(), GetCurrentEffectiveLayerId(), rect, glm::vec4(0.0f), CornerSpec(cornerRadius), lineWidth, c);
            return;
        }
        Renderer2D::UIQuadParams params;
        params.EffectType = 1.0f;
        params.ClipRect = m_currentClipRect;
        params.ClipCornerRadii = m_currentClipCornerRadii;
        params.CornerRadii = glm::vec4(cornerRadius);
        params.BorderWidth = lineWidth;
        params.BorderColor = color;
        params.BorderColor.a *= (m_isDispatchingBatches ? 1.0f : m_globalAlpha);
        
        glm::vec3 pos(rect.x + rect.z * 0.5f, rect.y + rect.w * 0.5f, getCurrentZ());
        Renderer2D::DrawUIQuad(pos, {rect.z, rect.w}, glm::vec4(0.0f), params);
        m_drawCallCount++;
    }

    void EngineUIRenderer::drawTexturedRoundedRect(const glm::vec4& rect, const glm::vec4& uvRect, TextureHandle texture, const glm::vec4& color, float cornerRadius, int segments) {
        if (m_useSlateBatching && !m_isDispatchingBatches) {
            glm::vec4 c = color;
            c.a *= m_globalAlpha;
            FSlateDrawElement::MakeTexturedBox(GetActiveElementListRef(), GetCurrentEffectiveLayerId(), rect, texture, uvRect, c, CornerSpec(cornerRadius));
            return;
        }
        Renderer2D::UIQuadParams params;
        params.EffectType = 1.0f;
        params.ClipRect = m_currentClipRect;
        params.ClipCornerRadii = m_currentClipCornerRadii;
        params.CornerRadii = glm::vec4(cornerRadius);
        
        glm::vec3 pos(rect.x + rect.z * 0.5f, rect.y + rect.w * 0.5f, getCurrentZ());
        glm::vec4 c = color;
        c.a *= (m_isDispatchingBatches ? 1.0f : m_globalAlpha);
        
        params.UVRect = uvRect;
        
        uint32_t texId = fromTextureHandle(texture);
        Renderer2D::DrawUIQuad(pos, {rect.z, rect.w}, texId, c, params);
        m_drawCallCount++;
    }

    void EngineUIRenderer::drawTexturedRect(const glm::vec4& rect, const glm::vec4& uvRect, TextureHandle texture, const glm::vec4& color, bool useSDF) {
        if (m_useSlateBatching && !m_isDispatchingBatches) {
            glm::vec4 c = color;
            c.a *= m_globalAlpha;
            if (useSDF) {
                FSlateDrawElement::MakeText(GetActiveElementListRef(), GetCurrentEffectiveLayerId(), rect, texture, uvRect, c);
            } else {
                FSlateDrawElement::MakeTexturedBox(GetActiveElementListRef(), GetCurrentEffectiveLayerId(), rect, texture, uvRect, c);
            }
            return;
        }
        Renderer2D::UIQuadParams params;
        params.EffectType = useSDF ? 2.0f : 0.0f;
        params.ClipRect = m_currentClipRect;
        params.ClipCornerRadii = m_currentClipCornerRadii;
        
        glm::vec3 pos(rect.x + rect.z * 0.5f, rect.y + rect.w * 0.5f, getCurrentZ());
        glm::vec4 c = color;
        c.a *= (m_isDispatchingBatches ? 1.0f : m_globalAlpha);
        
        params.UVRect = uvRect;
        
        uint32_t texId = fromTextureHandle(texture);
        Renderer2D::DrawUIQuad(pos, {rect.z, rect.w}, texId, c, params);
        m_drawCallCount++;
    }

    void EngineUIRenderer::drawSDFText(const glm::vec4& rect, const glm::vec4& uvRect, TextureHandle texture, const glm::vec4& color, const FTextEffectsBase& effects) {
        if (m_useSlateBatching && !m_isDispatchingBatches) {
            glm::vec4 c = color;
            c.a *= m_globalAlpha;
            FSlateDrawElement::MakeText(GetActiveElementListRef(), GetCurrentEffectiveLayerId(), rect, texture, uvRect, c, effects);
            return;
        }
        Renderer2D::UIQuadParams params;
        params.EffectType = 2.0f;
        params.ClipRect = m_currentClipRect;
        params.ClipCornerRadii = m_currentClipCornerRadii;
        
        glm::vec3 pos(rect.x + rect.z * 0.5f, rect.y + rect.w * 0.5f, getCurrentZ());
        glm::vec4 c = color;
        c.a *= (m_isDispatchingBatches ? 1.0f : m_globalAlpha);
        
        params.UVRect = uvRect;
        
        uint32_t texId = fromTextureHandle(texture);
        Renderer2D::DrawUIQuad(pos, {rect.z, rect.w}, texId, c, params);
        m_drawCallCount++;
    }

    void EngineUIRenderer::drawAnnulusSector(const glm::vec2& center, float innerRadius, float outerRadius, float startAngle, float endAngle, const glm::vec4& color, int segments) {
        if (m_useSlateBatching && !m_isDispatchingBatches) {
            float size = outerRadius * 2.0f + 2.0f;
            glm::vec4 rect(center.x - outerRadius - 1.0f, center.y - outerRadius - 1.0f, size, size);
            glm::vec4 c = color;
            c.a *= m_globalAlpha;
            FSlateDrawElement::MakeCustom(GetActiveElementListRef(), GetCurrentEffectiveLayerId(), rect, [=](IUIRenderer& r) {
                r.drawAnnulusSector(center, innerRadius, outerRadius, startAngle, endAngle, c, segments);
            });
            return;
        }
        float size = outerRadius * 2.0f + 2.0f;
        glm::vec3 pos(center.x, center.y, getCurrentZ());
        
        Renderer2D::UIQuadParams params;
        params.EffectType = 4.0f; // Annulus Sector SDF
        params.CornerRadii = { innerRadius, outerRadius, startAngle, endAngle };
        params.ClipRect = m_currentClipRect;
        params.ClipCornerRadii = m_currentClipCornerRadii;
        
        glm::vec4 c = color;
        c.a *= (m_isDispatchingBatches ? 1.0f : m_globalAlpha);
        Renderer2D::DrawUIQuad(pos, { size, size }, 0, c, params);
        m_drawCallCount++;
    }

    void EngineUIRenderer::drawTriangle(const glm::vec2& p0, const glm::vec2& p1, const glm::vec2& p2, const glm::vec4& color) {
        if (m_useSlateBatching && !m_isDispatchingBatches) {
            float minX = std::min({ p0.x, p1.x, p2.x }) - 1.0f;
            float maxX = std::max({ p0.x, p1.x, p2.x }) + 1.0f;
            float minY = std::min({ p0.y, p1.y, p2.y }) - 1.0f;
            float maxY = std::max({ p0.y, p1.y, p2.y }) + 1.0f;
            glm::vec4 rect(minX, minY, maxX - minX, maxY - minY);
            glm::vec4 c = color;
            c.a *= m_globalAlpha;
            FSlateDrawElement::MakeCustom(GetActiveElementListRef(), GetCurrentEffectiveLayerId(), rect, [=](IUIRenderer& r) {
                r.drawTriangle(p0, p1, p2, c);
            });
            return;
        }
        float minX = std::min({ p0.x, p1.x, p2.x }) - 2.0f;
        float maxX = std::max({ p0.x, p1.x, p2.x }) + 2.0f;
        float minY = std::min({ p0.y, p1.y, p2.y }) - 2.0f;
        float maxY = std::max({ p0.y, p1.y, p2.y }) + 2.0f;

        glm::vec2 center = { (minX + maxX) * 0.5f, (minY + maxY) * 0.5f };
        glm::vec2 size = { maxX - minX, maxY - minY };

        glm::vec2 l0 = p0 - center;
        glm::vec2 l1 = p1 - center;
        glm::vec2 l2 = p2 - center;

        Renderer2D::UIQuadParams params;
        params.EffectType = 3.0f; // Triangle SDF
        params.CornerRadii = { l0.x, l0.y, l1.x, l1.y };
        params.BorderColor = { l2.x, l2.y, 0.0f, 0.0f };
        params.ClipRect = m_currentClipRect;
        params.ClipCornerRadii = m_currentClipCornerRadii;

        glm::vec4 c = color;
        c.a *= (m_isDispatchingBatches ? 1.0f : m_globalAlpha);
        glm::vec3 pos(center.x, center.y, getCurrentZ());
        Renderer2D::DrawUIQuad(pos, size, 0, c, params);
        m_drawCallCount++;
    }

    void EngineUIRenderer::drawIcon(const glm::vec4& rect, const std::string& iconName, const glm::vec4& color) {
        auto& iconLib = IconLibrary::get();
        const auto& icon = iconLib.getIcon(iconName, (int)rect.z);
        if (icon.isValid) {
            unsigned int atlasHandle = iconLib.getAtlasTexture((int)rect.z);
            glm::vec4 uvRect(icon.uvMin.x, icon.uvMin.y, icon.uvMax.x - icon.uvMin.x, icon.uvMax.y - icon.uvMin.y);
            drawTexturedRect(rect, uvRect, toTextureHandle(atlasHandle), color);
        }
    }

    void EngineUIRenderer::drawBlurredRect(const glm::vec4& rect, const glm::vec4& blurColor, float blurStrength, float cornerRadius) {
        drawRoundedRect(rect, blurColor, cornerRadius);
    }

    void EngineUIRenderer::drawShape(const glm::vec4& rect, const CornerSpec& corners, const glm::vec4& color) {
        if (m_useSlateBatching && !m_isDispatchingBatches) {
            glm::vec4 c = color;
            c.a *= m_globalAlpha;
            FSlateDrawElement::MakeBox(GetActiveElementListRef(), GetCurrentEffectiveLayerId(), rect, c, corners);
            return;
        }
        Renderer2D::UIQuadParams params;
        params.EffectType = 1.0f;
        params.ClipRect = m_currentClipRect;
        params.ClipCornerRadii = m_currentClipCornerRadii;
        params.CornerRadii = {corners.topLeft.radius, corners.topRight.radius, corners.bottomRight.radius, corners.bottomLeft.radius};
        
        glm::vec3 pos(rect.x + rect.z * 0.5f, rect.y + rect.w * 0.5f, getCurrentZ());
        glm::vec4 c = color;
        c.a *= (m_isDispatchingBatches ? 1.0f : m_globalAlpha);
        
        Renderer2D::DrawUIQuad(pos, {rect.z, rect.w}, c, params);
        m_drawCallCount++;
    }

    void EngineUIRenderer::drawTexturedShape(const glm::vec4& rect, const glm::vec4& uvRect, TextureHandle texture, const CornerSpec& corners, const glm::vec4& color) {
        if (m_useSlateBatching && !m_isDispatchingBatches) {
            glm::vec4 c = color;
            c.a *= m_globalAlpha;
            FSlateDrawElement::MakeTexturedBox(GetActiveElementListRef(), GetCurrentEffectiveLayerId(), rect, texture, uvRect, c, corners);
            return;
        }
        Renderer2D::UIQuadParams params;
        params.EffectType = 1.0f;
        params.ClipRect = m_currentClipRect;
        params.ClipCornerRadii = m_currentClipCornerRadii;
        params.CornerRadii = {corners.topLeft.radius, corners.topRight.radius, corners.bottomRight.radius, corners.bottomLeft.radius};
        
        glm::vec3 pos(rect.x + rect.z * 0.5f, rect.y + rect.w * 0.5f, getCurrentZ());
        glm::vec4 c = color;
        c.a *= (m_isDispatchingBatches ? 1.0f : m_globalAlpha);
        
        params.UVRect = uvRect;
        
        uint32_t texId = fromTextureHandle(texture);
        Renderer2D::DrawUIQuad(pos, {rect.z, rect.w}, texId, c, params);
        m_drawCallCount++;
    }

    void EngineUIRenderer::drawShapeOutline(const glm::vec4& rect, const CornerSpec& corners, const glm::vec4& color, float lineWidth, int segments) {
        if (m_useSlateBatching && !m_isDispatchingBatches) {
            glm::vec4 c = color;
            c.a *= m_globalAlpha;
            FSlateDrawElement::MakeBox(GetActiveElementListRef(), GetCurrentEffectiveLayerId(), rect, glm::vec4(0.0f), corners, lineWidth, c);
            return;
        }
        Renderer2D::UIQuadParams params;
        params.EffectType = 1.0f;
        params.ClipRect = m_currentClipRect;
        params.ClipCornerRadii = m_currentClipCornerRadii;
        params.CornerRadii = {corners.topLeft.radius, corners.topRight.radius, corners.bottomRight.radius, corners.bottomLeft.radius};
        params.BorderWidth = lineWidth;
        params.BorderColor = color;
        params.BorderColor.a *= (m_isDispatchingBatches ? 1.0f : m_globalAlpha);
        
        glm::vec3 pos(rect.x + rect.z * 0.5f, rect.y + rect.w * 0.5f, getCurrentZ());
        Renderer2D::DrawUIQuad(pos, {rect.z, rect.w}, glm::vec4(0.0f), params);
        m_drawCallCount++;
    }

    void EngineUIRenderer::drawAdvancedRect(const glm::vec4& rect, const FAdvancedRectEffects& effects) {
        if (m_useSlateBatching && !m_isDispatchingBatches) {
            FSlateDrawElement elem;
            elem.Type = ESlateElementType::Box;
            elem.LayerId = GetCurrentEffectiveLayerId();
            elem.Rect = rect;
            elem.TintColor = effects.color;
            elem.TintColor.a *= m_globalAlpha;
            elem.Corners = effects.corners;
            elem.BorderWidth = effects.borderWidth;
            elem.BorderColor = effects.borderColor;
            elem.BorderColor.a *= m_globalAlpha;
            elem.ShadowBlur = effects.shadowBlur;
            elem.ShadowOffset = effects.shadowOffset;
            elem.ShadowColor = effects.shadowColor;
            elem.ShadowColor.a *= m_globalAlpha;
            elem.ClipRect = GetActiveElementListRef().GetCurrentClipRect();
            elem.ClipCornerRadii = GetActiveElementListRef().GetCurrentClipCorners();
            GetActiveElementListRef().AddElement(std::move(elem));
            return;
        }
        Renderer2D::UIQuadParams params;
        params.EffectType = 1.0f;
        params.ClipRect = m_currentClipRect;
        params.ClipCornerRadii = m_currentClipCornerRadii;
        params.CornerRadii = {effects.corners.topLeft.radius, effects.corners.topRight.radius, effects.corners.bottomRight.radius, effects.corners.bottomLeft.radius};
        params.BorderWidth = effects.borderWidth;
        params.BorderColor = effects.borderColor;
        params.BorderColor.a *= (m_isDispatchingBatches ? 1.0f : m_globalAlpha);
        
        if (effects.shadowEnabled) {
            params.ShadowBlur = effects.shadowBlur;
            params.ShadowOffset = effects.shadowOffset;
            params.ShadowColor = effects.shadowColor;
        }
        
        glm::vec3 pos(rect.x + rect.z * 0.5f, rect.y + rect.w * 0.5f, getCurrentZ());
        glm::vec4 c = effects.color;
        c.a *= (m_isDispatchingBatches ? 1.0f : m_globalAlpha);
        
        Renderer2D::DrawUIQuad(pos, {rect.z, rect.w}, c, params);
        m_drawCallCount++;
    }

    void EngineUIRenderer::pushClipRect(const glm::vec4& rect) {
        if (m_useSlateBatching && !m_isDispatchingBatches) {
            GetActiveElementListRef().PushClip(rect);
        }
        m_clipStack.push_back(m_currentClipRect);
        m_clipCornerRadiiStack.push_back(m_currentClipCornerRadii);
        
        m_currentClipCornerRadii = glm::vec4(0.0f); // Rect has zero corner radii
        
        if (m_currentClipRect.z < 0.0f) {
            m_currentClipRect = rect;
        } else {
            float x = std::max(m_currentClipRect.x, rect.x);
            float y = std::max(m_currentClipRect.y, rect.y);
            float r = std::min(m_currentClipRect.x + m_currentClipRect.z, rect.x + rect.z);
            float b = std::min(m_currentClipRect.y + m_currentClipRect.w, rect.y + rect.w);
            m_currentClipRect = {x, y, std::max(0.0f, r - x), std::max(0.0f, b - y)};
        }
    }

    void EngineUIRenderer::pushClipShape(const glm::vec4& rect, const CornerSpec& corners) {
        if (m_useSlateBatching && !m_isDispatchingBatches) {
            GetActiveElementListRef().PushClip(rect, glm::vec4(corners.topLeft.radius, corners.topRight.radius, corners.bottomRight.radius, corners.bottomLeft.radius));
        }
        m_clipStack.push_back(m_currentClipRect);
        m_clipCornerRadiiStack.push_back(m_currentClipCornerRadii);
        
        m_currentClipCornerRadii = {corners.topLeft.radius, corners.topRight.radius, corners.bottomRight.radius, corners.bottomLeft.radius};
        
        if (m_currentClipRect.z < 0.0f) {
            m_currentClipRect = rect;
        } else {
            float x = std::max(m_currentClipRect.x, rect.x);
            float y = std::max(m_currentClipRect.y, rect.y);
            float r = std::min(m_currentClipRect.x + m_currentClipRect.z, rect.x + rect.z);
            float b = std::min(m_currentClipRect.y + m_currentClipRect.w, rect.y + rect.w);
            m_currentClipRect = {x, y, std::max(0.0f, r - x), std::max(0.0f, b - y)};
        }
    }

    void EngineUIRenderer::popClipRect() {
        if (m_useSlateBatching && !m_isDispatchingBatches) {
            GetActiveElementListRef().PopClip();
        }
        if (!m_clipStack.empty()) {
            m_currentClipRect = m_clipStack.back();
            m_clipStack.pop_back();
        }
        if (!m_clipCornerRadiiStack.empty()) {
            m_currentClipCornerRadii = m_clipCornerRadiiStack.back();
            m_clipCornerRadiiStack.pop_back();
        }
    }

    glm::vec4 EngineUIRenderer::getCurrentClipRect() const {
        return m_currentClipRect;
    }

    void EngineUIRenderer::resetClipping() {
        m_clipStack.clear();
        m_clipCornerRadiiStack.clear();
        m_currentClipRect = {-1.0f, -1.0f, -1.0f, -1.0f};
        m_currentClipCornerRadii = glm::vec4(0.0f);
    }

    void EngineUIRenderer::beginViewportRenderPass(const glm::vec4& viewportRect) {
        Renderer2D::Flush();

        // Cached state preservation (replaces obsolete direct glGetIntegerv / glIsEnabled)
        m_savedViewport[0] = static_cast<int>(viewportRect.x);
        m_savedViewport[1] = static_cast<int>(viewportRect.y);
        m_savedViewport[2] = static_cast<int>(viewportRect.z);
        m_savedViewport[3] = static_cast<int>(viewportRect.w);
        m_savedScissorTest = false;

        RenderCommand::SetViewport(static_cast<uint32_t>(viewportRect.x),
                                   static_cast<uint32_t>(viewportRect.y),
                                   static_cast<uint32_t>(viewportRect.z),
                                   static_cast<uint32_t>(viewportRect.w));
    }

    void EngineUIRenderer::endViewportRenderPass() {
        RenderCommand::SetViewport(static_cast<uint32_t>(m_savedViewport[0]),
                                   static_cast<uint32_t>(m_savedViewport[1]),
                                   static_cast<uint32_t>(m_savedViewport[2]),
                                   static_cast<uint32_t>(m_savedViewport[3]));

        if (m_savedScissorTest) {
            RenderCommand::SetScissorTest(true);
            RenderCommand::SetScissor(m_savedScissorBox[0], m_savedScissorBox[1], m_savedScissorBox[2], m_savedScissorBox[3]);
        } else {
            RenderCommand::SetScissorTest(false);
        }

        Renderer2D::RestoreState();
    }
}
