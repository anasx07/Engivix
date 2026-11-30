#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Data/STreeView.h"
#include <functional>
#include <string>

namespace Engivix {

class EditorUI;

// ============================================================================
// SWidgetDetailsView - Unreal Engine 5 Grade Property Inspector
// ============================================================================
class ENG_EDITOR_CORE_API SWidgetDetailsView : public Engivix::UI::SCompoundWidget {
public:
    using FOnPropertyChanged = std::function<void()>;

    SWidgetDetailsView(EditorUI* editor = nullptr);
    virtual ~SWidgetDetailsView() override = default;

    SLATE_BEGIN_ARGS(SWidgetDetailsView) {}
        SLATE_EVENT(FOnPropertyChanged, OnPropertyChanged)
    SLATE_END_ARGS()

    void Construct(const FArguments& InArgs, EditorUI* editor = nullptr);
    void Construct(EditorUI* editor = nullptr);
    void construct(EditorUI* editor = nullptr) { Construct(editor); }

    virtual glm::vec2 computeDesiredSize() const override { return glm::vec2(280.0f, 300.0f); }

    void SetOnPropertyChanged(FOnPropertyChanged cb) { m_OnPropertyChanged = std::move(cb); }

    void SetSelectedNode(Ref<Engivix::UI::FTreeNode> node);
    void RefreshProperties();

private:
    EditorUI* m_Editor = nullptr;
    bool m_Constructed = false;
    FOnPropertyChanged m_OnPropertyChanged;
    Ref<Engivix::UI::FTreeNode> m_SelectedNode;

    Ref<Engivix::UI::SVerticalBox> m_Container;

    void BuildIdentitySection();
    void BuildCanvasRootSection();
    void BuildSlotSection();
    void BuildAppearanceSection();
    void BuildRenderTransformSection();
    void BuildEventsSection();

    // Helper builders
    Ref<Engivix::UI::SWidget> CreateSectionHeader(const std::string& title, const std::string& icon);
    Ref<Engivix::UI::SWidget> CreatePropertyRow(const std::string& label, Ref<Engivix::UI::SWidget> controlWidget);
    Ref<Engivix::UI::SWidget> CreateNumberInput(const std::string& attrKey, const std::string& defaultVal, float step = 1.0f);
    Ref<Engivix::UI::SWidget> CreateTextInput(const std::string& attrKey, const std::string& defaultVal);
};

} // namespace Engivix
