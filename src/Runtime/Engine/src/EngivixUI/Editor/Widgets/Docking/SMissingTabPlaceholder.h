#pragma once

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Core/Declarative/Declarative.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"

namespace Engivix::UI {

    /**
     * @brief A placeholder widget shown when a dock tab cannot be spawned.
     */
    class SMissingTabPlaceholder : public SCompoundWidget {
    public:
        void construct(const std::string& tabId) {
            setContent(
                Engivix::UI::Box()
                .hAlign(HAlign::Center)
                .vAlign(VAlign::Center)
                .Children(
                    Engivix::UI::VStack()
                    .spacing(12.0f)
                    .Children(
                        Engivix::UI::Text("Missing Tab: " + tabId)
                            .color(glm::vec4(0.9f, 0.4f, 0.4f, 1.0f)),

                        Engivix::UI::Text("The plugin or provider for this tab is not available.")
                            .color(glm::vec4(0.7f, 0.7f, 0.7f, 1.0f))
                    )
                )
            );
        }
    };

} // namespace Engivix::UI





