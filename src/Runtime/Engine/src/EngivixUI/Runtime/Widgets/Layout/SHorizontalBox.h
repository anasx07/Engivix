#pragma once

#include "SBoxPanel.h"

namespace Engivix::UI {

class SHorizontalBox : public SBoxPanel {
public:
    SHorizontalBox() : SBoxPanel(EOrientation::Horizontal) {}

    // Fluent alias for addSlot
    SHorizontalBox& slot(Ref<SWidget> widget) { 
        addSlot(widget); 
        return *this; 
    }
    
    // Spacing override alias
    SHorizontalBox& spacing(float s) { 
        SBoxPanel::spacing(s); 
        return *this; 
    }
    
    // Helpers
    BoxSlot& lastSlot() { return m_slots.back(); }
    
    // Explicitly use SBoxPanel methods
    using SBoxPanel::addSlot;
    using SBoxPanel::operator<<;
};

} // namespace Engivix::UI
