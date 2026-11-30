#pragma once

#include "Engivix/Core.h"
#include <concepts>
#include "Engivix/Core/Ref.h"
#include "Engivix/Core/RefCounted.h"

#include "EngivixUI/Runtime/Animation/Transition.h"
#include "EngivixUI/Runtime/Core/Components/WidgetAnimationState.h"
#include "EngivixUI/Runtime/Core/Components/WidgetInputState.h"
#include "EngivixUI/Runtime/Core/Context/PaintContext.h"
#include "EngivixUI/Runtime/Core/Context/WidgetContext.h"
#include "EngivixUI/Runtime/Core/Geometry/FTransform2D.h"
#include "EngivixUI/Runtime/Core/Geometry/Geometry.h"
#include "EngivixUI/Runtime/Core/Geometry/LayoutConstraints.h"
#include "EngivixUI/Runtime/Core/Interfaces/IUIRenderer.h"
#include "EngivixUI/Runtime/Core/Styles/CornerShape.h"
#include "EngivixUI/Runtime/Core/Styles/StyleBase.h"
#include "EngivixUI/Runtime/Core/Styles/StyleProperties.h"
#include "EngivixUI/Runtime/Core/Utilities/UILogger.h" // For debug logging
#include "EngivixUI/Runtime/Data/Attribute.h"
#include "EngivixUI/Runtime/Data/Property.h"
#include "EngivixUI/Runtime/Data/Event.h"
#include "EngivixUI/Runtime/Input/DragDrop.h"
#include "EngivixUI/Runtime/Input/InputTypes.h"
#include <algorithm>
#include <any>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>
#include <string>
#include <functional>
#include <optional>
#include <atomic>
#include <mutex>
#include <yoga/Yoga.h>

// Backward compatibility alias for widgets using the old name
#define m_AllottedGeometry m_geometry

namespace Engivix::UI {

using ::Engivix::Ref;
using ::Engivix::WeakRef;
using ::Engivix::CreateRef;

namespace detail {
template<typename T, typename LengthFn>
inline void StepDampedSpring(T& current, const T& target, T& velocity, bool& active,
                             float dt, float stiffness, float dampingRatio, LengthFn&& lengthFn) {
    if (!active || dt <= 0.0f) return;
    if (!std::isfinite(dt) || !std::isfinite(stiffness) || stiffness <= 0.0f || !std::isfinite(dampingRatio) ||
        !std::isfinite(lengthFn(current)) || !std::isfinite(lengthFn(target)) || !std::isfinite(lengthFn(velocity))) {
        current = target;
        velocity = T{};
        active = false;
        return;
    }

    const float clampedDt = std::min(dt, 0.25f);
    const float omega = std::sqrt(stiffness);
    const float safeDampingRatio = std::max(0.0f, dampingRatio);
    const float damping = 2.0f * safeDampingRatio * omega;
    // Substep semi-implicit Euler so high-stiffness UI springs stay unconditionally stable at low FPS
    const float maxRate = std::max(omega, damping);
    const float maxSubDt = 0.2f / std::max(1.0f, maxRate);
    const int subSteps = std::clamp(static_cast<int>(std::ceil(clampedDt / maxSubDt)), 1, 256);
    const float subDt = clampedDt / static_cast<float>(subSteps);

    for (int i = 0; i < subSteps; ++i) {
        const T force = -stiffness * (current - target) - damping * velocity;
        velocity += force * subDt;
        current += velocity * subDt;
    }

    if (!std::isfinite(lengthFn(current)) || !std::isfinite(lengthFn(velocity))) {
        current = target;
        velocity = T{};
        active = false;
        return;
    }

    if (lengthFn(current - target) < 0.001f && lengthFn(velocity) < 0.01f) {
        current = target;
        velocity = T{};
        active = false;
    }
}
} // namespace detail

struct FSpring1D {
    float current = 0.0f;
    float target = 0.0f;
    float velocity = 0.0f;
    bool active = false;

    void update(float dt, float stiffness, float dampingRatio) {
        detail::StepDampedSpring(current, target, velocity, active, dt, stiffness, dampingRatio,
            [](float v) { return std::abs(v); });
    }
};

struct FSpring2D {
    glm::vec2 current{0.0f};
    glm::vec2 target{0.0f};
    glm::vec2 velocity{0.0f};
    bool active = false;

    void update(float dt, float stiffness, float dampingRatio) {
        detail::StepDampedSpring(current, target, velocity, active, dt, stiffness, dampingRatio,
            [](const glm::vec2& v) { return glm::length(v); });
    }
};

struct FSpring4D {
    glm::vec4 current{0.0f};
    glm::vec4 target{0.0f};
    glm::vec4 velocity{0.0f};
    bool active = false;

    void update(float dt, float stiffness, float dampingRatio) {
        detail::StepDampedSpring(current, target, velocity, active, dt, stiffness, dampingRatio,
            [](const glm::vec4& v) { return glm::length(v); });
    }
};

struct FWidgetStateValues {
    bool hasScale = false;
    glm::vec2 scale{1.0f};

    bool hasOpacity = false;
    float opacity = 1.0f;

    bool hasColor = false;
    glm::vec4 color{1.0f};

    bool hasBorderColor = false;
    glm::vec4 borderColor{0.0f};
};

// Forward declarations
class SWidget;
class SWindow; // Forward declare SWindow for getWindow()

// HAlign and VAlign are now defined in Geometry.h to avoid circular dependency

// ============================================================================
// EVisibility - Unreal Slate-compatible visibility modes
// ============================================================================
enum class EVisibility : uint8_t {
  Visible,             // Painted, laid out, interactive
  Hidden,              // Not painted, still laid out, not interactive
  Collapsed,           // Not painted, not laid out, not interactive
  HitTestInvisible,    // Painted, laid out, NOT interactive (input passthrough)
  SelfHitTestInvisible // Painted, laid out, only children are interactive
};

// ============================================================================
// EInvalidateWidgetReason - Unreal Slate-compatible invalidation flags (UE 5.8)
// ============================================================================
enum class EInvalidateWidgetReason : uint16_t {
  None                  = 0,
  Layout                = 1 << 0, // Size/position changed, needs re-layout
  Paint                 = 1 << 1, // Visual appearance changed, needs repaint
  Volatility            = 1 << 2, // Dynamic bindings that mutate every frame
  ChildOrder            = 1 << 3, // Child list changed
  Children              = ChildOrder, // Backward compatibility alias
  RenderTransform       = 1 << 4, // Transformation matrix changed
  Visibility            = 1 << 5, // Visibility flag toggled
  AttributeRegistration = 1 << 6, // Reactive attribute binding changed
  Prepass               = 1 << 7, // Desired size prepass cache needs re-evaluation
  All                   = Layout | Paint | Volatility | ChildOrder | RenderTransform | Visibility | AttributeRegistration | Prepass
};

using EInvalidateReason = EInvalidateWidgetReason;

inline constexpr EInvalidateWidgetReason operator|(EInvalidateWidgetReason a, EInvalidateWidgetReason b) {
  return static_cast<EInvalidateWidgetReason>(static_cast<uint16_t>(a) | static_cast<uint16_t>(b));
}
inline constexpr EInvalidateWidgetReason operator&(EInvalidateWidgetReason a, EInvalidateWidgetReason b) {
  return static_cast<EInvalidateWidgetReason>(static_cast<uint16_t>(a) & static_cast<uint16_t>(b));
}
inline constexpr EInvalidateWidgetReason operator~(EInvalidateWidgetReason a) {
  return static_cast<EInvalidateWidgetReason>(~static_cast<uint16_t>(a));
}
inline constexpr bool EnumHasAnyFlags(EInvalidateWidgetReason flags, EInvalidateWidgetReason contains) {
  return (static_cast<uint16_t>(flags) & static_cast<uint16_t>(contains)) != 0;
}
inline constexpr bool EnumHasAllFlags(EInvalidateWidgetReason flags, EInvalidateWidgetReason contains) {
  return (static_cast<uint16_t>(flags) & static_cast<uint16_t>(contains)) == static_cast<uint16_t>(contains);
}

/**
 * @brief Base class for all Slate widgets.
 *
 * SWidget forms the root of the visual hierarchy. It handles:
 * - Layout (computeDesiredSize, onArrangeChildren)
 * - Painting (onPaint)
 * - Input handling (onMouseButtonDown, etc.)
 * - Reactive state (enabled, local geometry)
 * - Transformations and Transitions
 *
 * MEMORY OWNERSHIP GUIDELINES:
 * - PARENT owns CHILD: When parent is destroyed, all children are destroyed.
 * - Parent holds Ref<SWidget> to its children.
 * - Child holds WeakRef<SWidget> to its parent to avoid reference cycles.
 * - Use SNew(Type) to create widgets.
 */
class ENG_UI_CORE_API SWidget : public RefCounted {
  friend class SCompoundWidget;
  friend class SPanel;
  friend struct Slot;
  friend struct CompoundSlot;
public:
  SWidget();
  virtual ~SWidget();

  // --- Lifecycle Safety ---

  /**
   * @brief Safe alternative to shared_from_this().
   * @return Shared pointer to this widget, or nullptr if not managed by
   * shared_ptr (e.g. stack allocated).
   * @note Does NOT throw std::bad_weak_ptr.
   */
  Ref<SWidget> AsShared() { return weak_from_this().lock(); }
  Ref<SWidget> shared_from_this() {
    auto ref = weak_from_this().lock();
    if (!ref) {
      throw std::bad_weak_ptr();
    }
    return ref;
  }
  WeakRef<SWidget> weak_from_this() { return WeakRef<SWidget>(this); }

  // --- Lifecycle Safety ---

  /**
   * @brief Safe cast helper.
   * @return Shared pointer cast to T, or nullptr if cast failed or not managed.
   */
  template <typename T>
  requires std::derived_from<T, SWidget>
  Ref<T> AsShared() {
    auto shared = AsShared();
    return dynamic_pointer_cast<T>(shared);
  }

  // --- Core Interface ---

  /**
   * @brief Calculate the total desired size including padding and constraints.
   * Virtual to allow direct override by subclasses that need full control.
   * Default implementation calls computeContentSize() and applies padding.
   */
  virtual glm::vec2 computeDesiredSize() const;

  /**
   * @brief Calculate the size of the widget's internal content.
   * Template method pattern: subclasses can implement this for content-only sizing.
   * @return The local size of the content (WITHOUT padding).
   */
  virtual glm::vec2 computeContentSize() const { return {0, 0}; }


  // Get cached desired size (use this instead of computeDesiredSize() for performance)
  // Returns true if the size changed since last call (for optimization)
  std::pair<glm::vec2, bool> getDesiredSizeAndChanged() const {
    if (m_sizeDirty) {
      m_lastDesiredSize = m_cachedDesiredSize;
      m_cachedDesiredSize = computeDesiredSize();
      m_sizeDirty = false;
      
      // Check if size actually changed (with epsilon for floating point)
      constexpr float epsilon = 0.001f;
      bool changed = (std::abs(m_cachedDesiredSize.x - m_lastDesiredSize.x) > epsilon ||
                     std::abs(m_cachedDesiredSize.y - m_lastDesiredSize.y) > epsilon);
      return {m_cachedDesiredSize, changed};
    }
    return {m_cachedDesiredSize, false};
  }

  // Get cached desired size (simple version for backward compatibility)
  glm::vec2 getDesiredSize() const {
    return getDesiredSizeAndChanged().first;
  }


  // Wrapper for arrangement that handles caching and lifecycle tracking
  void arrangeChildren(const Geometry &allottedGeometry);

  // Set flag to indicate this widget is being arranged by the Yoga solver.
  // This allows compound widgets to intelligently skip manual recursion.
  void setIsArrangingFromYoga(bool arranging) { m_isArrangingFromYoga = arranging; }
  bool isArrangingFromYoga() const { return m_isArrangingFromYoga; }

  /**
   * @brief Determines if Yoga should discover and layout children of this widget.
   * Default: true.
   * Override to false in containers that manage their own children manually (e.g., SCanvas, SVirtualList)
   * to prevent Yoga from overwriting custom geometry results.
   */
  virtual bool shouldYogaRecurseChildren() const { return true; }

  /**
   * @brief Determines if this widget isolates its children from parent layout passes.
   * Default: false.
   * 
   * When true, layout invalidation from children stops at this widget instead of
   * propagating to the root. This is ideal for containers with fixed dimensions
   * (e.g., SScrollBox, SWindow) where child size changes don't affect ancestors.
   * 
   * Yoga can solve subtrees independently when the container has fixed dimensions,
   * avoiding full-tree DFS traversal for isolated changes.
   */
  virtual bool isLayoutIsolated() const { return m_isLayoutIsolated; }
  SWidget& layoutIsolated(bool isolated = true) { m_isLayoutIsolated = isolated; return *this; }
  void setLayoutIsolated(bool isolated = true) { m_isLayoutIsolated = isolated; }

  /**
   * @brief Determines if this widget can be culled by the coarse AABB paint culling in SWidget::paint.
   * Default: true, unless parent container is layout-isolated (e.g. SScrollBox).
   * 
   * Override to false for widgets that manage virtualized, procedural, or scrollable content
   * where elements extend beyond the widget's allotted geometry and are already clipped by GPU scissor.
   */
  virtual bool canBeCulledByPaint() const;

  // Arranges children based on allocated geometry
  virtual void onArrangeChildren(const Geometry &allottedGeometry) = 0;

  /**
   * @brief Paint this widget. Use this instead of calling onPaint directly.
   * Handles transparency, visibility, and Geometry Caching.
   */
  void paint(const PaintContext &context) const;

  /**
   * @brief Paint implementation.
   * @param context Painting context containing the Renderer and Layer info.
   * @note This function should be stateless and only issue draw commands.
   */
  virtual void onPaint(const PaintContext &context) const {}

  // Tick this widget (INTERNAL DRIVER - Updates animations then calls onTick)
  void tick(float deltaTime) {
    // 0. Reactive State Polling
    if (m_enabled.CheckAndResetDirty()) {
      invalidate(EInvalidateReason::Paint, false);
    }
    if (m_visibility.CheckAndResetDirty()) {
      invalidate(EInvalidateReason::Layout, true);
    }

    // 1 & 2. Update Animations & Transitions
    if (m_animationState) {
        m_animationState->tick(deltaTime);
    }

    // 2.5. Update Damped Springs State Machine
    updateSprings(deltaTime);

    // 3. Call subclass tick
    onTick(deltaTime);

    //=========================================================================
    // Root Fix: Conditional Invalidation
    //=========================================================================
    // If this widget has active animations, we must keep it alive.
    // Static widgets are no longer forced to paint every frame.
    //=========================================================================
    if ((m_animationState && m_animationState->needsTick()) || 
        m_ScaleSpring.active || m_OpacitySpring.active || m_ColorSpring.active || m_BorderColorSpring.active) {
        invalidate(EInvalidateReason::Paint, false);
    }
  }

  //=========================================================================
  // Performance Optimization - Check if widget needs per-frame updates
  //=========================================================================
  // Returns true if this widget needs to be ticked this frame.
  // Widgets with no active animations, transitions, or reactive bindings
  // can skip tick processing entirely, reducing CPU overhead significantly.
  // VIRTUAL to allow containers to propagate descendant tick needs.
  virtual bool needsTick() const {
    // Has active springs
    if (m_ScaleSpring.active || m_OpacitySpring.active || m_ColorSpring.active || m_BorderColorSpring.active)
      return true;

    // Has active animations via component
    if (m_animationState && m_animationState->needsTick())
      return true;

    // Has reactive bindings that need polling
    if (m_enabled.IsBound() || m_visibility.IsBound())
      return true;

    // Subclass override for custom tick logic
    return false;
  }

  /**
   * @brief Per-frame update logic.
   * @param deltaTime Time since last frame in seconds.
   * @note Base implementation does nothing. Override to add game logic or
   * custom animation.
   */
  virtual void onTick(float /*deltaTime*/) {}

  // --- Invalidation ---
  using EInvalidateWidgetReason = Engivix::UI::EInvalidateWidgetReason;
  using EInvalidateReason = Engivix::UI::EInvalidateReason;
  static constexpr auto EnumHasAnyFlags = Engivix::UI::EnumHasAnyFlags;
  static constexpr auto EnumHasAllFlags = Engivix::UI::EnumHasAllFlags;

  virtual void invalidate(EInvalidateWidgetReason reason = EInvalidateWidgetReason::All,
                          bool propagateToParent = true);


  /// Legacy invalidateLayout - now calls the granular version
  void invalidateLayout();

  /// Invalidate only this widget locally, without propagating to parent
  /// Use for subtree-only changes that don't affect parent layout
  void invalidateLocalOnly(EInvalidateReason reason = EInvalidateReason::All);

  /// Mark this widget's cached desired size as invalid
  /// Triggers layout recalculation for this widget and its parent chain
  void invalidateCache();

  /// Check if this widget needs repaint
  bool needsPaint() const { return m_paintDirty; }

  /// Clear paint dirty flag after painting
  void clearPaintDirty() { m_paintDirty = false; }

  // --- Optimization: Global Dirty Tracking ---
  static std::atomic<bool> s_isGlobalDirty;
  static void markDirty() { s_isGlobalDirty = true; }

  // --- Hierarchy ---

  // Get Parent
  Ref<SWidget> getParent() const { return m_parent.lock(); }

  //=========================================================================
  // Direct Parent Access for Container Destruction
  //=========================================================================
  // Called by containers (like SPanel, SCompoundWidget, Slot) during destruction when
  // shared_from_this() is unavailable. This bypasses the normal
  // setParent(nullptr) lifecycle to ensure onDetached() is called.
  //=========================================================================
public:
  void clearParentDirectly() { m_parent.reset(); }

  // Get the window this widget belongs to (traverses up the hierarchy)
  virtual Ref<class SWindow> getWindow();

  // Get the native window context (NativeWindow* or UIApplication*) this widget
  // belongs to
  virtual void *getNativeWindowContext();

  // Set an explicit window context override (used for root widgets of secondary
  // windows)
  void setNativeWindowContextOverride(void *context) {
    m_windowContextOverride = context;
  }

  virtual void construct() {}

  /**
   * @brief Set the primary content widget.
   * Overridden by containers like SCompoundWidget.
   */
  virtual SWidget &setContent(Ref<SWidget> content) {
    return *this;
  }

  /**
   * @brief Declarative content operator.
   * Maps to setContent() for consistent DSL usage across all widgets.
   */
  virtual SWidget &operator[](Ref<SWidget> content) {
    return setContent(content);
  }

  /**
   * @brief Cycle Detection - Checks if this widget or any of its ancestors is
   * the specified widget.
   * @param potentialAncestor The widget to check for in the parent chain.
   * @return True if potentialAncestor is found in the parent hierarchy.
   */
  bool hasAncestor(const SWidget *potentialAncestor) const {
    if (!potentialAncestor)
      return false;
    if (this == potentialAncestor)
      return true; // Direct cycle (self-parenting)

    Ref<SWidget> current = getParent();
    while (current) {
      if (current.get() == potentialAncestor)
        return true;
      current = current->getParent();
    }
    return false;
  }

  // Set Parent (triggers lifecycle events)
  void setParent(SWidget* parent);

  static void SetAllowAsyncInvalidate(bool allow);

   /**
    * @brief Detach this widget from its parent container.
    * Supports SPanel and SCompoundWidget parents.
    */
   void removeFromParent();

  /**
   * @brief Virtual hook for containers to handle child removal requests from children.
   * @param child The child widget requesting removal.
   */
  virtual void onRemoveChild(Ref<SWidget> child) {}

  /**
   * @brief External geometry override (used by layout solvers).
   * @param inGeometry The new geometry computed by an external solver.
   */
  void setGeometry(const Geometry &inGeometry) {
    m_geometry = inGeometry;
    m_layoutDirty = false;
    m_sizeDirty = false;
  }

  // --- Input Events ---
  // Returns FReply::Handled() if the event was handled, FReply::Unhandled()
  // otherwise

  // Mouse
  virtual void onMouseMove(const Geometry &myGeometry,
                           const FMouseEvent &mouseEvent) {}
  // --- SWidget Input Events ---

  // Preview (Tunneling/Capture) Phase - Called from Root down to Target
  // Return FReply::Handled() to consume the event before it reaches children
  virtual FReply onPreviewMouseButtonDown(const Geometry &myGeometry,
                                          const FMouseEvent &event) {
    return FReply::Unhandled();
  }

  virtual FReply onMouseButtonDown(const Geometry &myGeometry,
                                   const FMouseEvent &event) {
    if (m_VisualStates.contains("Pressed")) {
        setVisualState("Pressed");
    }
    if (m_onMouseButtonDown)
      return m_onMouseButtonDown(myGeometry, event);
    return FReply::Unhandled();
  }

  using FOnMouseButtonDown =
      std::function<FReply(const Geometry &, const FMouseEvent &)>;
  SWidget &onMouseButtonDown(FOnMouseButtonDown d) {
    m_onMouseButtonDown = std::move(d);
    return *this;
  }
  virtual FReply onMouseButtonDoubleClick(const Geometry &myGeometry,
                                          const FMouseEvent &mouseEvent) {
    return FReply::Unhandled();
  }
  virtual FReply onMouseButtonUp(const Geometry &myGeometry,
                                 const FMouseEvent &mouseEvent) {
    if (m_VisualStates.contains("Pressed")) {
        if (m_VisualStates.contains("Hovered")) {
            setVisualState("Hovered");
        } else {
            setVisualState("Idle");
        }
    }
    return FReply::Unhandled();
  }
  virtual FReply onMouseScroll(const Geometry &myGeometry,
                               const FScrollEvent &scrollEvent) {
    return FReply::Unhandled();
  }

  using FOnMouseEnter = std::function<void(const Geometry&, const FMouseEvent&)>;
  using FOnMouseLeave = std::function<void(const FMouseEvent&)>;

  SWidget& onMouseEnterCallback(FOnMouseEnter callback) { m_onMouseEnterCallback = std::move(callback); return *this; }
  SWidget& onMouseLeaveCallback(FOnMouseLeave callback) { m_onMouseLeaveCallback = std::move(callback); return *this; }

  virtual void onMouseEnter(const Geometry &myGeometry,
                            const FMouseEvent &mouseEvent) {
      if (m_VisualStates.contains("Hovered")) {
          setVisualState("Hovered");
      }
      if (m_onMouseEnterCallback) m_onMouseEnterCallback(myGeometry, mouseEvent);
  }
  virtual void onMouseLeave(const FMouseEvent &mouseEvent) {
      if (m_VisualStates.contains("Hovered")) {
          setVisualState("Idle");
      }
      if (m_onMouseLeaveCallback) m_onMouseLeaveCallback(mouseEvent);
  }

  // Keyboard
  virtual FReply onKeyDown(const Geometry &myGeometry,
                           const FKeyEvent &keyEvent) {
    return FReply::Unhandled();
  }
  virtual FReply onKeyUp(const Geometry &myGeometry,
                         const FKeyEvent &keyEvent) {
    return FReply::Unhandled();
  }
  virtual FReply onCharInput(const Geometry &myGeometry,
                             const FCharEvent &charEvent) {
    return FReply::Unhandled();
  }

  // --- Focus ---
  virtual bool isFocusable() const {
    return m_inputState ? (m_inputState->isFocusable && isEnabled()) : false;
  }
  void setFocusable(bool focusable) { GetInputState().isFocusable = focusable; }
  virtual void onFocusGained() { GetInputState().isFocused = true; }
  virtual void onFocusLost(Ref<SWidget> newFocus = nullptr) { GetInputState().isFocused = false; }
  virtual bool onSubmit() { return false; }
  virtual bool isTextInputWidget() const { return false; }

  // --- Explicit 4-Way Focus Navigation (Gamepad / Keyboard) ---
  Ref<SWidget> NextFocusUp = nullptr;
  Ref<SWidget> NextFocusDown = nullptr;
  Ref<SWidget> NextFocusLeft = nullptr;
  Ref<SWidget> NextFocusRight = nullptr;

  Ref<SWidget> getNextFocusUp() const { return NextFocusUp; }
  void setNextFocusUp(Ref<SWidget> w) { NextFocusUp = w; }
  Ref<SWidget> getNextFocusDown() const { return NextFocusDown; }
  void setNextFocusDown(Ref<SWidget> w) { NextFocusDown = w; }
  Ref<SWidget> getNextFocusLeft() const { return NextFocusLeft; }
  void setNextFocusLeft(Ref<SWidget> w) { NextFocusLeft = w; }
  Ref<SWidget> getNextFocusRight() const { return NextFocusRight; }
  void setNextFocusRight(Ref<SWidget> w) { NextFocusRight = w; }

  SWidget& nextFocusUp(Ref<SWidget> w) { NextFocusUp = w; return *this; }
  SWidget& nextFocusDown(Ref<SWidget> w) { NextFocusDown = w; return *this; }
  SWidget& nextFocusLeft(Ref<SWidget> w) { NextFocusLeft = w; return *this; }
  SWidget& nextFocusRight(Ref<SWidget> w) { NextFocusRight = w; return *this; }

  // --- Cursor ---
  void setCursor(ECursorType cursor) { GetInputState().cursor = cursor; }
  ECursorType getCursor() const { return m_inputState ? m_inputState->cursor : ECursorType::None; }
  virtual ECursorType onCursorQuery() const { return getCursor(); }
  ECursorType getEffectiveCursor() const {
    const SWidget* current = this;
    while (current) {
      ECursorType c = current->onCursorQuery();
      if (c != ECursorType::None) {
        return c;
      }
      current = current->getParent().get();
    }
    return ECursorType::Arrow;
  }

  // --- Tab Order ---
  void setTabIndex(int index) { m_tabIndex = index; }
  int getTabIndex() const { return m_tabIndex; }

  //-------------------------------------------------------------------------
  // Widget Lifecycle Events
  //-------------------------------------------------------------------------

  /// Called when widget is attached to a parent or window hierarchy
  virtual void onAttached() {}

  /// Called when widget is detached from parent or window hierarchy
  virtual void onDetached() {}

  /// Called when widget becomes visible (either self or ancestor visibility
  /// changed)
  virtual void onShown() {}

  /// Called when widget becomes hidden (either self or ancestor visibility
  /// changed)
  virtual void onHidden() {}

  /// Called after widget construction is complete (override for initialization)
  virtual void onInitialize() {}

  /// Check if widget is currently attached to a hierarchy
  bool isAttached() const { return m_attached; }

  /// Called when this widget is a popup and a click occurred outside of it
  virtual void onPopupDismissed() {}

  // --- Drag (low-level, called during mouse move while pressed) ---
  // Called when this widget loses mouse capture (stolen or explicitly released)
  virtual void onMouseCaptureLost() {}

  virtual void onDrag(const glm::vec2 & /*mousePos*/) {}

  // --- Drag & Drop (high-level system) ---
  // Called when a drag is detected (mouse moved while pressed beyond threshold)
  // Return a drag operation to start dragging, or nullptr to not start a drag
  virtual std::shared_ptr<FDragDropOperation>
  onDragDetected(const FDragDropEvent &event) {
    if (m_onDragDetected)
      return m_onDragDetected(event);
    return nullptr;
  }

  using FOnDragDetected = std::function<std::shared_ptr<FDragDropOperation>(
      const FDragDropEvent &)>;
  SWidget &onDragDetected(FOnDragDetected d) {
    m_onDragDetected = std::move(d);
    return *this;
  }

  using FOnDragEnter = std::function<void(const FDragDropEvent&)>;
  using FOnDragLeave = std::function<void()>;
  using FCanAcceptDrop = std::function<bool(const FDragDropEvent&)>;

  // Called when a drag enters this widget's bounds (for acceptance feedback)
  virtual void onDragEnter(const FDragDropEvent & event) {
      if (m_onDragEnterHandler) m_onDragEnterHandler(event);
  }

  // Called while dragging over this widget
  virtual void onDragOver(const FDragDropEvent & /*event*/) {}

  // Called when drag leaves this widget
  virtual void onDragLeave() {
      if (m_onDragLeaveHandler) m_onDragLeaveHandler();
  }

  // Called on source widget when drag is cancelled (Escape, invalid drop, etc.)
  virtual void onDragCancelled() {}

  // Called when something is dropped on this widget
  // Return true if the drop was accepted
  virtual bool onDrop(const FDragDropEvent & event) { 
      if (m_onDropHandler) return m_onDropHandler(event);
      return false; 
  }

  using FOnDrop = std::function<bool(const FDragDropEvent&)>;
  SWidget& onDrop(FOnDrop handler) {
      m_onDropHandler = std::move(handler);
      return *this;
  }

  SWidget& onDragEnter(FOnDragEnter handler) {
      m_onDragEnterHandler = std::move(handler);
      return *this;
  }

  SWidget& onDragLeave(FOnDragLeave handler) {
      m_onDragLeaveHandler = std::move(handler);
      return *this;
  }

  SWidget& onCanAcceptDrop(FCanAcceptDrop handler) {
      m_canAcceptDropHandler = std::move(handler);
      return *this;
  }

  // =========================================================================
  // Context API (React-like Provider/Consumer pattern)
  // =========================================================================

  /**
   * @brief Provide a context value for all descendants in the hierarchy.
   */
  template <typename T> void provideContext(const T &value) {
    if (!m_contextStore) {
      m_contextStore = std::make_unique<WidgetContextStore>();
    }
    m_contextStore->provide<T>(value);
  }

  /**
   * @brief Find the nearest context value of type T provided by an ancestor.
   */
  template <typename T> const T *findContext() const {
    if (m_contextStore) {
      if (auto *val = m_contextStore->get<T>()) {
        return val;
      }
    }
    if (auto parent = getParent()) {
      return parent->findContext<T>();
    }
    return nullptr;
  }

  // Check if this widget can accept the given drop
  virtual bool canAcceptDrop(const FDragDropEvent & event) const {
    if (m_canAcceptDropHandler) return m_canAcceptDropHandler(event);
    return m_onDropHandler != nullptr;
  }

  // Check if a point is within this widget's interactive area
  virtual bool containsPoint(const glm::vec2 &point) const {
    // Use render geometry for hit testing. If layout was marked dirty (e.g. during hover/animation),
    // cached render bounds from the last frame are still valid for hit-testing as long as size is non-zero.
    if (!m_geometry.isRenderValid() && (m_geometry.render.size.x <= 0.0f || m_geometry.render.size.y <= 0.0f)) {
      return false;
    }
    return m_geometry.contains(point);
  }

  // Hit testing - determines which widget receives input at a specific point.
  // CONTRACT:
  // - Return shared_ptr<SWidget> (usually self or child) to CLAIM the hit.
  //   This blocks input from reaching widgets physically behind this one.
  // - Return nullptr to IGNORE the hit (transparency).
  //   Input will fall through to widgets behind this one.
  virtual Ref<SWidget> hitTestChildren(const glm::vec2 &point) {
    if (getVisibility() != EVisibility::Visible)
      return nullptr;

    // Base implementation: if point is inside our bounds (using containsPoint),
    // return ourselves
    if (containsPoint(point)) {
      // SAFE: Return lock() to avoid exception if stack-allocated or being
      // destroyed
      return AsShared();
    }
    return nullptr;
  }

  // =========================================================================
  // Alignment (Universal support via Style System)
  // =========================================================================
  SWidget &hAlign(HAlign align) {
    return style(StylePropertyIds::HorizontalAlignment, (int)align);
  }
  SWidget &vAlign(VAlign align) {
    return style(StylePropertyIds::VerticalAlignment, (int)align);
  }

  // Shorthands
  SWidget &hLeft() { return hAlign(HAlign::Left); }
  SWidget &hCenter() { return hAlign(HAlign::Center); }
  SWidget &hRight() { return hAlign(HAlign::Right); }
  SWidget &hFill() { return hAlign(HAlign::Fill); }

  SWidget &vTop() { return vAlign(VAlign::Top); }
  SWidget &vCenter() { return vAlign(VAlign::Center); }
  SWidget &vBottom() {
    vAlign(VAlign::Bottom);
    return *this;
  }
  SWidget &vFill() { return vAlign(VAlign::Fill); }

  SWidget &center() { return hCenter().vCenter(); }
  SWidget &fill() { 
    return hFill().vFill(); 
  }

  HAlign getHAlign() const {
    return (HAlign)getComputedStyle()
        .tryGetAs<int>(StylePropertyIds::HorizontalAlignment)
        .value_or((int)m_hAlign);
  }
  VAlign getVAlign() const {
    return (VAlign)getComputedStyle()
        .tryGetAs<int>(StylePropertyIds::VerticalAlignment)
        .value_or((int)m_vAlign);
  }

  // --- Background (Universal support via Style System) ---
  SWidget &backgroundColor(const glm::vec4 &c) {
    return style(StylePropertyIds::Background_Color, c);
  }

  // --- Border (Universal support via Style System) ---
  SWidget &borderColor(const glm::vec4 &c) {
    return style(StylePropertyIds::Border_Color, c);
  }
  SWidget &borderThickness(float t) {
    return style(StylePropertyIds::Border_Width, t);
  }
  SWidget &borderSize(float t) { return borderThickness(t); }

  // --- Visibility / Enabled ---

  /**
   * @brief Set the Enabled state with a reactive attribute.
   *
   * If the attribute returns false, the widget becomes disabled (visually
   * grayed out, ignores input).
   * @param enabled Boolean attribute or reactive binder.
   * @return SWidget& Fluent reference.
   */
  SWidget &isEnabled(const TAttribute<bool> &enabled) {
    m_enabled = enabled;
    m_enabledCache = m_enabled.Get();
    return *this;
  }
  SWidget &IsEnabled(const TAttribute<bool> &enabled) {
    return isEnabled(enabled);
  }

  // Direct setter (legacy compatibility)
  void setEnabled(bool enabled) {
    m_enabled = enabled;
    m_enabledCache = enabled;
  }

  // Getter (evaluates attribute)
  bool isEnabled() const {
    // If bound, evaluate. Else return cached/static value.
    // CONST_CAST: We might need to cache the result if it's expensive,
    // but typically Get() is fast.
    return m_enabled.Get();
  }

  // Check if hierarchy is enabled (recursive)
  bool isHierarchyEnabled() const {
    if (!isEnabled())
      return false;
    if (auto p = getParent())
      return p->isHierarchyEnabled();
    return true;
  }

  // =========================================================================
  // Visibility (Unreal Slate-compatible)
  // =========================================================================
  SWidget &visibility(const TAttribute<EVisibility> &v) {
    m_visibility = v;
    invalidate(EInvalidateReason::Layout);
    return *this;
  }
  SWidget &visibility(EVisibility v) {
    return visibility(TAttribute<EVisibility>(v));
  }
  SWidget &Visibility(const TAttribute<EVisibility> &v) {
    return visibility(v);
  }
  SWidget &Visibility(EVisibility v) {
    return visibility(v);
  }

  // Shorthands
  SWidget &visible() { return visibility(EVisibility::Visible); }
  SWidget &hidden() { return visibility(EVisibility::Hidden); }
  SWidget &collapsed() { return visibility(EVisibility::Collapsed); }

  virtual SWidget &autoWidth() { return hAlign(HAlign::Left); }
  virtual SWidget &autoHeight() { return vAlign(VAlign::Top); }

  virtual SWidget &widthOverride(float w) {
    if (w >= 0) {
      constraints().addRule(EConstraintAttribute::Width, EConstraintType::EQ, w);
    } else {
      constraints().removeRulesForAttribute(EConstraintAttribute::Width);
    }
    invalidateLayout();
    return *this;
  }
  SWidget &w(float val) { return widthOverride(val); }

  virtual SWidget &heightOverride(float h) {
    if (h >= 0) {
      constraints().addRule(EConstraintAttribute::Height, EConstraintType::EQ, h);
    } else {
      constraints().removeRulesForAttribute(EConstraintAttribute::Height);
    }
    invalidateLayout();
    return *this;
  }
  SWidget &h(float val) { return heightOverride(val); }

  void setVisibility(EVisibility v) {
    if (m_visibility.Get() != v) {
      m_visibility = v;
      invalidate(EInvalidateReason::Layout);
    }
  }
  EVisibility getVisibility() const { return m_visibility.Get(); }

  SWidget& bindVisibility(TProperty<bool>& property) {
    m_visibilitySubscription = property.SubscribeAndCall([this](bool visible) {
      this->setVisibility(visible ? EVisibility::Visible : EVisibility::Collapsed);
    });
    return *this;
  }

  SWidget& bindVisibility(TProperty<EVisibility>& property) {
    m_visibilitySubscription = property.SubscribeAndCall([this](EVisibility vis) {
      this->setVisibility(vis);
    });
    return *this;
  }

  // Convenience: Is this widget painted?
  bool isVisible() const {
    return getVisibility() != EVisibility::Hidden &&
           getVisibility() != EVisibility::Collapsed;
  }

  // Does this widget participate in layout calculations?
  bool participatesInLayout() const {
    return getVisibility() != EVisibility::Collapsed;
  }

  // Is this widget interactive (responds to input)?
  bool isInteractive() const { return getVisibility() == EVisibility::Visible; }

  // Should hit-test include children but not self?
  bool isSelfHitTestInvisible() const {
    return getVisibility() == EVisibility::SelfHitTestInvisible;
  }

  // Check if hierarchy is visible
  bool isHierarchyVisible() const {
    if (!isVisible())
      return false;
    if (auto p = getParent())
      return p->isHierarchyVisible();
    return true;
  }

  bool isFocused() const { return m_inputState ? m_inputState->isFocused : false; }
  void setFocused(bool focused) {
    if (GetInputState().isFocused != focused) {
      GetInputState().isFocused = focused;
      invalidateStyle();
    }
  }

  bool isHovered() const { return m_inputState ? m_inputState->isHovered : false; }
  void setHovered(bool hovered) {
    if (GetInputState().isHovered != hovered) {
      GetInputState().isHovered = hovered;
      invalidateStyle();
    }
  }

  bool isPressed() const { return m_inputState ? m_inputState->isPressed : false; }
  void setPressed(bool pressed) {
    if (GetInputState().isPressed != pressed) {
      GetInputState().isPressed = pressed;
      invalidateStyle();
    }
  }

  /// Get the geometry for this widget
  const Geometry &getGeometry() const { return m_geometry; }

  /// @deprecated Use getGeometry().getLocal() or getGeometry().getRender()
  /// instead
  const Geometry &getAllottedGeometry() const { return m_geometry; }

  bool needsLayout() const { return m_layoutDirty; }

  /// Get the local geometry (always valid after attachment)
  const LocalGeometry &getLocalGeometry() const {
    return m_geometry.getLocal();
  }

  /// Get the render geometry (valid only after layout)
  const RenderGeometry &getRenderGeometry() const {
    return m_geometry.getRender();
  }

  /// Check if render geometry is valid (layout has been performed)
  bool isRenderValid() const { return m_geometry.isRenderValid(); }

  /// Assert that render geometry is valid
  /// In debug builds or with ENG_UI_ENABLE_GEOMETRY_ASSERTIONS, throws if render
  /// geometry is invalid
  void assertRenderValid() const { m_geometry.assertRenderValid(); }

  /// Try to get render geometry, returning nullptr if not valid
  /// Safer alternative to getRenderGeometry() when you're not sure if layout
  /// has been performed
  const RenderGeometry *tryGetRenderGeometry() const {
    return m_geometry.tryGetRender();
  }

  /// Get render geometry with fallback to local geometry if not yet valid
  /// Returns local geometry as fallback when render geometry is not available
  RenderGeometry getRenderGeometryOrLocal() const {
    return m_geometry.getRenderOrLocal();
  }

  // --- Render Properties (via Style system) ---
  SWidget &setOpacity(float opacity) {
    return style(StylePropertyIds::Opacity, opacity);
  }
  float getOpacity() const {
    return getComputedStyle()
        .tryGetAs<float>(StylePropertyIds::Opacity)
        .value_or(1.0f);
  }

  SWidget &setScale(const glm::vec2 &scale) {
    return style(StylePropertyIds::Transform_Scale, scale);
  }
  glm::vec2 getScale() const {
    return getComputedStyle()
        .tryGetAs<glm::vec2>(StylePropertyIds::Transform_Scale)
        .value_or(glm::vec2(1.0f));
  }

  // --- Visual State Machine & Damped Springs (UI Polish) ---
  void setVisualState(const std::string& stateName) {
      if (m_VisualState == stateName) return;
      m_VisualState = stateName;

      auto it = m_VisualStates.find(stateName);
      if (it != m_VisualStates.end()) {
          const auto& values = it->second;

          if (values.hasScale) {
              if (!m_ScaleSpring.active) {
                  m_ScaleSpring.current = getScale();
              }
              m_ScaleSpring.target = values.scale;
              m_ScaleSpring.active = true;
          }
          if (values.hasOpacity) {
              if (!m_OpacitySpring.active) {
                  m_OpacitySpring.current = getOpacity();
              }
              m_OpacitySpring.target = values.opacity;
              m_OpacitySpring.active = true;
          }
          if (values.hasColor) {
              if (!m_ColorSpring.active) {
                  auto bgProp = getComputedStyle().tryGetAs<glm::vec4>(StylePropertyIds::Background_Color);
                  m_ColorSpring.current = bgProp.value_or(glm::vec4(1.0f));
              }
              m_ColorSpring.target = values.color;
              m_ColorSpring.active = true;
          }
          if (values.hasBorderColor) {
              if (!m_BorderColorSpring.active) {
                  auto borderProp = getComputedStyle().tryGetAs<glm::vec4>(StylePropertyIds::Border_Color);
                  m_BorderColorSpring.current = borderProp.value_or(glm::vec4(0.0f));
              }
              m_BorderColorSpring.target = values.borderColor;
              m_BorderColorSpring.active = true;
          }

          invalidate(EInvalidateReason::Paint, false);
      }
  }

  void registerVisualState(const std::string& name, const FWidgetStateValues& values) {
      if (!m_VisualStates.contains("Idle")) {
          FWidgetStateValues idleValues;
          idleValues.hasScale = true;
          idleValues.scale = getScale();
          idleValues.hasOpacity = true;
          idleValues.opacity = getOpacity();
          
          auto bgProp = getComputedStyle().tryGetAs<glm::vec4>(StylePropertyIds::Background_Color);
          idleValues.hasColor = true;
          idleValues.color = bgProp.value_or(glm::vec4(1.0f));

          auto borderProp = getComputedStyle().tryGetAs<glm::vec4>(StylePropertyIds::Border_Color);
          idleValues.hasBorderColor = true;
          idleValues.borderColor = borderProp.value_or(glm::vec4(0.0f));

          m_VisualStates["Idle"] = idleValues;
      }
      m_VisualStates[name] = values;
  }

  void configureSpring(float dampingRatio, float stiffness) {
      m_SpringDamping = dampingRatio;
      m_SpringStiffness = stiffness;
  }

  std::string getVisualState() const { return m_VisualState; }
  float getSpringDamping() const { return m_SpringDamping; }
  float getSpringStiffness() const { return m_SpringStiffness; }

  // --- Flex/Layout Hints (v3.0 QoL) ---
  // These hints allow widgets to carry their flex preferences when used in
  // declarative lists
  SWidget &fill(float weight) {
    m_flexGrowHint = weight;
    // Also apply directly to Yoga if node exists
    if (m_yogaNode) {
        YGNodeStyleSetFlexGrow(m_yogaNode, weight);
        if (weight > 0.0f) {
            YGNodeStyleSetFlexBasis(m_yogaNode, 0.0f);
        }
        bumpHierarchyGeneration(); // Style affects Yoga layout
    }
    return *this;
  }
  SWidget &grow(float weight) {
    m_flexGrowHint = weight;
    return flexGrow(weight);
  }
  float getFlexGrowHint() const { return m_flexGrowHint; }

  // --- Yoga Flexbox Properties (v4.0) ---
  SWidget& flexGrow(float grow);
  SWidget& flexShrink(float shrink);
  SWidget& flexBasis(float basis);
  SWidget& flexBasisPercent(float percent);
  SWidget& aspectRatio(float ratio);
  
  // --- Yoga Position Properties (v4.1) ---
  // Absolute positioning for overlays, popups, tooltips
  SWidget& positionAbsolute();
  SWidget& positionRelative();
  SWidget& setPosition(float left, float top, float right = YGUndefined, float bottom = YGUndefined);
  SWidget& setPositionLeft(float value);
  SWidget& setPositionTop(float value);
  SWidget& setPositionRight(float value);
  SWidget& setPositionBottom(float value);
  
  // --- Yoga Border Properties (v4.1) ---
  // Border affects layout (not just visual)
  SWidget& layoutBorder(float uniform);
  SWidget& layoutBorder(float left, float top, float right, float bottom);
  
  // --- Yoga Gap Properties (v4.1) ---
  // Consistent spacing between flex items (containers only)
  SWidget& gap(float value);
  SWidget& rowGap(float value);
  SWidget& columnGap(float value);
  
  // --- Yoga Direction (v4.1) ---
  // RTL support
  SWidget& directionLTR();
  SWidget& directionRTL();
  SWidget& directionInherit();

  // Layout synchronization
  void syncYogaProperties();
  virtual void syncYogaStyle() {} // Hook for specialized widgets/panels
  YGNodeRef getYogaNode() const { return m_yogaNode; }
  
  // Incremental Tree Sync: Hierarchy generation tracking
  uint64_t getHierarchyGeneration() const { return m_hierarchyGeneration; }
  void bumpHierarchyGeneration() { 
      ++m_hierarchyGeneration; 
      if (auto p = m_parent.lock()) {
          p->bumpHierarchyGeneration();
      }
  }
  uint64_t getLastYogaSyncGeneration() const { return m_lastYogaSyncGeneration; }
  void setLastYogaSyncGeneration(uint64_t gen) { m_lastYogaSyncGeneration = gen; }
  bool needsYogaSync() const { return m_hierarchyGeneration != m_lastYogaSyncGeneration; }

  SWidget &applyShadow(const glm::vec4 &color, float blur,
                       const glm::vec2 &offset = {0, 0}) {
    FShadow shadowVal;
    shadowVal.push_back({offset, blur, 0.0f, color});
    return style(StylePropertyIds::ShadowID, shadowVal);
  }

  SWidget &dropShadow(EShadowDirection direction, float distance = 6.0f,
                      const glm::vec4 &color = {0, 0, 0, 0.5f},
                      float blur = 15.0f) {
    glm::vec2 offset = {0, 0};
    switch (direction) {
    case EShadowDirection::TopLeft:
      offset = {-distance, -distance};
      break;
    case EShadowDirection::TopRight:
      offset = {distance, -distance};
      break;
    case EShadowDirection::BottomLeft:
      offset = {-distance, distance};
      break;
    case EShadowDirection::BottomRight:
      offset = {distance, distance};
      break;
    case EShadowDirection::Top:
      offset = {0, -distance};
      break;
    case EShadowDirection::Bottom:
      offset = {0, distance};
      break;
    case EShadowDirection::Left:
      offset = {-distance, 0};
      break;
    case EShadowDirection::Right:
      offset = {distance, 0};
      break;
    case EShadowDirection::Center:
      offset = {0, 0};
      break;
    }
    return applyShadow(color, blur, offset);
  }

  SWidget &dropShadow(const Engivix::UI::Shadow::Config &config) {
    return applyShadow(config.m_Color, config.m_Blur, config.m_Offset);
  }

  // Standard alias
  SWidget &shadow(const glm::vec4 &color, float blur,
                  const glm::vec2 &offset = {0, 0}) {
    return applyShadow(color, blur, offset);
  }

  // Fluent Aliases
  SWidget &opacity(float o) { return setOpacity(o); }
  SWidget &scale(const glm::vec2 &s) { return setScale(s); }
  SWidget &scale(float s) { return setScale(glm::vec2(s)); }

  // --- Padding (Universal support via Style System) ---
  SWidget &padding(const FMargin &p) {
    return style(StylePropertyIds::Padding, p);
  }
  SWidget &padding(float uniform) { return padding(FMargin(uniform)); }
  SWidget &padding(float horizontal, float vertical) {
    return padding(FMargin(horizontal, vertical));
  }
  SWidget &padding(float left, float top, float right, float bottom) {
    return padding(FMargin(left, top, right, bottom));
  }

  // Shorthands
  SWidget &p(const FMargin &m) { return padding(m); }
  SWidget &p(float val) { return padding(val); }
  SWidget &p(float h, float v) { return padding(h, v); }
  SWidget &p(float l, float t, float r, float b) { return padding(l, t, r, b); }

  // Shorthands for directional padding
  SWidget &pL(float v) {
    return p(v, getPadding().Top, getPadding().Right, getPadding().Bottom);
  }
  SWidget &pT(float v) {
    return p(getPadding().Left, v, getPadding().Right, getPadding().Bottom);
  }
  SWidget &pR(float v) {
    return p(getPadding().Left, getPadding().Top, v, getPadding().Bottom);
  }
  SWidget &pB(float v) {
    return p(getPadding().Left, getPadding().Top, getPadding().Right, v);
  }
  SWidget &pH(float v) {
    return p(v, getPadding().Top, v, getPadding().Bottom);
  }
  SWidget &pV(float v) {
    return p(getPadding().Left, v, getPadding().Right, v);
  }

  FMargin getPadding() const {
    return getComputedStyle()
        .tryGetAs<FMargin>(StylePropertyIds::Padding)
        .value_or(FMargin(0));
  }

  // --- Margin (Universal support via Style System) ---
  SWidget &margin(const FMargin &m) {
    return style(StylePropertyIds::Margin, m);
  }
  SWidget &margin(float uniform) { return margin(FMargin(uniform)); }
  SWidget &margin(float horizontal, float vertical) {
    return margin(FMargin(horizontal, vertical));
  }
  SWidget &margin(float left, float top, float right, float bottom) {
    return margin(FMargin(left, top, right, bottom));
  }

  // Shorthands
  SWidget &m(const FMargin &mVal) { return margin(mVal); }
  SWidget &m(float val) { return margin(val); }
  SWidget &m(float h, float v) { return margin(h, v); }
  SWidget &m(float l, float t, float r, float b) { return margin(l, t, r, b); }

  FMargin getMargin() const {
    return getComputedStyle()
        .tryGetAs<FMargin>(StylePropertyIds::Margin)
        .value_or(FMargin(0));
  }

  // Shorthands for directional margins
  SWidget &mL(float v) {
    return m(v, getMargin().Top, getMargin().Right, getMargin().Bottom);
  }
  SWidget &mT(float v) {
    return m(getMargin().Left, v, getMargin().Right, getMargin().Bottom);
  }
  SWidget &mR(float v) {
    return m(getMargin().Left, getMargin().Top, v, getMargin().Bottom);
  }
  SWidget &mB(float v) {
    return m(getMargin().Left, getMargin().Top, getMargin().Right, v);
  }
  SWidget &mH(float v) { return m(v, getMargin().Top, v, getMargin().Bottom); }
  SWidget &mV(float v) { return m(getMargin().Left, v, getMargin().Right, v); }

  // --- Corner Rounding (Virtual for universal support) ---
  virtual SWidget &cornerRadius(float radius) { return *this; }
  virtual SWidget &cornerShape(CornerShape shape, float radius) {
    return *this;
  }
  virtual SWidget &cornerSpec(const CornerSpec &spec) { return *this; }
  virtual SWidget &rounded() { return cornerRadius(Radius::Rounded); }
  virtual SWidget &pill() { return cornerRadius(Radius::Pill); }

  // --- Clipping ---
  SWidget &clipToBounds(bool clip = true) {
    m_clipToBounds = clip;
    return *this;
  }
  bool isClippedToBounds() const { return m_clipToBounds; }

  // --- Corner Clipping ---
  SWidget &clipToCorners(bool clip = true) {
    m_clipToCorners = clip;
    return *this;
  }
  bool isClippingToCorners() const { return m_clipToCorners; }
  const CornerSpec &getClipCornerSpec() const { return m_clipCornerSpec; }
  void setClipCornerSpec(const CornerSpec &spec) { m_clipCornerSpec = spec; }

  // --- Tooltip ---
  void setTooltip(const std::string &tip) { m_tooltip = tip; }
  const std::string &getTooltip() const { return m_tooltip; }
  bool hasTooltip() const { return !m_tooltip.empty(); }
  SWidget &tooltip(const std::string &tip) {
    setTooltip(tip);
    return *this;
  }

  // --- Widget ID (for registry lookup) ---
  // Note: After calling widgetId(), register with
  // Application::get().registerWidget(id, shared_from_this())
  SWidget &widgetId(const std::string &id) {
    m_widgetId = id;
    invalidateStyle();
    return *this;
  }
  const std::string &getWidgetId() const { return m_widgetId; }
  bool hasWidgetId() const { return !m_widgetId.empty(); }

  SWidget &addStyleClass(const std::string &cls) {
    if (cls.empty())
      return *this;
    if (!hasStyleClass(cls)) {
      m_styleClasses.push_back(cls);
      invalidateStyle();
    }
    return *this;
  }

  // Alias for addStyleClass (idiomatic for CSS)
  SWidget &addClass(const std::string &cls) { return addStyleClass(cls); }

  SWidget &removeStyleClass(const std::string &cls) {
    if (cls.empty())
      return *this;
    auto it = std::remove(m_styleClasses.begin(), m_styleClasses.end(), cls);
    if (it != m_styleClasses.end()) {
      m_styleClasses.erase(it, m_styleClasses.end());
      invalidateStyle();
    }
    return *this;
  }

  // Alias for removeStyleClass (idiomatic for CSS)
  SWidget &removeClass(const std::string &cls) { return removeStyleClass(cls); }

  bool hasStyleClass(const std::string &cls) const {
    return std::find(m_styleClasses.begin(), m_styleClasses.end(), cls) !=
           m_styleClasses.end();
  }

  StyleSet &inlineStyle() { return m_inlineStyle; }
  const StyleSet &inlineStyle() const { return m_inlineStyle; }

  SWidget &style(FPropertyId property, StyleValue value) {
    m_inlineStyle.set(property, std::move(value));
    invalidateStyle();
    return *this;
  }

  const StyleSet &getComputedStyle() const;
  void invalidateStyle();

  // --- Z-Order (for render layer sorting) ---
  SWidget &zOrder(int z) {
    m_zOrder = z;
    return *this;
  }
  int getZOrder() const { return m_zOrder; }

  /**
   * @brief Define a CSS-like transition for a named property.
   * @param property The property ID or name (e.g., "color"_prop or "opacity").
   * @param duration Duration in seconds.
   * @param easing Easing curve (Default: EaseInOut).
   * @return SWidget& Fluent reference.
   */
  SWidget &transition(FPropertyId property, float duration,
                      EEasing easing = EEasing::EaseInOut) {
    GetAnimationState().transitions.addTransition(
        FTransition(property, duration, easing));
    return *this;
  }

  /** Legacy string-based transition definition (hashes internally) */
  SWidget &transition(const std::string &property, float duration,
                      EEasing easing = EEasing::EaseInOut) {
    return transition(FPropertyId::HashString(property.c_str()), duration,
                      easing);
  }

  FTransitionManager &getTransitions() { return GetAnimationState().transitions; }

  // =========================================================================
  // Unified Animation API (Leverages AnimationManager)
  // =========================================================================
  // These methods provide a centralized way to animate widget properties.
  // All animations are managed by AnimationManager for consistent timing/easing.
  // =========================================================================

  /**
   * @brief Animate opacity from current to target value.
   * @param targetOpacity Target opacity value (0.0 to 1.0)
   * @param duration Animation duration in seconds
   * @param easing Easing function (default: EaseOutQuad)
   * @return Shared pointer to the animation for chaining/cancellation
   */
  std::shared_ptr<FAnimation> animateOpacity(float targetOpacity, 
                                              float duration = 0.3f,
                                              EEasing easing = EEasing::EaseOutQuad);

  /**
   * @brief Animate padding from current to target value.
   * @param targetPadding Target padding value
   * @param duration Animation duration in seconds
   * @param easing Easing function (default: EaseOutCubic)
   * @return Shared pointer to the animation for chaining/cancellation
   */
  std::shared_ptr<FAnimation> animatePadding(const FMargin& targetPadding,
                                              float duration = 0.25f,
                                              EEasing easing = EEasing::EaseOutCubic);

  /**
   * @brief Animate scale from current to target value.
   * @param targetScale Target scale value
   * @param duration Animation duration in seconds
   * @param easing Easing function (default: EaseOutBack for bouncy feel)
   * @return Shared pointer to the animation for chaining/cancellation
   */
  std::shared_ptr<FAnimation> animateScale(const glm::vec2& targetScale,
                                            float duration = 0.3f,
                                            EEasing easing = EEasing::EaseOutBack);

  /**
   * @brief Animate scale uniformly from current to target value.
   * @param targetScale Target uniform scale value
   * @param duration Animation duration in seconds
   * @param easing Easing function (default: EaseOutBack)
   * @return Shared pointer to the animation for chaining/cancellation
   */
  std::shared_ptr<FAnimation> animateScale(float targetScale,
                                            float duration = 0.3f,
                                            EEasing easing = EEasing::EaseOutBack) {
    return animateScale(glm::vec2(targetScale), duration, easing);
  }

  /**
   * @brief Animate a custom float property.
   * @param propertyId Property ID to animate
   * @param from Start value
   * @param to End value
   * @param duration Animation duration in seconds
   * @param easing Easing function
   * @return Shared pointer to the animation
   */
  std::shared_ptr<FAnimation> animateProperty(FPropertyId propertyId,
                                              float from, float to,
                                              float duration = 0.3f,
                                              EEasing easing = EEasing::EaseOutQuad);

  /**
   * @brief Fade in this widget (opacity 0 -> 1).
   * @param duration Animation duration in seconds
   * @param easing Easing function
   * @return Shared pointer to the animation
   */
  std::shared_ptr<FAnimation> fadeIn(float duration = 0.3f,
                                      EEasing easing = EEasing::EaseOutQuad);

  /**
   * @brief Fade out this widget (opacity 1 -> 0).
   * @param duration Animation duration in seconds
   * @param easing Easing function
   * @return Shared pointer to the animation
   */
  std::shared_ptr<FAnimation> fadeOut(float duration = 0.3f,
                                       EEasing easing = EEasing::EaseOutQuad);

  /**
   * @brief Pop animation - scale up then back down (for button press feedback).
   * @param scale Maximum scale to reach (default 1.1)
   * @param duration Total duration in seconds
   * @return Shared pointer to the animation
   */
  std::shared_ptr<FAnimation> animatePop(float scale = 1.1f, float duration = 0.15f);

  // --- Reactive System ---
  void addSubscription(FSubscription sub) {
      m_subscriptions.push_back(std::move(sub));
  }

  // --- Layout Constraints ---
  FLayoutConstraints &constraints() { return m_constraints; }
  const FLayoutConstraints &getConstraints() const { return m_constraints; }

  // --- Hierarchy Inspection (Tooling) ---
  virtual void
  onVisitChildren(std::function<void(Ref<SWidget>)> /*visitor*/) {}

protected:
  WidgetInputState& GetInputState() {
    if (!m_inputState) m_inputState = std::make_unique<WidgetInputState>();
    return *m_inputState;
  }
  const WidgetInputState& GetInputState() const {
    if (!m_inputState) {
      const_cast<std::unique_ptr<WidgetInputState>&>(m_inputState) = std::make_unique<WidgetInputState>();
    }
    return *m_inputState;
  }

  WidgetAnimationState& GetAnimationState() {
    if (!m_animationState) m_animationState = std::make_unique<WidgetAnimationState>();
    return *m_animationState;
  }
  const WidgetAnimationState& GetAnimationState() const {
    if (!m_animationState) {
      const_cast<std::unique_ptr<WidgetAnimationState>&>(m_animationState) = std::make_unique<WidgetAnimationState>();
    }
    return *m_animationState;
  }

  // Combined geometry with lifecycle tracking
  Geometry m_geometry;

  // Legacy cached geometry (for backward compatibility during transition)
  Geometry m_cacheGeometry;

  // State
  TAttribute<EVisibility> m_visibility = EVisibility::Visible;
  HAlign m_hAlign = HAlign::Fill;
  VAlign m_vAlign = VAlign::Fill;
  TAttribute<bool> m_enabled = true;
  bool m_enabledCache =
      true; // Optimization: Cache last value to detect changes

  std::unordered_map<std::string, FWidgetStateValues> m_VisualStates;
  std::string m_VisualState = "Idle";
  float m_SpringDamping = 0.6f;
  float m_SpringStiffness = 120.0f;

  FSpring2D m_ScaleSpring;
  FSpring1D m_OpacitySpring;
  FSpring4D m_ColorSpring;
  FSpring4D m_BorderColorSpring;

  void updateSprings(float dt) {
      if (dt > 0.1f) dt = 0.1f;

      bool anyActive = false;

      if (m_ScaleSpring.active) {
          m_ScaleSpring.update(dt, m_SpringStiffness, m_SpringDamping);
          setScale(m_ScaleSpring.current);
          anyActive = true;
      }
      if (m_OpacitySpring.active) {
          m_OpacitySpring.update(dt, m_SpringStiffness, m_SpringDamping);
          setOpacity(m_OpacitySpring.current);
          anyActive = true;
      }
      if (m_ColorSpring.active) {
          m_ColorSpring.update(dt, m_SpringStiffness, m_SpringDamping);
          backgroundColor(m_ColorSpring.current);
          anyActive = true;
      }
      if (m_BorderColorSpring.active) {
          m_BorderColorSpring.update(dt, m_SpringStiffness, m_SpringDamping);
          borderColor(m_BorderColorSpring.current);
          anyActive = true;
      }

      if (anyActive) {
          invalidate(EInvalidateReason::Paint, false);
      }
  }

  // Components
  std::unique_ptr<WidgetInputState> m_inputState;
  std::unique_ptr<WidgetAnimationState> m_animationState;

  // Layout System
  bool m_layoutDirty = true;
  bool m_paintDirty = true; // Granular invalidation: visual repaint needed
  mutable bool m_sizeDirty = true;
  bool m_isLayoutIsolated = false;
  std::function<bool(const FDragDropEvent&)> m_onDropHandler;
  std::function<void(const FDragDropEvent&)> m_onDragEnterHandler;
  std::function<void()> m_onDragLeaveHandler;
  std::function<bool(const FDragDropEvent&)> m_canAcceptDropHandler;
  mutable glm::vec2 m_cachedDesiredSize{0, 0};
  mutable glm::vec2 m_lastDesiredSize{0, 0};
  uint64_t m_layoutResolvedVersion = 0;

  // Hierarchy
  WeakRef<SWidget> m_parent;
  bool m_attached = false; // Lifecycle: attached to hierarchy
  std::unique_ptr<WidgetContextStore>
      m_contextStore; // Lazy-init to keep widgets small

  // Reactive Subscriptions (auto-unsubscribe on destruction via FSubscription logic if extended, 
  // but for now we store handles to keep them alive if they rely on this widget)
  std::vector<FSubscription> m_subscriptions;

  // UI Properties
  std::string m_tooltip;
  std::string m_widgetId;
  int m_tabIndex = 0; // Tab order for focus navigation
  int m_zOrder = 0;   // Z-order for render layering (higher = on top)
  bool m_clipToBounds = false;
  bool m_clipToCorners = false;
  CornerSpec m_clipCornerSpec;

  // Layout constraints
  FLayoutConstraints m_constraints;

  // Styling
  std::vector<std::string> m_styleClasses;
  StyleSet m_inlineStyle;

  mutable StyleSet m_cachedComputedStyle;
  mutable uint64_t m_cachedStyleRevision = 0;
  mutable bool m_styleDirty = true;

  FOnDragDetected m_onDragDetected;
  FOnMouseButtonDown m_onMouseButtonDown;

  // Layout hints
  float m_flexGrowHint = 0.0f;
  
  // Explicit flex properties (take priority over hints)
  // These are set via direct flexGrow()/flexShrink()/flexBasis() calls
  std::optional<float> m_explicitFlexGrow;
  std::optional<float> m_explicitFlexShrink;
  std::optional<float> m_explicitFlexBasis;
  
  // Yoga Position Properties (v4.1)
  YGPositionType m_positionType = YGPositionTypeRelative;
  std::optional<float> m_positionLeft;
  std::optional<float> m_positionTop;
  std::optional<float> m_positionRight;
  std::optional<float> m_positionBottom;
  
  // Yoga Border Properties (v4.1) - affects layout, not visual
  float m_layoutBorderLeft = 0.0f;
  float m_layoutBorderTop = 0.0f;
  float m_layoutBorderRight = 0.0f;
  float m_layoutBorderBottom = 0.0f;
  
  // Yoga Gap Properties (v4.1) - for flex containers
  float m_gap = YGUndefined;
  float m_rowGap = YGUndefined;
  float m_columnGap = YGUndefined;
  
  // Yoga Direction (v4.1) - RTL support
  YGDirection m_direction = YGDirectionInherit;

  // Window Context cache/override
  void *m_windowContextOverride = nullptr;

  // Yoga Integration
  YGNodeRef m_yogaNode = nullptr;
  bool m_isArrangingFromYoga = false;
  
  // Incremental Tree Sync: Generation counter for detecting hierarchy changes
  // Incremented when children are added/removed or style properties change
  // Start at 1 so newly created widgets are guaranteed to perform their initial Yoga sync!
  uint64_t m_hierarchyGeneration = 1;
  uint64_t m_lastYogaSyncGeneration = 0;
  
  // Measure Function Cache: Yoga may call measure multiple times per layout pass
  // Caching prevents expensive recomputation (text shaping, image decode)
  struct MeasureCache {
    float lastWidth = 0;
    YGMeasureMode lastWidthMode = YGMeasureModeUndefined;
    float lastHeight = 0;
    YGMeasureMode lastHeightMode = YGMeasureModeUndefined;
    YGSize cachedSize = {0, 0};
    uint64_t contentGeneration = 0;  // Invalidate when content changes
    bool valid = false;
    
    bool matches(float w, YGMeasureMode wMode, float h, YGMeasureMode hMode, uint64_t gen) const {
      return valid && 
             contentGeneration == gen &&
             lastWidth == w && lastWidthMode == wMode &&
             lastHeight == h && lastHeightMode == hMode;
    }
    
    void update(float w, YGMeasureMode wMode, float h, YGMeasureMode hMode, uint64_t gen, YGSize size) {
      lastWidth = w;
      lastWidthMode = wMode;
      lastHeight = h;
      lastHeightMode = hMode;
      contentGeneration = gen;
      cachedSize = size;
      valid = true;
    }
    
    void invalidate() { valid = false; }
  };
  mutable MeasureCache m_measureCache;
  
  FOnMouseEnter m_onMouseEnterCallback;
  FOnMouseLeave m_onMouseLeaveCallback;

  FPropertyHandle m_visibilitySubscription;
  
public:
  MeasureCache& getMeasureCache() const { return m_measureCache; }
  uint64_t getContentGeneration() const { return m_hierarchyGeneration; }  // Content changes bump hierarchy
};

} // namespace Engivix::UI
