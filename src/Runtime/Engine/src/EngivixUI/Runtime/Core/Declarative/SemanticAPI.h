#pragma once

// Bundle Include for Modern Semantic API (v3.0)
// This file includes everything needed for the declarative DSL.

// 1. Core Styles and Types
#include "EngivixUI/Runtime/Core/Styles/MenuStyles.h"
#include "EngivixUI/Runtime/Core/Styles/StyleBase.h"
#include "EngivixUI/Runtime/Core/Utilities/ColorUtils.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include "EngivixUI/Runtime/Theming/UIStyle.h"

// 2. All Widgets
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Data/STreeView.h"
#include "EngivixUI/Runtime/Widgets/Input/SEditableText.h"
#include "EngivixUI/Runtime/Widgets/Input/SSearchBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SOverlay.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSpacer.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSplitter.h"
#include "EngivixUI/Runtime/Widgets/Layout/SGridPanel.h"
#include "EngivixUI/Runtime/Widgets/Layout/SUniformGridPanel.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SWidgetSwitcher.h"
#include "EngivixUI/Runtime/Widgets/Layout/SWrapBox.h"
#include "EngivixUI/Runtime/Widgets/Menu/SMenu.h"
#include "EngivixUI/Runtime/Widgets/Menu/SMenuItem.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Widgets/Visual/SAsyncImage.h"
#include "EngivixUI/Runtime/Widgets/Visual/SIcon.h"
#include "EngivixUI/Runtime/Widgets/Visual/SImage.h"
#include "EngivixUI/Runtime/Widgets/Window/SModalDialog.h"

// 3. The DSL Engine
#include "Declarative.h"

namespace Engivix::UI {

/** Slot Helpers */
inline GridSlot gSlot(int row, int col) { GridSlot s; s.row = row; s.col = col; return s; }
inline GridSlot uSlot(int row, int col) {
    GridSlot slot;
    slot.row = row;
    slot.col = col;
    return slot;
}
inline WrapSlot wSlot() { return WrapSlot(); }
inline SSplitter::SplitterSlot sSlot() { return SSplitter::SplitterSlot(); }
inline CanvasSlot cSlot() { return CanvasSlot(); }

} // namespace Engivix::UI
