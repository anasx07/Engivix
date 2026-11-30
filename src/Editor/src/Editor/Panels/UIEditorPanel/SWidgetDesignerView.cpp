#include "SWidgetDesignerView.h"
#include "Editor/EditorUI.h"
#include "EngivixUI/Runtime/Core/Context/PaintContext.h"
#include "EngivixUI/Runtime/Core/Geometry/Geometry.h"
#include "EngivixUI/Runtime/Core/Interfaces/IUIRenderer.h"
#include "EngivixUI/Runtime/Core/Interfaces/IFontRenderer.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Input/DragDrop.h"
#include "EngivixUI/Runtime/Text/TextUtils.h"
#include "EngivixUI/Runtime/Managers/FontManager.h"
#include "SAnchorPresetPicker.h"
#include <algorithm>
#include <cmath>

namespace Engivix {

using namespace Engivix::UI;

static std::string FormatFloat(float v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.1f", v);
    std::string s(buf);
    if (s.ends_with(".0")) {
        s.resize(s.size() - 2);
    }
    return s;
}

SWidgetDesignerView::SWidgetDesignerView(EditorUI* editor) : m_Editor(editor) {
    m_ZoomScale = 0.55f;
    m_PanOffset = glm::vec2(60.0f, 50.0f);
    Construct(editor);
}

void SWidgetDesignerView::Construct(EditorUI* editor) {
    FArguments args;
    Construct(args, editor);
}

void SWidgetDesignerView::Construct(const FArguments& InArgs, EditorUI* editor) {
    if (editor) m_Editor = editor;
    m_OnWidgetSelected = InArgs._OnWidgetSelected;
    m_OnDesignModified = InArgs._OnDesignModified;
    m_OnZoomChanged = InArgs._OnZoomChanged;
}

void SWidgetDesignerView::SetResolutionPreset(ECanvasResolutionPreset preset) {
    m_ResolutionPreset = preset;
    invalidate(Engivix::UI::EInvalidateReason::Paint, false);
}

void SWidgetDesignerView::SetCustomResolution(const glm::vec2& customSize) {
    m_ResolutionPreset = ECanvasResolutionPreset::Res_Custom;
    m_CustomResolution = customSize;
    invalidate(Engivix::UI::EInvalidateReason::Paint, false);
}

glm::vec2 SWidgetDesignerView::GetCanvasSize() const {
    switch (m_ResolutionPreset) {
        case ECanvasResolutionPreset::Res_1080p:     return glm::vec2(1920.0f, 1080.0f);
        case ECanvasResolutionPreset::Res_1440p:     return glm::vec2(2560.0f, 1440.0f);
        case ECanvasResolutionPreset::Res_4K:        return glm::vec2(3840.0f, 2160.0f);
        case ECanvasResolutionPreset::Res_720p:      return glm::vec2(1280.0f, 720.0f);
        case ECanvasResolutionPreset::Res_Ultrawide: return glm::vec2(3440.0f, 1440.0f);
        case ECanvasResolutionPreset::Res_Mobile_P:  return glm::vec2(1080.0f, 2400.0f);
        case ECanvasResolutionPreset::Res_Mobile_L:  return glm::vec2(2400.0f, 1080.0f);
        case ECanvasResolutionPreset::Res_Custom:    return m_CustomResolution;
    }
    return glm::vec2(1920.0f, 1080.0f);
}

void SWidgetDesignerView::SetZoom(float zoom) {
    m_ZoomScale = std::clamp(zoom, 0.15f, 4.0f);
    invalidate(Engivix::UI::EInvalidateReason::Paint, false);
}

void SWidgetDesignerView::ZoomToFit(const glm::vec2& viewportSize) {
    glm::vec2 canvasSize = GetCanvasSize();
    if (canvasSize.x <= 0 || canvasSize.y <= 0) return;

    float scaleX = (viewportSize.x - 120.0f) / canvasSize.x;
    float scaleY = (viewportSize.y - 120.0f) / canvasSize.y;
    m_ZoomScale = std::clamp(std::min(scaleX, scaleY), 0.15f, 2.0f);

    m_PanOffset.x = (viewportSize.x - canvasSize.x * m_ZoomScale) * 0.5f;
    m_PanOffset.y = (viewportSize.y - canvasSize.y * m_ZoomScale) * 0.5f;

    if (m_OnZoomChanged) m_OnZoomChanged(m_ZoomScale);

    invalidate(Engivix::UI::EInvalidateReason::Paint, false);
}

float SWidgetDesignerView::SnapValue(float val) const {
    if (!m_SnapToGrid || m_GridSnapSize <= 0.0f) return val;
    return std::round(val / m_GridSnapSize) * m_GridSnapSize;
}

glm::vec2 SWidgetDesignerView::CanvasToScreen(const glm::vec2& canvasPos, const Engivix::UI::Geometry& geom) const {
    return geom.absolutePosition() + m_PanOffset + canvasPos * m_ZoomScale;
}

glm::vec2 SWidgetDesignerView::ScreenToCanvas(const glm::vec2& screenPos, const Engivix::UI::Geometry& geom) const {
    return (screenPos - geom.absolutePosition() - m_PanOffset) / m_ZoomScale;
}

glm::vec4 SWidgetDesignerView::CanvasRectToScreen(const glm::vec4& canvasRect, const Engivix::UI::Geometry& geom) const {
    glm::vec2 screenTL = CanvasToScreen({canvasRect.x, canvasRect.y}, geom);
    return glm::vec4(screenTL.x, screenTL.y, canvasRect.z * m_ZoomScale, canvasRect.w * m_ZoomScale);
}

bool SWidgetDesignerView::IsCanvasChild(Ref<Engivix::UI::FTreeNode> node) const {
    if (!node) return false;
    auto parent = node->parent.lock();
    if (!parent) return true;
    return (parent->id == "CanvasRoot" || parent->id == "SConstraintCanvas");
}

Engivix::UI::FAnchor SWidgetDesignerView::GetNodeAnchor(Ref<Engivix::UI::FTreeNode> node) const {
    if (!node) return Engivix::UI::FAnchor::TopLeft();

    if (node->attributes.contains("Anchor")) {
        const std::string& a = node->attributes["Anchor"];
        if (a == "TopLeft") return Engivix::UI::FAnchor(0, 0, 0, 0);
        if (a == "TopCenter") return Engivix::UI::FAnchor(0.5f, 0, 0.5f, 0);
        if (a == "TopRight") return Engivix::UI::FAnchor(1, 0, 1, 0);
        if (a == "TopStretch") return Engivix::UI::FAnchor(0, 0, 1, 0);
        if (a == "CenterLeft") return Engivix::UI::FAnchor(0, 0.5f, 0, 0.5f);
        if (a == "Center") return Engivix::UI::FAnchor(0.5f, 0.5f, 0.5f, 0.5f);
        if (a == "CenterRight") return Engivix::UI::FAnchor(1, 0.5f, 1, 0.5f);
        if (a == "CenterStretch") return Engivix::UI::FAnchor(0, 0.5f, 1, 0.5f);
        if (a == "BottomLeft") return Engivix::UI::FAnchor(0, 1, 0, 1);
        if (a == "BottomCenter") return Engivix::UI::FAnchor(0.5f, 1, 0.5f, 1);
        if (a == "BottomRight") return Engivix::UI::FAnchor(1, 1, 1, 1);
        if (a == "BottomStretch") return Engivix::UI::FAnchor(0, 1, 1, 1);
        if (a == "StretchLeft") return Engivix::UI::FAnchor(0, 0, 0, 1);
        if (a == "StretchCenter") return Engivix::UI::FAnchor(0.5f, 0, 0.5f, 1);
        if (a == "StretchRight") return Engivix::UI::FAnchor(1, 0, 1, 1);
        if (a == "Fill" || a == "FullStretch") return Engivix::UI::FAnchor(0, 0, 1, 1);
    }

    try {
        if (node->attributes.contains("AnchorMinX") || node->attributes.contains("AnchorMinY") ||
            node->attributes.contains("AnchorMaxX") || node->attributes.contains("AnchorMaxY")) {
            float minX = node->attributes.contains("AnchorMinX") ? std::stof(node->attributes["AnchorMinX"]) : 0.0f;
            float minY = node->attributes.contains("AnchorMinY") ? std::stof(node->attributes["AnchorMinY"]) : 0.0f;
            float maxX = node->attributes.contains("AnchorMaxX") ? std::stof(node->attributes["AnchorMaxX"]) : minX;
            float maxY = node->attributes.contains("AnchorMaxY") ? std::stof(node->attributes["AnchorMaxY"]) : minY;
            return Engivix::UI::FAnchor(minX, minY, maxX, maxY);
        }
    } catch (...) {}

    return Engivix::UI::FAnchor::TopLeft();
}

glm::vec2 SWidgetDesignerView::GetNodeAlignment(Ref<Engivix::UI::FTreeNode> node) const {
    if (!node) return glm::vec2(0.0f);
    float ax = 0.0f, ay = 0.0f;
    try {
        if (node->attributes.contains("AlignmentX")) ax = std::stof(node->attributes["AlignmentX"]);
        if (node->attributes.contains("AlignmentY")) ay = std::stof(node->attributes["AlignmentY"]);
    } catch (...) {}
    return glm::vec2(ax, ay);
}

glm::vec4 SWidgetDesignerView::GetNodeCanvasRect(Ref<Engivix::UI::FTreeNode> node) const {
    if (!node) return glm::vec4(0.0f);

    glm::vec2 canvasSize = GetCanvasSize();
    auto parentNode = node->parent.lock();

    // 1. Canvas Panel child (CanvasRoot or SConstraintCanvas)
    bool isCanvas = (!parentNode || parentNode->id == "CanvasRoot" || parentNode->id == "SConstraintCanvas");

    if (isCanvas) {
        glm::vec4 parentRect = glm::vec4(0.0f, 0.0f, canvasSize.x, canvasSize.y);
        if (parentNode && parentNode->id != "CanvasRoot") {
            parentRect = GetNodeCanvasRect(parentNode);
        }

        float ox = 0.0f, oy = 0.0f;
        float sx = 100.0f, sy = 30.0f;
        if (node->id == "SVerticalBox" || node->id == "SHorizontalBox") {
            sx = 260.0f;
            sy = 320.0f;
        }

        try {
            if (node->attributes.contains("OffsetX")) ox = std::stof(node->attributes["OffsetX"]);
            if (node->attributes.contains("OffsetY")) oy = std::stof(node->attributes["OffsetY"]);
            if (node->attributes.contains("SizeX"))   sx = std::stof(node->attributes["SizeX"]);
            if (node->attributes.contains("SizeY"))   sy = std::stof(node->attributes["SizeY"]);
        } catch (...) {}

        Engivix::UI::FAnchor anchor = GetNodeAnchor(node);
        glm::vec2 align = GetNodeAlignment(node);

        glm::vec2 pMin = glm::vec2(parentRect.x, parentRect.y) + anchor.min * glm::vec2(parentRect.z, parentRect.w);
        glm::vec2 pMax = glm::vec2(parentRect.x, parentRect.y) + anchor.max * glm::vec2(parentRect.z, parentRect.w);

        glm::vec4 result;
        if (anchor.isStretchingX()) {
            result.x = pMin.x + ox;
            result.z = std::max(10.0f, (pMax.x - sx) - result.x);
        } else {
            result.z = std::max(10.0f, sx);
            result.x = pMin.x + ox - align.x * result.z;
        }

        if (anchor.isStretchingY()) {
            result.y = pMin.y + oy;
            result.w = std::max(10.0f, (pMax.y - sy) - result.y);
        } else {
            result.w = std::max(10.0f, sy);
            result.y = pMin.y + oy - align.y * result.w;
        }

        // Expand container if children require more space
        if (node->id == "SVerticalBox" && !node->children.empty()) {
            float totalChildH = 24.0f;
            for (const auto& ch : node->children) {
                float h = 36.0f;
                if (ch->id == "STextBlock") h = 24.0f;
                else if (ch->id == "SVerticalBox" || ch->id == "SHorizontalBox") h = 80.0f;
                try { if (ch->attributes.contains("SizeY")) h = std::stof(ch->attributes["SizeY"]); } catch (...) {}
                totalChildH += h + 6.0f;
            }
            result.w = std::max(result.w, totalChildH);
        } else if (node->id == "SHorizontalBox" && !node->children.empty()) {
            float totalChildW = 12.0f;
            for (const auto& ch : node->children) {
                float w = 100.0f;
                try { if (ch->attributes.contains("SizeX")) w = std::stof(ch->attributes["SizeX"]); } catch (...) {}
                totalChildW += w + 6.0f;
            }
            result.z = std::max(result.z, totalChildW);
        }

        return result;
    }

    // 2. SVerticalBox child
    if (parentNode->id == "SVerticalBox") {
        glm::vec4 parentRect = GetNodeCanvasRect(parentNode);
        float headerOffset = 20.0f;
        float currentY = parentRect.y + headerOffset;
        float availW = std::max(10.0f, parentRect.z - 8.0f);

        for (const auto& sibling : parentNode->children) {
            float padL = 4.0f, padT = 2.0f, padR = 4.0f, padB = 2.0f;
            try {
                if (sibling->attributes.contains("PaddingL")) padL = std::stof(sibling->attributes["PaddingL"]);
                if (sibling->attributes.contains("PaddingT")) padT = std::stof(sibling->attributes["PaddingT"]);
                if (sibling->attributes.contains("PaddingR")) padR = std::stof(sibling->attributes["PaddingR"]);
                if (sibling->attributes.contains("PaddingB")) padB = std::stof(sibling->attributes["PaddingB"]);
            } catch (...) {}

            float childH = 36.0f;
            if (sibling->id == "STextBlock") childH = 24.0f;
            else if (sibling->id == "SProgressBar" || sibling->id == "SSlider") childH = 20.0f;
            else if (sibling->id == "SVerticalBox" || sibling->id == "SHorizontalBox") childH = 80.0f;

            try {
                if (sibling->attributes.contains("SizeY")) childH = std::stof(sibling->attributes["SizeY"]);
            } catch (...) {}

            std::string hAlign = sibling->attributes.contains("HAlign") ? sibling->attributes["HAlign"] : "Fill";
            float childW = std::max(10.0f, parentRect.z - padL - padR);
            float childX = parentRect.x + padL;

            if (hAlign != "Fill") {
                float wantedW = 120.0f;
                try {
                    if (sibling->attributes.contains("SizeX")) wantedW = std::stof(sibling->attributes["SizeX"]);
                } catch (...) {}
                childW = std::min(childW, wantedW);
                if (hAlign == "Center") {
                    childX = parentRect.x + padL + (parentRect.z - padL - padR - childW) * 0.5f;
                } else if (hAlign == "Right") {
                    childX = parentRect.x + parentRect.z - padR - childW;
                }
            }

            if (sibling == node) {
                return glm::vec4(childX, currentY + padT, childW, childH);
            }

            currentY += padT + childH + padB + 2.0f;
        }
    }

    // 3. SHorizontalBox child
    if (parentNode->id == "SHorizontalBox") {
        glm::vec4 parentRect = GetNodeCanvasRect(parentNode);
        float currentX = parentRect.x + 4.0f;
        float availH = std::max(10.0f, parentRect.w - 24.0f);

        for (const auto& sibling : parentNode->children) {
            float padL = 4.0f, padT = 2.0f, padR = 4.0f, padB = 2.0f;
            try {
                if (sibling->attributes.contains("PaddingL")) padL = std::stof(sibling->attributes["PaddingL"]);
                if (sibling->attributes.contains("PaddingT")) padT = std::stof(sibling->attributes["PaddingT"]);
                if (sibling->attributes.contains("PaddingR")) padR = std::stof(sibling->attributes["PaddingR"]);
                if (sibling->attributes.contains("PaddingB")) padB = std::stof(sibling->attributes["PaddingB"]);
            } catch (...) {}

            float childW = 100.0f;
            if (sibling->id == "STextBlock") childW = 80.0f;
            else if (sibling->id == "SVerticalBox" || sibling->id == "SHorizontalBox") childW = 120.0f;

            try {
                if (sibling->attributes.contains("SizeX")) childW = std::stof(sibling->attributes["SizeX"]);
            } catch (...) {}

            std::string vAlign = sibling->attributes.contains("VAlign") ? sibling->attributes["VAlign"] : "Fill";
            float childH = availH - padT - padB;
            float childY = parentRect.y + 20.0f + padT;

            if (vAlign != "Fill") {
                float wantedH = 36.0f;
                try {
                    if (sibling->attributes.contains("SizeY")) wantedH = std::stof(sibling->attributes["SizeY"]);
                } catch (...) {}
                childH = std::min(childH, wantedH);
                if (vAlign == "Center") {
                    childY = parentRect.y + 20.0f + padT + (availH - padT - padB - childH) * 0.5f;
                } else if (vAlign == "Bottom") {
                    childY = parentRect.y + parentRect.w - padB - childH;
                }
            }

            if (sibling == node) {
                return glm::vec4(currentX + padL, childY, childW, childH);
            }

            currentX += padL + childW + padR + 2.0f;
        }
    }

    // 4. Default container fallback (e.g. SBorder)
    glm::vec4 parentRect = GetNodeCanvasRect(parentNode);
    return glm::vec4(parentRect.x + 6.0f, parentRect.y + 6.0f, std::max(10.0f, parentRect.z - 12.0f), std::max(10.0f, parentRect.w - 12.0f));
}

Ref<Engivix::UI::FTreeNode> SWidgetDesignerView::HitTestNodeAtCanvasPos(Ref<Engivix::UI::FTreeNode> root, const glm::vec2& canvasPos) const {
    if (!root) return nullptr;

    // Check children in reverse order (topmost first)
    for (auto it = root->children.rbegin(); it != root->children.rend(); ++it) {
        auto hit = HitTestNodeAtCanvasPos(*it, canvasPos);
        if (hit) return hit;
    }

    if (root->id != "CanvasRoot") {
        glm::vec4 r = GetNodeCanvasRect(root);
        if (canvasPos.x >= r.x && canvasPos.x <= r.x + r.z &&
            canvasPos.y >= r.y && canvasPos.y <= r.y + r.w) {
            return root;
        }
    }

    return nullptr;
}

EGizmoHandle SWidgetDesignerView::HitTestGizmoHandles(const glm::vec2& screenPos, const glm::vec4& s) const {
    float handleRadius = 6.0f;

    auto hitHandle = [&](float x, float y) {
        return (screenPos.x >= x - handleRadius && screenPos.x <= x + handleRadius &&
                screenPos.y >= y - handleRadius && screenPos.y <= y + handleRadius);
    };

    if (hitHandle(s.x, s.y)) return EGizmoHandle::TopLeft;
    if (hitHandle(s.x + s.z * 0.5f, s.y)) return EGizmoHandle::Top;
    if (hitHandle(s.x + s.z, s.y)) return EGizmoHandle::TopRight;
    if (hitHandle(s.x + s.z, s.y + s.w * 0.5f)) return EGizmoHandle::Right;
    if (hitHandle(s.x + s.z, s.y + s.w)) return EGizmoHandle::BottomRight;
    if (hitHandle(s.x + s.z * 0.5f, s.y + s.w)) return EGizmoHandle::Bottom;
    if (hitHandle(s.x, s.y + s.w)) return EGizmoHandle::BottomLeft;
    if (hitHandle(s.x, s.y + s.w * 0.5f)) return EGizmoHandle::Left;

    if (screenPos.x >= s.x && screenPos.x <= s.x + s.z &&
        screenPos.y >= s.y && screenPos.y <= s.y + s.w) {
        return EGizmoHandle::Body;
    }

    return EGizmoHandle::None;
}

EAnchorHandle SWidgetDesignerView::HitTestAnchorHandles(const glm::vec2& screenPos, const glm::vec4& selectedCanvasRect, const Engivix::UI::FAnchor& anchor, const Engivix::UI::Geometry& geom) const {
    glm::vec2 canvasSize = GetCanvasSize();
    float r = 10.0f;

    if (anchor.min == anchor.max) {
        glm::vec2 pt = CanvasToScreen(anchor.min * canvasSize, geom);
        if (glm::distance(screenPos, pt) <= r) {
            return EAnchorHandle::Center;
        }
    } else {
        glm::vec2 tl = CanvasToScreen(anchor.min * canvasSize, geom);
        glm::vec2 br = CanvasToScreen(anchor.max * canvasSize, geom);
        glm::vec2 tr = CanvasToScreen(glm::vec2(anchor.max.x, anchor.min.y) * canvasSize, geom);
        glm::vec2 bl = CanvasToScreen(glm::vec2(anchor.min.x, anchor.max.y) * canvasSize, geom);

        if (glm::distance(screenPos, tl) <= r) return EAnchorHandle::TopLeft;
        if (glm::distance(screenPos, tr) <= r) return EAnchorHandle::TopRight;
        if (glm::distance(screenPos, bl) <= r) return EAnchorHandle::BottomLeft;
        if (glm::distance(screenPos, br) <= r) return EAnchorHandle::BottomRight;
    }

    return EAnchorHandle::None;
}

glm::vec2 SWidgetDesignerView::computeDesiredSize() const {
    return glm::vec2(600.0f, 400.0f);
}

void SWidgetDesignerView::onPaint(const Engivix::UI::PaintContext& context) const {
    auto& renderer = context.renderer;
    const auto& geom = m_geometry.size().x > 0.0f ? m_geometry : context.parentGeometry;
    if (geom.size().x <= 0.0f || geom.size().y <= 0.0f) return;

    glm::vec2 basePos = geom.absolutePosition();
    glm::vec2 size = geom.size();

    // Solid dark backdrop
    renderer.drawRect({basePos.x, basePos.y, size.x, size.y}, glm::vec4(0.12f, 0.12f, 0.14f, 1.0f));

    // CRITICAL: Push clip rect to strictly clip all designer drawing inside the viewport!
    renderer.pushClipRect(glm::vec4(basePos.x, basePos.y, size.x, size.y));

    // 1. Grid Background
    DrawDesignerGrid(renderer, geom);

    // 2. Virtual Screen Frame (Monitor/Canvas)
    DrawVirtualScreenFrame(renderer, geom);

    // 3. Safe Zones Overlay
    if (m_ShowSafeZones) {
        DrawSafeZones(renderer, geom);
    }

    // 4. Render Widget Hierarchy
    if (m_Editor) {
        auto root = m_Editor->GetState().UICanvasRoot;
        if (root) {
            DrawWidgetTree(renderer, root, geom);
        }
    }

    // 5. Alignment Snapping Guides
    DrawAlignmentGuides(renderer, geom);

    // 6. Selected Widget Transform Gizmo & Anchor Cloverleaf
    if (m_Editor && !m_IsLivePreview) {
        auto selected = m_Editor->GetState().UISelectedNode;
        if (selected && selected->id != "CanvasRoot" && selected->label != "CanvasRoot") {
            DrawTransformGizmo(renderer, selected, geom);
            DrawAnchorGizmo(renderer, selected, geom);
        }
    }

    renderer.popClipRect();
}

void SWidgetDesignerView::DrawDesignerGrid(Engivix::UI::IUIRenderer& renderer, const Engivix::UI::Geometry& geom) const {
    glm::vec2 basePos = geom.absolutePosition();
    glm::vec2 size = geom.size();

    // Solid dark canvas backdrop
    renderer.drawRect({basePos.x, basePos.y, size.x, size.y}, glm::vec4(0.12f, 0.12f, 0.14f, 1.0f));

    if (!m_ShowGrid) return;

    float minorStep = 20.0f * m_ZoomScale;
    float majorStep = 100.0f * m_ZoomScale;

    if (minorStep >= 6.0f) {
        // Minor grid lines
        float startX = std::fmod(m_PanOffset.x, minorStep);
        if (startX < 0) startX += minorStep;
        for (float x = basePos.x + startX; x < basePos.x + size.x; x += minorStep) {
            renderer.drawRect({x, basePos.y, 1.0f, size.y}, glm::vec4(0.16f, 0.16f, 0.18f, 0.8f));
        }

        float startY = std::fmod(m_PanOffset.y, minorStep);
        if (startY < 0) startY += minorStep;
        for (float y = basePos.y + startY; y < basePos.y + size.y; y += minorStep) {
            renderer.drawRect({basePos.x, y, size.x, 1.0f}, glm::vec4(0.16f, 0.16f, 0.18f, 0.8f));
        }
    }

    // Major grid lines
    if (majorStep >= 12.0f) {
        float startX = std::fmod(m_PanOffset.x, majorStep);
        if (startX < 0) startX += majorStep;
        for (float x = basePos.x + startX; x < basePos.x + size.x; x += majorStep) {
            renderer.drawRect({x, basePos.y, 1.0f, size.y}, glm::vec4(0.20f, 0.20f, 0.24f, 0.9f));
        }

        float startY = std::fmod(m_PanOffset.y, majorStep);
        if (startY < 0) startY += majorStep;
        for (float y = basePos.y + startY; y < basePos.y + size.y; y += majorStep) {
            renderer.drawRect({basePos.x, y, size.x, 1.0f}, glm::vec4(0.20f, 0.20f, 0.24f, 0.9f));
        }
    }
}

void SWidgetDesignerView::DrawVirtualScreenFrame(Engivix::UI::IUIRenderer& renderer, const Engivix::UI::Geometry& geom) const {
    glm::vec2 canvasSize = GetCanvasSize();
    glm::vec4 screen = CanvasRectToScreen({0.0f, 0.0f, canvasSize.x, canvasSize.y}, geom);

    // Drop shadow
    renderer.drawRoundedRect({screen.x + 8.0f, screen.y + 8.0f, screen.z, screen.w}, glm::vec4(0.0f, 0.0f, 0.0f, 0.45f), 4.0f, 16);

    // Virtual Screen Surface
    renderer.drawRect(screen, glm::vec4(0.18f, 0.18f, 0.20f, 1.0f));

    // Outer Crisp Border
    renderer.drawRectOutline(screen, glm::vec4(0.35f, 0.38f, 0.45f, 0.8f), 1.0f);

    // Screen Header Pill (Resolution badge)
    glm::vec4 badgeRect = {screen.x, screen.y - 24.0f, std::min(screen.z, 260.0f), 20.0f};
    if (badgeRect.y >= geom.absolutePosition().y) {
        renderer.drawRoundedRect(badgeRect, glm::vec4(0.12f, 0.12f, 0.14f, 0.95f), 3.0f, 8);
        renderer.drawRoundedRectStroke(badgeRect, glm::vec4(0.25f, 0.28f, 0.35f, 0.8f), 3.0f, 1.0f, 8);
        
        // Small active screen dot
        renderer.drawRect({badgeRect.x + 6.0f, badgeRect.y + 6.0f, 8.0f, 8.0f}, glm::vec4(0.0f, 0.7f, 1.0f, 1.0f));

        auto fr = FontManager::get().getFont();
        float ascent = TextUtils::getAscent(fr);
        std::string resText = "Screen (" + FormatFloat(canvasSize.x) + " × " + FormatFloat(canvasSize.y) + ")";
        float textY = badgeRect.y + (badgeRect.w + ascent) * 0.5f - 2.0f;
        TextUtils::drawText(renderer, fr, resText, badgeRect.x + 18.0f, textY, glm::vec4(0.85f, 0.88f, 0.95f, 0.9f));
    }
}

void SWidgetDesignerView::DrawSafeZones(Engivix::UI::IUIRenderer& renderer, const Engivix::UI::Geometry& geom) const {
    glm::vec2 canvasSize = GetCanvasSize();
    
    // Action Safe (90%)
    glm::vec4 actionSafeCanvas = {
        canvasSize.x * 0.05f,
        canvasSize.y * 0.05f,
        canvasSize.x * 0.90f,
        canvasSize.y * 0.90f
    };
    glm::vec4 actionSafeScreen = CanvasRectToScreen(actionSafeCanvas, geom);
    renderer.drawRectOutline(actionSafeScreen, glm::vec4(0.85f, 0.75f, 0.1f, 0.35f), 1.0f);

    // Title Safe (80%)
    glm::vec4 titleSafeCanvas = {
        canvasSize.x * 0.10f,
        canvasSize.y * 0.10f,
        canvasSize.x * 0.80f,
        canvasSize.y * 0.80f
    };
    glm::vec4 titleSafeScreen = CanvasRectToScreen(titleSafeCanvas, geom);
    renderer.drawRectOutline(titleSafeScreen, glm::vec4(0.0f, 0.75f, 0.9f, 0.35f), 1.0f);
}

void SWidgetDesignerView::DrawWidgetTree(Engivix::UI::IUIRenderer& renderer, Ref<Engivix::UI::FTreeNode> node, const Engivix::UI::Geometry& geom) const {
    if (!node) return;

    if (node->id != "CanvasRoot" && node->label != "CanvasRoot" && (!m_Editor || node != m_Editor->GetState().UICanvasRoot)) {
        glm::vec4 canvasRect = GetNodeCanvasRect(node);
        glm::vec4 screenRect = CanvasRectToScreen(canvasRect, geom);
        DrawWidgetNode(renderer, node, screenRect);
    }

    for (const auto& child : node->children) {
        DrawWidgetTree(renderer, child, geom);
    }
}

void SWidgetDesignerView::DrawWidgetNode(Engivix::UI::IUIRenderer& renderer, Ref<Engivix::UI::FTreeNode> node, const glm::vec4& screenRect) const {
    if (!node) return;

    bool bHovered = (m_HoveredNode == node);
    auto fr = FontManager::get().getFont();

    if (node->id == "SButton") {
        glm::vec4 btnBg = bHovered ? glm::vec4(0.24f, 0.28f, 0.36f, 1.0f) : glm::vec4(0.18f, 0.20f, 0.24f, 1.0f);
        renderer.drawRoundedRect(screenRect, btnBg, 4.0f * m_ZoomScale, 16);
        renderer.drawRoundedRectStroke(screenRect, glm::vec4(0.35f, 0.40f, 0.50f, 0.8f), 4.0f * m_ZoomScale, 1.0f, 16);
        
        // Inner accent bar
        renderer.drawRect({screenRect.x + 2.0f, screenRect.y + screenRect.w - 3.0f, screenRect.z - 4.0f, 2.0f}, glm::vec4(0.0f, 0.65f, 1.0f, 0.7f));

        // Centered button text
        float textY = screenRect.y + (screenRect.w - 12.0f) * 0.5f;
        TextUtils::drawText(renderer, fr, node->label, screenRect.x + 10.0f * m_ZoomScale, textY, glm::vec4(0.95f, 0.95f, 0.98f, 1.0f));
    }
    else if (node->id == "STextBlock") {
        // Text block outline & subtle background
        renderer.drawRect(screenRect, glm::vec4(0.14f, 0.14f, 0.16f, 0.4f));
        renderer.drawRectOutline(screenRect, glm::vec4(0.4f, 0.4f, 0.45f, 0.4f), 1.0f);

        float textY = screenRect.y + (screenRect.w - 12.0f) * 0.5f;
        TextUtils::drawText(renderer, fr, node->label, screenRect.x + 4.0f * m_ZoomScale, textY, glm::vec4(0.95f, 0.95f, 0.95f, 1.0f));
    }
    else if (node->id == "SProgressBar") {
        renderer.drawRoundedRect(screenRect, glm::vec4(0.12f, 0.12f, 0.14f, 1.0f), 3.0f * m_ZoomScale, 8);
        renderer.drawRoundedRectStroke(screenRect, glm::vec4(0.3f, 0.3f, 0.35f, 0.8f), 3.0f * m_ZoomScale, 1.0f, 8);

        // 55% progress fill
        glm::vec4 fillRect = {screenRect.x + 2.0f, screenRect.y + 2.0f, (screenRect.z - 4.0f) * 0.55f, screenRect.w - 4.0f};
        renderer.drawRoundedRect(fillRect, glm::vec4(0.0f, 0.65f, 1.0f, 0.9f), 2.0f * m_ZoomScale, 8);

        float textY = screenRect.y + (screenRect.w - 12.0f) * 0.5f;
        TextUtils::drawText(renderer, fr, "55%", screenRect.x + screenRect.z * 0.5f - 10.0f, textY, glm::vec4(1.0f));
    }
    else if (node->id == "SSlider") {
        float grooveH = 6.0f * m_ZoomScale;
        glm::vec4 groove = {screenRect.x, screenRect.y + (screenRect.w - grooveH) * 0.5f, screenRect.z, grooveH};
        renderer.drawRoundedRect(groove, glm::vec4(0.12f, 0.12f, 0.14f, 1.0f), 3.0f * m_ZoomScale, 8);

        // Thumb handle
        float thumbR = 8.0f * m_ZoomScale;
        glm::vec4 thumb = {screenRect.x + screenRect.z * 0.4f - thumbR, screenRect.y + screenRect.w * 0.5f - thumbR, thumbR * 2.0f, thumbR * 2.0f};
        renderer.drawRoundedRect(thumb, glm::vec4(0.9f, 0.9f, 0.9f, 1.0f), thumbR, 16);
    }
    else if (node->id == "SImage") {
        renderer.drawRect(screenRect, glm::vec4(0.12f, 0.14f, 0.18f, 0.85f));
        renderer.drawRectOutline(screenRect, glm::vec4(0.25f, 0.32f, 0.42f, 0.6f), 1.0f);

        float centerX = screenRect.x + screenRect.z * 0.5f;
        float centerY = screenRect.y + screenRect.w * 0.5f;

        if (screenRect.z > 40.0f && screenRect.w > 24.0f) {
            std::string imgLabel = node->label.empty() ? "Image" : node->label;
            float labelW = TextUtils::measureTextWidth(fr, imgLabel);
            float labelX = centerX - labelW * 0.5f;
            float labelY = centerY + 12.0f;
            TextUtils::drawText(renderer, fr, imgLabel, labelX, labelY, glm::vec4(0.55f, 0.60f, 0.70f, 0.9f));

            float crossR = std::clamp(std::min(screenRect.z, screenRect.w) * 0.12f, 4.0f, 16.0f);
            renderer.drawRectOutline({centerX - crossR, centerY - crossR - 6.0f, crossR * 2.0f, crossR * 2.0f}, glm::vec4(0.35f, 0.45f, 0.60f, 0.5f), 1.0f);
        }
    }
    else if (node->id == "SInputGlyph") {
        // Procedural Controller Auto-Glyph
        float rad = std::min(screenRect.w, 24.0f) * 0.45f;
        glm::vec4 pill = {screenRect.x + 4.0f, screenRect.y + (screenRect.w - rad * 2.0f) * 0.5f, rad * 2.0f, rad * 2.0f};
        
        // Draw Xbox green button prompt
        renderer.drawRoundedRect(pill, glm::vec4(0.10f, 0.50f, 0.25f, 1.0f), rad, 16);
        renderer.drawRoundedRectStroke(pill, glm::vec4(0.2f, 0.9f, 0.4f, 1.0f), rad, 1.5f, 16);
        TextUtils::drawText(renderer, fr, "A", pill.x + rad - 4.0f, pill.y + rad - 6.0f, glm::vec4(1.0f));

        std::string action = node->attributes.contains("ActionName") ? node->attributes["ActionName"] : "Interact";
        float textY = screenRect.y + (screenRect.w - 12.0f) * 0.5f;
        TextUtils::drawText(renderer, fr, action, pill.x + pill.z + 8.0f, textY, glm::vec4(0.9f, 0.9f, 0.95f, 1.0f));
    }
    else {
        // Generic panel container (VerticalBox, HorizontalBox, Border, Canvas)
        renderer.drawRect(screenRect, glm::vec4(0.14f, 0.15f, 0.18f, 0.25f));
        renderer.drawRectOutline(screenRect, glm::vec4(0.28f, 0.32f, 0.40f, 0.6f), 1.0f);

        // Header band with icon
        float headerH = 18.0f * m_ZoomScale;
        renderer.drawRect({screenRect.x, screenRect.y, screenRect.z, headerH}, glm::vec4(0.16f, 0.18f, 0.22f, 0.7f));
        
        std::string containerIcon = "aspect-ratio";
        if (node->id == "SVerticalBox") containerIcon = "view-headline";
        else if (node->id == "SHorizontalBox") containerIcon = "view-column";

        renderer.drawIcon({screenRect.x + 4.0f, screenRect.y + (headerH - 12.0f) * 0.5f, 12.0f, 12.0f}, containerIcon, glm::vec4(0.0f, 0.7f, 1.0f, 0.8f));

        if (!m_Editor || m_Editor->GetState().UISelectedNode != node) {
            float textY = screenRect.y + (headerH + TextUtils::getAscent(fr)) * 0.5f - 2.0f;
            TextUtils::drawText(renderer, fr, node->label, screenRect.x + 20.0f, textY, glm::vec4(0.6f, 0.65f, 0.75f, 0.85f));
        }
    }

    if (bHovered && (!m_Editor || m_Editor->GetState().UISelectedNode != node)) {
        renderer.drawRectOutline(screenRect, glm::vec4(1.0f, 1.0f, 1.0f, 0.65f), 1.0f);
    }
}

void SWidgetDesignerView::DrawTransformGizmo(Engivix::UI::IUIRenderer& renderer, Ref<Engivix::UI::FTreeNode> selectedNode, const Engivix::UI::Geometry& geom) const {
    if (!selectedNode) return;

    glm::vec4 canvasRect = GetNodeCanvasRect(selectedNode);
    glm::vec4 s = CanvasRectToScreen(canvasRect, geom);

    // 1. Vibrant Unreal Cyan Selection Bounding Box
    glm::vec4 cyanColor = glm::vec4(0.0f, 0.68f, 1.0f, 1.0f);
    renderer.drawRectOutline(s, cyanColor, 1.5f);

    // 2. The 8 Resize Handles (White fill with Cyan border)
    float handleSize = 7.0f;
    glm::vec4 handleFill = glm::vec4(1.0f, 1.0f, 1.0f, 1.0f);
    glm::vec4 handleStroke = cyanColor;

    auto drawHandle = [&](float x, float y, EGizmoHandle handleType) {
        glm::vec4 hRect = {x - handleSize * 0.5f, y - handleSize * 0.5f, handleSize, handleSize};
        bool isHandleHovered = (m_HoveredHandle == handleType || m_ActiveHandle == handleType);
        
        glm::vec4 fill = isHandleHovered ? cyanColor : handleFill;
        glm::vec4 stroke = isHandleHovered ? glm::vec4(1.0f) : handleStroke;

        renderer.drawRect(hRect, fill);
        renderer.drawRectOutline(hRect, stroke, 1.0f);
    };

    drawHandle(s.x, s.y, EGizmoHandle::TopLeft);
    drawHandle(s.x + s.z * 0.5f, s.y, EGizmoHandle::Top);
    drawHandle(s.x + s.z, s.y, EGizmoHandle::TopRight);
    drawHandle(s.x + s.z, s.y + s.w * 0.5f, EGizmoHandle::Right);
    drawHandle(s.x + s.z, s.y + s.w, EGizmoHandle::BottomRight);
    drawHandle(s.x + s.z * 0.5f, s.y + s.w, EGizmoHandle::Bottom);
    drawHandle(s.x, s.y + s.w, EGizmoHandle::BottomLeft);
    drawHandle(s.x, s.y + s.w * 0.5f, EGizmoHandle::Left);

    // 3. Dimension readout badge above the widget
    auto fr = FontManager::get().getFont();
    float ascent = TextUtils::getAscent(fr);

    std::string badgeText = selectedNode->label + " (" + FormatFloat(canvasRect.z) + " × " + FormatFloat(canvasRect.w) + ")";
    float badgeTextW = TextUtils::measureTextWidth(fr, badgeText);
    float badgeW = badgeTextW + 20.0f;
    float badgeY = s.y - 20.0f;
    if (badgeY < geom.absolutePosition().y + 4.0f) {
        badgeY = s.y + 4.0f;
    }
    glm::vec4 dimBadge = {s.x, badgeY, badgeW, 16.0f};

    renderer.drawRoundedRect(dimBadge, glm::vec4(0.08f, 0.09f, 0.12f, 0.95f), 3.0f, 8);
    renderer.drawRoundedRectStroke(dimBadge, glm::vec4(0.0f, 0.68f, 1.0f, 0.7f), 3.0f, 1.0f, 8);
    renderer.drawRect({dimBadge.x + 4.0f, dimBadge.y + 5.0f, 6.0f, 6.0f}, cyanColor);

    float textY = dimBadge.y + (dimBadge.w + ascent) * 0.5f - 2.0f;
    TextUtils::drawText(renderer, fr, badgeText, dimBadge.x + 14.0f, textY, glm::vec4(0.92f, 0.94f, 0.98f, 1.0f));
}

void SWidgetDesignerView::DrawAnchorGizmo(Engivix::UI::IUIRenderer& renderer, Ref<Engivix::UI::FTreeNode> selectedNode, const Engivix::UI::Geometry& geom) const {
    if (!selectedNode || !IsCanvasChild(selectedNode)) return;

    glm::vec2 canvasSize = GetCanvasSize();
    Engivix::UI::FAnchor anchor = GetNodeAnchor(selectedNode);

    glm::vec4 canvasRect = GetNodeCanvasRect(selectedNode);
    glm::vec4 s = CanvasRectToScreen(canvasRect, geom);

    glm::vec4 cloverColor = glm::vec4(1.0f, 0.85f, 0.15f, 1.0f);
    glm::vec4 marginLineColor = glm::vec4(1.0f, 0.85f, 0.15f, 0.55f);

    if (anchor.min == anchor.max) {
        // Point anchor -> 4-petal cloverleaf medallion
        glm::vec2 anchorScreenPos = CanvasToScreen(anchor.min * canvasSize, geom);

        // Draw dotted/solid margin lines connecting anchor to widget corners/edges
        renderer.drawRect({std::min(anchorScreenPos.x, s.x), anchorScreenPos.y, std::abs(s.x - anchorScreenPos.x), 1.0f}, marginLineColor);
        renderer.drawRect({anchorScreenPos.x, std::min(anchorScreenPos.y, s.y), 1.0f, std::abs(s.y - anchorScreenPos.y)}, marginLineColor);

        // Cloverleaf 4 petals
        float petalSize = 5.0f;
        float offset = 4.0f;
        // Center core
        renderer.drawRoundedRect({anchorScreenPos.x - 3.0f, anchorScreenPos.y - 3.0f, 6.0f, 6.0f}, cloverColor, 3.0f, 16);
        // Top petal
        renderer.drawTriangle({anchorScreenPos.x - petalSize, anchorScreenPos.y - offset},
                             {anchorScreenPos.x + petalSize, anchorScreenPos.y - offset},
                             {anchorScreenPos.x, anchorScreenPos.y - offset - petalSize * 1.5f}, cloverColor);
        // Bottom petal
        renderer.drawTriangle({anchorScreenPos.x - petalSize, anchorScreenPos.y + offset},
                             {anchorScreenPos.x + petalSize, anchorScreenPos.y + offset},
                             {anchorScreenPos.x, anchorScreenPos.y + offset + petalSize * 1.5f}, cloverColor);
        // Left petal
        renderer.drawTriangle({anchorScreenPos.x - offset, anchorScreenPos.y - petalSize},
                             {anchorScreenPos.x - offset, anchorScreenPos.y + petalSize},
                             {anchorScreenPos.x - offset - petalSize * 1.5f, anchorScreenPos.y}, cloverColor);
        // Right petal
        renderer.drawTriangle({anchorScreenPos.x + offset, anchorScreenPos.y - petalSize},
                             {anchorScreenPos.x + offset, anchorScreenPos.y + petalSize},
                             {anchorScreenPos.x + offset + petalSize * 1.5f, anchorScreenPos.y}, cloverColor);
    } else {
        // Stretch anchor -> 4 corner split anchors with margin lines
        glm::vec2 tl = CanvasToScreen(anchor.min * canvasSize, geom);
        glm::vec2 br = CanvasToScreen(anchor.max * canvasSize, geom);
        glm::vec2 tr = CanvasToScreen(glm::vec2(anchor.max.x, anchor.min.y) * canvasSize, geom);
        glm::vec2 bl = CanvasToScreen(glm::vec2(anchor.min.x, anchor.max.y) * canvasSize, geom);

        auto drawCorner = [&](const glm::vec2& pt) {
            renderer.drawRoundedRect({pt.x - 3.0f, pt.y - 3.0f, 6.0f, 6.0f}, cloverColor, 3.0f, 8);
        };

        drawCorner(tl);
        drawCorner(tr);
        drawCorner(bl);
        drawCorner(br);

        // Margin lines
        renderer.drawRect({tl.x, s.y, tr.x - tl.x, 1.0f}, marginLineColor);
        renderer.drawRect({bl.x, s.y + s.w, br.x - bl.x, 1.0f}, marginLineColor);
        renderer.drawRect({s.x, tl.y, 1.0f, bl.y - tl.y}, marginLineColor);
        renderer.drawRect({s.x + s.z, tr.y, 1.0f, br.y - tr.y}, marginLineColor);
    }
}

void SWidgetDesignerView::DrawAlignmentGuides(Engivix::UI::IUIRenderer& renderer, const Engivix::UI::Geometry& geom) const {
    glm::vec2 basePos = geom.absolutePosition();
    glm::vec2 size = geom.size();
    glm::vec4 guideColor = glm::vec4(1.0f, 0.2f, 0.6f, 0.85f); // Unreal Pink Snap Guide

    if (m_ShowSnapGuideX) {
        glm::vec2 screenPt = CanvasToScreen({m_SnapGuideX, 0.0f}, geom);
        renderer.drawRect({screenPt.x, basePos.y, 1.0f, size.y}, guideColor);
    }
    if (m_ShowSnapGuideY) {
        glm::vec2 screenPt = CanvasToScreen({0.0f, m_SnapGuideY}, geom);
        renderer.drawRect({basePos.x, screenPt.y, size.x, 1.0f}, guideColor);
    }
}

Engivix::UI::FReply SWidgetDesignerView::onMouseButtonDown(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) {
    // Right click, Middle click or Alt+Left for Pan (Unreal Engine standard)
    if (mouseEvent.button == Engivix::UI::EKeys::RightMouseButton ||
        mouseEvent.button == Engivix::UI::EKeys::MiddleMouseButton ||
        (mouseEvent.button == Engivix::UI::EKeys::LeftMouseButton && mouseEvent.hasAlt())) {
        m_IsPanning = true;
        m_PanStartMousePos = mouseEvent.position;
        m_PanStartOffset = m_PanOffset;
        return Engivix::UI::FReply::Handled().capture().setFocus();
    }

    if (mouseEvent.button == Engivix::UI::EKeys::LeftMouseButton && m_Editor) {
        auto selected = m_Editor->GetState().UISelectedNode;

        // 1. Check anchor handle hit
        if (selected && selected->id != "CanvasRoot" && IsCanvasChild(selected)) {
            glm::vec4 canvasRect = GetNodeCanvasRect(selected);
            auto anchor = GetNodeAnchor(selected);
            auto anchorHit = HitTestAnchorHandles(mouseEvent.position, canvasRect, anchor, myGeometry);
            if (anchorHit != EAnchorHandle::None) {
                m_ActiveAnchorHandle = anchorHit;
                m_DragStartMousePos = mouseEvent.position;
                m_DragInitialAnchorMin = anchor.min;
                m_DragInitialAnchorMax = anchor.max;
                return Engivix::UI::FReply::Handled().capture();
            }

            // 2. Check gizmo handle hit
            glm::vec4 s = CanvasRectToScreen(canvasRect, myGeometry);
            auto gizmoHit = HitTestGizmoHandles(mouseEvent.position, s);
            if (gizmoHit != EGizmoHandle::None) {
                m_ActiveHandle = gizmoHit;
                m_DragStartMousePos = mouseEvent.position;
                try {
                    float ox = selected->attributes.contains("OffsetX") ? std::stof(selected->attributes["OffsetX"]) : 0.0f;
                    float oy = selected->attributes.contains("OffsetY") ? std::stof(selected->attributes["OffsetY"]) : 0.0f;
                    float sx = selected->attributes.contains("SizeX") ? std::stof(selected->attributes["SizeX"]) : 100.0f;
                    float sy = selected->attributes.contains("SizeY") ? std::stof(selected->attributes["SizeY"]) : 30.0f;
                    m_DragInitialOffset = glm::vec2(ox, oy);
                    m_DragInitialSize = glm::vec2(sx, sy);
                } catch (...) {}
                return Engivix::UI::FReply::Handled().capture();
            }
        }

        // 3. Check clicking on widget to select
        glm::vec2 canvasPos = ScreenToCanvas(mouseEvent.position, myGeometry);
        auto hit = HitTestNodeAtCanvasPos(m_Editor->GetState().UICanvasRoot, canvasPos);
        glm::vec2 canvasSize = GetCanvasSize();
        if (!hit && canvasPos.x >= 0.0f && canvasPos.x <= canvasSize.x && canvasPos.y >= 0.0f && canvasPos.y <= canvasSize.y) {
            hit = m_Editor->GetState().UICanvasRoot;
        }

        m_Editor->GetState().UISelectedNode = hit;
        if (m_OnWidgetSelected) {
            m_OnWidgetSelected(hit);
        }

        if (hit) {
            m_ActiveHandle = EGizmoHandle::Body;
            m_DragStartMousePos = mouseEvent.position;
            try {
                float ox = hit->attributes.contains("OffsetX") ? std::stof(hit->attributes["OffsetX"]) : 0.0f;
                float oy = hit->attributes.contains("OffsetY") ? std::stof(hit->attributes["OffsetY"]) : 0.0f;
                float sx = hit->attributes.contains("SizeX") ? std::stof(hit->attributes["SizeX"]) : 100.0f;
                float sy = hit->attributes.contains("SizeY") ? std::stof(hit->attributes["SizeY"]) : 30.0f;
                m_DragInitialOffset = glm::vec2(ox, oy);
                m_DragInitialSize = glm::vec2(sx, sy);
            } catch (...) {}
            invalidate(Engivix::UI::EInvalidateReason::Paint, false);
            return Engivix::UI::FReply::Handled().capture();
        }

        invalidate(Engivix::UI::EInvalidateReason::Paint, false);
        return Engivix::UI::FReply::Handled();
    }

    return Engivix::UI::FReply::Unhandled();
}

Engivix::UI::FReply SWidgetDesignerView::onMouseButtonUp(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) {
    if (m_IsPanning) {
        m_IsPanning = false;
        return Engivix::UI::FReply::Handled().release();
    }

    if (m_ActiveHandle != EGizmoHandle::None || m_ActiveAnchorHandle != EAnchorHandle::None) {
        m_ActiveHandle = EGizmoHandle::None;
        m_ActiveAnchorHandle = EAnchorHandle::None;
        m_ShowSnapGuideX = false;
        m_ShowSnapGuideY = false;
        if (m_OnDesignModified) {
            m_OnDesignModified();
        }
        invalidate(Engivix::UI::EInvalidateReason::Paint, false);
        return Engivix::UI::FReply::Handled().release();
    }

    return Engivix::UI::FReply::Unhandled();
}

void SWidgetDesignerView::onMouseMove(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) {
    if (m_IsPanning) {
        glm::vec2 delta = mouseEvent.position - m_PanStartMousePos;
        m_PanOffset = m_PanStartOffset + delta;
        invalidate(Engivix::UI::EInvalidateReason::Paint, false);
        return;
    }

    // Anchor dragging
    if (m_ActiveAnchorHandle != EAnchorHandle::None && m_Editor && m_Editor->GetState().UISelectedNode) {
        auto node = m_Editor->GetState().UISelectedNode;
        glm::vec2 canvasPos = ScreenToCanvas(mouseEvent.position, myGeometry);
        glm::vec2 canvasSize = GetCanvasSize();
        glm::vec2 norm = glm::clamp(canvasPos / canvasSize, glm::vec2(0.0f), glm::vec2(1.0f));

        // Snap near 0.0, 0.5, 1.0
        auto snapAnchor = [](float v) {
            if (std::abs(v - 0.0f) < 0.03f) return 0.0f;
            if (std::abs(v - 0.5f) < 0.03f) return 0.5f;
            if (std::abs(v - 1.0f) < 0.03f) return 1.0f;
            return v;
        };
        norm.x = snapAnchor(norm.x);
        norm.y = snapAnchor(norm.y);

        if (m_ActiveAnchorHandle == EAnchorHandle::Center) {
            node->attributes["AnchorMinX"] = std::to_string(norm.x);
            node->attributes["AnchorMinY"] = std::to_string(norm.y);
            node->attributes["AnchorMaxX"] = std::to_string(norm.x);
            node->attributes["AnchorMaxY"] = std::to_string(norm.y);
            node->attributes["Anchor"] = "Custom";
        }
        else if (m_ActiveAnchorHandle == EAnchorHandle::TopLeft) {
            node->attributes["AnchorMinX"] = std::to_string(norm.x);
            node->attributes["AnchorMinY"] = std::to_string(norm.y);
            node->attributes["Anchor"] = "Custom";
        }
        else if (m_ActiveAnchorHandle == EAnchorHandle::BottomRight) {
            node->attributes["AnchorMaxX"] = std::to_string(norm.x);
            node->attributes["AnchorMaxY"] = std::to_string(norm.y);
            node->attributes["Anchor"] = "Custom";
        }

        if (m_OnDesignModified) m_OnDesignModified();
        invalidate(Engivix::UI::EInvalidateReason::Paint, false);
        return;
    }

    // Transform Gizmo dragging
    if (m_ActiveHandle != EGizmoHandle::None && m_Editor && m_Editor->GetState().UISelectedNode) {
        auto node = m_Editor->GetState().UISelectedNode;
        auto parent = node->parent.lock();
        bool isCanvas = IsCanvasChild(node);

        if (!isCanvas && parent) {
            if (parent->id == "SVerticalBox") {
                if (m_ActiveHandle == EGizmoHandle::Bottom || m_ActiveHandle == EGizmoHandle::BottomRight) {
                    glm::vec2 screenDelta = mouseEvent.position - m_DragStartMousePos;
                    glm::vec2 canvasDelta = screenDelta / m_ZoomScale;
                    float newH = std::max(16.0f, SnapValue(m_DragInitialSize.y + canvasDelta.y));
                    node->attributes["SizeY"] = FormatFloat(newH);
                    if (m_OnDesignModified) m_OnDesignModified();
                    invalidate(Engivix::UI::EInvalidateReason::Paint, false);
                    return;
                }
                if (m_ActiveHandle == EGizmoHandle::Body) {
                    glm::vec2 screenDelta = mouseEvent.position - m_DragStartMousePos;
                    if (std::abs(screenDelta.y) > 24.0f * m_ZoomScale) {
                        auto& ch = parent->children;
                        auto it = std::find(ch.begin(), ch.end(), node);
                        if (it != ch.end()) {
                            size_t idx = std::distance(ch.begin(), it);
                            if (screenDelta.y > 0 && idx + 1 < ch.size()) {
                                std::swap(ch[idx], ch[idx + 1]);
                                m_DragStartMousePos = mouseEvent.position;
                                if (m_OnDesignModified) m_OnDesignModified();
                                invalidate(Engivix::UI::EInvalidateReason::Paint, false);
                                return;
                            } else if (screenDelta.y < 0 && idx > 0) {
                                std::swap(ch[idx], ch[idx - 1]);
                                m_DragStartMousePos = mouseEvent.position;
                                if (m_OnDesignModified) m_OnDesignModified();
                                invalidate(Engivix::UI::EInvalidateReason::Paint, false);
                                return;
                            }
                        }
                    }
                    return;
                }
            }
            else if (parent->id == "SHorizontalBox") {
                if (m_ActiveHandle == EGizmoHandle::Right || m_ActiveHandle == EGizmoHandle::BottomRight) {
                    glm::vec2 screenDelta = mouseEvent.position - m_DragStartMousePos;
                    glm::vec2 canvasDelta = screenDelta / m_ZoomScale;
                    float newW = std::max(20.0f, SnapValue(m_DragInitialSize.x + canvasDelta.x));
                    node->attributes["SizeX"] = FormatFloat(newW);
                    if (m_OnDesignModified) m_OnDesignModified();
                    invalidate(Engivix::UI::EInvalidateReason::Paint, false);
                    return;
                }
                if (m_ActiveHandle == EGizmoHandle::Body) {
                    glm::vec2 screenDelta = mouseEvent.position - m_DragStartMousePos;
                    if (std::abs(screenDelta.x) > 24.0f * m_ZoomScale) {
                        auto& ch = parent->children;
                        auto it = std::find(ch.begin(), ch.end(), node);
                        if (it != ch.end()) {
                            size_t idx = std::distance(ch.begin(), it);
                            if (screenDelta.x > 0 && idx + 1 < ch.size()) {
                                std::swap(ch[idx], ch[idx + 1]);
                                m_DragStartMousePos = mouseEvent.position;
                                if (m_OnDesignModified) m_OnDesignModified();
                                invalidate(Engivix::UI::EInvalidateReason::Paint, false);
                                return;
                            } else if (screenDelta.x < 0 && idx > 0) {
                                std::swap(ch[idx], ch[idx - 1]);
                                m_DragStartMousePos = mouseEvent.position;
                                if (m_OnDesignModified) m_OnDesignModified();
                                invalidate(Engivix::UI::EInvalidateReason::Paint, false);
                                return;
                            }
                        }
                    }
                    return;
                }
            }
        }

        glm::vec2 screenDelta = mouseEvent.position - m_DragStartMousePos;
        glm::vec2 canvasDelta = screenDelta / m_ZoomScale;

        glm::vec2 canvasSize = GetCanvasSize();
        m_ShowSnapGuideX = false;
        m_ShowSnapGuideY = false;

        if (m_ActiveHandle == EGizmoHandle::Body) {
            float newX = SnapValue(m_DragInitialOffset.x + canvasDelta.x);
            float newY = SnapValue(m_DragInitialOffset.y + canvasDelta.y);

            // Alignment snaps with canvas center
            if (std::abs(newX + m_DragInitialSize.x * 0.5f - canvasSize.x * 0.5f) < 8.0f) {
                newX = canvasSize.x * 0.5f - m_DragInitialSize.x * 0.5f;
                m_ShowSnapGuideX = true;
                m_SnapGuideX = canvasSize.x * 0.5f;
            }
            if (std::abs(newY + m_DragInitialSize.y * 0.5f - canvasSize.y * 0.5f) < 8.0f) {
                newY = canvasSize.y * 0.5f - m_DragInitialSize.y * 0.5f;
                m_ShowSnapGuideY = true;
                m_SnapGuideY = canvasSize.y * 0.5f;
            }

            node->attributes["OffsetX"] = FormatFloat(newX);
            node->attributes["OffsetY"] = FormatFloat(newY);
        }
        else if (m_ActiveHandle == EGizmoHandle::Right) {
            float newW = std::max(10.0f, SnapValue(m_DragInitialSize.x + canvasDelta.x));
            node->attributes["SizeX"] = FormatFloat(newW);
        }
        else if (m_ActiveHandle == EGizmoHandle::Bottom) {
            float newH = std::max(10.0f, SnapValue(m_DragInitialSize.y + canvasDelta.y));
            node->attributes["SizeY"] = FormatFloat(newH);
        }
        else if (m_ActiveHandle == EGizmoHandle::BottomRight) {
            float newW = std::max(10.0f, SnapValue(m_DragInitialSize.x + canvasDelta.x));
            float newH = std::max(10.0f, SnapValue(m_DragInitialSize.y + canvasDelta.y));
            node->attributes["SizeX"] = FormatFloat(newW);
            node->attributes["SizeY"] = FormatFloat(newH);
        }
        else if (m_ActiveHandle == EGizmoHandle::Left) {
            float newW = std::max(10.0f, SnapValue(m_DragInitialSize.x - canvasDelta.x));
            float newX = SnapValue(m_DragInitialOffset.x + (m_DragInitialSize.x - newW));
            node->attributes["SizeX"] = FormatFloat(newW);
            node->attributes["OffsetX"] = FormatFloat(newX);
        }
        else if (m_ActiveHandle == EGizmoHandle::Top) {
            float newH = std::max(10.0f, SnapValue(m_DragInitialSize.y - canvasDelta.y));
            float newY = SnapValue(m_DragInitialOffset.y + (m_DragInitialSize.y - newH));
            node->attributes["SizeY"] = FormatFloat(newH);
            node->attributes["OffsetY"] = FormatFloat(newY);
        }
        else if (m_ActiveHandle == EGizmoHandle::TopLeft) {
            float newW = std::max(10.0f, SnapValue(m_DragInitialSize.x - canvasDelta.x));
            float newX = SnapValue(m_DragInitialOffset.x + (m_DragInitialSize.x - newW));
            float newH = std::max(10.0f, SnapValue(m_DragInitialSize.y - canvasDelta.y));
            float newY = SnapValue(m_DragInitialOffset.y + (m_DragInitialSize.y - newH));
            node->attributes["SizeX"] = FormatFloat(newW);
            node->attributes["OffsetX"] = FormatFloat(newX);
            node->attributes["SizeY"] = FormatFloat(newH);
            node->attributes["OffsetY"] = FormatFloat(newY);
        }
        else if (m_ActiveHandle == EGizmoHandle::TopRight) {
            float newW = std::max(10.0f, SnapValue(m_DragInitialSize.x + canvasDelta.x));
            float newH = std::max(10.0f, SnapValue(m_DragInitialSize.y - canvasDelta.y));
            float newY = SnapValue(m_DragInitialOffset.y + (m_DragInitialSize.y - newH));
            node->attributes["SizeX"] = FormatFloat(newW);
            node->attributes["SizeY"] = FormatFloat(newH);
            node->attributes["OffsetY"] = FormatFloat(newY);
        }

        if (m_OnDesignModified) m_OnDesignModified();
        invalidate(Engivix::UI::EInvalidateReason::Paint, false);
        return;
    }

    // Hover state detection
    if (m_Editor) {
        auto selected = m_Editor->GetState().UISelectedNode;
        if (selected && selected->id != "CanvasRoot") {
            glm::vec4 canvasRect = GetNodeCanvasRect(selected);
            if (IsCanvasChild(selected)) {
                auto anchor = GetNodeAnchor(selected);
                m_HoveredAnchorHandle = HitTestAnchorHandles(mouseEvent.position, canvasRect, anchor, myGeometry);
            } else {
                m_HoveredAnchorHandle = EAnchorHandle::None;
            }
            
            glm::vec4 s = CanvasRectToScreen(canvasRect, myGeometry);
            m_HoveredHandle = HitTestGizmoHandles(mouseEvent.position, s);
        }

        glm::vec2 canvasPos = ScreenToCanvas(mouseEvent.position, myGeometry);
        auto hit = HitTestNodeAtCanvasPos(m_Editor->GetState().UICanvasRoot, canvasPos);
        if (hit != m_HoveredNode) {
            m_HoveredNode = hit;
            invalidate(Engivix::UI::EInvalidateReason::Paint, false);
        }
    }
}

void SWidgetDesignerView::onMouseLeave(const Engivix::UI::FMouseEvent& mouseEvent) {
    if (m_HoveredNode != nullptr || m_HoveredHandle != EGizmoHandle::None || m_HoveredAnchorHandle != EAnchorHandle::None) {
        m_HoveredNode = nullptr;
        m_HoveredHandle = EGizmoHandle::None;
        m_HoveredAnchorHandle = EAnchorHandle::None;
        invalidate(Engivix::UI::EInvalidateReason::Paint, false);
    }
}

Engivix::UI::FReply SWidgetDesignerView::onMouseScroll(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FScrollEvent& scrollEvent) {
    float zoomFactor = scrollEvent.deltaY > 0 ? 1.15f : 0.87f;
    float oldZoom = m_ZoomScale;
    float newZoom = std::clamp(m_ZoomScale * zoomFactor, 0.15f, 4.0f);

    if (std::abs(newZoom - oldZoom) > 0.001f) {
        // Zoom centered around mouse cursor
        glm::vec2 mousePos = scrollEvent.position;
        glm::vec2 mouseRel = mousePos - myGeometry.absolutePosition() - m_PanOffset;

        m_ZoomScale = newZoom;
        m_PanOffset = mousePos - myGeometry.absolutePosition() - mouseRel * (newZoom / oldZoom);

        if (m_OnZoomChanged) m_OnZoomChanged(m_ZoomScale);

        invalidate(Engivix::UI::EInvalidateReason::Paint, false);
        return Engivix::UI::FReply::Handled();
    }

    return Engivix::UI::FReply::Unhandled();
}

Engivix::UI::FReply SWidgetDesignerView::onKeyDown(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FKeyEvent& keyEvent) {
    if (keyEvent.key == Engivix::UI::EKeys::F || keyEvent.key == Engivix::UI::EKeys::Home) {
        ZoomToFit(myGeometry.size());
        return Engivix::UI::FReply::Handled();
    }

    if (!m_Editor) return Engivix::UI::FReply::Unhandled();

    auto selected = m_Editor->GetState().UISelectedNode;
    if (!selected || selected->id == "CanvasRoot") return Engivix::UI::FReply::Unhandled();

    // Delete selected widget
    if (keyEvent.key == Engivix::UI::EKeys::Delete) {
        if (auto parent = selected->parent.lock()) {
            auto& children = parent->children;
            auto it = std::find(children.begin(), children.end(), selected);
            if (it != children.end()) {
                children.erase(it);
                m_Editor->GetState().UISelectedNode = nullptr;
                if (m_OnWidgetSelected) m_OnWidgetSelected(nullptr);
                if (m_OnDesignModified) m_OnDesignModified();
                invalidate(Engivix::UI::EInvalidateReason::Paint, false);
                return Engivix::UI::FReply::Handled();
            }
        }
    }

    // Arrow keys nudge
    float nudge = keyEvent.hasShift() ? 10.0f : 1.0f;
    bool moved = false;
    float ox = selected->attributes.contains("OffsetX") ? std::stof(selected->attributes["OffsetX"]) : 0.0f;
    float oy = selected->attributes.contains("OffsetY") ? std::stof(selected->attributes["OffsetY"]) : 0.0f;

    if (keyEvent.key == Engivix::UI::EKeys::Left) { ox -= nudge; moved = true; }
    if (keyEvent.key == Engivix::UI::EKeys::Right) { ox += nudge; moved = true; }
    if (keyEvent.key == Engivix::UI::EKeys::Up) { oy -= nudge; moved = true; }
    if (keyEvent.key == Engivix::UI::EKeys::Down) { oy += nudge; moved = true; }

    if (moved) {
        selected->attributes["OffsetX"] = FormatFloat(ox);
        selected->attributes["OffsetY"] = FormatFloat(oy);
        if (m_OnDesignModified) m_OnDesignModified();
        invalidate(Engivix::UI::EInvalidateReason::Paint, false);
        return Engivix::UI::FReply::Handled();
    }

    return Engivix::UI::FReply::Unhandled();
}

void SWidgetDesignerView::onDragOver(const Engivix::UI::FDragDropEvent& dragDropEvent) {
}

static std::string GenerateUniqueWidgetName(Ref<Engivix::UI::FTreeNode> root, const std::string& typeId) {
    std::string base = typeId;
    if (base.starts_with("S")) base = base.substr(1);
    
    int index = 0;
    std::string candidate;
    auto exists = [&](const std::string& name) {
        bool found = false;
        std::function<void(Ref<Engivix::UI::FTreeNode>)> check = [&](Ref<Engivix::UI::FTreeNode> n) {
            if (!n) return;
            if (n->label == name) found = true;
            for (auto& c : n->children) check(c);
        };
        check(root);
        return found;
    };

    do {
        candidate = base + "_" + std::to_string(index++);
    } while (exists(candidate));

    return candidate;
}

bool SWidgetDesignerView::onDrop(const Engivix::UI::FDragDropEvent& dragDropEvent) {
    if (dragDropEvent.operation && dragDropEvent.operation->getTag() == "Widget" && m_Editor) {
        std::string widgetType = dragDropEvent.operation->getPayload<std::string>();
        auto root = m_Editor->GetState().UICanvasRoot;
        if (root) {
            glm::vec2 dropCanvasPos = ScreenToCanvas(dragDropEvent.mousePosition, m_geometry);
            if (m_SnapToGrid) {
                dropCanvasPos.x = SnapValue(dropCanvasPos.x);
                dropCanvasPos.y = SnapValue(dropCanvasPos.y);
            }

            auto newNode = root->addChild(widgetType);
            newNode->label = GenerateUniqueWidgetName(root, widgetType);
            newNode->attributes["OffsetX"] = FormatFloat(dropCanvasPos.x);
            newNode->attributes["OffsetY"] = FormatFloat(dropCanvasPos.y);
            newNode->attributes["SizeX"] = "120";
            newNode->attributes["SizeY"] = "36";
            newNode->attributes["Anchor"] = "TopLeft";

            m_Editor->GetState().UISelectedNode = newNode;
            if (m_OnWidgetSelected) m_OnWidgetSelected(newNode);
            if (m_OnDesignModified) m_OnDesignModified();

            invalidate(Engivix::UI::EInvalidateReason::Paint, false);
            return true;
        }
    }
    return false;
}

} // namespace Engivix
