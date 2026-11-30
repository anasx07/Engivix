#include "FDockTabDragDropOp.h"
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "SDockNode.h"
#include "SFloatingDockPanel.h"
#include "EngivixUI/Runtime/Widgets/Window/SWindow.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include "EngivixUI/Runtime/Input/InputRouter.h"

namespace Engivix::UI {

std::shared_ptr<FDockTabDragDropOp> FDockTabDragDropOp::Create(Ref<SDockTab> tab, Ref<SDockNode> sourceNode) {
    auto op = std::make_shared<FDockTabDragDropOp>();
    op->m_draggedTab = tab;
    op->m_sourceNode = sourceNode;
    op->setPayload(tab);
    op->setSourceWidget(tab);
    
    // Create premium window-sized visual preview (Visual Ghosting of the Panel)
    const auto& palette = Theme::get().getPalette();
    glm::vec4 winBgColor = palette.SurfaceVariant;
    winBgColor.a = 0.4f; // Transparent panel background
    
    glm::vec4 titleBgColor = palette.Primary;
    titleBgColor.a = 0.6f; // Styled title bar

    Ref<SWidget> preview = Engivix::UI::Border()
        .color(winBgColor)
        .borderColor(palette.Primary * 0.8f)
        .borderThickness(1.5f)
        .cornerRadius(6.0f)
        .widthOverride(250.0f)
        .heightOverride(180.0f)
        .content(
            Engivix::UI::VStack().Children(
                // Mini Title Bar
                Engivix::UI::Border()
                    .color(titleBgColor)
                    .padding(FMargin(10, 6))
                    .content(
                        Engivix::UI::HStack().Children(
                            Engivix::UI::Icon(tab->getIconName()).WithStyle(Engivix::UI::Style().Size(14.0f).Color(palette.OnPrimary)),
                            Engivix::UI::Spacer().width(6.0f),
                            Engivix::UI::Label(tab->getTitle()).color(palette.OnPrimary)
                        )
                    ),
                // Semi-transparent content filler representing the panel body
                Engivix::UI::Border()
                    .color(glm::vec4(0, 0, 0, 0.15f))
                    .padding(FMargin(12))
                    .content(
                        Engivix::UI::Label("Floating Panel Preview")
                            .color(palette.OnSurfaceVariant * 0.6f)
                    )
            )
        );
    
    op->setVisualPreview(preview);
    
    return op;
}

bool FDockTabDragDropOp::onDragMoved(const glm::vec2& mousePos, const glm::vec2& startPos) {
    // Preserve drag & drop operation so the tab can be dragged across panels and docked via the 5-way compass
    return false;
}
} // namespace Engivix::UI
