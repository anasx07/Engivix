#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Renderer/FSlateWindowElementList.h"
#include <atomic>
#include <cstdint>

namespace Engivix::UI {

/**
 * @brief Invalidation Panel / Invalidation Root.
 * Directly reverse-engineered from Unreal Engine 5.8 Slate SInvalidationPanel (UnrealEditor-Slate.dll).
 * 
 * SInvalidationPanel isolates its child widget tree from global layout and paint passes.
 * When child widgets are static and do not trigger invalidations, this panel reuses
 * cached layout geometry and paint draw lists (Fast-Path), eliminating full-tree DFS passes.
 */
class ENG_UI_CORE_API SInvalidationPanel : public SCompoundWidget {
public:
    SInvalidationPanel();
    virtual ~SInvalidationPanel() override = default;

    // --- Declarative / Fluent API ---
    SInvalidationPanel& CanCache(bool canCache) {
        SetCanCache(canCache);
        return *this;
    }

    SInvalidationPanel& UseDynamicInvalidation(bool use) {
        SetUseDynamicInvalidation(use);
        return *this;
    }

    // --- UE 5.8 Slate Invalidation Interface ---

    /**
     * @brief Toggles whether this panel is allowed to cache layout and rendering.
     */
    void SetCanCache(bool canCache);
    bool GetCanCache() const { return m_canCache; }

    /**
     * @brief Toggles dynamic invalidation optimization.
     */
    void SetUseDynamicInvalidation(bool use) { m_useDynamicInvalidation = use; }
    bool GetUseDynamicInvalidation() const { return m_useDynamicInvalidation; }

    /**
     * @brief Checks if this panel can use fast-path caching during the current frame.
     */
    bool CanCacheThisFrame() const;

    /**
     * @brief Marks this panel as an explicit Slate invalidation root.
     */
    bool Advanced_IsInvalidationRoot() const { return true; }

    /**
     * @brief Forces next arrangement and paint to run through the full slow path.
     */
    void InvalidateSlowPath();

    virtual void invalidate(EInvalidateWidgetReason reason = EInvalidateWidgetReason::All, bool propagateToParent = true) override;

    /**
     * @brief Isolates children layout from propagating up to parent hierarchy.
     */
    virtual bool isLayoutIsolated() const override {
        return m_canCache && s_globalInvalidationPanelsEnabled;
    }

    // --- Global Controls ---
    static void EnableInvalidationPanels(bool enable) { s_globalInvalidationPanelsEnabled = enable; }
    static bool AreInvalidationPanelsEnabled() { return s_globalInvalidationPanelsEnabled; }

    // --- Lifecycle & Layout ---
    virtual void onArrangeChildren(const Geometry& allottedGeometry) override;
    virtual void onPaint(const PaintContext& context) const override;

    // --- Telemetry & Profiling Metrics ---
    uint32_t GetSlowPathLayoutCount() const { return m_slowPathLayoutCount; }
    uint32_t GetFastPathLayoutCount() const { return m_fastPathLayoutCount; }
    uint32_t GetSlowPathPaintCount() const { return m_slowPathPaintCount; }
    uint32_t GetFastPathPaintCount() const { return m_fastPathPaintCount; }
    const FSlateWindowElementList& GetCachedElements() const { return m_cachedElementList; }
    void ResetMetrics() {
        m_slowPathLayoutCount = 0;
        m_fastPathLayoutCount = 0;
        m_slowPathPaintCount = 0;
        m_fastPathPaintCount = 0;
    }

private:
    bool m_canCache = true;
    bool m_useDynamicInvalidation = true;
    mutable bool m_needsSlowPathLayout = true;
    mutable bool m_needsSlowPathPaint = true;
    mutable Geometry m_cachedAllottedGeometry;
    mutable FSlateWindowElementList m_cachedElementList;

    mutable uint32_t m_slowPathLayoutCount = 0;
    mutable uint32_t m_fastPathLayoutCount = 0;
    mutable uint32_t m_slowPathPaintCount = 0;
    mutable uint32_t m_fastPathPaintCount = 0;

    static inline bool s_globalInvalidationPanelsEnabled = true;
};

} // namespace Engivix::UI
