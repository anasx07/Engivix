#pragma once

#include "Editor/EditorUI.h"
#include "Editor/ContentBrowser/SContentBrowser.h"
#include "Engivix/Core/VFS.h"
#include "EngivixUI/Runtime/Core/Declarative/Declarative.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Input/SEditableText.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Widgets/Window/SPopup.h"
#include "EngivixUI/Runtime/Managers/PopupManager.h"
#include "EngivixUI/Runtime/Input/InputRouter.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace Engivix {

class SAudioAssetPathPicker : public UI::SCompoundWidget {
public:
    using FOnPathChanged = std::function<void(const std::string&)>;

    SAudioAssetPathPicker() { Build(); }

    SAudioAssetPathPicker& editor(EditorUI* editor) {
        m_Editor = editor;
        return *this;
    }

    SAudioAssetPathPicker& path(const std::string& value) {
        m_Path = value;
        return *this;
    }

    SAudioAssetPathPicker& onPathChanged(FOnPathChanged callback) {
        m_OnPathChanged = std::move(callback);
        return *this;
    }

    bool canAcceptDrop(const UI::FDragDropEvent& event) const override {
        const std::string path = GetPathFromDrag(event);
        return IsAudioFile(path);
    }

    bool onDrop(const UI::FDragDropEvent& event) override {
        const std::string path = GetPathFromDrag(event);
        if (!IsAudioFile(path)) return false;
        CommitPath(path);
        return true;
    }

private:
    struct AudioEntry {
        std::string Label;
        std::string PhysicalPath;
    };

    static bool IsAudioFile(const std::string& path) {
        if (path.empty()) return false;
        std::error_code error;
        if (std::filesystem::exists(path, error) && std::filesystem::is_directory(path, error)) return false;
        std::string extension = std::filesystem::path(path).extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) {
            return static_cast<char>(std::tolower(c));
        });
        return extension == ".wav" || extension == ".mp3" || extension == ".ogg";
    }

    static std::string GetPathFromDrag(const UI::FDragDropEvent& event) {
        if (!event.operation || event.operation->getTag() != "Asset" ||
            !event.operation->isPayloadType<std::string>()) return {};
        return event.operation->getPayload<std::string>();
    }

    void Build() {
        using namespace UI;
        auto row = SNew(SHorizontalBox).spacing(4.0f);
        auto pathEdit = SNew(SEditableText);
        pathEdit->text([this]() { return m_Path; }, [this](const std::string& value) { m_Path = value; });
        pathEdit->onTextCommitted([this](const std::string& value) { CommitPath(value); });
        pathEdit->hFill();
        *row << hSlot().fill().vCenter()[pathEdit];

        auto browseButton = SNew(SButton).text("▼").onClicked([this]() { ShowAudioList(); });
        browseButton->w(28.0f).h(24.0f);
        browseButton->setTooltip("Choose a sound from Project or Engine Content");
        *row << hSlot().autoWidth().vCenter()[browseButton];

        setContent(row);
    }

    std::vector<AudioEntry> CollectAudioEntries() const {
        std::vector<AudioEntry> entries;
        if (!m_Editor) return entries;
        auto browser = m_Editor->GetContentBrowser();
        if (!browser) return entries;

        for (const auto& root : browser->getRoots()) {
            std::error_code error;
            if (!std::filesystem::is_directory(root.Path, error)) continue;
            std::filesystem::recursive_directory_iterator it(root.Path, std::filesystem::directory_options::skip_permission_denied, error);
            const std::filesystem::recursive_directory_iterator end;
            for (; it != end; it.increment(error)) {
                if (error) { error.clear(); continue; }
                if (!it->is_regular_file(error) || !IsAudioFile(it->path().string())) continue;

                std::string relative = std::filesystem::relative(it->path(), root.Path, error).generic_string();
                if (error) { error.clear(); relative = it->path().filename().generic_string(); }
                entries.push_back({ root.Name + "/" + relative, it->path().string() });
            }
        }
        std::sort(entries.begin(), entries.end(), [](const AudioEntry& a, const AudioEntry& b) {
            return a.Label < b.Label;
        });
        return entries;
    }

    void ShowAudioList() {
        using namespace UI;
        const auto entries = CollectAudioEntries();
        auto content = SNew(SVerticalBox).spacing(5.0f).padding(8.0f, 6.0f);

        auto search = SNew(SEditableText).placeholder("Search Project and Engine sounds...");
        search->hFill();
        *content << vSlot().autoHeight()[search];

        auto selectedRow = SNew(SHorizontalBox).spacing(6.0f);
        *selectedRow << hSlot().fill().vCenter()[SNew(STextBlock).text("Use the selected audio asset from Content Browser")];
        auto useSelected = SNew(SButton).text("Use Selected");
        *selectedRow << hSlot().autoWidth().vCenter()[useSelected];
        *content << vSlot().autoHeight()[selectedRow];

        auto results = SNew(SVerticalBox).spacing(2.0f);
        auto scroll = SNew(SScrollBox).showScrollbar(true).heightOverride(260.0f);
        scroll->setContent(results);
        *content << vSlot().fill()[scroll];

        auto border = SNew(SBorder)
            .backgroundColor(glm::vec4(0.12f, 0.12f, 0.14f, 1.0f))
            .borderColor(glm::vec4(0.28f, 0.28f, 0.31f, 1.0f))
            .borderThickness(1.0f)
            .cornerRadius(4.0f)
            .padding(4.0f)[content];
        auto popup = SNew(SPopup).content(border);
        popup->widthOverride(430.0f).heightOverride(340.0f);

        WeakRef<SAudioAssetPathPicker> weakSelf(this);
        WeakRef<SPopup> weakPopup(popup.widget);
        auto refreshResults = [weakSelf, entries, resultsWidget = results.widget, weakPopup](const std::string& query) {
            resultsWidget->clearSlots();
            std::string needle = query;
            std::transform(needle.begin(), needle.end(), needle.begin(), [](unsigned char c) {
                return static_cast<char>(std::tolower(c));
            });
            size_t shown = 0;
            for (const auto& entry : entries) {
                std::string labelLower = entry.Label;
                std::transform(labelLower.begin(), labelLower.end(), labelLower.begin(), [](unsigned char c) {
                    return static_cast<char>(std::tolower(c));
                });
                if (!needle.empty() && labelLower.find(needle) == std::string::npos) continue;
                auto button = SNew(SButton).text(entry.Label).onClicked([weakSelf, entry, weakPopup]() {
                    if (auto self = weakSelf.lock()) self->CommitPath(entry.PhysicalPath);
                    if (auto currentPopup = weakPopup.lock()) currentPopup->hide();
                });
                button->h(25.0f);
                *resultsWidget << vSlot().autoHeight()[button];
                ++shown;
            }
            if (shown == 0) {
                *resultsWidget << vSlot().autoHeight()[SNew(STextBlock).text(entries.empty() ? "No sounds found in Content Browser roots." : "No sounds match this search.")];
            }
        };
        refreshResults("");
        search->onTextChanged([refreshResults](const std::string& query) { refreshResults(query); });

        useSelected->onClicked([weakSelf, weakPopup]() {
            auto self = weakSelf.lock();
            if (!self || !self->m_Editor) return;
            auto browser = self->m_Editor->GetContentBrowser();
            if (!browser) return;
            const auto& selected = browser->GetSelectedPaths();
            auto it = std::find_if(selected.begin(), selected.end(), [](const std::filesystem::path& path) {
                return IsAudioFile(path.string());
            });
            if (it == selected.end()) return;
            self->CommitPath(it->string());
            if (auto currentPopup = weakPopup.lock()) currentPopup->hide();
        });

        const glm::vec2 anchor = UIApplication::get().getInputRouter()->getLastMousePosition();
        popup->show(anchor);
        PopupManager::get().addPopup(popup).anchorPoint(anchor).orientation(EPopupOrientation::Below).autoFlip(true);
    }

    void CommitPath(const std::string& physicalOrVirtualPath) {
        if (!IsAudioFile(physicalOrVirtualPath)) return;
        std::string normalized = VFS::ToVirtualPath(physicalOrVirtualPath);
        if (normalized.empty()) normalized = physicalOrVirtualPath;
        if (normalized == m_Path) return;
        m_Path = normalized;
        invalidate(EInvalidateReason::Paint);
        if (m_OnPathChanged) m_OnPathChanged(m_Path);
    }

    EditorUI* m_Editor = nullptr;
    std::string m_Path;
    FOnPathChanged m_OnPathChanged;
};

} // namespace Engivix
