#pragma once

#include <memory>
#include <string>
#include <vector>
#include <functional>
#include <cassert>

#ifndef JSON_ASSERT
#define JSON_ASSERT(x) do {} while(0)
#endif

#include <nlohmann/json.hpp>

namespace Engivix { class IPlatformWindow; }

namespace Engivix::UI {

    class SDockNode;
    class SDockTab;

    /**
     * @brief Interface for the host of a docking system (usually the Application).
     * Decouples docking logic from specific backend window management.
     */
    class IDockSystemHost {
    public:
        virtual ~IDockSystemHost() = default;

        /**
         * @brief Create a new native OS window to host floating tabs.
         */
        virtual std::shared_ptr<Engivix::IPlatformWindow> createDockWindow(const std::string& title, int width, int height) = 0;

        /**
         * @brief Get the current DPI scale factor of the host.
         */
        virtual float getDPIScaleFactor() const = 0;

        // --- Tab History ---
        virtual void recordClosedTab(const nlohmann::json& tabState) = 0;
        virtual void restoreLastClosedTab() = 0;
        virtual void registerTabRestorer(std::function<void(const nlohmann::json&)> restorer) = 0;

        // --- Focus Management ---
        virtual void reportNodeFocused(const Ref<SDockNode>& node) = 0;
        virtual bool isNodeFocused(const class SDockNode* node) const = 0;
    };

} // namespace Engivix::UI
