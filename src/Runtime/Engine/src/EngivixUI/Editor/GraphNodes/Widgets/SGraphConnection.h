#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SLeafWidget.h"
#include "GraphNodes/Core/GraphLink.h"
#include "SGraphPin.h"

namespace Engivix::UI {

class ENG_UI_EDITOR_API SGraphConnection : public SLeafWidget {
public:
    using Ptr = Ref<SGraphConnection>;
    
    SGraphConnection(Ref<GraphLink> link, SGraphPin::Ptr start, SGraphPin::Ptr end);
    
    // Custom painting usually handled by SGraphPanel directly to handle layers correctly
    // or we can make this a widget. For efficiency, often links are batch drawn by the panel.
    // However, making it a widget allows for easy hover/selection.
    
    void onPaint(const PaintContext& context) const override;
    
    // No specific layout logic needed as it's absolute positions
    
protected:
    Ref<GraphLink> m_link;
    WeakRef<SGraphPin> m_startPin;
    WeakRef<SGraphPin> m_endPin;
};

} // namespace Engivix::UI




