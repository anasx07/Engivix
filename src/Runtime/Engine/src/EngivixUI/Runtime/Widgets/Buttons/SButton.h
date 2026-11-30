#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include "EngivixUI/Runtime/Theming/Theme.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include "Animation/Animation.h"
#include <functional>
#include <string>
#include <cmath>
#include "EngivixUI/Runtime/Core/Utilities/UILogger.h"
#include "EngivixUI/Runtime/Input/InputRouter.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Core/Declarative/DeclarativeStyles.h"

namespace Engivix::UI {

class ENG_UI_CORE_API SButton : public SCompoundWidget {
public:
    SButton() {
        m_hAlign = HAlign::Center;
        m_vAlign = VAlign::Center;
        m_colorAnim.setCurrent(m_style.Normal.TintColor);
        m_borderColorAnim.setCurrent(m_style.Border.TintColor);
        setFocusable(true);
        setCursor(ECursorType::Hand);
        padding(m_style.ContentPadding);
    }

    using FOnClicked = std::function<void()>; // Switch to std::function to allow multiple listeners/copying easily if needed, or stick to move_only for performance
    using FOnClickedWithSelf = std::function<void(Ref<SButton>)>;
    using FOnHovered = std::function<void()>;
    using FOnUnhovered = std::function<void()>;
    using FOnDragDetected = std::function<std::shared_ptr<FDragDropOperation>(const FDragDropEvent&)>;
    using FOnRightClicked = std::function<void()>;

    SLATE_BEGIN_ARGS(SButton)
        : _Text("")
        , _ColorAndOpacity(glm::vec4(1.0f))
    {}
        SLATE_ATTRIBUTE(std::string, Text)
        SLATE_ATTRIBUTE(glm::vec4, ColorAndOpacity)
        SLATE_EVENT(FOnClicked, OnClicked)
    SLATE_END_ARGS()

    void Construct(const FArguments& InArgs) {
        if (InArgs._Text.IsSet()) Text(InArgs._Text);
        if (InArgs._ColorAndOpacity.IsSet()) ColorAndOpacity(InArgs._ColorAndOpacity);
        if (InArgs._OnClicked) onClicked(InArgs._OnClicked);
    }

    SButton& Text(const TAttribute<std::string>& t) { return text(t); }
    SButton& Label(const TAttribute<std::string>& t) { return text(t); }
    SButton& ColorAndOpacity(const TAttribute<glm::vec4>& c) { return color(c); }
    SButton& OnClicked(FOnClicked handler) { return onClicked(std::move(handler)); }
    SButton& OnClicked(FOnClickedWithSelf handler) { return onClickedWithSelf(std::move(handler)); }
    template<typename UserClass>
    SButton& OnClicked(UserClass* InUserObject, void (UserClass::*InFunc)()) {
        m_onClickedHandlers.clear();
        m_onClickedHandlers.push_back([InUserObject, InFunc]() {
            if (InUserObject) (InUserObject->*InFunc)();
        });
        return *this;
    }

    // Event handlers - unified fluent API
    SButton& onClicked(FOnClicked handler) { m_onClickedHandlers.clear(); m_onClickedHandlers.push_back(std::move(handler)); return *this; }
    SButton& onClickedWithSelf(FOnClickedWithSelf handler) {
        m_onClickedHandlers.clear();
        WeakRef<SWidget> weakSelf = weak_from_this();
        m_onClickedHandlers.push_back([weakSelf, h = std::move(handler)]() {
            if (auto strong = dynamic_pointer_cast<SButton>(weakSelf.lock())) {
                h(strong);
            }
        });
        return *this;
    }
    SButton& onClicked(FOnClickedWithSelf handler) {
        return onClickedWithSelf(std::move(handler));
    }
    template<typename UserClass>
    SButton& onClicked(UserClass* InUserObject, void (UserClass::*InFunc)()) {
        return OnClicked(InUserObject, InFunc);
    }
    SButton& addOnClicked(FOnClicked handler) { m_onClickedHandlers.push_back(std::move(handler)); return *this; }
    SButton& onHovered(FOnHovered handler) { m_onHovered = std::move(handler); return *this; }
    SButton& onUnhovered(FOnUnhovered handler) { m_onUnhovered = std::move(handler); return *this; }
    SButton& onDragDetected(FOnDragDetected handler) { m_onDragDetected = std::move(handler); return *this; }
    SButton& onRightClicked(FOnRightClicked handler) { m_onRightClicked = std::move(handler); return *this; }

    // Note: void setOnClicked() removed for fluent API consistency. Use onClicked() instead.

    // --- Safe Binding Helpers (Prevent Circular References) ---

    // Bind a callback with a weak reference to a context object.
    // Usage: btn->onClicked(this_shared, [](auto self){ self->method(); });
    template <typename T>
    SButton& onClicked(std::shared_ptr<T> context, std::function<void(std::shared_ptr<T>)> handler) {
        std::weak_ptr<T> weakContext = context;
        m_onClickedHandlers.clear();
        m_onClickedHandlers.push_back([weakContext, handler]() {
            if (auto strong = weakContext.lock()) {
                handler(strong);
            }
        });
        return *this;
    }
    
    // Bind a member function with a weak reference.
    // Usage: btn->onClicked(this_shared, &MyClass::OnClicked);
    template <typename T>
    SButton& onClicked(std::shared_ptr<T> context, void (T::*method)()) {
        std::weak_ptr<T> weakContext = context;
        m_onClickedHandlers.clear();
        m_onClickedHandlers.push_back([weakContext, method]() {
            if (auto strong = weakContext.lock()) {
                (strong.get()->*method)();
            }
        });
        return *this;
    }

    // Declarative content
    SButton& operator[](Ref<SWidget> content) {
        setContent(content);
        return *this;
    }

    // Convenience for setting text content (Reactive)
    SButton& text(const TAttribute<std::string>& t) {
        auto lbl = CreateRef<SLabel>(t);
        lbl->text(t); // Pass attribute to label
        setContent(lbl);
        if (m_slot.Padding.Left <= 4.0f && m_slot.Padding.Right <= 4.0f) {
            padding(10.0f, 4.0f);
        }
        return *this;
    }

    // Unify API
    SButton& label(const std::string& t) { return text(t); }

    // Use Context API to provide font to all descendants (Labels, TextBlocks, etc.)
    SButton& font(std::shared_ptr<IFontRenderer> fr) {
        provideContext(FontContext{ std::move(fr) });
        return *this;
    }

    SButton& color(const TAttribute<glm::vec4>& c) {
        m_colorAttr = c;
        glm::vec4 val = m_colorAttr.Get();
        m_style.Normal.TintColor = val;
        m_style.Hovered.TintColor = glm::min(
            glm::vec4(1.0f),
            glm::vec4(val.r * 1.18f + 0.05f, val.g * 1.18f + 0.05f, val.b * 1.18f + 0.05f, std::min(1.0f, val.a + 0.04f))
        );
        m_style.Pressed.TintColor = glm::vec4(val.r * 0.82f, val.g * 0.82f, val.b * 0.82f, val.a);
        m_style.BorderHovered.TintColor = glm::vec4(0.45f, 0.86f, 1.0f, 1.0f);
        m_colorAnim.setCurrent(val);
        m_colorAnim.setTarget(val);
        return *this;
    }

    SButton& color(const glm::vec4& c) { return color(TAttribute<glm::vec4>(c)); }

    SButton& hoverColor(const glm::vec4& c) {
        m_style.Hovered.TintColor = c;
        return *this;
    }

    SButton& pressColor(const glm::vec4& c) {
        m_style.Pressed.TintColor = c;
        return *this;
    }

    SButton& hoverScale(const glm::vec2& s) {
        m_style.HoveredScale = s;
        return *this;
    }

    SButton& pressScale(const glm::vec2& s) {
        m_style.PressedScale = s;
        return *this;
    }

    glm::vec2 getAnimatedScale() const { return m_scaleAnim.current(); }
    glm::vec4 getAnimatedColor() const { return m_colorAnim.current(); }

    // --- Semantic Shortcuts ---

    SButton& primary() {
        m_style.Normal.TintColor = glm::vec4(0.14f, 0.44f, 0.82f, 1.0f);
        m_style.Hovered.TintColor = glm::vec4(0.20f, 0.52f, 0.94f, 1.0f);
        m_style.Pressed.TintColor = glm::vec4(0.10f, 0.38f, 0.72f, 1.0f);
        m_style.Border.TintColor = glm::vec4(0.35f, 0.65f, 1.0f, 0.5f);
        m_style.BorderHovered.TintColor = glm::vec4(0.45f, 0.75f, 1.0f, 0.8f);
        m_style.BorderPressed.TintColor = glm::vec4(0.25f, 0.50f, 0.85f, 0.4f);
        m_style.BorderWidth = 1.0f;
        m_style.Normal.Corners.uniform(5.0f);
        m_style.CornerConfig.uniform(5.0f);
        m_colorAnim.setCurrent(m_style.Normal.TintColor);
        m_colorAnim.setTarget(m_style.Normal.TintColor);
        m_borderColorAnim.setCurrent(m_style.Border.TintColor);
        m_borderColorAnim.setTarget(m_style.Border.TintColor);
        return *this;
    }

    SButton& secondary() {
        m_style.Normal.TintColor = glm::vec4(0.20f, 0.20f, 0.24f, 1.0f);
        m_style.Hovered.TintColor = glm::vec4(0.27f, 0.27f, 0.32f, 1.0f);
        m_style.Pressed.TintColor = glm::vec4(0.15f, 0.15f, 0.18f, 1.0f);
        m_style.Border.TintColor = glm::vec4(0.32f, 0.32f, 0.38f, 0.7f);
        m_style.BorderHovered.TintColor = glm::vec4(0.42f, 0.42f, 0.48f, 0.9f);
        m_style.BorderPressed.TintColor = glm::vec4(0.25f, 0.25f, 0.30f, 0.6f);
        m_style.BorderWidth = 1.0f;
        m_style.Normal.Corners.uniform(5.0f);
        m_style.CornerConfig.uniform(5.0f);
        m_colorAnim.setCurrent(m_style.Normal.TintColor);
        m_colorAnim.setTarget(m_style.Normal.TintColor);
        m_borderColorAnim.setCurrent(m_style.Border.TintColor);
        m_borderColorAnim.setTarget(m_style.Border.TintColor);
        return *this;
    }

    SButton& textColor(const glm::vec4& c) {
        if (auto lbl = dynamic_pointer_cast<SLabel>(getContentWidget())) {
            lbl->colorImmediate(c);
        } else if (auto txt = dynamic_pointer_cast<STextBlock>(getContentWidget())) {
            txt->color(c);
        }
        return *this;
    }

    SButton& danger() {
        m_style.Normal.TintColor = GlobalTheme::Error();
        m_style.Hovered.TintColor = GlobalTheme::Error() * 1.1f;
        m_style.Pressed.TintColor = GlobalTheme::Error() * 0.9f;
        m_style.Normal.Corners.uniform(Radius::Rounded);
        m_style.CornerConfig.uniform(Radius::Rounded);
        return *this;
    }

    SButton& ghost() {
        m_style.Normal.TintColor = {0, 0, 0, 0};
        m_style.Hovered.TintColor = {1, 1, 1, 0.15f};
        m_style.Pressed.TintColor = {1, 1, 1, 0.25f};
        m_style.Border.TintColor = GlobalTheme::OnSurface() * 0.7f;
        m_style.BorderWidth = 1.0f;
        m_style.Normal.Corners.uniform(Radius::Rounded);
        m_style.CornerConfig.uniform(Radius::Rounded);
        return *this;
    }

    SButton& glass() {
        m_style.Normal.TintColor = {1, 1, 1, 0.08f};
        m_style.Hovered.TintColor = {1, 1, 1, 0.15f};
        m_style.Pressed.TintColor = {1, 1, 1, 0.05f};
        m_style.Border.TintColor = {1, 1, 1, 0.25f};
        m_style.BorderWidth = 1.0f;
        m_style.Normal.Corners.uniform(5.0f);
        m_style.CornerConfig.uniform(5.0f);
        m_style.EnableRipple = true;
        m_style.RippleColor = {1, 1, 1, 0.2f};
        return *this;
    }

    SButton& pill() {
        m_style.CornerConfig.uniform(Radius::Pill);
        return *this;
    }

    SButton& bold() {
        if (auto lbl = dynamic_pointer_cast<SLabel>(getContentWidget())) {
            lbl->bold();
        } else if (auto txt = dynamic_pointer_cast<STextBlock>(getContentWidget())) {
            txt->bold();
        }
        return *this;
    }

    SButton& fontSize(float size) {
        if (auto txt = dynamic_pointer_cast<STextBlock>(getContentWidget())) {
            txt->fontSize(size);
        }
        return *this;
    }

    SButton& rounded() {
        m_style.CornerConfig.uniform(Radius::Rounded);
        return *this;
    }

    SButton& cornerRadius(float r) {
        m_style.CornerConfig.uniform(r);
        return *this;
    }

    SButton& hAlign(HAlign align) { m_hAlign = align; invalidateLayout(); return *this; }
    SButton& vAlign(VAlign align) { m_vAlign = align; invalidateLayout(); return *this; }
    SButton& hLeft() { return hAlign(HAlign::Left); }
    SButton& hCenter() { return hAlign(HAlign::Center); }
    SButton& hRight() { return hAlign(HAlign::Right); }
    SButton& hFill() { return hAlign(HAlign::Fill); }
    SButton& vTop() { return vAlign(VAlign::Top); }
    SButton& vCenter() { return vAlign(VAlign::Center); }
    SButton& vBottom() { return vAlign(VAlign::Bottom); }
    SButton& vFill() { return vAlign(VAlign::Fill); }

    // --- Padding & Spacing ---
    SButton& padding(const FMargin& m) {
        m_style.NormalPadding = m;
        m_style.ContentPadding = m;
        SCompoundWidget::padding(m);
        return *this;
    }
    SButton& padding(float uniform) { return padding(FMargin(uniform)); }
    SButton& padding(float h, float v) { return padding(FMargin(h, v)); }
    SButton& padding(float l, float t, float r, float b) { return padding(FMargin(l, t, r, b)); }

    // Shorthands
    SButton& p(const FMargin& m) { return padding(m); }
    SButton& p(float val) { return padding(val); }
    SButton& p(float h, float v) { return padding(h, v); }
    SButton& p(float l, float t, float r, float b) { return padding(l, t, r, b); }

    SButton& dropShadow(const glm::vec4& color = {0, 0, 0, 0.5f}, float blur = 15.0f, const glm::vec2& offset = {0, 6}) {
        SWidget::shadow(color, blur, offset);
        
        m_style.NormalShadow = blur;
        m_style.HoveredShadow = blur * 1.5f; // Slight lift on hover
        m_style.PressedShadow = blur * 0.8f;
        
        // Initialize anims if already ticking
        m_shadowAnim.setCurrent(blur);
        m_shadowAnim.setTarget(blur);
        
        return *this;
    }

    SButton& dropShadow(EShadowDirection direction, float distance = 6.0f, const glm::vec4& color = {0, 0, 0, 0.5f}, float blur = 15.0f) {
        return (SButton&)SWidget::dropShadow(direction, distance, color, blur);
    }

    SButton& dropShadow(const Engivix::UI::Shadow::Config& config) {
        return dropShadow(config.m_Color, config.m_Blur, config.m_Offset);
    }

    SButton& shadow(const glm::vec4& color, float blur, const glm::vec2& offset = {0,0}) {
        return dropShadow(color, blur, offset);
    }

    // --- Declarative Styling (Fluent API) ---
    template <typename... Args>
    SButton& hovered(Args&&... args) {
        (applyStyle(m_style.Hovered, m_style.HoveredScale, m_style.HoveredShadow, m_style.HoveredPadding, std::forward<Args>(args)), ...);
        return *this;
    }

    template <typename... Args>
    SButton& clicked(Args&&... args) {
        (applyStyle(m_style.Pressed, m_style.PressedScale, m_style.PressedShadow, m_style.PressedPadding, std::forward<Args>(args)), ...);
        return *this;
    }

    template <typename... Args>
    SButton& normal(Args&&... args) {
        (applyStyle(m_style.Normal, m_style.NormalScale, m_style.NormalShadow, m_style.NormalPadding, std::forward<Args>(args)), ...);
        m_style.ContentPadding = m_style.NormalPadding; // Sync base padding
        return *this;
    }

    // Uppercase aliases for backward compatibility if needed
    template <typename... Args> SButton& Hovered(Args&&... args) { return hovered(std::forward<Args>(args)...); }
    template <typename... Args> SButton& Clicked(Args&&... args) { return clicked(std::forward<Args>(args)...); }

    void invokeOnClicked();
    void click() { invokeOnClicked(); }
    
    // Style Access
    const FButtonStyle& getStyle() const { return m_style; }
    

    
    // State Access
    bool isPressed() const { return SWidget::isPressed(); }
    bool isHovered() const { return SWidget::isHovered(); }
    // isEnabled inherited from SWidget
    


    // --- Focus Interface ---
    // isFocusable handled by base class using m_isFocusable && m_enabled
    
    virtual void onFocusGained() override {
        SCompoundWidget::onFocusGained();
        updateColorState();
    }
    
    virtual void onFocusLost(Ref<SWidget> newFocus = nullptr) override;

    virtual bool onSubmit() override {
        if (!m_enabled.Get()) return false;
        invokeOnClicked();
        return true;
    }

    virtual bool needsTick() const override;
    
    virtual void onTick(float deltaTime) override;

    // --- Keyboard Input ---
    virtual FReply onKeyDown(const Geometry& myGeometry, const FKeyEvent& event) override;

    virtual FReply onKeyUp(const Geometry& myGeometry, const FKeyEvent& event) override;
    
    // --- Interaction ---
    virtual std::shared_ptr<FDragDropOperation> onDragDetected(const FDragDropEvent& event) override;

    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& event) override;
    
    virtual FReply onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& event) override;
    
    virtual void onMouseEnter(const Geometry& myGeometry, const FMouseEvent& event) override;
    
    virtual void onMouseLeave(const FMouseEvent& event) override;

    // --- Hit Testing ---
    virtual bool containsPoint(const glm::vec2& point) const override;

    virtual Ref<SWidget> hitTestChildren(const glm::vec2& point) override;

    // --- Layout ---
    virtual glm::vec2 computeContentSize() const override;


    virtual void onArrangeChildren(const Geometry& allottedGeometry) override;

    // --- Painting ---
    virtual void onPaint(const PaintContext& context) const override;

    // Add content(shared_ptr) setter - unified fluent API
    SButton& content(Ref<SWidget> content) { 
        setContent(content); 
        return *this; 
    }

    // Style setter - unified fluent API (no more pointer overload)
    SButton& style(const FButtonStyle& s) {
        m_style = s;
        padding(m_style.ContentPadding);
        updateColorState();
        invalidateCache();
        return *this;
    }
    
    // Fluent enabled setter (setEnabled() removed for API consistency)
    SButton& enabled(bool e) { 
        if (isEnabled() != e) {
            m_enabled = e; 
            updateColorState();
        }
        return *this;
    }

private:
   void updateColorState();

private:
    // Helper to unpack Set:: properties
    void applyStyle(FBrush& brush, glm::vec2& scale, float& shadow, FMargin& padding, const Set::Color& c) { brush.TintColor = c.Value; }
    void applyStyle(FBrush& brush, glm::vec2& scale, float& shadow, FMargin& padding, const glm::vec4& c) { brush.TintColor = c; }
    void applyStyle(FBrush& brush, glm::vec2& scale, float& shadow, FMargin& padding, const Set::Scale& s) { scale = s.Value; }
    
    // Simplification: Shadow struct maps to float blur or full struct? 
    // For now, mapping Set::Shadow to (float blur). If Set::Shadow has color, we might need to expand FButtonStyle support later.
    void applyStyle(FBrush& brush, glm::vec2& scale, float& shadow, FMargin& padding, const Set::Shadow& s) { shadow = s.Blur; }
    
    void applyStyle(FBrush& brush, glm::vec2& scale, float& shadow, FMargin& padding, const Set::Padding& p) { 
        padding = p.Value; 
        m_style.IsPaddingAnimated = true; // Flag to enable padding animation logic
    }

    // No-op for other types (safety)
    template<typename T>
    void applyStyle(FBrush& brush, glm::vec2& scale, float& shadow, FMargin& padding, const T& t) {}

protected:
    FButtonStyle m_style; 
    std::vector<FOnClicked> m_onClickedHandlers;
    FOnHovered m_onHovered;
    FOnUnhovered m_onUnhovered;
    FOnDragDetected m_onDragDetected;
    FOnRightClicked m_onRightClicked;
    
    // m_inputState.isHovered/isPressed/isFocused inherited from SWidget
    // m_enabled inherited from SWidget
    
    // Animation state
    FAnimatedColor m_colorAnim;
    FAnimatedColor m_borderColorAnim;
    TAttribute<glm::vec4> m_colorAttr;
    
    // New Animations
    FAnimatedVector2 m_scaleAnim;
    FAnimatedFloat  m_shadowAnim;
    
    // Start with Vector4 for padding (L, T, R, B)
    FAnimatedVector4 m_paddingVecAnim; 
    
    FRippleEffect m_ripple;
    bool m_initialized = false;
};

} // namespace Engivix::UI






