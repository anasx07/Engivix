#pragma once

#include "Engivix/Core.h"
#include "Engivix/Core/Ref.h"
#include "Engivix/Core/RefCounted.h"

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "Widgets/Text/SLabel.h"
#include "GraphNodes/Core/GraphNode.h"
#include "SGraphPin.h"
#include <unordered_map>
#include <functional>
#include <string>

namespace Engivix::UI {

class SHorizontalBox;

enum class ENodeDirtyFlags : uint32_t {
    None = 0,
    Title = 1 << 0,
    Pins = 1 << 1,
    Appearance = 1 << 2,
    Advanced = 1 << 3,
    All = 0xFFFFFFFF
};

class ENG_UI_EDITOR_API SGraphNode : public SCompoundWidget {
public:
    using Ptr = Ref<SGraphNode>;
    using FStringPinDefaultValueWidgetFactory = std::function<Ref<SWidget>(Ref<GraphNode>, std::shared_ptr<GraphPin>, std::function<void()>)>;
    
    SGraphNode(Ref<GraphNode> node);
    
    void onPaint(const PaintContext& context) const override;
    
    FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    FReply onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    void onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    
    Ref<GraphNode> getNode() const { return m_node; }
    Ref<SGraphPin> getPinAt(const glm::vec2& screenPos);
    Ref<SGraphPin> findPinWidget(const std::string& pinId) const;
    
    void construct();
    void markDirty(ENodeDirtyFlags flag);
    void refresh();
    void setStringPinDefaultValueWidgetFactory(FStringPinDefaultValueWidgetFactory factory) {
        m_stringPinDefaultValueWidgetFactory = std::move(factory);
        markDirty(ENodeDirtyFlags::Pins);
        refresh();
    }
    
    void setSelected(bool selected);
    bool isSelected() const { return m_isSelected; }
    
    void onDragStart(const glm::vec2& mousePos);
    void onDragUpdate(const glm::vec2& mousePos);
    void onDragEnd();
    
    void toggleAdvanced();
    
    void showColorPicker(const glm::vec2& position);
    void showColorPickerForPin(GraphPin* pin, const glm::vec2& position);

    bool isHeaderHit(const glm::vec2& screenPos) const;
    virtual Ref<SWidget> hitTestChildren(const glm::vec2& point) override;

    std::function<void()> onNodeChanged;

    using FResolveTexture = std::function<unsigned int(const std::string&)>;
    static void SetResolveTextureCallback(FResolveTexture callback);

protected:
    Ref<GraphNode> m_node;
    FStringPinDefaultValueWidgetFactory m_stringPinDefaultValueWidgetFactory;
    
    Ref<SVerticalBox> m_rootLayout;
    Ref<SLabel> m_titleLabel;
    Ref<SVerticalBox> m_inputBox;
    Ref<SVerticalBox> m_outputBox;
    
    // Cache for pin rows to allow incremental updates
    std::unordered_map<std::string, Ref<SHorizontalBox>> m_pinRowMap;
    
    void syncPins();
    
    Ref<SBorder> m_headerBorder;
    Ref<SBorder> m_bodyBorder;
    Ref<SBorder> m_colorPreviewBorder;
    Ref<SBorder> m_devTagBorder;
    Ref<SButton> m_advancedButton;
    
    uint32_t m_dirtyFlags = (uint32_t)ENodeDirtyFlags::All;
    bool m_isSelected = false;
    bool m_isDragging = false;
    bool m_showAdvanced = false;
    glm::vec2 m_dragOffset = {0.0f, 0.0f};
    
    friend class SGraphPanel;
};

} // namespace Engivix::UI





