#pragma once

#include <memory>
#include <vector>
#include <string>
#include <functional>

#include "Platform/WindowUtils.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include "EngivixUI/Runtime/Widgets/Window/SModalDialog.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSpacer.h"
#include "EngivixUI/Runtime/Core/Declarative/Declarative.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include "Core/Interfaces/IFontRenderer.h"
#include "EngivixUI/Runtime/Managers/FontManager.h"

namespace Engivix::UI {

class SFormDialog : public SModalDialog {
public:
    SFormDialog() {
        m_size = {420, 320};
        m_minSize = {380, 280};
    }

    virtual glm::vec2 computeDesiredSize() const override {
        const FModalDialogStyle& s = m_style;
        float contentW = m_contentBox ? m_contentBox->getDesiredSize().x : 0.0f;
        float actionW = m_actionBox ? m_actionBox->getDesiredSize().x : 0.0f;
        float contentH = m_contentBox ? m_contentBox->getDesiredSize().y : 0.0f;
        float actionH = m_actionBox ? m_actionBox->getDesiredSize().y : 0.0f;

        float neededW = std::max(contentW, actionW) + s.Padding.Left + s.Padding.Right;
        float neededH = contentH + actionH + 28.0f + s.TitleBarHeight + s.Padding.Top + s.Padding.Bottom;

        glm::vec2 desired = m_size;
        desired.x = std::max(desired.x, neededW);
        desired.y = std::max(desired.y, neededH);
        return glm::max(desired, m_minSize);
    }

    void construct() {
        std::shared_ptr<IFontRenderer> fr = FontManager::get().getFont();
        m_activeFont = fr ? fr : (UIApplication::isSet() ? UIApplication::get().getFontRenderer() : nullptr);

        // Main Layout: spacing between form content, flexible spacer, and action buttons
        m_mainLayout = Engivix::UI::VStack().spacing(14);
        
        // Content Container (Forms): spacing between distinct input sections
        m_contentBox = Engivix::UI::VStack().spacing(12);
        // Use autoHeight so input fields always retain their natural height and are never crushed
        *m_mainLayout << Engivix::UI::vSlot().autoHeight()[m_contentBox];

        // Spacer to push actions to bottom if dialog is sized larger than its content
        *m_mainLayout << Engivix::UI::vSlot().fill(1.0f)[Engivix::UI::Spacer()]; 

        // Action Buttons Container
        m_actionBox = Engivix::UI::HStack().spacing(10);
        
        // Add Action Box to layout
        *m_mainLayout << Engivix::UI::vSlot().autoHeight()[m_actionBox];
        
        // Right align actions by default
        *m_actionBox << Engivix::UI::hSlot().fill(1.0f)[Engivix::UI::Spacer()];

        // Setup Base Dialog
        this->content(m_mainLayout);
        SModalDialog::construct();
    }

    // Add a labeled input section
    void addInputSection(const std::string& labelText, Ref<SWidget> inputWidget) {
        auto section = Engivix::UI::VStack().spacing(6);
        auto label = Engivix::UI::Label(labelText);
        label.font(m_activeFont);
        label.color(glm::vec4(0.88f, 0.88f, 0.90f, 1.0f));
        
        *section << Engivix::UI::vSlot().autoHeight()[label.widget];
        *section << Engivix::UI::vSlot().autoHeight()[inputWidget];

        *m_contentBox << Engivix::UI::vSlot().autoHeight()[section];
    }
    
    // Add a generic widget section (e.g. a button in the middle or custom row)
    void addWidgetSection(Ref<SWidget> widget) {
         *m_contentBox << Engivix::UI::vSlot().autoHeight()[widget];
    }

    // Add an action button to the bottom bar
    void addAction(const std::string& label, std::function<void()> onClick, bool isPrimary = false) {
        bool isSecondary = (label == "Cancel" || label == "Close" || label == "Discard" || label == "Don't Save");
        bool primary = isPrimary || !isSecondary;

        auto btnBuilder = Engivix::UI::Button(label)
            .onClicked(onClick);
        auto btn = btnBuilder.widget;
        btn->font(m_activeFont);
        btn->padding(20.0f, 7.0f);
        btn->cornerRadius(5.0f);

        if (primary) {
            btn->primary();
            btn->bold();
            btn->textColor(glm::vec4(1.0f, 1.0f, 1.0f, 1.0f));
        } else {
            btn->secondary();
            btn->textColor(glm::vec4(0.85f, 0.85f, 0.88f, 1.0f));
        }

        float minW = isSecondary ? 76.0f : 96.0f;
        btn->constraints().rules.push_back(FConstraint::Abs(EConstraintAttribute::Width, EConstraintType::GE, minW));

        *m_actionBox << Engivix::UI::hSlot().autoWidth().vCenter()[btn];
    }

protected:
    Ref<SVerticalBox> m_mainLayout;
    Ref<SVerticalBox> m_contentBox;
    Ref<SHorizontalBox> m_actionBox;
    
    std::shared_ptr<IFontRenderer> m_activeFont = nullptr;
};

} // namespace Engivix::UI





