#pragma once

#include "SBoxPanel.h"

namespace Engivix::UI {

class SVerticalBox : public SBoxPanel {
public:
    SVerticalBox() : SBoxPanel(EOrientation::Vertical) {}

    // Fluent alias for addSlot
    SVerticalBox& slot(Ref<SWidget> widget) { 
        addSlot(widget); 
        return *this; 
    }
    
    // Spacing override alias
    SVerticalBox& spacing(float s) { 
        SBoxPanel::spacing(s); 
        return *this; 
    }
    
    using SBoxPanel::addSlot;
    using SBoxPanel::operator<<;

    // Helpers
    BoxSlot& lastSlot() { return m_slots.back(); }
};

} // namespace Engivix::UI
