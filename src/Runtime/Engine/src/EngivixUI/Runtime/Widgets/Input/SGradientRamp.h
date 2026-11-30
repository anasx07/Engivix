#pragma once

#include "EngivixUI/Runtime/Core/Base/SLeafWidget.h"
#include "EngivixUI/Runtime/Core/Styles/InputStyles.h"
#include "EngivixUI/Runtime/Text/TextUtils.h"
#include "EngivixUI/Runtime/Data/Event.h"
#include <vector>
#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <sstream>
#include <iomanip>

namespace Engivix::UI {

// ============================================================================
// FColorStop - Position & RGBA Color Stop in a Gradient
// ============================================================================
struct FColorStop {
    float position = 0.0f; // [0.0f, 1.0f]
    glm::vec4 color = {1.0f, 1.0f, 1.0f, 1.0f};

    FColorStop() = default;
    FColorStop(float pos, const glm::vec4& col) 
        : position(std::clamp(pos, 0.0f, 1.0f)), color(col) {}

    bool operator<(const FColorStop& other) const {
        return position < other.position;
    }
};

// ============================================================================
// FColorGradient - Multi-stop Color Gradient Model
// ============================================================================
struct FColorGradient {
    std::string name = "Gradient";
    std::vector<FColorStop> stops;

    void sortStops() {
        std::stable_sort(stops.begin(), stops.end());
    }

    int addStop(float pos, const glm::vec4& col) {
        pos = std::clamp(pos, 0.0f, 1.0f);
        stops.push_back({pos, col});
        sortStops();
        for (size_t i = 0; i < stops.size(); ++i) {
            if (std::abs(stops[i].position - pos) < 0.0001f && stops[i].color == col) {
                return static_cast<int>(i);
            }
        }
        return static_cast<int>(stops.size() - 1);
    }

    bool removeStop(size_t index) {
        if (stops.size() <= 2 || index >= stops.size()) {
            return false;
        }
        stops.erase(stops.begin() + index);
        return true;
    }

    glm::vec4 evaluate(float t) const {
        t = std::clamp(t, 0.0f, 1.0f);
        if (stops.empty()) {
            return {1.0f, 1.0f, 1.0f, 1.0f};
        }
        if (stops.size() == 1 || t <= stops.front().position) {
            return stops.front().color;
        }
        if (t >= stops.back().position) {
            return stops.back().color;
        }

        for (size_t i = 0; i < stops.size() - 1; ++i) {
            if (t >= stops[i].position && t <= stops[i + 1].position) {
                float range = stops[i + 1].position - stops[i].position;
                if (range < 0.00001f) {
                    return stops[i].color;
                }
                float alpha = (t - stops[i].position) / range;
                return glm::mix(stops[i].color, stops[i + 1].color, alpha);
            }
        }
        return stops.back().color;
    }

    // --- Industry AAA Presets ---
    static FColorGradient Default() {
        FColorGradient g;
        g.name = "Black to White";
        g.stops = {
            {0.0f, {0.0f, 0.0f, 0.0f, 1.0f}},
            {1.0f, {1.0f, 1.0f, 1.0f, 1.0f}}
        };
        return g;
    }

    static FColorGradient SkyDayNight() {
        FColorGradient g;
        g.name = "Sky Day/Night Cycle";
        g.stops = {
            {0.00f, {0.02f, 0.02f, 0.08f, 1.0f}}, // Deep Midnight
            {0.25f, {0.88f, 0.40f, 0.15f, 1.0f}}, // Sunrise Red/Orange
            {0.50f, {0.35f, 0.68f, 0.95f, 1.0f}}, // Midday Sky Blue
            {0.75f, {0.92f, 0.48f, 0.22f, 1.0f}}, // Sunset Amber
            {1.00f, {0.02f, 0.02f, 0.08f, 1.0f}}  // Midnight
        };
        return g;
    }

    static FColorGradient Fire() {
        FColorGradient g;
        g.name = "Fire";
        g.stops = {
            {0.00f, {0.05f, 0.00f, 0.00f, 0.0f}},
            {0.20f, {0.75f, 0.08f, 0.00f, 0.7f}},
            {0.50f, {1.00f, 0.45f, 0.00f, 1.0f}},
            {0.80f, {1.00f, 0.90f, 0.15f, 1.0f}},
            {1.00f, {1.00f, 1.00f, 1.00f, 1.0f}}
        };
        return g;
    }

    static FColorGradient Heatmap() {
        FColorGradient g;
        g.name = "Heatmap";
        g.stops = {
            {0.00f, {0.0f, 0.0f, 0.7f, 1.0f}},
            {0.25f, {0.0f, 0.8f, 0.8f, 1.0f}},
            {0.50f, {0.0f, 0.9f, 0.0f, 1.0f}},
            {0.75f, {1.0f, 0.85f, 0.0f, 1.0f}},
            {1.00f, {0.9f, 0.1f, 0.0f, 1.0f}}
        };
        return g;
    }

    static FColorGradient Rainbow() {
        FColorGradient g;
        g.name = "Rainbow";
        g.stops = {
            {0.00f, {1.0f, 0.0f, 0.0f, 1.0f}},
            {0.17f, {1.0f, 0.6f, 0.0f, 1.0f}},
            {0.33f, {1.0f, 1.0f, 0.0f, 1.0f}},
            {0.50f, {0.0f, 1.0f, 0.0f, 1.0f}},
            {0.67f, {0.0f, 0.6f, 1.0f, 1.0f}},
            {0.83f, {0.5f, 0.0f, 1.0f, 1.0f}},
            {1.00f, {1.0f, 0.0f, 0.5f, 1.0f}}
        };
        return g;
    }
};

// ============================================================================
// SGradientRamp - Interactive Multi-stop Color Gradient Editor
// ============================================================================
class SGradientRamp : public SLeafWidget {
public:
    using FOnGradientChanged = std::function<void(const FColorGradient&)>;
    using FOnStopSelected = std::function<void(int index, const FColorStop& stop)>;
    using FOnColorPickerRequested = std::function<void(int index, const glm::vec4& color, std::function<void(const glm::vec4&)> setColorCallback)>;

    SGradientRamp() {
        m_gradient = FColorGradient::Default();
    }

    // --- Fluent Builders ---
    SGradientRamp& gradient(const FColorGradient& g) {
        m_gradient = g;
        m_gradient.sortStops();
        m_selectedStopIndex = std::clamp(m_selectedStopIndex, 0, (int)m_gradient.stops.size() - 1);
        return *this;
    }

    SGradientRamp& style(const FGradientRampStyle& s) {
        m_style = s;
        return *this;
    }

    SGradientRamp& selectedStop(int index) {
        m_selectedStopIndex = std::clamp(index, -1, (int)m_gradient.stops.size() - 1);
        return *this;
    }

    SGradientRamp& showScrubber(bool show) {
        m_showScrubber = show;
        return *this;
    }

    SGradientRamp& scrubberTime(float t) {
        m_scrubberTime = t;
        return *this;
    }

    SGradientRamp& allowAddDelete(bool allow) {
        m_allowAddDelete = allow;
        return *this;
    }

    SGradientRamp& readOnly(bool ro) {
        m_readOnly = ro;
        return *this;
    }

    SGradientRamp& onGradientChanged(FOnGradientChanged callback) {
        m_onGradientChanged = std::move(callback);
        return *this;
    }

    SGradientRamp& onStopSelected(FOnStopSelected callback) {
        m_onStopSelected = std::move(callback);
        return *this;
    }

    SGradientRamp& onColorPickerRequested(FOnColorPickerRequested callback) {
        m_onColorPickerRequested = std::move(callback);
        return *this;
    }

    // --- State Getters & Mutators ---
    const FColorGradient& getGradient() const { return m_gradient; }
    FColorGradient& getGradientMut() { return m_gradient; }

    int getSelectedStopIndex() const { return m_selectedStopIndex; }

    const FColorStop* getSelectedStop() const {
        if (m_selectedStopIndex >= 0 && m_selectedStopIndex < (int)m_gradient.stops.size()) {
            return &m_gradient.stops[m_selectedStopIndex];
        }
        return nullptr;
    }

    void setSelectedStopColor(const glm::vec4& col) {
        if (m_selectedStopIndex >= 0 && m_selectedStopIndex < (int)m_gradient.stops.size()) {
            m_gradient.stops[m_selectedStopIndex].color = col;
            if (m_onGradientChanged) m_onGradientChanged(m_gradient);
            invalidate(EInvalidateReason::Paint);
        }
    }

    void setScrubberTime(float t) {
        m_scrubberTime = t;
        invalidate(EInvalidateReason::Paint);
    }

    float getScrubberTime() const {
        return m_scrubberTime;
    }

    // --- Geometry / Layout ---
    virtual glm::vec2 computeDesiredSize() const override {
        float minH = m_style.RampHeight + m_style.StopPinHeight + 16.0f;
        return glm::vec2(240.0f, minH);
    }

    // --- Mouse & Interaction ---
    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (m_readOnly) return FReply::Unhandled();

        glm::vec2 mousePos = mouseEvent.position;
        glm::vec4 rampRect = getRampRect(myGeometry);

        if (mouseEvent.button == EKeys::LeftMouseButton) {
            // Check if clicking on existing stop pin
            int hitIndex = hitTestStop(mousePos, myGeometry);
            if (hitIndex >= 0) {
                m_selectedStopIndex = hitIndex;
                m_isDraggingStop = true;
                m_dragStartPos = mousePos;

                if (m_onStopSelected) {
                    m_onStopSelected(m_selectedStopIndex, m_gradient.stops[m_selectedStopIndex]);
                }
                invalidate(EInvalidateReason::Paint);
                return FReply::Handled().capture();
            }

            // Check if clicking inside ramp area to add new stop
            if (m_allowAddDelete && isPointInRect(mousePos, rampRect)) {
                float pos = (mousePos.x - rampRect.x) / rampRect.z;
                pos = std::clamp(pos, 0.0f, 1.0f);
                glm::vec4 interpCol = m_gradient.evaluate(pos);
                m_selectedStopIndex = m_gradient.addStop(pos, interpCol);
                m_isDraggingStop = true;
                m_dragStartPos = mousePos;

                if (m_onGradientChanged) m_onGradientChanged(m_gradient);
                if (m_onStopSelected && m_selectedStopIndex >= 0) {
                    m_onStopSelected(m_selectedStopIndex, m_gradient.stops[m_selectedStopIndex]);
                }
                invalidate(EInvalidateReason::Paint);
                return FReply::Handled().capture();
            }
        } else if (mouseEvent.button == EKeys::RightMouseButton) {
            if (m_allowAddDelete) {
                int hitIndex = hitTestStop(mousePos, myGeometry);
                if (hitIndex >= 0 && m_gradient.stops.size() > 2) {
                    m_gradient.removeStop(hitIndex);
                    if (m_selectedStopIndex >= (int)m_gradient.stops.size()) {
                        m_selectedStopIndex = (int)m_gradient.stops.size() - 1;
                    }
                    if (m_onGradientChanged) m_onGradientChanged(m_gradient);
                    invalidate(EInvalidateReason::Paint);
                    return FReply::Handled();
                }
            }
        }

        return FReply::Unhandled();
    }

    virtual FReply onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (mouseEvent.button == EKeys::LeftMouseButton && m_isDraggingStop) {
            m_isDraggingStop = false;
            return FReply::Handled().release();
        }
        return FReply::Unhandled();
    }

    virtual void onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        glm::vec2 mousePos = mouseEvent.position;
        m_hoveredStopIndex = hitTestStop(mousePos, myGeometry);

        if (m_isDraggingStop && m_selectedStopIndex >= 0 && m_selectedStopIndex < (int)m_gradient.stops.size()) {
            glm::vec4 rampRect = getRampRect(myGeometry);

            // Photoshop gesture: dragging far down deletes the stop
            float dragDownDist = mousePos.y - (rampRect.y + rampRect.w + m_style.StopPinHeight);
            if (m_allowAddDelete && dragDownDist > 35.0f && m_gradient.stops.size() > 2) {
                m_gradient.removeStop(m_selectedStopIndex);
                m_isDraggingStop = false;
                m_selectedStopIndex = std::clamp(m_selectedStopIndex, 0, (int)m_gradient.stops.size() - 1);
                if (m_onGradientChanged) m_onGradientChanged(m_gradient);
                invalidate(EInvalidateReason::Paint);
                return;
            }

            // Move position
            float newPos = (mousePos.x - rampRect.x) / rampRect.z;
            newPos = std::clamp(newPos, 0.0f, 1.0f);

            glm::vec4 currentColor = m_gradient.stops[m_selectedStopIndex].color;
            m_gradient.stops[m_selectedStopIndex].position = newPos;
            m_gradient.sortStops();

            // Find new index after sort
            for (size_t i = 0; i < m_gradient.stops.size(); ++i) {
                if (std::abs(m_gradient.stops[i].position - newPos) < 0.0001f && m_gradient.stops[i].color == currentColor) {
                    m_selectedStopIndex = static_cast<int>(i);
                    break;
                }
            }

            if (m_onGradientChanged) m_onGradientChanged(m_gradient);
            invalidate(EInvalidateReason::Paint);
        }
    }

    virtual FReply onMouseButtonDoubleClick(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (mouseEvent.button == EKeys::LeftMouseButton) {
            int hitIndex = hitTestStop(mouseEvent.position, myGeometry);
            if (hitIndex >= 0) {
                m_selectedStopIndex = hitIndex;
                if (m_onColorPickerRequested) {
                    m_onColorPickerRequested(
                        hitIndex,
                        m_gradient.stops[hitIndex].color,
                        [this, hitIndex](const glm::vec4& newCol) {
                            if (hitIndex >= 0 && hitIndex < (int)m_gradient.stops.size()) {
                                m_gradient.stops[hitIndex].color = newCol;
                                if (m_onGradientChanged) m_onGradientChanged(m_gradient);
                                invalidate(EInvalidateReason::Paint);
                            }
                        }
                    );
                }
                invalidate(EInvalidateReason::Paint);
                return FReply::Handled();
            }
        }
        return FReply::Unhandled();
    }

    // --- Painting ---
    virtual void onPaint(const PaintContext& context) const override {
        glm::vec2 pos = m_geometry.absolutePosition();
        glm::vec2 size = m_geometry.size();

        // 1. Base frame & container
        float cornerRad = m_style.Corners.topLeft.radius;
        context.renderer.drawRoundedRect({pos.x, pos.y, size.x, size.y}, m_style.Background.TintColor, cornerRad);
        if (m_style.BorderWidth > 0.0f) {
            context.renderer.drawRoundedRectOutline({pos.x, pos.y, size.x, size.y}, m_style.Border.TintColor, cornerRad, m_style.BorderWidth);
        }

        glm::vec4 rampRect = getRampRect(m_geometry);

        // 2. Checkerboard backdrop for alpha transparency
        drawCheckerboard(context, rampRect);

        // 3. Multi-stop gradient ribbons
        drawGradientSegments(context, rampRect);

        // 4. Ramp outline border
        context.renderer.drawRectOutline(rampRect, {0.35f, 0.35f, 0.4f, 1.0f}, 1.0f);

        // 5. Stop pins beneath the ramp
        drawStopPins(context, rampRect);

        // 6. Playhead Scrubber / Sample Needle (if enabled)
        if (m_showScrubber && m_scrubberTime >= 0.0f && m_scrubberTime <= 1.0f) {
            float scrubX = rampRect.x + m_scrubberTime * rampRect.z;
            context.renderer.drawRect({scrubX - 1.0f, rampRect.y - 1.0f, 2.0f, rampRect.w + m_style.StopPinHeight + 4.0f}, {1.0f, 0.25f, 0.25f, 0.9f});
            context.renderer.drawTriangle(
                {scrubX - 4.0f, rampRect.y - 4.0f},
                {scrubX + 4.0f, rampRect.y - 4.0f},
                {scrubX, rampRect.y + 1.0f},
                {1.0f, 0.25f, 0.25f, 1.0f}
            );
        }
    }

private:
    glm::vec4 getRampRect(const Geometry& geo) const {
        glm::vec2 pos = geo.absolutePosition();
        glm::vec2 size = geo.size();
        float marginX = 8.0f;
        float marginY = 6.0f;
        return glm::vec4(pos.x + marginX, pos.y + marginY, std::max(size.x - marginX * 2.0f, 1.0f), m_style.RampHeight);
    }

    bool isPointInRect(const glm::vec2& pt, const glm::vec4& rect) const {
        return pt.x >= rect.x && pt.x <= rect.x + rect.z &&
               pt.y >= rect.y && pt.y <= rect.y + rect.w;
    }

    int hitTestStop(const glm::vec2& pt, const Geometry& geo) const {
        glm::vec4 rampRect = getRampRect(geo);
        float pinY = rampRect.y + rampRect.w + 2.0f;
        float pinH = m_style.StopPinHeight;
        float pinW = m_style.StopPinWidth;

        // Iterate in reverse so front-rendered stops have precedence
        for (int i = (int)m_gradient.stops.size() - 1; i >= 0; --i) {
            float pinX = rampRect.x + m_gradient.stops[i].position * rampRect.z;
            if (std::abs(pt.x - pinX) <= pinW * 0.75f &&
                pt.y >= pinY - 2.0f && pt.y <= pinY + pinH + 4.0f) {
                return i;
            }
        }
        return -1;
    }

    void drawCheckerboard(const PaintContext& context, const glm::vec4& rect) const {
        float tileSize = 4.0f;
        glm::vec4 c1 = {0.2f, 0.2f, 0.22f, 1.0f};
        glm::vec4 c2 = {0.28f, 0.28f, 0.30f, 1.0f};

        context.renderer.drawRect(rect, c1);
        int cols = static_cast<int>(rect.z / tileSize) + 1;
        int rows = static_cast<int>(rect.w / tileSize) + 1;

        for (int r = 0; r < rows; ++r) {
            for (int c = 0; c < cols; ++c) {
                if ((r + c) % 2 == 1) {
                    float tx = rect.x + c * tileSize;
                    float ty = rect.y + r * tileSize;
                    float tw = std::min(tileSize, rect.x + rect.z - tx);
                    float th = std::min(tileSize, rect.y + rect.w - ty);
                    if (tw > 0 && th > 0) {
                        context.renderer.drawRect({tx, ty, tw, th}, c2);
                    }
                }
            }
        }
    }

    void drawGradientSegments(const PaintContext& context, const glm::vec4& rect) const {
        if (m_gradient.stops.empty()) {
            context.renderer.drawRect(rect, {0.5f, 0.5f, 0.5f, 1.0f});
            return;
        }

        if (m_gradient.stops.size() == 1) {
            context.renderer.drawRect(rect, m_gradient.stops[0].color);
            return;
        }

        // Before first stop
        if (m_gradient.stops.front().position > 0.0f) {
            float w = m_gradient.stops.front().position * rect.z;
            context.renderer.drawRect({rect.x, rect.y, w, rect.w}, m_gradient.stops.front().color);
        }

        // Between adjacent stops
        for (size_t i = 0; i < m_gradient.stops.size() - 1; ++i) {
            float x0 = rect.x + m_gradient.stops[i].position * rect.z;
            float x1 = rect.x + m_gradient.stops[i + 1].position * rect.z;
            float segW = std::max(0.5f, x1 - x0);

            context.renderer.drawGradientRect(
                {x0, rect.y, segW, rect.w},
                m_gradient.stops[i].color,
                m_gradient.stops[i + 1].color,
                IUIRenderer::EGradientType::Horizontal,
                glm::vec4(0.0f)
            );
        }

        // After last stop
        if (m_gradient.stops.back().position < 1.0f) {
            float x0 = rect.x + m_gradient.stops.back().position * rect.z;
            float w = rect.x + rect.z - x0;
            if (w > 0.0f) {
                context.renderer.drawRect({x0, rect.y, w, rect.w}, m_gradient.stops.back().color);
            }
        }
    }

    void drawStopPins(const PaintContext& context, const glm::vec4& rampRect) const {
        float pinY = rampRect.y + rampRect.w + 2.0f;
        float pinH = m_style.StopPinHeight;
        float pinW = m_style.StopPinWidth;

        for (int i = 0; i < (int)m_gradient.stops.size(); ++i) {
            const auto& stop = m_gradient.stops[i];
            float pinX = rampRect.x + stop.position * rampRect.z;
            bool isSelected = (i == m_selectedStopIndex);
            bool isHovered = (i == m_hoveredStopIndex);

            glm::vec4 outlineCol = isSelected ? m_style.StopSelectedBorderColor : 
                                   (isHovered ? glm::vec4(1.0f, 1.0f, 1.0f, 1.0f) : m_style.StopBorderColor);

            // Halo for selected stop
            if (isSelected) {
                context.renderer.drawRoundedRect(
                    {pinX - pinW * 0.7f, pinY - 2.0f, pinW * 1.4f, pinH + 6.0f},
                    m_style.StopSelectedBorderColor * glm::vec4(1, 1, 1, 0.25f),
                    3.0f
                );
            }

            // Upward triangle pointer to ramp
            glm::vec2 pTop = {pinX, pinY};
            glm::vec2 pLeft = {pinX - pinW * 0.5f, pinY + 5.0f};
            glm::vec2 pRight = {pinX + pinW * 0.5f, pinY + 5.0f};

            context.renderer.drawTriangle(pTop, pLeft, pRight, outlineCol);

            // Swatch body rect
            glm::vec4 swatchRect = {pinX - pinW * 0.5f, pinY + 4.0f, pinW, pinH - 4.0f};
            context.renderer.drawRect(swatchRect, stop.color);
            context.renderer.drawRectOutline(swatchRect, outlineCol, isSelected ? 1.5f : 1.0f);
        }
    }

private:
    FColorGradient m_gradient;
    FGradientRampStyle m_style;

    int m_selectedStopIndex = 0;
    int m_hoveredStopIndex = -1;

    bool m_isDraggingStop = false;
    glm::vec2 m_dragStartPos = {0.0f, 0.0f};

    bool m_showScrubber = false;
    float m_scrubberTime = -1.0f;

    bool m_allowAddDelete = true;
    bool m_readOnly = false;

    FOnGradientChanged m_onGradientChanged;
    FOnStopSelected m_onStopSelected;
    FOnColorPickerRequested m_onColorPickerRequested;
};

} // namespace Engivix::UI