#pragma once

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Core/Styles/CornerShape.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include "EngivixUI/Runtime/Renderer/FSlateWindowElementList.h"
#include <cmath>


namespace Engivix::UI {

class SBorder : public SCompoundWidget {
public:
  SLATE_BEGIN_ARGS(SBorder)
    : _Padding(FMargin(0.0f))
    , _ColorAndOpacity(glm::vec4(0.0f))
    , _BorderColor(glm::vec4(0.3f, 0.3f, 0.35f, 1.0f))
    , _BorderThickness(0.0f)
    , _CornerRadius(0.0f)
  {}
    SLATE_ARGUMENT(FMargin, Padding)
    SLATE_ATTRIBUTE(glm::vec4, ColorAndOpacity)
    SLATE_ATTRIBUTE(glm::vec4, BorderColor)
    SLATE_ARGUMENT(float, BorderThickness)
    SLATE_ARGUMENT(float, CornerRadius)
  SLATE_END_ARGS()

  void Construct(const FArguments& InArgs) {
    setPadding(InArgs._Padding);
    if (InArgs._ColorAndOpacity.IsSet()) ColorAndOpacity(InArgs._ColorAndOpacity);
    if (InArgs._BorderColor.IsSet()) BorderColor(InArgs._BorderColor);
    borderThickness(InArgs._BorderThickness);
    cornerRadius(InArgs._CornerRadius);
  }

  virtual void syncYogaStyle() override {
    if (!m_yogaNode) return;
    SCompoundWidget::syncYogaStyle();
  }

  SBorder &ColorAndOpacity(const TAttribute<glm::vec4> &c) { return color(c); }
  SBorder &ColorAndOpacity(const glm::vec4 &c) { return color(c); }
  SBorder &BorderColor(const TAttribute<glm::vec4> &c) { return borderColor(c); }
  SBorder &BorderColor(const glm::vec4 &c) { return borderColor(c); }

  SBorder &p(const FMargin &m) { return padding(m); }
  SBorder &p(float val) { return padding(val); }
  SBorder &p(float h, float v) { return padding(h, v); }
  SBorder &p(float l, float t, float r, float b) { return padding(l, t, r, b); }

  SBorder &setPadding(const FMargin &p) { return padding(p); }
  SBorder &setPadding(float p) { return padding(p); }

  SBorder &brush(const FBrush *brush) {
    if (brush)
      m_brush = brush;
    return *this;
  }

  SBorder &color(const TAttribute<glm::vec4> &color) {
    m_colorAttr = color;
    m_localBrush = FBrush::Color(m_colorAttr.Get());
    m_brush = &m_localBrush;
    return *this;
  }

  // Overload for initializer lists {r,g,b,a}
  SBorder &color(const glm::vec4 &c) { return color(TAttribute<glm::vec4>(c)); }
  SBorder &color(float r, float g, float b, float a = 1.0f) {
    return color(glm::vec4(r, g, b, a));
  }

  SBorder &backgroundColor(const glm::vec4 &color) {
    return this->color(color);
  }
  SBorder &backgroundColor(float r, float g, float b, float a = 1.0f) {
    return color(r, g, b, a);
  }

  SBorder &cornerRadius(float radius) {
    m_cornerRadius = radius;
    m_cornerConfig.uniform(m_cornerRadius);
    return *this;
  }

  SBorder &rounded() { return cornerRadius(Radius::Rounded); }
  SBorder &pill() { return cornerRadius(Radius::Pill); }

  SBorder &cornerShape(CornerShape shape) {
    m_cornerConfig.uniform(shape, m_cornerRadius);
    return *this;
  }

  SBorder &cornerSpec(const CornerSpec &spec) {
    m_cornerConfig = spec;
    // Keep m_cornerRadius in sync (approx for simple getters)
    m_cornerRadius = spec.topLeft.radius; // Simplify
    return *this;
  }

  SBorder &borderColor(const TAttribute<glm::vec4> &color) {
    m_borderColorAttr = color;
    m_hasBorder = true;
    return *this;
  }
  SBorder &borderColor(const glm::vec4 &c) {
    return borderColor(TAttribute<glm::vec4>(c));
  }
  SBorder &borderColor(float r, float g, float b, float a = 1.0f) {
    return borderColor(glm::vec4(r, g, b, a));
  }
  SBorder &borderThickness(float thickness) {
    m_borderThickness = thickness;
    return *this;
  }
  SBorder &borderSize(float thickness) { return borderThickness(thickness); }

  SBorder &operator[](Ref<SWidget> content) {
    setContent(content);
    return *this;
  }

  SBorder &onDrop(FOnDrop h) { SWidget::onDrop(std::move(h)); return *this; }
  SBorder &onDragEnter(FOnDragEnter h) { SWidget::onDragEnter(std::move(h)); return *this; }
  SBorder &onDragLeave(FOnDragLeave h) { SWidget::onDragLeave(std::move(h)); return *this; }
  SBorder &onCanAcceptDrop(FCanAcceptDrop h) { SWidget::onCanAcceptDrop(std::move(h)); return *this; }

  // --- Semantic Shortcuts ---

  // Glass/Frosted effects
  SBorder &blur(float strength = 20.0f,
                const glm::vec4 &tint = {1, 1, 1, 0.1f}) {
    FBlurFill blur;
    blur.strength = strength;
    blur.color = tint;
    m_localFill = blur;
    m_useLocalFill = true;
    return *this;
  }

  SBorder &glass() {
    m_glassMode = true;
    m_hasBorder = true;
    m_borderColorAttr = glm::vec4{1, 1, 1, 0.25f};
    m_borderThickness = 1.2f;
    return cornerRadius(12.0f);
  }

  SBorder &ambientShadow() {
    return (SBorder &)seedShadow({0, 0, 0, 0.25f}, 30.0f, {0, 0});
  }

  SBorder &primary() {
    return color(0.0f, 0.47f, 0.83f, 1.0f); // #0078D4
  }

  // Seed shadow helper if needed
  SBorder &seedShadow(const glm::vec4 &color, float blur,
                      const glm::vec2 &offset) {
    // Implementation or just return *this for now to satisfy calls
    return *this;
  }

  // Gradients
  SBorder &gradient(const glm::vec4 &colorA, const glm::vec4 &colorB,
                    bool vertical = true) {
    FLinearGradient grad;
    grad.start = {0, 0};
    grad.end = vertical ? glm::vec2{0, 1} : glm::vec2{1, 0};
    grad.stops = {{0.0f, colorA}, {1.0f, colorB}};
    m_localFill = grad;
    m_useLocalFill = true;
    return *this;
  }

  virtual glm::vec2 computeContentSize() const override {
    return SCompoundWidget::computeContentSize();
  }

  virtual void onArrangeChildren(const Geometry &allottedGeometry) override {
    m_geometry = allottedGeometry; // Use base member
    m_AllottedGeometry =
        allottedGeometry; // Keep legacy cache for paint if needed

    if (!m_content || !m_content->isVisible())
      return;

    if (isArrangingFromYoga())
      return;

    FMargin padding = getPadding();

    // Shrink the geometry by padding before passing to arrangeChild
    // Apply padding to allotted geometry to get the content area
    Geometry paddedGeo = allottedGeometry;
    float scale = allottedGeometry.scale();
    FMargin scaledPadding = padding * scale;

    paddedGeo.render.absolutePosition +=
        glm::vec2(scaledPadding.Left, scaledPadding.Top);
    paddedGeo.render.size -=
        glm::vec2(scaledPadding.horizontal(), scaledPadding.vertical());
    paddedGeo.render.size = glm::max(paddedGeo.render.size, glm::vec2(0.0f));

    // Temporarily override m_geometry so arrangeChild uses the padded area as
    // its "available space", and zero the slot padding to prevent double-subtraction
    // since we already applied padding to the geometry above.
    Geometry oldGeo = m_geometry;
    FMargin oldPadding = m_slot.Padding;
    m_geometry = paddedGeo;
    m_slot.Padding = FMargin(0);
    arrangeChild(m_content);
    m_slot.Padding = oldPadding;
    m_geometry = oldGeo;
  }

  virtual bool needsTick() const override {
    return m_colorAttr.IsBound() || m_borderColorAttr.IsBound() ||
           SCompoundWidget::needsTick();
  }

  virtual void onTick(float deltaTime) override {
    SCompoundWidget::onTick(deltaTime);
    if (m_colorAttr.CheckAndResetDirty() || m_borderColorAttr.CheckAndResetDirty()) {
      invalidate(EInvalidateReason::Paint);
    }
  }

  virtual void onPaint(const PaintContext &context) const override {
    const auto &cs = getComputedStyle();

    // Use (x, y, width, height) format for rect
    glm::vec4 rect = {
        m_AllottedGeometry.absolutePosition().x,
        m_AllottedGeometry.absolutePosition().y,
        m_AllottedGeometry.size().x, // width
        m_AllottedGeometry.size().y  // height
    };

    float opacity =
        cs.tryGetAs<float>(StylePropertyIds::Opacity).value_or(1.0f);

    CornerSpec corners = m_cornerConfig;
    if (auto spec =
            cs.tryGetAs<CornerSpec>(StylePropertyIds::Border_CornerSpec)) {
      corners = *spec;
    } else if (auto radius =
                   cs.tryGetAs<float>(StylePropertyIds::Border_Radius)) {
      corners.uniform(*radius);
    }

    // Draw Background
    glm::vec4 bgColor = {0, 0, 0, 0};
    bool hasBg = false;

    if (m_glassMode) {
      float radius = corners.isSharp() ? 0.0f : corners.topLeft.radius;
      // 1. Frosted Blur Layer (White tint)
      context.renderer.drawBlurredRect(rect, {1, 1, 1, 0.12f}, 0.6f, radius);
      // 2. Sheen Gradient Layer (Top to Bottom)
      context.renderer.drawGradientRect(rect, {1, 1, 1, 0.15f},
                                        {1, 1, 1, 0.02f},
                                        IUIRenderer::EGradientType::Vertical,
                                        glm::vec4(radius));
      hasBg = true;
    }

    if (m_useLocalFill) {
      if (const auto *brush = std::get_if<FBrush>(&m_localFill)) {
        bgColor = brush->TintColor;
        bgColor.a *= opacity;
        hasBg = brush->Type != EBrushType::None;
        if (!brush->Corners.isSharp())
          corners = brush->Corners;
      } else if (const auto *blur = std::get_if<FBlurFill>(&m_localFill)) {
        glm::vec4 c = blur->color;
        c.a *= opacity;
        context.renderer.drawBlurredRect(rect, c, blur->strength,
                                         corners.topLeft.radius);
        hasBg = true;
      } else if (const auto *grad =
                     std::get_if<FLinearGradient>(&m_localFill)) {
        if (!grad->stops.empty()) {
          glm::vec4 a = grad->stops.front().color;
          glm::vec4 b = grad->stops.back().color;
          a.a *= opacity;
          b.a *= opacity;
          IUIRenderer::EGradientType gt =
              (std::abs(grad->end.x - grad->start.x) <
               std::abs(grad->end.y - grad->start.y))
                  ? IUIRenderer::EGradientType::Vertical
                  : IUIRenderer::EGradientType::Horizontal;
          glm::vec4 cRadii(corners.topLeft.radius, corners.topRight.radius,
                           corners.bottomRight.radius, corners.bottomLeft.radius);
          context.renderer.drawGradientRect(rect, a, b, gt, cRadii);
          hasBg = true;
        }
      }
    }

    if (!hasBg) {
      if (auto fill =
              cs.tryGetAs<FBackgroundFill>(StylePropertyIds::Background_Fill)) {
        if (const auto *brush = std::get_if<FBrush>(&(*fill))) {
          bgColor = brush->TintColor;
          bgColor.a *= opacity;
          hasBg = brush->Type != EBrushType::None;
          if (brush->Corners.isSharp() == false) {
            corners = brush->Corners;
          }
        } else if (const auto *blur = std::get_if<FBlurFill>(&(*fill))) {
          glm::vec4 c = blur->color;
          c.a *= opacity;
          float radius = corners.isSharp() ? 0.0f : corners.topLeft.radius;
          context.renderer.drawBlurredRect(rect, c, blur->strength, radius);
          hasBg = true;
        } else if (const auto *grad = std::get_if<FLinearGradient>(&(*fill))) {
          if (!grad->stops.empty()) {
            glm::vec4 a = grad->stops.front().color;
            glm::vec4 b = grad->stops.back().color;
            a.a *= opacity;
            b.a *= opacity;
            IUIRenderer::EGradientType gt =
                IUIRenderer::EGradientType::Horizontal;
            glm::vec2 d = grad->end - grad->start;
            if (std::abs(d.x) < std::abs(d.y))
              gt = IUIRenderer::EGradientType::Vertical;
            else if (std::abs(d.x) > 0.0001f && std::abs(d.y) > 0.0001f)
              gt = IUIRenderer::EGradientType::Diagonal;
            glm::vec4 cRadii(corners.topLeft.radius, corners.topRight.radius,
                             corners.bottomRight.radius, corners.bottomLeft.radius);
            context.renderer.drawGradientRect(rect, a, b, gt, cRadii);
            hasBg = true;
          }
        }
      }
    }

    if (!hasBg) {
      if (auto c = cs.tryGetAs<glm::vec4>(StylePropertyIds::Background_Color)) {
        bgColor = *c;
        bgColor.a *= opacity;
        hasBg = bgColor.a > 0.0f;
      } else if (m_colorAttr.IsBound() || m_brush) {
        bgColor = m_colorAttr.Get();
        bgColor.a *= opacity;
        hasBg = bgColor.a > 0.0f;
      }
    }

    // Draw Advanced Rect (Handles Background, Shadow, and Border in one shader
    // pass)
    FAdvancedRectEffects effects;
    effects.corners = corners;
    effects.color = bgColor;

    // Shadow (Local or Styles)
    if (auto shadowVal = cs.tryGetAs<FShadow>(StylePropertyIds::ShadowID)) {
      if (!shadowVal->empty()) {
        const auto &stop = shadowVal->front();
        effects.shadowEnabled = 1;
        effects.shadowColor = stop.color;
        effects.shadowBlur = stop.blur;
        effects.shadowOffset = stop.offset;
      }
    }

    // Border (Local or Styles)
    glm::vec4 borderColor = m_borderColorAttr.Get();
    float borderWidth = m_borderThickness;
    bool hasBorder = m_hasBorder;

    if (auto bc = cs.tryGetAs<glm::vec4>(StylePropertyIds::Border_Color)) {
      borderColor = *bc;
      hasBorder = true;
    }
    if (auto bw = cs.tryGetAs<float>(StylePropertyIds::Border_Width)) {
      borderWidth = *bw;
      hasBorder = true;
    }
    borderColor.a *= opacity;

    if (hasBorder && borderWidth > 0.0f) {
      effects.borderWidth = borderWidth;
      effects.borderColor = borderColor;
    }

    // Prefer shader-based advanced rect for high fidelity
    context.renderer.drawAdvancedRect(rect, effects);

    // Draw Content
    if (m_clipToCorners) {
      context.pushClipShape(rect, corners);
    }

    if (context.elementList) {
      context.elementList->PushLayer(context.elementList->GetCurrentLayerId() + 1);
    }

    SCompoundWidget::onPaint(context);

    if (context.elementList) {
      context.elementList->PopLayer();
    }

    if (m_clipToCorners) {
      context.popClipShape();
    }
  }

  // Hit Testing: SBorder is transparent - only returns child hits, never
  // itself. This prevents hover interruptions when moving through
  // padding/margin areas.
  virtual Ref<SWidget>
  hitTestChildren(const glm::vec2 &point) override {
    if (m_content && m_content->isVisible()) {
      auto result = m_content->hitTestChildren(point);
      if (result)
        return result;
    }
    // If the user explicitly added interactive handlers, SBorder can consume hits
    if (m_onDropHandler || m_onMouseButtonDown) {
        if (containsPoint(point)) return AsShared();
    }
    // Return nullptr instead of self - SBorder doesn't consume hits by default
    return nullptr;
  }

private:
  const FBrush *m_brush = nullptr;
  FBrush m_localBrush; // Legacy, kept for m_brush pointer compatibility

  FBackgroundFill m_localFill;
  bool m_useLocalFill = false;

  float m_cornerRadius = 0.0f;
  CornerSpec m_cornerConfig; // Extended configuration
  TAttribute<glm::vec4> m_colorAttr = glm::vec4(0);
  TAttribute<glm::vec4> m_borderColorAttr = glm::vec4(0.3f, 0.3f, 0.35f, 1.0f);
  float m_borderThickness = 0.0f;
  bool m_hasBorder = false;

  bool m_glassMode = false;
};

} // namespace Engivix::UI
