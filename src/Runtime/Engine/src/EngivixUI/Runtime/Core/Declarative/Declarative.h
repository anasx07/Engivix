#pragma once
#include <chrono>
#include <format>
#include <functional>
#include <future>
#include <memory>
#include <set>
#include <stack>
#include <string>
#include <type_traits>
#include <utility>

#include <glm/glm.hpp>

// Core Base types
#include "EngivixUI/Runtime/Core/Base/SPanel.h"
#include "EngivixUI/Runtime/Core/Base/SWidget.h"
#include "EngivixUI/Runtime/Theming/UIStyle.h"
#include "EngivixUI/Runtime/Animation/Animation.h"

// Essential Layouts (Safe to include here as they don't depend on
// Declarative.h)
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SOverlay.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSpacer.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Visual/SIcon.h"
#include "EngivixUI/Runtime/Widgets/Visual/SImage.h"
#include "EngivixUI/Runtime/Widgets/Visual/SAsyncImage.h"
#include "EngivixUI/Runtime/Widgets/Layout/SWidgetSwitcher.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSplitter.h"
#include "EngivixUI/Runtime/Widgets/Layout/SWrapBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SDivider.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScaleBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SCanvas.h"
#include "EngivixUI/Runtime/Widgets/Layout/SGridPanel.h"
#include "EngivixUI/Runtime/Widgets/Layout/SColumnBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SInvalidationPanel.h"
#include "EngivixUI/Runtime/Widgets/Input/SSearchBox.h"
#include "EngivixUI/Runtime/Widgets/Data/STreeView.h"
#include "EngivixUI/Runtime/Widgets/Menu/SMenu.h"
#include "EngivixUI/Runtime/Widgets/Menu/SMenuBar.h"

namespace Engivix::UI {

template <typename T> struct TDeclarativeBuilder;
template <typename T> struct FWidgetStateBuilder;

// SNew Implementation
template <typename T, typename... Args>
TDeclarativeBuilder<T> _Internal_SNew(Args &&...args) {
  if constexpr (std::is_default_constructible_v<T> &&
                requires(T &t) { t.Construct(std::forward<Args>(args)...); }) {
    auto widget = CreateRef<T>();
    widget->Construct(std::forward<Args>(args)...);
    return TDeclarativeBuilder<T>(widget);
  } else if constexpr (std::is_default_constructible_v<T> &&
                       requires(T &t) { t.construct(std::forward<Args>(args)...); }) {
    auto widget = CreateRef<T>();
    widget->construct(std::forward<Args>(args)...);
    return TDeclarativeBuilder<T>(widget);
  } else {
    return TDeclarativeBuilder<T>(CreateRef<T>(std::forward<Args>(args)...));
  }
}

#define SNew(WidgetType, ...) ::Engivix::UI::_Internal_SNew<WidgetType>(__VA_ARGS__)

template <typename T, typename... Args>
TDeclarativeBuilder<T> _Internal_SAssignNew(Ref<T> &OutVar,
                                            Args &&...args) {
  auto builder = _Internal_SNew<T>(std::forward<Args>(args)...);
  OutVar = builder.widget;
  return builder;
}

#define SAssignNew(OutVar, WidgetType, ...)                                    \
  ::Engivix::UI::_Internal_SAssignNew<WidgetType>(OutVar, ##__VA_ARGS__)

/** Slot Helpers */
inline BoxSlot vSlot() { return BoxSlot(); }
inline BoxSlot hSlot() { return BoxSlot(); }
inline OverlaySlot oSlot() { return OverlaySlot(); }

template <typename T> struct TDeclarativeBuilder;

template <typename T>
struct TAnimationBuilder {
    TDeclarativeBuilder<T> parent;
    
    using SetterFn = std::function<void(T&, float)>;
    SetterFn m_Setter;
    float m_From = 0.0f;
    float m_To = 0.0f;
    float m_Duration = 0.15f;
    EEasing m_Easing = EEasing::EaseOutQuad;

    TAnimationBuilder(TDeclarativeBuilder<T> p) : parent(p) {}

    TAnimationBuilder& Property(SetterFn setter) {
        m_Setter = setter;
        return *this;
    }

    TAnimationBuilder& From(float from) {
        m_From = from;
        return *this;
    }

    TAnimationBuilder& To(float to) {
        m_To = to;
        return *this;
    }

    TAnimationBuilder& Duration(float duration) {
        m_Duration = duration;
        return *this;
    }

    TAnimationBuilder& Ease(EEasing easing) {
        m_Easing = easing;
        return *this;
    }

    operator Ref<T>() const {
        auto w = parent.widget;
        auto setter = m_Setter;
        float fromVal = m_From;
        float toVal = m_To;
        float durationVal = m_Duration;
        EEasing easingVal = m_Easing;

        if (w && setter) {
            auto baseWidget = static_pointer_cast<SWidget>(w);
            // Bind onMouseEnter to start transition from 'fromVal' to 'toVal'
            baseWidget->onMouseEnterCallback([w, setter, fromVal, toVal, durationVal, easingVal](const Geometry&, const FMouseEvent&) {
                AnimationManager::get().animate(fromVal, toVal, durationVal, [w, setter](float v) {
                    if (w) setter(*w, v);
                }, easingVal);
            });

            // Bind onMouseLeave to start transition back from 'toVal' to 'fromVal'
            baseWidget->onMouseLeaveCallback([w, setter, fromVal, toVal, durationVal, easingVal](const FMouseEvent&) {
                AnimationManager::get().animate(toVal, fromVal, durationVal, [w, setter](float v) {
                    if (w) setter(*w, v);
                }, easingVal);
            });
        }

        return w;
    }

    template <typename Base>
      requires std::is_base_of_v<Base, T> ||
               std::is_convertible_v<Ref<T>, Ref<Base>>
    operator Ref<Base>() const {
        return Ref<Base>(operator Ref<T>());
    }
};

template <typename T>
struct FWidgetStateBuilder {
    TDeclarativeBuilder<T> parent;
    std::string stateName;
    FWidgetStateValues values;
    Ref<T> widget;

    FWidgetStateBuilder(TDeclarativeBuilder<T> p, const std::string& name)
        : parent(p), stateName(name), widget(p.widget) {
        values.hasScale = false;
        values.hasOpacity = false;
        values.hasColor = false;
        values.hasBorderColor = false;
    }

    ~FWidgetStateBuilder() {
        if (parent.widget) {
            parent.widget->registerVisualState(stateName, values);
        }
    }

    FWidgetStateBuilder& Scale(float s) {
        values.hasScale = true;
        values.scale = glm::vec2(s);
        return *this;
    }

    FWidgetStateBuilder& Scale(const glm::vec2& s) {
        values.hasScale = true;
        values.scale = s;
        return *this;
    }

    FWidgetStateBuilder& Opacity(float o) {
        values.hasOpacity = true;
        values.opacity = o;
        return *this;
    }

    FWidgetStateBuilder& Color(const glm::vec4& c) {
        values.hasColor = true;
        values.color = c;
        return *this;
    }

    FWidgetStateBuilder& BorderColor(const glm::vec4& c) {
        values.hasBorderColor = true;
        values.borderColor = c;
        return *this;
    }

    FWidgetStateBuilder State(const std::string& nextStateName) {
        if (parent.widget) {
            parent.widget->registerVisualState(stateName, values);
        }
        return parent.State(nextStateName);
    }

    FWidgetStateBuilder& SpringDamping(float damping) {
        if (widget) {
            widget->configureSpring(damping, widget->getSpringStiffness());
        }
        return *this;
    }

    FWidgetStateBuilder& SpringStiffness(float stiffness) {
        if (widget) {
            widget->configureSpring(widget->getSpringDamping(), stiffness);
        }
        return *this;
    }

    operator TDeclarativeBuilder<T>&() {
        if (parent.widget) {
            parent.widget->registerVisualState(stateName, values);
        }
        return parent;
    }

    operator Ref<T>() const {
        if (parent.widget) {
            parent.widget->registerVisualState(stateName, const_cast<FWidgetStateValues&>(values));
        }
        return parent.widget;
    }

    template <typename Base>
    requires std::is_base_of_v<Base, T> ||
             std::is_convertible_v<Ref<T>, Ref<Base>>
    operator Ref<Base>() const {
        if (parent.widget) {
            parent.widget->registerVisualState(stateName, const_cast<FWidgetStateValues&>(values));
        }
        return parent.widget;
    }
};

class FMenuBuilder {
public:
    FMenuBuilder(Ref<SMenu> menu) : m_Menu(menu) {}

    FMenuBuilder& Item(const std::string& label, std::function<void()> action, const std::string& icon = "", const std::string& shortcut = "") {
        m_Menu->addItem(label, action, icon, shortcut);
        return *this;
    }

    FMenuBuilder& Item(Ref<SMenuItem> customItem) {
        m_Menu->addItem(customItem);
        return *this;
    }

    FMenuBuilder& Submenu(const std::string& label, std::function<void(FMenuBuilder&)> submenuSetup, const std::string& icon = "") {
        auto subMenu = CreateRef<SMenu>();
        FMenuBuilder subBuilder(subMenu);
        submenuSetup(subBuilder);
        auto item = CreateRef<SMenuItem>();
        item->label(label).icon(icon).submenu(subMenu);
        m_Menu->addItem(item);
        return *this;
    }

    FMenuBuilder& Separator() {
        m_Menu->addSeparator();
        return *this;
    }

    FMenuBuilder& Section(const std::string& title) {
        m_Menu->addSection(title);
        return *this;
    }

    Ref<SMenu> Build() {
        m_Menu->construct();
        return m_Menu;
    }

    operator Ref<SMenu>() const {
        m_Menu->construct();
        return m_Menu;
    }

private:
    Ref<SMenu> m_Menu;
};

inline Ref<SMenu> BuildMenu(std::function<void(FMenuBuilder&)> setup) {
    auto menu = CreateRef<SMenu>();
    FMenuBuilder builder(menu);
    setup(builder);
    return builder.Build();
}

/**
 * Modern Slate-style declarative syntax builder for EngivixUI with automatic
 * forwarding
 */
template <typename T> struct TDeclarativeBuilder {
  Ref<T> widget;

  TDeclarativeBuilder() : widget(CreateRef<T>()) {
    if constexpr (requires { widget->Construct(); }) {
      widget->Construct();
    } else if constexpr (requires { widget->construct(); }) {
      widget->construct();
    }
  }

  template <typename... Args>
  explicit TDeclarativeBuilder(Args &&...args) : widget(CreateRef<T>()) {
    if constexpr (requires {
                    widget->Construct(std::forward<Args>(args)...);
                  }) {
      widget->Construct(std::forward<Args>(args)...);
    } else if constexpr (requires {
                    widget->construct(std::forward<Args>(args)...);
                  }) {
      widget->construct(std::forward<Args>(args)...);
    }
  }

  explicit TDeclarativeBuilder(Ref<T> widget)
      : widget(std::move(widget)) {}

  T &operator*() { return *widget; }
  const T &operator*() const { return *widget; }
  T *operator->() { return widget.GetPtr(); }
  const T *operator->() const { return widget.GetPtr(); }

  operator Ref<T>() const { return widget; }

  template <typename Base>
    requires std::is_base_of_v<Base, T> ||
             std::is_convertible_v<Ref<T>, Ref<Base>>
  operator Ref<Base>() const {
    return widget;
  }

  operator WeakRef<T>() const { return widget; }

  Ref<T> Expose(Ref<T> &OutVar) const {
    OutVar = widget;
    return widget;
  }

  template <typename ChildT>
  const TDeclarativeBuilder<T> &addSlot(Ref<ChildT> childWidget) const {
    if constexpr (requires { widget->addSlot(childWidget); }) {
      widget->addSlot(childWidget);
    } else if constexpr (requires { widget->addChild(childWidget); }) {
      widget->addChild(childWidget);
    }
    return *this;
  }
  template <typename ChildT>
  const TDeclarativeBuilder<T> &operator[](Ref<ChildT> child) const {
    if constexpr (requires { widget->setContent(child); }) {
      widget->setContent(child);
    } else if constexpr (requires { widget->content(child); }) {
      widget->content(child);
    }
    return *this;
  }

  template <typename ChildT>
  const TDeclarativeBuilder<T> &operator[](const TDeclarativeBuilder<ChildT> &child) const {
    if constexpr (requires { widget->setContent(child.widget); }) {
      widget->setContent(child.widget);
    } else if constexpr (requires { widget->content(child.widget); }) {
      widget->content(child.widget);
    }
    return *this;
  }

  const TDeclarativeBuilder<T> &WithStyle(const UIStyle &style) const {
    if (auto val = style.getSize(); val.has_value())
      size(*val);
    if (auto val = style.getSizeVec(); val.has_value())
      size(*val);
    if (auto val = style.getColor(); val.has_value())
      color(*val);
    if (auto val = style.getPadding(); val.has_value())
      padding(*val);
    if (auto val = style.getAlpha(); val.has_value()) {
      if constexpr (requires { widget->alpha(*val); })
        widget->alpha(*val);
      else if constexpr (requires { widget->setAlpha(*val); })
        widget->setAlpha(*val);
    }
    if (auto val = style.getVisible(); val.has_value()) {
      if (*val)
        visible();
      else
        hidden();
    }
    if (auto val = style.getBorderRadius(); val.has_value())
      cornerRadius(*val);
    if (auto val = style.getWidth(); val.has_value())
      widthOverride(*val);
    if (auto val = style.getHeight(); val.has_value())
      heightOverride(*val);
    return *this;
  }

  template <typename... ChildTypes>
  const TDeclarativeBuilder<T> &Children(ChildTypes &&...children) const {
    if constexpr (sizeof...(children) == 1 &&
                  (std::is_same_v<std::decay_t<ChildTypes>,
                                  std::vector<Ref<SWidget>>> &&
                   ...)) {
      // Special case for vector (result of forEach)
      return operator+((children, ...));
    } else {
      (operator+(children), ...);
    }
    return *this;
  }

  // Explicit overload for vector to avoid template ambiguity
  const TDeclarativeBuilder<T> &
  Children(const std::vector<Ref<SWidget>> &list) const {
    return operator+(list);
  }

  template <typename SlotT>
  const TDeclarativeBuilder<T> &operator+(const SlotT &slot) const {
    if constexpr (requires { widget->addSlot(slot); }) {
      widget->addSlot(slot);
    }
    return *this;
  }

  template <typename ChildT>
  const TDeclarativeBuilder<T> &
  operator+(const TDeclarativeBuilder<ChildT> &childBuilder) const {
    if constexpr (requires { widget->addSlot(childBuilder.widget); }) {
      widget->addSlot(childBuilder.widget);
    } else if constexpr (requires {
                           widget->setContent(childBuilder.widget);
                         }) {
      widget->setContent(childBuilder.widget);
    } else if constexpr (requires { widget->content(childBuilder.widget); }) {
      widget->content(childBuilder.widget);
    }
    return *this;
  }

  template <typename ChildT>
  const TDeclarativeBuilder<T> &operator+(Ref<ChildT> childWidget) const {
    if constexpr (requires { widget->addSlot(childWidget); }) {
      widget->addSlot(childWidget);
    } else if constexpr (requires { widget->setContent(childWidget); }) {
      widget->setContent(childWidget);
    } else if constexpr (requires { widget->content(childWidget); }) {
      widget->content(childWidget);
    } else if constexpr (requires { widget->addChild(childWidget); }) {
      widget->addChild(childWidget);
    }
    return *this;
  }

  const TDeclarativeBuilder<T> &
  operator+(const std::vector<Ref<SWidget>> &list) const {
    for (const auto &child : list)
      operator+(child);
    return *this;
  }

  // Support for operator << as an alias for operator +
  template <typename ArgT>
  const TDeclarativeBuilder<T> &operator<<(ArgT &&arg) const {
    return operator+(std::forward<ArgT>(arg));
  }

  template <typename Fn>
  const TDeclarativeBuilder<T> &operator|(Fn &&fn) const
    requires std::invocable<Fn, T &>
  {
    fn(*widget);
    return *this;
  }

  template <typename Fn>
  const TDeclarativeBuilder<T> &operator|(Fn &&fn) const
    requires std::invocable<Fn, T *>
  {
    fn(widget.get());
    return *this;
  }

// DSL Forwarder Macros
#define ENG_UI_DECL_FORWARDER_ATTR(Type, Method)                                  \
  const TDeclarativeBuilder<T> &Method(const TAttribute<Type> &attr) const        \
    requires (requires { widget->Method(attr); } ||                            \
              requires { widget->set##Method(attr); }) {                       \
    if constexpr (requires { widget->Method(attr); })                          \
      widget->Method(attr);                                                    \
    else if constexpr (requires { widget->set##Method(attr); })                \
      widget->set##Method(attr);                                               \
    return *this;                                                              \
  }                                                                            \
  template <typename UserClass>                                                \
  const TDeclarativeBuilder<T> &Method(UserClass* InUserObject, Type (UserClass::*InFunc)() const) const \
    requires (requires { widget->Method(std::declval<TAttribute<Type>>()); } || \
              requires { widget->set##Method(std::declval<TAttribute<Type>>()); }) { \
    return Method(TAttribute<Type>::Create(InUserObject, InFunc));             \
  }                                                                            \
  template <typename UserClass>                                                \
  const TDeclarativeBuilder<T> &Method(UserClass* InUserObject, Type (UserClass::*InFunc)()) const \
    requires (requires { widget->Method(std::declval<TAttribute<Type>>()); } || \
              requires { widget->set##Method(std::declval<TAttribute<Type>>()); }) { \
    return Method(TAttribute<Type>::Create(InUserObject, InFunc));             \
  }                                                                            \
  template <typename GetterT>                                                  \
  const TDeclarativeBuilder<T> &Method##_Bound(GetterT &&getter) const {       \
    return Method(TAttribute<Type>(std::forward<GetterT>(getter)));            \
  }

#define ENG_UI_DECL_FORWARDER_FUNC(Method)                                        \
  template <typename... Args>                                                  \
  const TDeclarativeBuilder<T> &Method(Args &&...args) const                   \
    requires (requires { widget->Method(std::forward<Args>(args)...); } ||     \
              requires { widget->set##Method(std::forward<Args>(args)...); }) { \
    if constexpr (requires { widget->Method(std::forward<Args>(args)...); })   \
      widget->Method(std::forward<Args>(args)...);                             \
    else if constexpr (requires {                                              \
                         widget->set##Method(std::forward<Args>(args)...);     \
                       })                                                      \
      widget->set##Method(std::forward<Args>(args)...);                        \
    return *this;                                                              \
  }

  ENG_UI_DECL_FORWARDER_ATTR(bool, enabled)
  ENG_UI_DECL_FORWARDER_ATTR(EVisibility, visibility)
  ENG_UI_DECL_FORWARDER_FUNC(visible)
  ENG_UI_DECL_FORWARDER_FUNC(hidden)
  ENG_UI_DECL_FORWARDER_FUNC(collapsed)
  ENG_UI_DECL_FORWARDER_FUNC(tooltip)
  ENG_UI_DECL_FORWARDER_FUNC(widgetId)
  ENG_UI_DECL_FORWARDER_FUNC(addClass)
  ENG_UI_DECL_FORWARDER_FUNC(removeClass)
  ENG_UI_DECL_FORWARDER_FUNC(zOrder)
  ENG_UI_DECL_FORWARDER_FUNC(cornerRadius)
  ENG_UI_DECL_FORWARDER_FUNC(defaultValue)
  ENG_UI_DECL_FORWARDER_FUNC(showResetToDefault)
  ENG_UI_DECL_FORWARDER_FUNC(cornerShape)
  ENG_UI_DECL_FORWARDER_FUNC(cornerSpec)
  ENG_UI_DECL_FORWARDER_FUNC(pill)
  ENG_UI_DECL_FORWARDER_FUNC(rounded)
  ENG_UI_DECL_FORWARDER_FUNC(padding)
  ENG_UI_DECL_FORWARDER_FUNC(spacing)
  ENG_UI_DECL_FORWARDER_FUNC(hAlign)
  ENG_UI_DECL_FORWARDER_FUNC(vAlign)
  ENG_UI_DECL_FORWARDER_FUNC(vTop)
  ENG_UI_DECL_FORWARDER_FUNC(vCenter)
  ENG_UI_DECL_FORWARDER_FUNC(vBottom)
  ENG_UI_DECL_FORWARDER_FUNC(vFill)
  ENG_UI_DECL_FORWARDER_FUNC(hLeft)
  ENG_UI_DECL_FORWARDER_FUNC(hCenter)
  ENG_UI_DECL_FORWARDER_FUNC(hRight)
  ENG_UI_DECL_FORWARDER_FUNC(hFill)
  ENG_UI_DECL_FORWARDER_FUNC(p)
  ENG_UI_DECL_FORWARDER_FUNC(pL)
  ENG_UI_DECL_FORWARDER_FUNC(pT)
  ENG_UI_DECL_FORWARDER_FUNC(pR)
  ENG_UI_DECL_FORWARDER_FUNC(pB)
  ENG_UI_DECL_FORWARDER_FUNC(pH)
  ENG_UI_DECL_FORWARDER_FUNC(pV)
  ENG_UI_DECL_FORWARDER_ATTR(std::string, text)
  ENG_UI_DECL_FORWARDER_ATTR(std::string, Text) // Case-insensitive fallback
  ENG_UI_DECL_FORWARDER_ATTR(std::string, label)
  ENG_UI_DECL_FORWARDER_ATTR(std::string, Label)
  ENG_UI_DECL_FORWARDER_ATTR(std::string, shortcut)
  ENG_UI_DECL_FORWARDER_ATTR(std::string, placeholder)
  ENG_UI_DECL_FORWARDER_ATTR(glm::vec4, color)
  ENG_UI_DECL_FORWARDER_ATTR(glm::vec4, Color)
  ENG_UI_DECL_FORWARDER_ATTR(glm::vec4, colorAndOpacity)
  ENG_UI_DECL_FORWARDER_ATTR(glm::vec4, ColorAndOpacity)
  ENG_UI_DECL_FORWARDER_ATTR(glm::vec4, borderColor)
  ENG_UI_DECL_FORWARDER_ATTR(glm::vec4, BorderColor)
  ENG_UI_DECL_FORWARDER_ATTR(bool, isEnabled)
  ENG_UI_DECL_FORWARDER_ATTR(bool, IsEnabled)
  ENG_UI_DECL_FORWARDER_ATTR(EVisibility, Visibility)
  ENG_UI_DECL_FORWARDER_FUNC(style)
  ENG_UI_DECL_FORWARDER_FUNC(url)
  ENG_UI_DECL_FORWARDER_FUNC(iconName)
  ENG_UI_DECL_FORWARDER_FUNC(iconSize)
  ENG_UI_DECL_FORWARDER_FUNC(size)
  ENG_UI_DECL_FORWARDER_FUNC(widthOverride)
  ENG_UI_DECL_FORWARDER_FUNC(heightOverride)
  ENG_UI_DECL_FORWARDER_FUNC(w)
  ENG_UI_DECL_FORWARDER_FUNC(h)
  ENG_UI_DECL_FORWARDER_FUNC(autoWidth)
  ENG_UI_DECL_FORWARDER_FUNC(autoHeight)
  ENG_UI_DECL_FORWARDER_FUNC(fill)
  ENG_UI_DECL_FORWARDER_FUNC(grow)
  ENG_UI_DECL_FORWARDER_FUNC(basis)
  ENG_UI_DECL_FORWARDER_FUNC(minWidth)
  ENG_UI_DECL_FORWARDER_FUNC(minHeight)
  ENG_UI_DECL_FORWARDER_FUNC(maxWidth)
  ENG_UI_DECL_FORWARDER_FUNC(maxHeight)
  ENG_UI_DECL_FORWARDER_FUNC(minW)
  ENG_UI_DECL_FORWARDER_FUNC(minH)
  ENG_UI_DECL_FORWARDER_FUNC(maxW)
  ENG_UI_DECL_FORWARDER_FUNC(maxH)
  ENG_UI_DECL_FORWARDER_FUNC(activeIndex)
  ENG_UI_DECL_FORWARDER_FUNC(onClicked)
  ENG_UI_DECL_FORWARDER_FUNC(onClickedWithSelf)
  ENG_UI_DECL_FORWARDER_FUNC(OnClicked)
  ENG_UI_DECL_FORWARDER_FUNC(onClick)
  template <typename UserClass>
  const TDeclarativeBuilder<T> &OnClicked(UserClass *InUserObject, void (UserClass::*InFunc)()) const {
    if constexpr (requires { widget->OnClicked(InUserObject, InFunc); }) {
      widget->OnClicked(InUserObject, InFunc);
    } else if constexpr (requires { widget->onClicked(InUserObject, InFunc); }) {
      widget->onClicked(InUserObject, InFunc);
    }
    return *this;
  }
  template <typename UserClass>
  const TDeclarativeBuilder<T> &onClicked(UserClass *InUserObject, void (UserClass::*InFunc)()) const {
    return OnClicked(InUserObject, InFunc);
  }
  ENG_UI_DECL_FORWARDER_FUNC(onSelectionChanged)
  ENG_UI_DECL_FORWARDER_FUNC(onNodeDropped)
  ENG_UI_DECL_FORWARDER_FUNC(onDrop)
  ENG_UI_DECL_FORWARDER_FUNC(onCanAcceptDrop)
  ENG_UI_DECL_FORWARDER_FUNC(onDragEnter)
  ENG_UI_DECL_FORWARDER_FUNC(onDragLeave)
  ENG_UI_DECL_FORWARDER_FUNC(onBackgroundClick)
  ENG_UI_DECL_FORWARDER_FUNC(onTextChanged)
  ENG_UI_DECL_FORWARDER_FUNC(onValueChanged)
  ENG_UI_DECL_FORWARDER_FUNC(onChanged)
  ENG_UI_DECL_FORWARDER_FUNC(onColorChanged)
  ENG_UI_DECL_FORWARDER_FUNC(onTextCommitted)
  ENG_UI_DECL_FORWARDER_FUNC(onSearch)
  ENG_UI_DECL_FORWARDER_FUNC(onValueCommitted)
  ENG_UI_DECL_FORWARDER_FUNC(onDragDetected)
  ENG_UI_DECL_FORWARDER_FUNC(onRightClicked)
  ENG_UI_DECL_FORWARDER_FUNC(addChild)
  
  // Special handling for content() to support setContent() (CamelCase)
  // The generic macro generates setcontent() (lowercase) which fails for SCompoundWidget
  template <typename... Args>
  const TDeclarativeBuilder<T> &content(Args &&...args) const {
    if constexpr (requires { widget->content(std::forward<Args>(args)...); })
      widget->content(std::forward<Args>(args)...);
    else if constexpr (requires { widget->setContent(std::forward<Args>(args)...); })
      widget->setContent(std::forward<Args>(args)...);
    return *this;
  }

  ENG_UI_DECL_FORWARDER_FUNC(setContent)
  ENG_UI_DECL_FORWARDER_FUNC(normal)
  ENG_UI_DECL_FORWARDER_FUNC(hovered)
  ENG_UI_DECL_FORWARDER_FUNC(clicked)
  ENG_UI_DECL_FORWARDER_FUNC(title)
  ENG_UI_DECL_FORWARDER_FUNC(font)
  ENG_UI_DECL_FORWARDER_FUNC(fontSize)
  ENG_UI_DECL_FORWARDER_FUNC(cellSize)
  ENG_UI_DECL_FORWARDER_FUNC(orientation)
  ENG_UI_DECL_FORWARDER_FUNC(showScrollbar)
  ENG_UI_DECL_FORWARDER_FUNC(gap)
  ENG_UI_DECL_FORWARDER_FUNC(autoColumns)
  ENG_UI_DECL_FORWARDER_FUNC(tabId)
  ENG_UI_DECL_FORWARDER_FUNC(onClose)
  ENG_UI_DECL_FORWARDER_FUNC(onActivate)
  ENG_UI_DECL_FORWARDER_FUNC(pinned)
  ENG_UI_DECL_FORWARDER_FUNC(majorTab)
  ENG_UI_DECL_FORWARDER_FUNC(tabHeight)
  ENG_UI_DECL_FORWARDER_FUNC(dropShadow)
  ENG_UI_DECL_FORWARDER_FUNC(glass)
  ENG_UI_DECL_FORWARDER_FUNC(h1)
  ENG_UI_DECL_FORWARDER_FUNC(h2)
  ENG_UI_DECL_FORWARDER_FUNC(h3)
  ENG_UI_DECL_FORWARDER_FUNC(h4)
  ENG_UI_DECL_FORWARDER_FUNC(subheading)
  ENG_UI_DECL_FORWARDER_FUNC(ratioSquare)
  ENG_UI_DECL_FORWARDER_FUNC(fit)
  ENG_UI_DECL_FORWARDER_FUNC(center)
  ENG_UI_DECL_FORWARDER_FUNC(autoWrap)
  ENG_UI_DECL_FORWARDER_FUNC(tint)
  ENG_UI_DECL_FORWARDER_FUNC(icon)
  ENG_UI_DECL_FORWARDER_FUNC(addItem)
  ENG_UI_DECL_FORWARDER_FUNC(addMenu)
  ENG_UI_DECL_FORWARDER_FUNC(addSection)
  ENG_UI_DECL_FORWARDER_FUNC(addSeparator)
  ENG_UI_DECL_FORWARDER_FUNC(submenu)
  ENG_UI_DECL_FORWARDER_FUNC(borderThickness)
  ENG_UI_DECL_FORWARDER_FUNC(borderSize)
  ENG_UI_DECL_FORWARDER_FUNC(m) // Margin shorthand
  ENG_UI_DECL_FORWARDER_FUNC(mL)
  ENG_UI_DECL_FORWARDER_FUNC(mT)
  ENG_UI_DECL_FORWARDER_FUNC(mR)
  ENG_UI_DECL_FORWARDER_FUNC(mB)
  ENG_UI_DECL_FORWARDER_FUNC(mH)
  ENG_UI_DECL_FORWARDER_FUNC(mV)
  ENG_UI_DECL_FORWARDER_FUNC(width)
  ENG_UI_DECL_FORWARDER_FUNC(height)
  ENG_UI_DECL_FORWARDER_FUNC(wrapWidth)
  ENG_UI_DECL_FORWARDER_FUNC(ghost)
  ENG_UI_DECL_FORWARDER_FUNC(flex)
  ENG_UI_DECL_FORWARDER_FUNC(value)
  ENG_UI_DECL_FORWARDER_FUNC(min)
  ENG_UI_DECL_FORWARDER_FUNC(max)
  ENG_UI_DECL_FORWARDER_FUNC(range)
  ENG_UI_DECL_FORWARDER_FUNC(step)
  ENG_UI_DECL_FORWARDER_FUNC(precision)
  ENG_UI_DECL_FORWARDER_FUNC(draggable)
  ENG_UI_DECL_FORWARDER_FUNC(dragSensitivity)
  ENG_UI_DECL_FORWARDER_FUNC(checkStyle)
  ENG_UI_DECL_FORWARDER_FUNC(backgroundColor)
  ENG_UI_DECL_FORWARDER_FUNC(minSize)
  ENG_UI_DECL_FORWARDER_FUNC(position)
  ENG_UI_DECL_FORWARDER_FUNC(colorImmediate)
  ENG_UI_DECL_FORWARDER_FUNC(color)
  ENG_UI_DECL_FORWARDER_FUNC(borderColor)
  ENG_UI_DECL_FORWARDER_FUNC(primary)
  ENG_UI_DECL_FORWARDER_FUNC(isChecked)
  ENG_UI_DECL_FORWARDER_FUNC(checked)
  ENG_UI_DECL_FORWARDER_FUNC(checkable)
  ENG_UI_DECL_FORWARDER_FUNC(onCheckChanged)
  ENG_UI_DECL_FORWARDER_FUNC(minValue)
  ENG_UI_DECL_FORWARDER_FUNC(maxValue)
  ENG_UI_DECL_FORWARDER_FUNC(components)
  ENG_UI_DECL_FORWARDER_FUNC(showLinkButtons)
  ENG_UI_DECL_FORWARDER_FUNC(items)
  ENG_UI_DECL_FORWARDER_FUNC(selectedItem)
  ENG_UI_DECL_FORWARDER_FUNC(selectedIndex)
  ENG_UI_DECL_FORWARDER_FUNC(columns)
  ENG_UI_DECL_FORWARDER_FUNC(rows)
  ENG_UI_DECL_FORWARDER_FUNC(stretch)
  ENG_UI_DECL_FORWARDER_FUNC(thickness)
  ENG_UI_DECL_FORWARDER_FUNC(curve)
  ENG_UI_DECL_FORWARDER_FUNC(gradient)
  ENG_UI_DECL_FORWARDER_FUNC(showGrid)
  ENG_UI_DECL_FORWARDER_FUNC(showScrubber)
  ENG_UI_DECL_FORWARDER_FUNC(scrubberTime)
  ENG_UI_DECL_FORWARDER_FUNC(timeRange)
  ENG_UI_DECL_FORWARDER_FUNC(valueRange)
  ENG_UI_DECL_FORWARDER_FUNC(allowAddDelete)
  ENG_UI_DECL_FORWARDER_FUNC(onCurveChanged)
  ENG_UI_DECL_FORWARDER_FUNC(onKeySelected)
  ENG_UI_DECL_FORWARDER_FUNC(onScrubberMoved)
  ENG_UI_DECL_FORWARDER_FUNC(onGradientChanged)
  ENG_UI_DECL_FORWARDER_FUNC(onStopSelected)
  ENG_UI_DECL_FORWARDER_FUNC(onColorPickerRequested)
  ENG_UI_DECL_FORWARDER_FUNC(allowedType)
  ENG_UI_DECL_FORWARDER_FUNC(asset)
  ENG_UI_DECL_FORWARDER_FUNC(slotName)
  ENG_UI_DECL_FORWARDER_FUNC(editor)
  ENG_UI_DECL_FORWARDER_FUNC(onAssetChanged)

  // --- Explicit Value Overloads (Avoid deduction issues with initializer lists) ---
  const TDeclarativeBuilder<T>& value(float v) const {
    if constexpr (requires { widget->value(v); }) widget->value(v);
    else if constexpr (requires { widget->setValue(v); }) widget->setValue(v);
    return *this;
  }
  const TDeclarativeBuilder<T>& value(int v) const {
    if constexpr (requires { widget->value(v); }) widget->value(v);
    else if constexpr (requires { widget->setValue(v); }) widget->setValue(v);
    return *this;
  }
  const TDeclarativeBuilder<T>& value(bool v) const {
    if constexpr (requires { widget->value(v); }) widget->value(v);
    else if constexpr (requires { widget->setValue(v); }) widget->setValue(v);
    return *this;
  }
  const TDeclarativeBuilder<T>& value(const std::string& v) const {
    if constexpr (requires { widget->value(v); }) widget->value(v);
    else if constexpr (requires { widget->setValue(v); }) widget->setValue(v);
    return *this;
  }
  const TDeclarativeBuilder<T>& value(const std::vector<float>& v) const {
    if constexpr (requires { widget->value(v); }) widget->value(v);
    else if constexpr (requires { widget->setValue(v); }) widget->setValue(v);
    return *this;
  }
  const TDeclarativeBuilder<T>& value(std::initializer_list<float> list) const {
    return value(std::vector<float>(list));
  }

  // Explicit overload for glm::vec4 to handle initializer lists {r,g,b,a}
  const TDeclarativeBuilder<T>& color(const glm::vec4& c) const {
    if constexpr (requires { widget->color(c); })
      widget->color(c);
    else if constexpr (requires { widget->setColor(c); })
      widget->setColor(c);
    return *this;
  }

  // --- Semantic Helpers ---
  const TDeclarativeBuilder<T> &white() const { return color(glm::vec4(1, 1, 1, 1)); }
  const TDeclarativeBuilder<T> &bold(bool b = true) const {
    if constexpr (requires { widget->bold(); })
      if (b)
        widget->bold();
    return *this;
  }
  const TDeclarativeBuilder<T> &italic() const {
    if constexpr (requires { widget->italic(); })
      widget->italic();
    return *this;
  }
  const TDeclarativeBuilder<T> &uppercase() const {
    if constexpr (requires { widget->uppercase(); })
      widget->uppercase();
    return *this;
  }

#undef ENG_UI_DECL_FORWARDER_ATTR
#undef ENG_UI_DECL_FORWARDER_FUNC

  template <typename... Args>
  auto addSlot(Args &&...args)
      -> decltype(widget->addSlot(std::forward<Args>(args)...)) {
    return widget->addSlot(std::forward<Args>(args)...);
  }

  // Handle builder in addSlot to avoid ambiguity with generic template
  template <typename ChildT>
  auto addSlot(const TDeclarativeBuilder<ChildT> &builder)
      -> decltype(widget->addSlot(builder.widget)) {
    return widget->addSlot(builder.widget);
  }

  TAnimationBuilder<T> AnimateHover() const {
    return TAnimationBuilder<T>(*this);
  }

  FWidgetStateBuilder<T> State(const std::string& stateName) {
      return FWidgetStateBuilder<T>(*this, stateName);
  }

  const TDeclarativeBuilder<T>& SpringDamping(float damping) const {
      widget->configureSpring(damping, widget->getSpringStiffness());
      return *this;
  }

  const TDeclarativeBuilder<T>& SpringStiffness(float stiffness) const {
      widget->configureSpring(widget->getSpringDamping(), stiffness);
      return *this;
  }

  template <typename Dummy = T>
  requires std::is_same_v<Dummy, SMenuBar>
  const TDeclarativeBuilder<T>& Menu(const std::string& title, Ref<SMenu> menu) const {
      widget->addMenu(title, menu);
      return *this;
  }

  template <typename Dummy = T>
  requires std::is_same_v<Dummy, SMenuBar>
  const TDeclarativeBuilder<T>& Menu(const std::string& title, std::function<void(FMenuBuilder&)> menuSetup) const {
      auto menu = CreateRef<SMenu>();
      FMenuBuilder builder(menu);
      menuSetup(builder);
      widget->addMenu(title, menu);
      return *this;
  }
};

template <typename Container, typename Func>
auto forEach(Container &&container, Func &&func) {
  std::vector<Ref<SWidget>> result;
  for (auto &item : container) {
    auto res = func(item);
    if constexpr (requires { res.widget; }) {
      result.push_back(res.widget);
    } else {
      result.push_back(res);
    }
  }
  return result;
}

} // namespace Engivix::UI

#include "PanelAliases.h"
    
