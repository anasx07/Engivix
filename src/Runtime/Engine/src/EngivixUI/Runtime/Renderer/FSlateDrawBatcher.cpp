#include "FSlateDrawBatcher.h"
#include <algorithm>
#include <cmath>

namespace Engivix::UI {

void FSlateDrawBatcher::Reset() {
    m_batches.clear();
    m_totalElements = 0;
    m_dispatchedDrawCalls = 0;
}

void FSlateDrawBatcher::BuildBatches(const FSlateWindowElementList& elementList) {
    Reset();
    if (elementList.IsEmpty()) return;

    m_totalElements = static_cast<uint32_t>(elementList.NumElements());
    std::vector<FSlateDrawElement> sortedElements = elementList.GetElements();

    // UE 5.8 Slate Sorting Order:
    // 1. LayerId (Ascending - proper depth ordering)
    // 2. ClipRect (Groups elements sharing identical clipping state)
    // 3. Texture (Maximizes texture atlas batching)
    // 4. ElementType (Groups identical shader passes)
    auto safeFloatCmp = [](float a, float b) -> int {
        const float sa = std::isfinite(a) ? a : 0.0f;
        const float sb = std::isfinite(b) ? b : 0.0f;
        return (sa < sb) ? -1 : ((sa > sb) ? 1 : 0);
    };

    std::stable_sort(sortedElements.begin(), sortedElements.end(),
        [&](const FSlateDrawElement& a, const FSlateDrawElement& b) {
            if (a.LayerId != b.LayerId) return a.LayerId < b.LayerId;
            if (int c = safeFloatCmp(a.ClipRect.x, b.ClipRect.x); c != 0) return c < 0;
            if (int c = safeFloatCmp(a.ClipRect.y, b.ClipRect.y); c != 0) return c < 0;
            if (int c = safeFloatCmp(a.ClipRect.z, b.ClipRect.z); c != 0) return c < 0;
            if (int c = safeFloatCmp(a.ClipRect.w, b.ClipRect.w); c != 0) return c < 0;
            if (int c = safeFloatCmp(a.ClipCornerRadii.x, b.ClipCornerRadii.x); c != 0) return c < 0;
            if (int c = safeFloatCmp(a.ClipCornerRadii.y, b.ClipCornerRadii.y); c != 0) return c < 0;
            if (int c = safeFloatCmp(a.ClipCornerRadii.z, b.ClipCornerRadii.z); c != 0) return c < 0;
            if (int c = safeFloatCmp(a.ClipCornerRadii.w, b.ClipCornerRadii.w); c != 0) return c < 0;
            if (a.Texture != b.Texture) return a.Texture < b.Texture;
            return static_cast<uint8_t>(a.Type) < static_cast<uint8_t>(b.Type);
        });

    // Coalesce into contiguous batches
    for (const auto& elem : sortedElements) {
        if (m_batches.empty() || !m_batches.back().CanMergeWith(elem)) {
            FSlateRenderBatch newBatch;
            newBatch.Key.LayerId = elem.LayerId;
            newBatch.Key.Texture = elem.Texture;
            newBatch.Key.ElementType = elem.Type;
            newBatch.Key.ClipRect = elem.ClipRect;
            newBatch.Key.ClipCornerRadii = elem.ClipCornerRadii;
            newBatch.AddElement(elem);
            m_batches.push_back(std::move(newBatch));
        } else {
            m_batches.back().AddElement(elem);
        }
    }
}

void FSlateDrawBatcher::RenderBatches(IUIRenderer& renderer) {
    m_dispatchedDrawCalls = 0;

    for (const auto& batch : m_batches) {
        bool hasClip = (batch.Key.ClipRect.z > 0.0f && batch.Key.ClipRect.w > 0.0f);
        if (hasClip) {
            bool hasRoundedClip = (batch.Key.ClipCornerRadii.x > 0.001f ||
                                   batch.Key.ClipCornerRadii.y > 0.001f ||
                                   batch.Key.ClipCornerRadii.z > 0.001f ||
                                   batch.Key.ClipCornerRadii.w > 0.001f);
            if (hasRoundedClip) {
                CornerSpec corners;
                corners.setRadii(batch.Key.ClipCornerRadii.x,
                                 batch.Key.ClipCornerRadii.y,
                                 batch.Key.ClipCornerRadii.z,
                                 batch.Key.ClipCornerRadii.w);
                renderer.pushClipShape(batch.Key.ClipRect, corners);
            } else {
                renderer.pushClipRect(batch.Key.ClipRect);
            }
        }

        // Emit batch primitives
        for (const auto& elem : batch.Elements) {
            switch (elem.Type) {
                case ESlateElementType::Box: {
                    if (std::abs(elem.Rotation) > 1e-4f) {
                        glm::vec2 center(elem.Rect.x + elem.Rect.z * 0.5f, elem.Rect.y + elem.Rect.w * 0.5f);
                        glm::vec2 size(elem.Rect.z, elem.Rect.w);
                        renderer.drawRotatedRect(center, size, elem.Rotation, elem.TintColor, elem.Corners.topLeft.radius);
                    } else if (elem.BorderWidth > 0.0f || elem.ShadowBlur > 0.0f) {
                        FAdvancedRectEffects adv;
                        adv.corners = elem.Corners;
                        adv.color = elem.TintColor;
                        adv.borderWidth = elem.BorderWidth;
                        adv.borderColor = elem.BorderColor;
                        adv.shadowBlur = elem.ShadowBlur;
                        adv.shadowOffset = elem.ShadowOffset;
                        adv.shadowColor = elem.ShadowColor;
                        adv.shadowEnabled = (elem.ShadowBlur > 0.0f || elem.ShadowColor.a > 0.0f);
                        renderer.drawAdvancedRect(elem.Rect, adv);
                    } else if (!elem.Corners.isSharp()) {
                        renderer.drawShape(elem.Rect, elem.Corners, elem.TintColor);
                    } else {
                        renderer.drawRect(elem.Rect, elem.TintColor);
                    }
                    break;
                }
                case ESlateElementType::TexturedBox: {
                    if (!elem.Corners.isSharp()) {
                        renderer.drawTexturedShape(elem.Rect, elem.UVRect, elem.Texture, elem.Corners, elem.TintColor);
                    } else {
                        renderer.drawTexturedRect(elem.Rect, elem.UVRect, elem.Texture, elem.TintColor, false);
                    }
                    break;
                }
                case ESlateElementType::Text: {
                    renderer.drawSDFText(elem.Rect, elem.UVRect, elem.Texture, elem.TintColor, elem.TextEffects);
                    break;
                }
                case ESlateElementType::Lines: {
                    if (elem.LinePoints.size() >= 2) {
                        for (size_t i = 0; i < elem.LinePoints.size() - 1; ++i) {
                            // Render line segment as thin rotated rectangle
                            glm::vec2 p0 = elem.LinePoints[i];
                            glm::vec2 p1 = elem.LinePoints[i + 1];
                            glm::vec2 dir = p1 - p0;
                            float len = glm::length(dir);
                            if (len > 0.0001f) {
                                float angle = std::atan2(dir.y, dir.x);
                                glm::vec2 center = (p0 + p1) * 0.5f;
                                renderer.drawRotatedRect(center, glm::vec2(len + elem.LineWidth, elem.LineWidth), angle, elem.TintColor, elem.LineWidth * 0.5f);
                            }
                        }
                    }
                    break;
                }
                case ESlateElementType::Gradient: {
                    glm::vec4 corners(elem.Corners.topLeft.radius, elem.Corners.topRight.radius,
                                      elem.Corners.bottomRight.radius, elem.Corners.bottomLeft.radius);
                    renderer.drawGradientRect(elem.Rect, elem.TintColor, elem.BorderColor, 
                                              static_cast<IUIRenderer::EGradientType>(static_cast<int>(elem.Rotation)),
                                              corners);
                    break;
                }
                case ESlateElementType::Custom: {
                    if (elem.CustomCallback) {
                        elem.CustomCallback(renderer);
                    }
                    break;
                }
                default:
                    break;
            }
        }

        if (hasClip) {
            renderer.popClipRect();
        }

        m_dispatchedDrawCalls++;
    }
}

} // namespace Engivix::UI
