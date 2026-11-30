#pragma once

#include <any>
#include <typeindex>
#include <unordered_map>
#include <memory>

namespace Engivix::UI {

class IFontRenderer;

/**
 * @brief Context data for font rendering.
 */
struct FontContext {
    std::shared_ptr<IFontRenderer> fontRenderer = nullptr;
};

/**
 * @brief Stores context values provided by a widget.
 * 
 * Widgets that act as context providers hold an instance of this.
 * Uses type-erasure via std::any to store arbitrary data types keyed by their type_index.
 */
class WidgetContextStore {
public:
    WidgetContextStore() = default;
    
    // Prevent copying to maintain clear ownership
    WidgetContextStore(const WidgetContextStore&) = delete;
    WidgetContextStore& operator=(const WidgetContextStore&) = delete;
    
    WidgetContextStore(WidgetContextStore&&) = default;
    WidgetContextStore& operator=(WidgetContextStore&&) = default;

    /**
     * @brief Provide a value for a specific type.
     * @tparam T The type of context data to store.
     * @param value The value to store.
     */
    template<typename T>
    void provide(const T& value) {
        m_values[std::type_index(typeid(T))] = value;
    }

    /**
     * @brief Retrieve a pointer to a context value of type T.
     * @tparam T The type of context data to retrieve.
     * @return Const pointer to the value, or nullptr if not found or type mismatch.
     */
    template<typename T>
    const T* get() const {
        auto it = m_values.find(std::type_index(typeid(T)));
        if (it != m_values.end()) {
            return std::any_cast<T>(&it->second);
        }
        return nullptr;
    }

    /**
     * @brief Check if any context values are currently stored.
     */
    bool hasAny() const { return !m_values.empty(); }

private:
    std::unordered_map<std::type_index, std::any> m_values;
};

} // namespace Engivix::UI
