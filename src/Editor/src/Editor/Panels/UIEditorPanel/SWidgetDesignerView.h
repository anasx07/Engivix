#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include "EngivixUI/Runtime/Widgets/Data/STreeView.h"
#include "EngivixUI/Runtime/Widgets/Layout/SConstraintCanvas.h"
#include <functional>
#include <vector>
#include <string>

namespace Engivix {

class EditorUI;

// ============================================================================
// ECanvasResolutionPreset - Screen resolution presets for UI design
// ============================================================================
enum class ECanvasResolutionPreset : uint8_t {
    Res_1080p,        // 1920 x 1080 (16:9 Full HD)
    Res_1440p,        // 2560 x 1440 (16:9 QHD)
    Res_4K,           // 3840 x 2160 (16:9 UHD)
    Res_720p,         // 1280 x 720  (16:9 HD)
    Res_Ultrawide,    // 3440 x 1440 (21:9 Ultrawide)
    Res_Mobile_P,     // 1080 x 2400 (Mobile Portrait)
    Res_Mobile_L,     // 2400 x 1080 (Mobile Landscape)
    Res_Custom
};

// ============================================================================
// EGizmoHandle - 8-directional transform handles
// ============================================================================
enum class EGizmoHandle : uint8_t {
    None,
    TopLeft,
    Top,
    TopRight,
    Right,
    BottomRight,
    Bottom,
    BottomLeft,
    Left,
    Body
};

// ============================================================================
// EAnchorHandle - 4-petal cloverleaf anchor handles
// ============================================================================
enum class EAnchorHandle : uint8_t {
    None,
    Center,     // Unified 4-petal cloverleaf
    TopLeft,
    TopRight,
    BottomLeft,
    BottomRight
};

// ============================================================================
// SWidgetDesignerView - Unreal Engine 5 Grade 2D Visual Design Surface
// ============================================================================
class ENG_EDITOR_CORE_API SWidgetDesignerView : public Engivix::UI::SCompoundWidget {
public:
    using FOnWidgetSelected = std::function<void(Ref<Engivix::UI::FTreeNode> node)>;
    using FOnDesignModified = std::function<void()>;
    using FOnZoomChanged = std::function<void(float zoom)>;

    SWidgetDesignerView(EditorUI* editor = nullptr);
    virtual ~SWidgetDesignerView() override = default;

    SLATE_BEGIN_ARGS(SWidgetDesignerView) {}
        SLATE_EVENT(FOnWidgetSelected, OnWidgetSelected)
        SLATE_EVENT(FOnDesignModified, OnDesignModified)
        SLATE_EVENT(FOnZoomChanged, OnZoomChanged)
    SLATE_END_ARGS()

    void Construct(const FArguments& InArgs, EditorUI* editor = nullptr);
    void Construct(EditorUI* editor = nullptr);
    void construct(EditorUI* editor = nullptr) { Construct(editor); }

    void SetOnWidgetSelected(FOnWidgetSelected cb) { m_OnWidgetSelected = std::move(cb); }
    void SetOnDesignModified(FOnDesignModified cb) { m_OnDesignModified = std::move(cb); }
    void SetOnZoomChanged(FOnZoomChanged cb) { m_OnZoomChanged = std::move(cb); }

    void SetEditor(EditorUI* editor) { m_Editor = editor; }
    void SetResolutionPreset(ECanvasResolutionPreset preset);
    void SetCustomResolution(const glm::vec2& customSize);
    glm::vec2 GetCanvasSize() const;

    void SetZoom(float zoom);
    float GetZoom() const { return m_ZoomScale; }
    void ZoomToFit(const glm::vec2& viewportSize);

    void SetSnapToGrid(bool snap) { m_SnapToGrid = snap; }
    bool GetSnapToGrid() const { return m_SnapToGrid; }
    void SetGridSnapSize(float size) { m_GridSnapSize = size; }
    float GetGridSnapSize() const { return m_GridSnapSize; }

    void SetShowGrid(bool show) { m_ShowGrid = show; invalidate(Engivix::UI::EInvalidateReason::Paint, false); }
    bool GetShowGrid() const { return m_ShowGrid; }

    void SetShowSafeZones(bool show) { m_ShowSafeZones = show; invalidate(Engivix::UI::EInvalidateReason::Paint, false); }
    bool GetShowSafeZones() const { return m_ShowSafeZones; }

    void SetLivePreview(bool live) { m_IsLivePreview = live; invalidate(Engivix::UI::EInvalidateReason::Paint, false); }
    bool IsLivePreview() const { return m_IsLivePreview; }

    // Coordinate conversion
    glm::vec2 ScreenToCanvas(const glm::vec2& screenPos, const Engivix::UI::Geometry& geom) const;
    glm::vec2 CanvasToScreen(const glm::vec2& canvasPos, const Engivix::UI::Geometry& geom) const;
    glm::vec4 CanvasRectToScreen(const glm::vec4& canvasRect, const Engivix::UI::Geometry& geom) const;

    // SWidget overrides
    virtual void onPaint(const Engivix::UI::PaintContext& context) const override;
    virtual glm::vec2 computeDesiredSize() const override;

    virtual Engivix::UI::FReply onMouseButtonDown(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) override;
    virtual Engivix::UI::FReply onMouseButtonUp(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) override;
    virtual void onMouseMove(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) override;
    virtual void onMouseLeave(const Engivix::UI::FMouseEvent& mouseEvent) override;
    virtual Engivix::UI::FReply onMouseScroll(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FScrollEvent& scrollEvent) override;
    virtual bool isFocusable() const override { return true; }
    virtual Engivix::UI::FReply onKeyDown(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FKeyEvent& keyEvent) override;

    virtual void onDragOver(const Engivix::UI::FDragDropEvent& dragDropEvent) override;
    virtual bool onDrop(const Engivix::UI::FDragDropEvent& dragDropEvent) override;

    // Node layout query helpers
    glm::vec4 GetNodeCanvasRect(Ref<Engivix::UI::FTreeNode> node) const;
    Engivix::UI::FAnchor GetNodeAnchor(Ref<Engivix::UI::FTreeNode> node) const;
    glm::vec2 GetNodeAlignment(Ref<Engivix::UI::FTreeNode> node) const;
    bool IsCanvasChild(Ref<Engivix::UI::FTreeNode> node) const;

private:
    EditorUI* m_Editor = nullptr;
    FOnWidgetSelected m_OnWidgetSelected;
    FOnDesignModified m_OnDesignModified;
    FOnZoomChanged m_OnZoomChanged;

    // Viewport pan & zoom
    glm::vec2 m_PanOffset{80.0f, 60.0f};
    float m_ZoomScale = 0.55f;
    bool m_IsPanning = false;
    glm::vec2 m_PanStartMousePos{0.0f};
    glm::vec2 m_PanStartOffset{0.0f};

    // Canvas resolution
    ECanvasResolutionPreset m_ResolutionPreset = ECanvasResolutionPreset::Res_1080p;
    glm::vec2 m_CustomResolution{1920.0f, 1080.0f};

    // Grid & Snapping
    bool m_ShowGrid = true;
    bool m_SnapToGrid = true;
    float m_GridSnapSize = 10.0f;
    bool m_ShowSafeZones = true;
    bool m_IsLivePreview = false;

    float SnapValue(float val) const;

    // Transform Gizmo state
    EGizmoHandle m_ActiveHandle = EGizmoHandle::None;
    mutable EGizmoHandle m_HoveredHandle = EGizmoHandle::None;
    glm::vec2 m_DragStartMousePos{0.0f};
    glm::vec2 m_DragInitialOffset{0.0f};
    glm::vec2 m_DragInitialSize{0.0f};

    // Anchor Gizmo state
    EAnchorHandle m_ActiveAnchorHandle = EAnchorHandle::None;
    mutable EAnchorHandle m_HoveredAnchorHandle = EAnchorHandle::None;
    glm::vec2 m_DragInitialAnchorMin{0.0f};
    glm::vec2 m_DragInitialAnchorMax{0.0f};

    // Alignment snapping lines
    bool m_ShowSnapGuideX = false;
    float m_SnapGuideX = 0.0f;
    bool m_ShowSnapGuideY = false;
    float m_SnapGuideY = 0.0f;

    // Hover detection
    mutable Ref<Engivix::UI::FTreeNode> m_HoveredNode;

    // Hit testing
    Ref<Engivix::UI::FTreeNode> HitTestNodeAtCanvasPos(Ref<Engivix::UI::FTreeNode> root, const glm::vec2& canvasPos) const;
    EGizmoHandle HitTestGizmoHandles(const glm::vec2& screenPos, const glm::vec4& selectedScreenRect) const;
    EAnchorHandle HitTestAnchorHandles(const glm::vec2& screenPos, const glm::vec4& selectedCanvasRect, const Engivix::UI::FAnchor& anchor, const Engivix::UI::Geometry& geom) const;

    // Painting helpers
    void DrawDesignerGrid(Engivix::UI::IUIRenderer& renderer, const Engivix::UI::Geometry& geom) const;
    void DrawVirtualScreenFrame(Engivix::UI::IUIRenderer& renderer, const Engivix::UI::Geometry& geom) const;
    void DrawSafeZones(Engivix::UI::IUIRenderer& renderer, const Engivix::UI::Geometry& geom) const;
    void DrawWidgetTree(Engivix::UI::IUIRenderer& renderer, Ref<Engivix::UI::FTreeNode> node, const Engivix::UI::Geometry& geom) const;
    void DrawWidgetNode(Engivix::UI::IUIRenderer& renderer, Ref<Engivix::UI::FTreeNode> node, const glm::vec4& screenRect) const;
    void DrawTransformGizmo(Engivix::UI::IUIRenderer& renderer, Ref<Engivix::UI::FTreeNode> selectedNode, const Engivix::UI::Geometry& geom) const;
    void DrawAnchorGizmo(Engivix::UI::IUIRenderer& renderer, Ref<Engivix::UI::FTreeNode> selectedNode, const Engivix::UI::Geometry& geom) const;
    void DrawAlignmentGuides(Engivix::UI::IUIRenderer& renderer, const Engivix::UI::Geometry& geom) const;
};

} // namespace Engivix
