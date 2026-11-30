#pragma once
#include "Engivix/Core/Ref.h"
#include "Engivix/Core/RefCounted.h"
#include <memory>
#include <any>
#include <string>
#include <glm/glm.hpp>
#include <functional>
#include <typeinfo>

namespace Engivix::UI {

// Forward declarations
class SWidget;

// Drag operation types (like OS drag/drop)
enum class EDragOperationType {
    None,
    Move,   // Move the item (default)
    Copy,   // Copy the item (usually Ctrl+Drag)
    Link    // Create a shortcut/reference (usually Alt+Drag)
};

// Drag operation data - carries payload between widgets
class FDragDropOperation {
public:
    virtual ~FDragDropOperation() = default;
    FDragDropOperation() = default;
    
    // Callback during mouse move of drag operation
    virtual bool onDragMoved(const glm::vec2& mousePos, const glm::vec2& startPos) { return false; }
    
    // Set payload data (type-erased)
    template<typename T>
    void setPayload(const T& data) {
        m_payload = data;
        m_payloadType = typeid(T).name();
    }
    
    // Get payload data
    template<typename T>
    T getPayload() const {
        return std::any_cast<T>(m_payload);
    }
    
    // Check if payload is of specific type
    template<typename T>
    bool isPayloadType() const {
        return m_payloadType == typeid(T).name();
    }
    
    // Check if has payload
    bool hasPayload() const { return m_payload.has_value(); }
    
    // Visual preview widget (optional)
    void setVisualPreview(Ref<SWidget> preview) { m_visualPreview = preview; }
    Ref<SWidget> getVisualPreview() const { return m_visualPreview; }
    
    // Source widget
    void setSourceWidget(Ref<SWidget> source) { m_sourceWidget = source; }
    Ref<SWidget> getSourceWidget() const { return m_sourceWidget.lock(); }
    
    // Custom tag for identifying drag types
    void setTag(const std::string& tag) { m_tag = tag; }
    const std::string& getTag() const { return m_tag; }
    
    // Operation Type (Move, Copy, Link)
    void setOperationType(EDragOperationType type) { m_operationType = type; }
    EDragOperationType getOperationType() const { return m_operationType; }
    
    // Cancellation callback
    using FOnDragCancelled = std::function<void()>;
    void setOnCancelled(FOnDragCancelled callback) { m_onCancelled = std::move(callback); }
    void notifyCancelled() { if (m_onCancelled) m_onCancelled(); }
    
private:
    std::any m_payload;
    std::string m_payloadType;
    Ref<SWidget> m_visualPreview;
    WeakRef<SWidget> m_sourceWidget;
    std::string m_tag;
    EDragOperationType m_operationType = EDragOperationType::Move;
    FOnDragCancelled m_onCancelled;
};

// Drag event passed to widgets
struct FDragDropEvent {
    glm::vec2 mousePosition{0, 0};
    glm::vec2 dragStartPosition{0, 0};
    glm::vec2 dragDelta{0, 0};
    std::shared_ptr<FDragDropOperation> operation;
    bool isPropagationStopped = false;

    // Convenience methods
    float getDragDistance() const {
        return glm::length(dragDelta);
    }

    // Stop propagation to parent widgets
    void stopPropagation() { isPropagationStopped = true; }
};

// Result of drag detection
enum class EDragDropResult {
    Unhandled,      // Widget doesn't handle this drag
    Handled,        // Widget handled the drag/drop
    AcceptDrop,     // Widget accepts this drop
    RejectDrop      // Widget rejects this drop
};

// Specialized operation for native files dropped from the OS (Win32 Explorer / macOS Finder)
class FNativeFileDragDropOp : public FDragDropOperation {
public:
    std::vector<std::string> files;
    FNativeFileDragDropOp(const std::vector<std::string>& filePaths) : files(filePaths) {
        setTag("NativeFiles");
    }
};

} // namespace Engivix::UI
