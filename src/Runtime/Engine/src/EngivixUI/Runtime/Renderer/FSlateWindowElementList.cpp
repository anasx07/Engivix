#include "FSlateWindowElementList.h"
#include <algorithm>

namespace Engivix::UI {

void FSlateWindowElementList::PushClip(const glm::vec4& clipRect, const glm::vec4& clipCorners) {
    m_clipStack.push_back(m_currentClipRect);
    m_clipCornerStack.push_back(m_currentClipCorners);

    if (m_currentClipRect.z > 0.0f && m_currentClipRect.w > 0.0f && clipRect.z > 0.0f && clipRect.w > 0.0f) {
        // Intersect child clip with parent clip
        float left = std::max(m_currentClipRect.x, clipRect.x);
        float top = std::max(m_currentClipRect.y, clipRect.y);
        float right = std::min(m_currentClipRect.x + m_currentClipRect.z, clipRect.x + clipRect.z);
        float bottom = std::min(m_currentClipRect.y + m_currentClipRect.w, clipRect.y + clipRect.w);

        float width = std::max(0.0f, right - left);
        float height = std::max(0.0f, bottom - top);
        m_currentClipRect = glm::vec4(left, top, width, height);
    } else {
        m_currentClipRect = clipRect;
    }
    m_currentClipCorners = clipCorners;
}

void FSlateWindowElementList::PopClip() {
    if (!m_clipStack.empty()) {
        m_currentClipRect = m_clipStack.back();
        m_clipStack.pop_back();
    } else {
        m_currentClipRect = { -1.0f, -1.0f, -1.0f, -1.0f };
    }

    if (!m_clipCornerStack.empty()) {
        m_currentClipCorners = m_clipCornerStack.back();
        m_clipCornerStack.pop_back();
    } else {
        m_currentClipCorners = { 0.0f, 0.0f, 0.0f, 0.0f };
    }
}

void FSlateWindowElementList::PushLayer(uint32_t layerId) {
    m_layerStack.push_back(m_currentLayerId);
    m_currentLayerId = layerId;
}

void FSlateWindowElementList::PopLayer() {
    if (!m_layerStack.empty()) {
        m_currentLayerId = m_layerStack.back();
        m_layerStack.pop_back();
    } else {
        m_currentLayerId = 0;
    }
}

void FSlateWindowElementList::BeginDeferredGroup() {
    m_inDeferredGroup = true;
}

void FSlateWindowElementList::EndDeferredGroup() {
    m_inDeferredGroup = false;
    if (!m_deferredElements.empty()) {
        m_elements.insert(m_elements.end(), m_deferredElements.begin(), m_deferredElements.end());
        m_deferredElements.clear();
    }
}

void FSlateWindowElementList::AddElement(FSlateDrawElement element) {
    if (element.LayerId == 0 && m_currentLayerId != 0) {
        element.LayerId = m_currentLayerId;
    }

    if (element.ClipRect.z < 0.0f && m_currentClipRect.z >= 0.0f) {
        element.ClipRect = m_currentClipRect;
        element.ClipCornerRadii = m_currentClipCorners;
    }

    if (m_inDeferredGroup) {
        m_deferredElements.push_back(std::move(element));
    } else {
        m_elements.push_back(std::move(element));
    }
}

void FSlateWindowElementList::Clear() {
    m_elements.clear();
    m_deferredElements.clear();
    m_clipStack.clear();
    m_clipCornerStack.clear();
    m_layerStack.clear();
    m_currentClipRect = { -1.0f, -1.0f, -1.0f, -1.0f };
    m_currentClipCorners = { 0.0f, 0.0f, 0.0f, 0.0f };
    m_currentLayerId = 0;
    m_inDeferredGroup = false;
}

void FSlateWindowElementList::Append(const FSlateWindowElementList& other) {
    if (other.m_elements.empty()) return;
    m_elements.insert(m_elements.end(), other.m_elements.begin(), other.m_elements.end());
}

} // namespace Engivix::UI
