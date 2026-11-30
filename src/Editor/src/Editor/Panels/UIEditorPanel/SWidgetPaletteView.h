#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include <functional>
#include <string>
#include <vector>

namespace Engivix {

class EditorUI;

struct FPaletteWidgetEntry {
    std::string typeId;
    std::string displayName;
    std::string icon;
    std::string category;
    std::string description;
};

// ============================================================================
// SWidgetPaletteView - Searchable, categorized widget library with drag & drop
// ============================================================================
class ENG_EDITOR_CORE_API SWidgetPaletteView : public Engivix::UI::SCompoundWidget {
public:
    using FOnWidgetCreated = std::function<void(const std::string& typeId)>;

    SWidgetPaletteView(EditorUI* editor = nullptr);
    virtual ~SWidgetPaletteView() override = default;

    SLATE_BEGIN_ARGS(SWidgetPaletteView) {}
        SLATE_EVENT(FOnWidgetCreated, OnWidgetCreated)
    SLATE_END_ARGS()

    void Construct(const FArguments& InArgs, EditorUI* editor = nullptr);
    void Construct(EditorUI* editor = nullptr);
    void construct(EditorUI* editor = nullptr) { Construct(editor); }

    virtual glm::vec2 computeDesiredSize() const override { return glm::vec2(240.0f, 300.0f); }

    void SetOnWidgetCreated(FOnWidgetCreated cb) { m_OnWidgetCreated = std::move(cb); }

    void Filter(const std::string& query);
    void RefreshList();

private:
    EditorUI* m_Editor = nullptr;
    bool m_Constructed = false;
    FOnWidgetCreated m_OnWidgetCreated;
    std::string m_SearchFilter;

    std::vector<FPaletteWidgetEntry> m_PaletteEntries;
    Ref<Engivix::UI::SVerticalBox> m_ItemsContainer;

    void BuildPaletteEntries();
    Ref<Engivix::UI::SWidget> CreateCategorySection(const std::string& categoryName, const std::vector<FPaletteWidgetEntry>& entries);
    Ref<Engivix::UI::SWidget> CreatePaletteItem(const FPaletteWidgetEntry& entry);
};

} // namespace Engivix
