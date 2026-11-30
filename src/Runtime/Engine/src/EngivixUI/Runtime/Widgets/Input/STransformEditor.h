#pragma once

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "SNumberField.h"
#include "SVectorInput.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include <vector>
#include <memory>

namespace Engivix::UI {

// Transform Editor: Location, Rotation, Scale
class STransformEditor : public SCompoundWidget {
public:
    STransformEditor() {
    }
    
    void construct() {
        if (m_constructed) return;
        m_constructed = true;
        
        auto col = Engivix::UI::VStack().spacing(4.0f);
        
        // --- Location ---
        *col << createRow("Location", &m_locationInput);
        
        // --- Rotation ---
        *col << createRow("Rotation", &m_rotationInput);
        
        // --- Scale ---
        *col << createRow("Scale", &m_scaleInput);
        
        // Restore font renderer if set before construction
        if (m_fontRenderer) {
            font(m_fontRenderer);
        }
        
        setContent(col);
    }
    
    virtual glm::vec2 computeDesiredSize() const override {
        const_cast<STransformEditor*>(this)->construct();
        return SCompoundWidget::computeDesiredSize();
    }
    
    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        const_cast<STransformEditor*>(this)->construct();
        SCompoundWidget::onArrangeChildren(allottedGeometry);
    }

    STransformEditor& font(std::shared_ptr<IFontRenderer> fr) {
        m_fontRenderer = std::move(fr);
        if (m_locationInput) m_locationInput->font(m_fontRenderer);
        if (m_rotationInput) m_rotationInput->font(m_fontRenderer);
        if (m_scaleInput) m_scaleInput->font(m_fontRenderer);
        for (auto& label : m_rowLabels) {
            label->font(m_fontRenderer);
        }
        return *this;
    }

    Ref<SVectorInput> getLocationInput() { return m_locationInput; }
    Ref<SVectorInput> getRotationInput() { return m_rotationInput; }
    Ref<SVectorInput> getScaleInput() { return m_scaleInput; }

private:
    Ref<SWidget> createRow(const std::string& labelText, Ref<SVectorInput>* outInput) {
        auto row = Engivix::UI::HStack().spacing(10.0f);
        
        // Label
        auto label = Engivix::UI::Label(labelText);
        if (m_fontRenderer) label.font(m_fontRenderer);
        m_rowLabels.push_back(label.widget);
        
        auto labelBox = Engivix::UI::Box().w(70).content(label);
        *row << Engivix::UI::hSlot().autoWidth().vCenter()[labelBox];
        
        // Vector Input
        auto input = CreateRef<SVectorInput>();
        input->components(SVectorInput::EComponents::XYZ);
        if (m_fontRenderer) input->font(m_fontRenderer);
        *outInput = input;
        
        auto inputBox = Engivix::UI::Box().h(32.0f).content(input);
        *row << Engivix::UI::hSlot().fill(1.0f)[inputBox];
        
        return row;
    }

    Ref<SVectorInput> m_locationInput;
    Ref<SVectorInput> m_rotationInput;
    Ref<SVectorInput> m_scaleInput;
    
    std::vector<Ref<SLabel>> m_rowLabels;
    std::shared_ptr<IFontRenderer> m_fontRenderer = nullptr;
    bool m_constructed = false;
};

} // namespace Engivix::UI





