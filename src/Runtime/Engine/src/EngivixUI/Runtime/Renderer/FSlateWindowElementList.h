#pragma once

#include "Engivix/Core.h"

#include "FSlateDrawElement.h"
#include <vector>
#include <cstdint>

namespace Engivix::UI {

/**
 * @brief Window Element List.
 * Directly reverse-engineered from Unreal Engine 5.8 Slate FSlateWindowElementList (UnrealEditor-SlateCore.dll).
 * 
 * Collects lightweight FSlateDrawElement instances emitted during OnPaint traversal.
 * Also manages the active Clipping Stack, Layer Stack, and Deferred Rendering Groups.
 */
class ENG_UI_CORE_API FSlateWindowElementList {
public:
    FSlateWindowElementList() = default;
    ~FSlateWindowElementList() = default;

    // --- Clipping Stack Management ---
    void PushClip(const glm::vec4& clipRect, const glm::vec4& clipCorners = { 0.0f, 0.0f, 0.0f, 0.0f });
    void PopClip();
    const glm::vec4& GetCurrentClipRect() const { return m_currentClipRect; }
    const glm::vec4& GetCurrentClipCorners() const { return m_currentClipCorners; }

    // --- Layer Depth Stack Management ---
    void PushLayer(uint32_t layerId);
    void PopLayer();
    uint32_t GetCurrentLayerId() const { return m_currentLayerId; }

    // --- RenderLayer Category ---
    void SetRenderLayer(RenderLayer layer) { m_currentRenderLayer = layer; }
    RenderLayer GetRenderLayer() const { return m_currentRenderLayer; }

    // --- Deferred Groups (For tooltips / popups / overlays) ---
    void BeginDeferredGroup();
    void EndDeferredGroup();
    bool IsInDeferredGroup() const { return m_inDeferredGroup; }

    // --- Element Accumulation ---
    void AddElement(FSlateDrawElement element);
    
    // --- Accessors ---
    const std::vector<FSlateDrawElement>& GetElements() const { return m_elements; }
    std::vector<FSlateDrawElement>& GetElements() { return m_elements; }
    
    size_t NumElements() const { return m_elements.size(); }
    bool IsEmpty() const { return m_elements.empty(); }

    void Clear();

    /**
     * @brief Appends another element list into this one.
     * Crucial for SInvalidationPanel fast-path replay, where pre-recorded
     * draw elements are directly appended to the master window list without traversal.
     */
    void Append(const FSlateWindowElementList& other);

private:
    std::vector<FSlateDrawElement> m_elements;
    std::vector<FSlateDrawElement> m_deferredElements;

    std::vector<glm::vec4> m_clipStack;
    std::vector<glm::vec4> m_clipCornerStack;
    glm::vec4 m_currentClipRect = { -1.0f, -1.0f, -1.0f, -1.0f };
    glm::vec4 m_currentClipCorners = { 0.0f, 0.0f, 0.0f, 0.0f };

    std::vector<uint32_t> m_layerStack;
    uint32_t m_currentLayerId = 0;
    RenderLayer m_currentRenderLayer = RenderLayer::Content;

    bool m_inDeferredGroup = false;
};

} // namespace Engivix::UI
