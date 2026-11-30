#pragma once

#include <cstdint>
#include <vector>
#include <string>
#include <memory>
#include <filesystem>

#include "EngivixUI/Runtime/Core/Styles/StyleResolver.h"
#include "EngivixUI/Runtime/Core/Styles/StyleSheet.h"
#include "EngivixUI/Runtime/Core/Styles/StyleLoader.h"

namespace Engivix::UI {

class StyleEngine {
public:
    static StyleEngine& get() {
        static StyleEngine instance;
        return instance;
    }

    uint64_t revision() const { return m_revision; }

    void clearStyleSheets() {
        m_sheets.clear();
        m_watchedSheets.clear();
        rebuildResolver();
        bumpRevision();
    }

    void addStyleSheet(const StyleSheet* sheet) {
        if (!sheet) return;
        m_sheets.push_back(sheet);
        rebuildResolver();
        bumpRevision();
    }

    /**
     * @brief Adds a stylesheet that is linked to a file and can be hot-reloaded.
     */
    void addWatchedStyleSheet(const std::string& path) {
        auto stylesheet = StyleLoader::loadFromFile(path);
        if (stylesheet) {
            auto watched = std::make_unique<WatchedStyleSheet>();
            watched->path = path;
            watched->sheet = std::move(*stylesheet);
            m_watchedSheets.push_back(std::move(watched));
            
            rebuildResolver();
            bumpRevision();
        }
    }

    /**
     * @brief Reloads all file-backed stylesheets if they exist.
     */
    void reloadWatchedSheets() {
        bool changed = false;
        for (auto& watched : m_watchedSheets) {
            auto reloaded = StyleLoader::loadFromFile(watched->path);
            if (reloaded) {
                watched->sheet = std::move(*reloaded);
                changed = true;
            }
        }

        if (changed) {
            rebuildResolver();
            bumpRevision();
        }
    }

    StyleSet resolve(const SWidget& widget) const {
        return m_resolver.resolve(widget);
    }

private:
    StyleEngine() = default;

    void bumpRevision() {
        // Avoid 0 and keep monotonic.
        ++m_revision;
        if (m_revision == 0) m_revision = 1;
    }

    void rebuildResolver() {
        m_resolver.clearStyleSheets();
        
        // Add manual sheets first
        for (const auto* s : m_sheets) {
            m_resolver.addStyleSheet(s);
        }

        // Add watched sheets (later rules override earlier)
        for (const auto& w : m_watchedSheets) {
            m_resolver.addStyleSheet(&w->sheet);
        }
    }

    struct WatchedStyleSheet {
        std::string path;
        StyleSheet sheet;
    };

    uint64_t m_revision = 1;
    std::vector<const StyleSheet*> m_sheets;
    std::vector<std::unique_ptr<WatchedStyleSheet>> m_watchedSheets;
    StyleResolver m_resolver;
};

} // namespace Engivix::UI

