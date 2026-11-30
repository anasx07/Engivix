#pragma once

#include "EngivixUI/Runtime/Widgets/Input/SSegmentedBox.h"
#include "EngivixUI/Runtime/Widgets/Input/SColorBlock.h"
#include "EngivixUI/Runtime/Widgets/Input/SCurveEditor.h"
#include "EngivixUI/Runtime/Widgets/Input/SGradientRamp.h"

namespace Engivix::UI {

/** Panel Aliases */
inline auto VStack() { return SNew(SVerticalBox); }
inline auto HStack() { return SNew(SHorizontalBox); }
inline auto ZStack() { return SNew(SOverlay); }

/** Widget Shorthands */
inline auto Label(const std::string& txt = "") { return SNew(SLabel).text(txt); }
inline auto Text(const std::string& txt = "") { return SNew(STextBlock).text(txt); }
inline auto Icon(const std::string& name = "") { return SNew(SIcon).iconName(name); }
inline auto Box() { return SNew(SBox); }
inline auto Border() { return SNew(SBorder); }
inline auto Spacer() { return SNew(SSpacer); }
inline auto ScrollBox() { return SNew(SScrollBox); }
inline auto Button(const std::string& txt = "") { return SNew(SButton).label(txt); }
inline auto Image() { return SNew(SImage); }
inline auto AsyncImage(const std::string &url = "") { return SNew(SAsyncImage).url(url); }
inline auto Switcher() { return SNew(SWidgetSwitcher); }
inline auto Splitter() { return SNew(SSplitter); }
inline auto WrapBox() { return SNew(SWrapBox); }
inline auto SearchBox() { return SNew(SSearchBox); }
inline auto TreeView() { return SNew(STreeView); }
inline auto Divider() { return SNew(SDivider); }
inline auto ScaleBox() { return SNew(SScaleBox); }
inline auto Canvas() { return SNew(SCanvas); }
inline auto Grid() { return SNew(SGridPanel); }
inline auto InvalidationPanel() { return SNew(SInvalidationPanel); }
template<typename OptionType>
inline auto SegmentedBox() { return SNew(SSegmentedBox<OptionType>); }
inline auto ColorBlock() { return SNew(SColorBlock); }
inline auto CurveEditor() { return SNew(SCurveEditor); }
inline auto GradientRamp() { return SNew(SGradientRamp); }

// ============================================================================
// New<T>() Helper - Returns Declarative Builder for fluent API
// ============================================================================
template<typename WidgetType, typename... Args>
TDeclarativeBuilder<WidgetType> New(Args&&... args) {
    return _Internal_SNew<WidgetType>(std::forward<Args>(args)...);
}

} // namespace Engivix::UI
