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
// Curve Interpolation Modes
// ============================================================================
enum class ECurveInterpMode {
    Constant,    // Discrete step jump
    Linear,      // Straight line interpolation
    CubicBezier  // Smooth cubic spline with tangent handles
};

// ============================================================================
// FCurveKeyframe
// ============================================================================
struct FCurveKeyframe {
    float time = 0.0f;
    float value = 0.0f;
    glm::vec2 arriveTangent = {-0.1f, 0.0f}; // Left handle offset in (dt, dv)
    glm::vec2 leaveTangent = {0.1f, 0.0f};   // Right handle offset in (dt, dv)
    ECurveInterpMode interpMode = ECurveInterpMode::CubicBezier;
    bool brokenTangents = false;             // If false, left & right tangents stay colinear

    bool operator<(const FCurveKeyframe& other) const {
        return time < other.time;
    }
};

// ============================================================================
// FRichCurve - High performance curve data structure
// ============================================================================
struct FRichCurve {
    std::string name = "Curve";
    std::vector<FCurveKeyframe> keys;

    void sortKeys() {
        std::sort(keys.begin(), keys.end());
    }

    int addKey(float time, float value, ECurveInterpMode mode = ECurveInterpMode::CubicBezier) {
        FCurveKeyframe k;
        k.time = time;
        k.value = value;
        k.interpMode = mode;
        k.arriveTangent = {-0.1f, 0.0f};
        k.leaveTangent = {0.1f, 0.0f};
        keys.push_back(k);
        sortKeys();

        // Return new index
        for (size_t i = 0; i < keys.size(); ++i) {
            if (std::abs(keys[i].time - time) < 0.0001f) {
                return (int)i;
            }
        }
        return (int)keys.size() - 1;
    }

    bool removeKey(int index) {
        if (index >= 0 && index < (int)keys.size()) {
            keys.erase(keys.begin() + index);
            return true;
        }
        return false;
    }

    float evaluate(float t) const {
        if (keys.empty()) return 0.0f;
        if (keys.size() == 1) return keys[0].value;
        if (t <= keys.front().time) return keys.front().value;
        if (t >= keys.back().time) return keys.back().value;

        // Find segment
        for (size_t i = 0; i < keys.size() - 1; ++i) {
            const auto& k0 = keys[i];
            const auto& k1 = keys[i + 1];

            if (t >= k0.time && t <= k1.time) {
                float dt = k1.time - k0.time;
                if (dt <= 0.00001f) return k0.value;

                float u = (t - k0.time) / dt; // Normalized [0, 1]

                if (k0.interpMode == ECurveInterpMode::Constant) {
                    return k0.value;
                } else if (k0.interpMode == ECurveInterpMode::Linear) {
                    return k0.value + u * (k1.value - k0.value);
                } else {
                    // Cubic Hermite / Bezier evaluation
                    // P0 = k0.value, P3 = k1.value
                    // P1 = P0 + k0.leaveTangent.y * (1.0f / 3.0f)
                    // P2 = P3 - k1.arriveTangent.y * (1.0f / 3.0f)
                    float p0 = k0.value;
                    float p1 = k0.value + k0.leaveTangent.y;
                    float p2 = k1.value + k1.arriveTangent.y;
                    float p3 = k1.value;

                    float oneMinusU = 1.0f - u;
                    return oneMinusU * oneMinusU * oneMinusU * p0 +
                           3.0f * oneMinusU * oneMinusU * u * p1 +
                           3.0f * oneMinusU * u * u * p2 +
                           u * u * u * p3;
                }
            }
        }
        return keys.back().value;
    }

    // --- Industry Standard Presets ---
    static FRichCurve Linear(float startVal = 0.0f, float endVal = 1.0f, float duration = 1.0f) {
        FRichCurve c;
        c.name = "Linear";
        c.addKey(0.0f, startVal, ECurveInterpMode::Linear);
        c.addKey(duration, endVal, ECurveInterpMode::Linear);
        return c;
    }

    static FRichCurve EaseInOut(float startVal = 0.0f, float endVal = 1.0f, float duration = 1.0f) {
        FRichCurve c;
        c.name = "Ease In-Out";
        int k0 = c.addKey(0.0f, startVal, ECurveInterpMode::CubicBezier);
        c.keys[k0].leaveTangent = { duration * 0.35f, 0.0f };

        int k1 = c.addKey(duration, endVal, ECurveInterpMode::CubicBezier);
        c.keys[k1].arriveTangent = { -duration * 0.35f, 0.0f };
        return c;
    }

    static FRichCurve EaseIn(float startVal = 0.0f, float endVal = 1.0f, float duration = 1.0f) {
        FRichCurve c;
        c.name = "Ease In";
        int k0 = c.addKey(0.0f, startVal, ECurveInterpMode::CubicBezier);
        c.keys[k0].leaveTangent = { duration * 0.5f, 0.0f };

        int k1 = c.addKey(duration, endVal, ECurveInterpMode::CubicBezier);
        c.keys[k1].arriveTangent = { -duration * 0.1f, (endVal - startVal) * 0.6f };
        return c;
    }

    static FRichCurve EaseOut(float startVal = 0.0f, float endVal = 1.0f, float duration = 1.0f) {
        FRichCurve c;
        c.name = "Ease Out";
        int k0 = c.addKey(0.0f, startVal, ECurveInterpMode::CubicBezier);
        c.keys[k0].leaveTangent = { duration * 0.1f, (endVal - startVal) * 0.6f };

        int k1 = c.addKey(duration, endVal, ECurveInterpMode::CubicBezier);
        c.keys[k1].arriveTangent = { -duration * 0.5f, 0.0f };
        return c;
    }

    static FRichCurve Bounce(float duration = 1.0f) {
        FRichCurve c;
        c.name = "Bounce";
        c.addKey(0.0f, 0.0f, ECurveInterpMode::CubicBezier);
        c.addKey(duration * 0.35f, 1.0f, ECurveInterpMode::CubicBezier);
        c.addKey(duration * 0.65f, 0.75f, ECurveInterpMode::CubicBezier);
        c.addKey(duration * 0.85f, 0.95f, ECurveInterpMode::CubicBezier);
        c.addKey(duration, 1.0f, ECurveInterpMode::CubicBezier);
        return c;
    }

    static FRichCurve Bell(float duration = 1.0f) {
        FRichCurve c;
        c.name = "Bell";
        c.addKey(0.0f, 0.0f, ECurveInterpMode::CubicBezier);
        int mid = c.addKey(duration * 0.5f, 1.0f, ECurveInterpMode::CubicBezier);
        c.keys[mid].arriveTangent = { -duration * 0.2f, 0.0f };
        c.keys[mid].leaveTangent = { duration * 0.2f, 0.0f };
        c.addKey(duration, 0.0f, ECurveInterpMode::CubicBezier);
        return c;
    }
};

// ============================================================================
// SCurveEditor - Interactive Curve & Spline Visual Editor
// ============================================================================
class SCurveEditor : public SLeafWidget {
public:
    using FOnCurveChanged = std::function<void(const FRichCurve&)>;
    using FOnKeySelected = std::function<void(int keyIndex)>;
    using FOnScrubberMoved = std::function<void(float time)>;

    SCurveEditor() {
        m_curve = FRichCurve::EaseInOut();
    }

    // --- Fluent Builders ---
    SCurveEditor& curve(const FRichCurve& c) {
        m_curve = c;
        m_curve.sortKeys();
        autoFit();
        return *this;
    }

    SCurveEditor& style(const FCurveEditorStyle& s) {
        m_style = s;
        return *this;
    }

    SCurveEditor& timeRange(float minT, float maxT) {
        m_timeMin = minT;
        m_timeMax = maxT;
        return *this;
    }

    SCurveEditor& valueRange(float minV, float maxV) {
        m_valueMin = minV;
        m_valueMax = maxV;
        return *this;
    }

    SCurveEditor& showGrid(bool show) {
        m_showGrid = show;
        return *this;
    }

    SCurveEditor& showScrubber(bool show) {
        m_showScrubber = show;
        return *this;
    }

    SCurveEditor& scrubberTime(float t) {
        m_scrubberTime = t;
        return *this;
    }

    SCurveEditor& allowAddDelete(bool allow) {
        m_allowAddDelete = allow;
        return *this;
    }

    SCurveEditor& onCurveChanged(FOnCurveChanged callback) {
        m_onCurveChanged = std::move(callback);
        return *this;
    }

    SCurveEditor& onKeySelected(FOnKeySelected callback) {
        m_onKeySelected = std::move(callback);
        return *this;
    }

    SCurveEditor& onScrubberMoved(FOnScrubberMoved callback) {
        m_onScrubberMoved = std::move(callback);
        return *this;
    }

    // --- State Getters & Mutators ---
    const FRichCurve& getCurve() const { return m_curve; }
    FRichCurve& getCurveMut() { return m_curve; }

    int getSelectedKeyIndex() const { return m_selectedKeyIndex; }
    void setSelectedKeyIndex(int idx) {
        m_selectedKeyIndex = std::clamp(idx, -1, (int)m_curve.keys.size() - 1);
        if (m_onKeySelected && m_selectedKeyIndex >= 0) m_onKeySelected(m_selectedKeyIndex);
    }

    void setScrubberTime(float t) {
        m_scrubberTime = t;
        if (m_onScrubberMoved) m_onScrubberMoved(t);
    }

    float getScrubberTime() const { return m_scrubberTime; }

    void autoFit() {
        if (m_curve.keys.empty()) return;
        m_timeMin = m_curve.keys.front().time;
        m_timeMax = m_curve.keys.back().time;
        if (std::abs(m_timeMax - m_timeMin) < 0.001f) {
            m_timeMax = m_timeMin + 1.0f;
        }

        m_valueMin = m_curve.keys[0].value;
        m_valueMax = m_curve.keys[0].value;
        for (const auto& k : m_curve.keys) {
            m_valueMin = std::min(m_valueMin, k.value);
            m_valueMax = std::max(m_valueMax, k.value);
        }

        // Add 15% margins
        float vPad = std::max((m_valueMax - m_valueMin) * 0.15f, 0.2f);
        m_valueMin -= vPad;
        m_valueMax += vPad;

        float tPad = std::max((m_timeMax - m_timeMin) * 0.05f, 0.05f);
        m_timeMin -= tPad;
        m_timeMax += tPad;
    }

    // --- Geometry / Layout ---
    virtual glm::vec2 computeDesiredSize() const override {
        return glm::vec2(280.0f, 160.0f);
    }

    // --- Coordinate Transformations ---
    glm::vec2 timeValueToScreen(const glm::vec2& tv, const glm::vec4& plotRect) const {
        float normX = (tv.x - m_timeMin) / std::max(m_timeMax - m_timeMin, 0.0001f);
        float normY = (tv.y - m_valueMin) / std::max(m_valueMax - m_valueMin, 0.0001f);

        float sx = plotRect.x + normX * plotRect.z;
        float sy = plotRect.y + (1.0f - normY) * plotRect.w; // Invert Y: higher value is higher on screen
        return { sx, sy };
    }

    glm::vec2 screenToTimeValue(const glm::vec2& screen, const glm::vec4& plotRect) const {
        float normX = (screen.x - plotRect.x) / plotRect.z;
        float normY = 1.0f - (screen.y - plotRect.y) / plotRect.w; // Invert Y

        float time = m_timeMin + normX * (m_timeMax - m_timeMin);
        float value = m_valueMin + normY * (m_valueMax - m_valueMin);
        return { time, value };
    }

    // --- Mouse & Keyboard Event Handlers ---
    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        glm::vec2 mousePos = mouseEvent.position;
        glm::vec4 plotRect = getPlotRect(myGeometry);

        if (mouseEvent.button == EKeys::LeftMouseButton) {
            // 1. Check Tangents of selected key first
            if (m_selectedKeyIndex >= 0 && m_selectedKeyIndex < (int)m_curve.keys.size()) {
                const auto& key = m_curve.keys[m_selectedKeyIndex];
                if (key.interpMode == ECurveInterpMode::CubicBezier) {
                    glm::vec2 keyScr = timeValueToScreen({ key.time, key.value }, plotRect);
                    glm::vec2 arrScr = timeValueToScreen({ key.time + key.arriveTangent.x, key.value + key.arriveTangent.y }, plotRect);
                    glm::vec2 leaveScr = timeValueToScreen({ key.time + key.leaveTangent.x, key.value + key.leaveTangent.y }, plotRect);

                    if (glm::distance(mousePos, arrScr) <= m_style.TangentHandleRadius * 2.0f) {
                        m_dragTarget = EDragTarget::ArriveTangent;
                        m_dragStartMouse = mousePos;
                        return FReply::Handled().capture();
                    }
                    if (glm::distance(mousePos, leaveScr) <= m_style.TangentHandleRadius * 2.0f) {
                        m_dragTarget = EDragTarget::LeaveTangent;
                        m_dragStartMouse = mousePos;
                        return FReply::Handled().capture();
                    }
                }
            }

            // 2. Check Keyframe Points
            for (int i = 0; i < (int)m_curve.keys.size(); ++i) {
                glm::vec2 keyScr = timeValueToScreen({ m_curve.keys[i].time, m_curve.keys[i].value }, plotRect);
                if (glm::distance(mousePos, keyScr) <= m_style.KeyRadius * 1.8f) {
                    m_selectedKeyIndex = i;
                    m_dragTarget = EDragTarget::KeyPoint;
                    m_dragStartMouse = mousePos;
                    if (m_onKeySelected) m_onKeySelected(i);
                    invalidate(EInvalidateReason::Paint);
                    return FReply::Handled().capture();
                }
            }

            // 3. Double-Click or Click on Plot Area: Deselect or prepare scrubber
            m_selectedKeyIndex = -1;
            invalidate(EInvalidateReason::Paint);
            return FReply::Handled();
        } else if (mouseEvent.button == EKeys::RightMouseButton) {
            // Right-click on a key to delete it
            if (m_allowAddDelete && m_curve.keys.size() > 1) {
                for (int i = 0; i < (int)m_curve.keys.size(); ++i) {
                    glm::vec2 keyScr = timeValueToScreen({ m_curve.keys[i].time, m_curve.keys[i].value }, plotRect);
                    if (glm::distance(mousePos, keyScr) <= m_style.KeyRadius * 1.8f) {
                        m_curve.removeKey(i);
                        m_selectedKeyIndex = -1;
                        if (m_onCurveChanged) m_onCurveChanged(m_curve);
                        invalidate(EInvalidateReason::Paint);
                        return FReply::Handled();
                    }
                }
            }

            // Right-click drag to Pan
            m_dragTarget = EDragTarget::PanView;
            m_dragStartMouse = mousePos;
            m_dragStartTimeMin = m_timeMin;
            m_dragStartTimeMax = m_timeMax;
            m_dragStartValueMin = m_valueMin;
            m_dragStartValueMax = m_valueMax;
            return FReply::Handled().capture();
        }

        return FReply::Unhandled();
    }

    virtual FReply onMouseButtonDoubleClick(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (!m_allowAddDelete || mouseEvent.button != EKeys::LeftMouseButton) return FReply::Unhandled();

        glm::vec4 plotRect = getPlotRect(myGeometry);
        if (mouseEvent.position.x >= plotRect.x && mouseEvent.position.x <= plotRect.x + plotRect.z &&
            mouseEvent.position.y >= plotRect.y && mouseEvent.position.y <= plotRect.y + plotRect.w) {
            
            glm::vec2 tv = screenToTimeValue(mouseEvent.position, plotRect);
            int newIdx = m_curve.addKey(tv.x, tv.y, ECurveInterpMode::CubicBezier);
            m_selectedKeyIndex = newIdx;
            if (m_onCurveChanged) m_onCurveChanged(m_curve);
            if (m_onKeySelected) m_onKeySelected(newIdx);
            invalidate(EInvalidateReason::Paint);
            return FReply::Handled();
        }
        return FReply::Unhandled();
    }

    virtual void onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        glm::vec4 plotRect = getPlotRect(myGeometry);

        if (m_dragTarget == EDragTarget::KeyPoint && m_selectedKeyIndex >= 0 && m_selectedKeyIndex < (int)m_curve.keys.size()) {
            glm::vec2 tv = screenToTimeValue(mouseEvent.position, plotRect);
            m_curve.keys[m_selectedKeyIndex].time = tv.x;
            m_curve.keys[m_selectedKeyIndex].value = tv.y;
            m_curve.sortKeys();

            // Re-find selected key index
            for (int i = 0; i < (int)m_curve.keys.size(); ++i) {
                if (std::abs(m_curve.keys[i].time - tv.x) < 0.0001f) {
                    m_selectedKeyIndex = i;
                    break;
                }
            }

            if (m_onCurveChanged) m_onCurveChanged(m_curve);
            invalidate(EInvalidateReason::Paint);
        } else if (m_dragTarget == EDragTarget::ArriveTangent && m_selectedKeyIndex >= 0 && m_selectedKeyIndex < (int)m_curve.keys.size()) {
            auto& key = m_curve.keys[m_selectedKeyIndex];
            glm::vec2 tv = screenToTimeValue(mouseEvent.position, plotRect);
            key.arriveTangent = { tv.x - key.time, tv.y - key.value };
            if (!key.brokenTangents) {
                key.leaveTangent = -key.arriveTangent; // Symmetric
            }
            if (m_onCurveChanged) m_onCurveChanged(m_curve);
            invalidate(EInvalidateReason::Paint);
        } else if (m_dragTarget == EDragTarget::LeaveTangent && m_selectedKeyIndex >= 0 && m_selectedKeyIndex < (int)m_curve.keys.size()) {
            auto& key = m_curve.keys[m_selectedKeyIndex];
            glm::vec2 tv = screenToTimeValue(mouseEvent.position, plotRect);
            key.leaveTangent = { tv.x - key.time, tv.y - key.value };
            if (!key.brokenTangents) {
                key.arriveTangent = -key.leaveTangent; // Symmetric
            }
            if (m_onCurveChanged) m_onCurveChanged(m_curve);
            invalidate(EInvalidateReason::Paint);
        } else if (m_dragTarget == EDragTarget::PanView) {
            glm::vec2 deltaScr = mouseEvent.position - m_dragStartMouse;
            float dt = (deltaScr.x / plotRect.z) * (m_dragStartTimeMax - m_dragStartTimeMin);
            float dv = (-deltaScr.y / plotRect.w) * (m_dragStartValueMax - m_dragStartValueMin);

            m_timeMin = m_dragStartTimeMin - dt;
            m_timeMax = m_dragStartTimeMax - dt;
            m_valueMin = m_dragStartValueMin - dv;
            m_valueMax = m_dragStartValueMax - dv;
            invalidate(EInvalidateReason::Paint);
        }
    }

    virtual FReply onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (m_dragTarget != EDragTarget::None) {
            m_dragTarget = EDragTarget::None;
            return FReply::Handled().release();
        }
        return FReply::Unhandled();
    }

    virtual FReply onMouseScroll(const Geometry& myGeometry, const FScrollEvent& scrollEvent) override {
        glm::vec4 plotRect = getPlotRect(myGeometry);
        float zoomFactor = (scrollEvent.deltaY > 0) ? 0.88f : 1.14f;

        glm::vec2 focusTV = screenToTimeValue(scrollEvent.position, plotRect);

        m_timeMin = focusTV.x + (m_timeMin - focusTV.x) * zoomFactor;
        m_timeMax = focusTV.x + (m_timeMax - focusTV.x) * zoomFactor;
        m_valueMin = focusTV.y + (m_valueMin - focusTV.y) * zoomFactor;
        m_valueMax = focusTV.y + (m_valueMax - focusTV.y) * zoomFactor;

        invalidate(EInvalidateReason::Paint);
        return FReply::Handled();
    }

    virtual FReply onKeyDown(const Geometry& myGeometry, const FKeyEvent& keyEvent) override {
        if (m_allowAddDelete && (keyEvent.key == EKeys::Delete || keyEvent.key == EKeys::Backspace)) {
            if (m_selectedKeyIndex >= 0 && m_curve.keys.size() > 1) {
                m_curve.removeKey(m_selectedKeyIndex);
                m_selectedKeyIndex = -1;
                if (m_onCurveChanged) m_onCurveChanged(m_curve);
                invalidate(EInvalidateReason::Paint);
                return FReply::Handled();
            }
        }
        return FReply::Unhandled();
    }

    // --- Painting ---
    virtual void onPaint(const PaintContext& context) const override {
        glm::vec2 size = m_geometry.size();
        glm::vec2 pos = m_geometry.absolutePosition();
        glm::vec4 bounds = { pos.x, pos.y, size.x, size.y };

        // 1. Draw Outer Frame & Background
        float cornerRad = m_style.Corners.topLeft.radius;
        context.renderer.drawRoundedRect(bounds, m_style.Background.TintColor, cornerRad);
        if (m_style.BorderWidth > 0.0f) {
            context.renderer.drawRoundedRectOutline(bounds, m_style.Border.TintColor, cornerRad, m_style.BorderWidth);
        }

        glm::vec4 plotRect = getPlotRectFromBounds(bounds);
        if (plotRect.z <= 10.0f || plotRect.w <= 10.0f) return;

        context.renderer.pushClipRect(plotRect);

        // 2. Draw Major & Minor Grid
        if (m_showGrid) {
            drawGrid(context, plotRect);
        }

        // 3. Draw Area Fill Under Curve
        drawCurveFill(context, plotRect);

        // 4. Draw Main Curve Line
        drawCurveSpline(context, plotRect);

        // 5. Draw Tangent Lines & Handles for selected key
        drawTangents(context, plotRect);

        // 6. Draw Keyframe Nodes
        drawKeyframeNodes(context, plotRect);

        // 7. Draw Scrubber Line
        if (m_showScrubber) {
            drawScrubber(context, plotRect);
        }

        context.renderer.popClipRect();

        // 8. Draw Border around plot rect
        context.renderer.drawRectOutline(plotRect, m_style.GridMajor.TintColor * 0.7f, 1.0f);
    }

private:
    enum class EDragTarget {
        None,
        KeyPoint,
        ArriveTangent,
        LeaveTangent,
        PanView,
        Scrubber
    };

    glm::vec4 getPlotRect(const Geometry& geo) const {
        glm::vec2 pos = geo.absolutePosition();
        glm::vec2 size = geo.size();
        return getPlotRectFromBounds({ pos.x, pos.y, size.x, size.y });
    }

    glm::vec4 getPlotRectFromBounds(const glm::vec4& b) const {
        float marginL = 26.0f; // Space for Value axis numbers
        float marginR = 10.0f;
        float marginT = 10.0f;
        float marginB = 20.0f; // Space for Time axis numbers
        return { b.x + marginL, b.y + marginT, std::max(b.z - marginL - marginR, 1.0f), std::max(b.w - marginT - marginB, 1.0f) };
    }

    void drawGrid(const PaintContext& context, const glm::vec4& plotRect) const {
        // Horizontal value grid lines
        int vDivisions = 4;
        for (int i = 0; i <= vDivisions; ++i) {
            float frac = (float)i / (float)vDivisions;
            float y = plotRect.y + frac * plotRect.w;
            context.renderer.drawRect({ plotRect.x, y, plotRect.z, 1.0f }, m_style.GridMinor.TintColor);
        }

        // Vertical time grid lines
        int tDivisions = 6;
        for (int i = 0; i <= tDivisions; ++i) {
            float frac = (float)i / (float)tDivisions;
            float x = plotRect.x + frac * plotRect.z;
            context.renderer.drawRect({ x, plotRect.y, 1.0f, plotRect.w }, m_style.GridMinor.TintColor);
        }

        // Draw Zero Value line if visible
        if (m_valueMin <= 0.0f && m_valueMax >= 0.0f) {
            glm::vec2 zeroPt = timeValueToScreen({ 0.0f, 0.0f }, plotRect);
            context.renderer.drawRect({ plotRect.x, zeroPt.y - 0.5f, plotRect.z, 1.5f }, m_style.ZeroAxis.TintColor);
        }
    }

    void drawCurveFill(const PaintContext& context, const glm::vec4& plotRect) const {
        if (m_style.CurveFillColor.a <= 0.001f || m_curve.keys.empty()) return;

        int samples = 80;
        float dt = (m_timeMax - m_timeMin) / (float)samples;
        float bottomY = plotRect.y + plotRect.w;

        for (int i = 0; i < samples; ++i) {
            float t0 = m_timeMin + i * dt;
            float t1 = t0 + dt;
            float v0 = m_curve.evaluate(t0);
            float v1 = m_curve.evaluate(t1);

            glm::vec2 pt0 = timeValueToScreen({ t0, v0 }, plotRect);
            glm::vec2 pt1 = timeValueToScreen({ t1, v1 }, plotRect);

            float segW = std::max(pt1.x - pt0.x, 1.0f);
            float segH = std::max(bottomY - std::min(pt0.y, pt1.y), 1.0f);
            float topY = std::min(pt0.y, pt1.y);

            context.renderer.drawRect({ pt0.x, topY, segW, segH }, m_style.CurveFillColor);
        }
    }

    void drawCurveSpline(const PaintContext& context, const glm::vec4& plotRect) const {
        if (m_curve.keys.empty()) return;

        int samples = 140;
        float dt = (m_timeMax - m_timeMin) / (float)samples;

        glm::vec2 prevPt = timeValueToScreen({ m_timeMin, m_curve.evaluate(m_timeMin) }, plotRect);

        for (int i = 1; i <= samples; ++i) {
            float t = m_timeMin + i * dt;
            float v = m_curve.evaluate(t);
            glm::vec2 curPt = timeValueToScreen({ t, v }, plotRect);

            glm::vec2 diff = curPt - prevPt;
            float len = glm::length(diff);
            if (len > 0.1f) {
                float angle = std::atan2(diff.y, diff.x);
                context.renderer.drawRotatedRect(
                    prevPt + diff * 0.5f,
                    { len + 0.5f, m_style.CurveThickness },
                    angle,
                    m_style.CurveColor,
                    0.0f
                );
            }
            prevPt = curPt;
        }
    }

    void drawTangents(const PaintContext& context, const glm::vec4& plotRect) const {
        if (m_selectedKeyIndex < 0 || m_selectedKeyIndex >= (int)m_curve.keys.size()) return;

        const auto& key = m_curve.keys[m_selectedKeyIndex];
        if (key.interpMode != ECurveInterpMode::CubicBezier) return;

        glm::vec2 keyScr = timeValueToScreen({ key.time, key.value }, plotRect);
        glm::vec2 arrScr = timeValueToScreen({ key.time + key.arriveTangent.x, key.value + key.arriveTangent.y }, plotRect);
        glm::vec2 leaveScr = timeValueToScreen({ key.time + key.leaveTangent.x, key.value + key.leaveTangent.y }, plotRect);

        // Arrive tangent line & handle (left)
        glm::vec2 diffArr = arrScr - keyScr;
        float lenArr = glm::length(diffArr);
        if (lenArr > 0.1f) {
            context.renderer.drawRotatedRect(keyScr + diffArr * 0.5f, { lenArr, 1.2f }, std::atan2(diffArr.y, diffArr.x), m_style.TangentLineColor, 0.0f);
            context.renderer.drawRoundedRect({ arrScr.x - m_style.TangentHandleRadius, arrScr.y - m_style.TangentHandleRadius, m_style.TangentHandleRadius * 2.0f, m_style.TangentHandleRadius * 2.0f }, m_style.TangentHandleColor, m_style.TangentHandleRadius);
        }

        // Leave tangent line & handle (right)
        glm::vec2 diffLeave = leaveScr - keyScr;
        float lenLeave = glm::length(diffLeave);
        if (lenLeave > 0.1f) {
            context.renderer.drawRotatedRect(keyScr + diffLeave * 0.5f, { lenLeave, 1.2f }, std::atan2(diffLeave.y, diffLeave.x), m_style.TangentLineColor, 0.0f);
            context.renderer.drawRoundedRect({ leaveScr.x - m_style.TangentHandleRadius, leaveScr.y - m_style.TangentHandleRadius, m_style.TangentHandleRadius * 2.0f, m_style.TangentHandleRadius * 2.0f }, m_style.TangentHandleColor, m_style.TangentHandleRadius);
        }
    }

    void drawKeyframeNodes(const PaintContext& context, const glm::vec4& plotRect) const {
        for (int i = 0; i < (int)m_curve.keys.size(); ++i) {
            const auto& k = m_curve.keys[i];
            glm::vec2 ptScr = timeValueToScreen({ k.time, k.value }, plotRect);

            bool isSelected = (i == m_selectedKeyIndex);
            float r = isSelected ? (m_style.KeyRadius * 1.3f) : m_style.KeyRadius;
            glm::vec4 col = isSelected ? m_style.KeySelectedColor : m_style.KeyColor;

            // Halo glow for selected node
            if (isSelected) {
                context.renderer.drawRoundedRect({ ptScr.x - r * 1.6f, ptScr.y - r * 1.6f, r * 3.2f, r * 3.2f }, col * glm::vec4(1, 1, 1, 0.25f), r * 1.6f);
            }

            // Key diamond / circular handle
            context.renderer.drawRotatedRect(ptScr, { r * 1.6f, r * 1.6f }, 0.785398f, col, 2.0f); // Diamond (45 deg)
        }
    }

    void drawScrubber(const PaintContext& context, const glm::vec4& plotRect) const {
        glm::vec2 scrubScr = timeValueToScreen({ m_scrubberTime, 0.0f }, plotRect);
        if (scrubScr.x >= plotRect.x && scrubScr.x <= plotRect.x + plotRect.z) {
            // Vertical playhead line
            context.renderer.drawRect({ scrubScr.x - 1.0f, plotRect.y, 2.0f, plotRect.w }, m_style.ScrubberColor);

            // Playhead triangle at top
            float triSize = 6.0f;
            context.renderer.drawTriangle(
                { scrubScr.x - triSize, plotRect.y },
                { scrubScr.x + triSize, plotRect.y },
                { scrubScr.x, plotRect.y + triSize * 1.5f },
                m_style.ScrubberColor
            );

            // Live readout text
            float evalVal = m_curve.evaluate(m_scrubberTime);
            std::stringstream ss;
            ss << "T: " << std::fixed << std::setprecision(2) << m_scrubberTime
               << "s  V: " << std::fixed << std::setprecision(2) << evalVal;
            TextUtils::drawText(context.renderer, nullptr, ss.str(), scrubScr.x + 4.0f, plotRect.y + 4.0f, m_style.ScrubberColor);
        }
    }

private:
    FRichCurve m_curve;
    FCurveEditorStyle m_style;

    float m_timeMin = 0.0f;
    float m_timeMax = 1.0f;
    float m_valueMin = -0.2f;
    float m_valueMax = 1.2f;

    bool m_showGrid = true;
    bool m_showScrubber = false;
    float m_scrubberTime = 0.0f;
    bool m_allowAddDelete = true;

    int m_selectedKeyIndex = -1;
    EDragTarget m_dragTarget = EDragTarget::None;
    glm::vec2 m_dragStartMouse = { 0.0f, 0.0f };

    float m_dragStartTimeMin = 0.0f;
    float m_dragStartTimeMax = 1.0f;
    float m_dragStartValueMin = 0.0f;
    float m_dragStartValueMax = 1.0f;

    FOnCurveChanged m_onCurveChanged;
    FOnKeySelected m_onKeySelected;
    FOnScrubberMoved m_onScrubberMoved;
};

} // namespace Engivix::UI