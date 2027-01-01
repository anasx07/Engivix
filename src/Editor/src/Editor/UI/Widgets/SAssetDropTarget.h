#pragma once

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Core/Declarative/Declarative.h"
#include "EngivixUI/Runtime/Core/Declarative/PanelAliases.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Visual/SIcon.h"
#include "EngivixUI/Runtime/Widgets/Menu/SMenu.h"
#include "EngivixUI/Runtime/Widgets/Menu/SMenuItem.h"
#include "EngivixUI/Runtime/Widgets/Menu/SMenuSeparator.h"
#include "EngivixUI/Runtime/Input/DragDrop.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include "EngivixUI/Runtime/Input/InputRouter.h"
#include "Editor/UI/Widgets/EditorCommonWidgets.h"
#include "Editor/UI/Widgets/SThumbnailPreview.h"
#include "Editor/ContentBrowser/ContentBrowserCommon.h"
#include "Editor/ContentBrowser/SContentBrowser.h"
#include "Editor/EditorUI.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/AssetRegistry.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Application.h"

#include <filesystem>
#include <algorithm>
#include <string>
#include <functional>
#include <vector>

namespace Engivix {

// ============================================================================
// SAssetDropTarget - Smart UE5-style Asset Slot & Drag-Drop Target
// ============================================================================
class SAssetDropTarget : public Engivix::UI::SCompoundWidget {
public:
    enum class EDropHighlightState {
        Normal,
        ValidHover,   // Hovering with compatible asset (Glows Green)
        InvalidHover  // Hovering with incompatible asset (Glows Red)
    };

    using FOnAssetChanged = std::function<void(AssetHandle newHandle, const std::string& assetPath)>;

    SAssetDropTarget() {
        m_allowedType = AssetType::Mesh;
        m_assetHandle = 0;
        m_dropState = EDropHighlightState::Normal;
        buildUI();
    }

    // --- Fluent Builders ---
    SAssetDropTarget& allowedType(AssetType type) {
        m_allowedType = type;
        updateAssetDisplay();
        return *this;
    }

    SAssetDropTarget& asset(AssetHandle h) {
        m_assetHandle = h;
        updateAssetDisplay();
        return *this;
    }

    SAssetDropTarget& slotName(const std::string& name) {
        m_slotName = name;
        return *this;
    }

    SAssetDropTarget& editor(EditorUI* ed) {
        m_editor = ed;
        return *this;
    }

    SAssetDropTarget& onAssetChanged(FOnAssetChanged callback) {
        m_onAssetChanged = std::move(callback);
        return *this;
    }

    // Mutator
    void setAsset(AssetHandle h, const std::string& path = "") {
        m_assetHandle = h;
        updateAssetDisplay();
        if (m_onAssetChanged) {
            std::string resolvedPath = path;
            if (resolvedPath.empty() && h != 0) {
                resolvedPath = AssetManager::GetPath(h);
                if (resolvedPath.empty()) {
                    AssetMetadata meta;
                    if (AssetRegistry::GetAssetData(h, meta)) resolvedPath = meta.FilePath;
                }
            }
            m_onAssetChanged(h, resolvedPath);
        }
    }

    AssetHandle getAssetHandle() const { return m_assetHandle; }
    AssetType getAllowedType() const { return m_allowedType; }
    EDropHighlightState getDropState() const { return m_dropState; }

    // --- Drag and Drop Overrides ---
    virtual bool canAcceptDrop(const Engivix::UI::FDragDropEvent& event) const override {
        std::string path = getAssetPathFromDrag(event);
        return isPathCompatible(path, m_allowedType);
    }

    virtual void onDragEnter(const Engivix::UI::FDragDropEvent& event) override {
        std::string path = getAssetPathFromDrag(event);
        if (isPathCompatible(path, m_allowedType)) {
            setDropState(EDropHighlightState::ValidHover);
        } else {
            setDropState(EDropHighlightState::InvalidHover);
        }
    }

    virtual void onDragLeave() override {
        setDropState(EDropHighlightState::Normal);
    }

    virtual bool onDrop(const Engivix::UI::FDragDropEvent& event) override {
        std::string path = getAssetPathFromDrag(event);
        bool bSuccess = false;

        if (isPathCompatible(path, m_allowedType)) {
            AssetHandle handle = AssetManager::ImportAsset(path);
            setAsset(handle, path);
            bSuccess = true;
        }

        setDropState(EDropHighlightState::Normal);
        return bSuccess;
    }

private:
    static std::string getAssetPathFromDrag(const Engivix::UI::FDragDropEvent& e) {
        if (!e.operation) return "";
        if (e.operation->getTag() == "Asset" && e.operation->isPayloadType<std::string>()) {
            return e.operation->getPayload<std::string>();
        }
        if (auto nativeOp = std::dynamic_pointer_cast<Engivix::UI::FNativeFileDragDropOp>(e.operation)) {
            if (!nativeOp->files.empty()) return nativeOp->files[0];
        }
        return "";
    }

    static bool isPathCompatible(const std::string& path, AssetType type) {
        if (path.empty()) return false;
        std::string ext = std::filesystem::path(path).extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);

        switch (type) {
        case AssetType::Mesh:
            return ext == ".obj" || ext == ".gltf" || ext == ".glb" || ext == ".fbx" || ext == ".exmesh";
        case AssetType::Material:
            return ext == ".exmat";
        case AssetType::Texture2D:
            return ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".tga" || ext == ".bmp" || ext == ".hdr";
        case AssetType::TextureCube:
            return ext == ".hdr" || ext == ".dds" || ext == ".png";
        case AssetType::Blueprint:
            return ext == ".bp" || ext == ".json";
        case AssetType::Scriptable:
            return ext == ".lua" || ext == ".cpp" || ext == ".cs";
        default:
            return false;
        }
    }

    static std::string getAssetDisplayName(AssetHandle handle, const std::string& fallback = "None") {
        if (!handle) return fallback;
        std::string path = AssetManager::GetPath(handle);
        if (!path.empty()) {
            std::string stem = std::filesystem::path(path).stem().string();
            if (!stem.empty()) return stem;
        }
        AssetMetadata meta;
        if (AssetRegistry::GetAssetData(handle, meta) && !meta.FilePath.empty()) {
            std::string stem = std::filesystem::path(meta.FilePath).stem().string();
            if (!stem.empty()) return stem;
        }
        return fallback;
    }

    static std::string getAssetSubText(AssetHandle handle, AssetType type) {
        if (!handle) {
            switch (type) {
            case AssetType::Mesh: return "StaticMesh (Empty Slot)";
            case AssetType::Material: return "Material (Empty Slot)";
            case AssetType::Texture2D: return "Texture2D (Empty Slot)";
            case AssetType::Blueprint: return "Blueprint (Empty Slot)";
            default: return "None";
            }
        }
        std::string path = AssetManager::GetPath(handle);
        if (path.empty()) {
            AssetMetadata meta;
            if (AssetRegistry::GetAssetData(handle, meta)) path = meta.FilePath;
        }
        if (!path.empty()) return VFS::ToVirtualPath(path);
        return "Asset Handle: " + std::to_string((uint64_t)handle);
    }

    static glm::vec4 getClassAccentColor(AssetType type) {
        switch (type) {
        case AssetType::Mesh:       return glm::vec4{0.0f, 0.80f, 0.85f, 1.0f}; // Cyan for Mesh
        case AssetType::Material:   return glm::vec4{0.20f, 0.85f, 0.30f, 1.0f}; // Green for Material
        case AssetType::Texture2D:  return glm::vec4{1.0f, 0.58f, 0.0f, 1.0f};  // Orange for Texture
        case AssetType::Blueprint:  return glm::vec4{0.15f, 0.60f, 1.0f, 1.0f};  // Blue for Blueprint
        case AssetType::Scriptable: return glm::vec4{0.75f, 0.35f, 0.95f, 1.0f}; // Purple for Script
        default:                    return glm::vec4{0.55f, 0.60f, 0.65f, 1.0f};
        }
    }

    static std::string getClassIcon(AssetType type) {
        switch (type) {
        case AssetType::Mesh:       return "box-perspective";
        case AssetType::Material:   return "sphere";
        case AssetType::Texture2D:  return "image";
        case AssetType::Blueprint:  return Engivix::UI::ContentBrowser::Icons::Blueprint;
        default:                    return "file";
        }
    }

    void setDropState(EDropHighlightState state) {
        if (m_dropState == state) return;
        m_dropState = state;
        updateHighlightStyle();
    }

    void updateHighlightStyle() {
        if (!m_containerBorder) return;

        switch (m_dropState) {
        case EDropHighlightState::Normal:
            m_containerBorder->backgroundColor(glm::vec4{0.11f, 0.11f, 0.125f, 1.0f})
                              .borderColor(glm::vec4{0.20f, 0.20f, 0.23f, 1.0f})
                              .borderThickness(1.0f);
            if (m_statusBadge) m_statusBadge->visibility(Engivix::UI::EVisibility::Collapsed);
            break;

        case EDropHighlightState::ValidHover:
            m_containerBorder->backgroundColor(glm::vec4{0.10f, 0.28f, 0.14f, 0.90f}) // Emerald Green translucent
                              .borderColor(glm::vec4{0.25f, 0.92f, 0.42f, 1.0f})      // Vibrant Green border
                              .borderThickness(2.0f);
            if (m_statusBadge) {
                m_statusBadge->text("Drop to Assign Asset")
                              .color(glm::vec4{0.35f, 0.95f, 0.50f, 1.0f})
                              .visibility(Engivix::UI::EVisibility::Visible);
            }
            break;

        case EDropHighlightState::InvalidHover:
            m_containerBorder->backgroundColor(glm::vec4{0.32f, 0.10f, 0.10f, 0.90f}) // Ruby Red translucent
                              .borderColor(glm::vec4{0.95f, 0.25f, 0.25f, 1.0f})      // Vibrant Red border
                              .borderThickness(2.0f);
            if (m_statusBadge) {
                m_statusBadge->text("✗ Incompatible Asset Type")
                              .color(glm::vec4{1.0f, 0.35f, 0.35f, 1.0f})
                              .visibility(Engivix::UI::EVisibility::Visible);
            }
            break;
        }
        m_containerBorder->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
    }

    void buildUI() {
        using namespace Engivix::UI;

        // 1. Thumbnail Wrapper (48x48) with 3px class color accent strip
        m_thumbnail = CreateRef<SThumbnailPreview>();
        m_thumbnail->previewSize(48);

        m_accentStripBorder = SNew(SBorder)
            .backgroundColor(getClassAccentColor(m_allowedType))
            .padding(0).widget;

        auto thumbnailWrapper = SNew(SBox).widthOverride(48.0f)[
            SNew(SVerticalBox)
            + vSlot().autoHeight()[
                SNew(SBorder)
                    .backgroundColor(glm::vec4{0.07f, 0.07f, 0.08f, 1.0f})
                    .cornerRadius(3.0f)
                    .padding(0)[
                        SNew(SBox).widthOverride(48.0f).heightOverride(48.0f).fill()[m_thumbnail]
                    ]
            ]
            + vSlot().autoHeight()[
                SNew(SBox).widthOverride(48.0f).heightOverride(3.0f)[m_accentStripBorder]
            ]
        ];

        // 2. Middle Slot: Asset Title, Subtitle, and Drag Badge
        m_nameText = SNew(STextBlock)
            .text("None")
            .bold()
            .fontSize(12.5f)
            .color(editor::EditorColors::TextPrimary).widget;

        m_pathText = SNew(STextBlock)
            .text(getAssetSubText(0, m_allowedType))
            .fontSize(11.0f)
            .color(editor::EditorColors::TextSecondary).widget;

        m_statusBadge = SNew(STextBlock)
            .text("")
            .fontSize(10.5f)
            .bold()
            .color(glm::vec4{0.35f, 0.95f, 0.50f, 1.0f}).widget;
        m_statusBadge->visibility(EVisibility::Collapsed);

        auto infoBox = SNew(SVerticalBox).spacing(3)
            + vSlot().autoHeight()[m_nameText]
            + vSlot().autoHeight()[m_pathText]
            + vSlot().autoHeight()[m_statusBadge];

        // 3. Right Slot: Action Buttons (Use Selected, Browse, Quick Search Picker, Clear)
        // Button A: Use Selected Asset from Content Browser
        m_useSelectedBtn = SNew(SButton)
            .style(editor::EditorStyles::IconButton())
            .tooltip("Use Selected Asset from Content Browser")
            [Icon(ContentBrowser::Icons::NavBack).iconSize(14).color(glm::vec4{0.75f, 0.75f, 0.75f, 1.0f})]
            .onClicked([this]() {
                if (!m_editor) return;
                auto cb = m_editor->GetContentBrowser();
                if (cb) {
                    auto selected = cb->GetSelectedPath();
                    std::string p = selected.string();
                    if (isPathCompatible(p, m_allowedType)) {
                        AssetHandle handle = AssetManager::ImportAsset(p);
                        setAsset(handle, p);
                    }
                }
            }).widget;

        // Button B: Browse to Asset in Content Browser
        m_browseBtn = SNew(SButton)
            .style(editor::EditorStyles::IconButton())
            .tooltip("Browse to Asset in Content Browser")
            [Icon(ContentBrowser::Icons::FolderClosedFilled).iconSize(14).color(glm::vec4{0.75f, 0.75f, 0.75f, 1.0f})]
            .onClicked([this]() {
                if (m_assetHandle == 0 || !m_editor) return;
                std::string path = AssetManager::GetPath(m_assetHandle);
                if (path.empty()) {
                    AssetMetadata meta;
                    if (AssetRegistry::GetAssetData(m_assetHandle, meta)) path = meta.FilePath;
                }
                if (!path.empty()) {
                    auto cb = m_editor->GetContentBrowser();
                    if (!cb) {
                        m_editor->TryInvokePanel("ContentBrowserTab");
                        cb = m_editor->GetContentBrowser();
                    }
                    if (cb) {
                        cb->selectAsset(path);
                    }
                }
            }).widget;

        // Button C: Quick Asset Search Picker
        m_quickPickerBtn = SNew(SButton)
            .style(editor::EditorStyles::IconButton())
            .tooltip("Quick Asset Picker (Search & select asset directly)")
            [Icon("search").iconSize(13).color(glm::vec4{0.75f, 0.75f, 0.75f, 1.0f})]
            .onClicked([this]() {
                openQuickAssetPicker();
            }).widget;

        // Button D: Clear / Reset Asset
        m_clearBtn = SNew(SButton)
            .style(editor::EditorStyles::IconButton())
            .tooltip("Clear (Set to None)")
            [Icon("x").iconSize(12).color(glm::vec4{0.85f, 0.55f, 0.55f, 1.0f})]
            .onClicked([this]() {
                setAsset(0, "");
            }).widget;

        auto actionButtons = SNew(SHorizontalBox).spacing(3)
            + hSlot().autoWidth().vCenter()[m_useSelectedBtn]
            + hSlot().autoWidth().vCenter()[m_browseBtn]
            + hSlot().autoWidth().vCenter()[m_quickPickerBtn]
            + hSlot().autoWidth().vCenter()[m_clearBtn];

        // Combine into main container
        auto contentRow = SNew(SHorizontalBox).spacing(8)
            + hSlot().autoWidth().vCenter()[thumbnailWrapper]
            + hSlot().fill().vCenter()[infoBox]
            + hSlot().autoWidth().vCenter()[actionButtons];

        m_containerBorder = SNew(SBorder)
            .backgroundColor(glm::vec4{0.11f, 0.11f, 0.125f, 1.0f})
            .borderColor(glm::vec4{0.20f, 0.20f, 0.23f, 1.0f})
            .borderThickness(1.0f)
            .cornerRadius(4.0f)
            .padding(FMargin(6.0f, 5.0f, 6.0f, 5.0f))
            .content(contentRow).widget;

        setContent(m_containerBorder);
        updateAssetDisplay();
    }

    void updateAssetDisplay() {
        if (m_thumbnail) {
            m_thumbnail->asset(m_assetHandle, m_allowedType);
        }

        if (m_accentStripBorder) {
            m_accentStripBorder->backgroundColor(getClassAccentColor(m_allowedType));
        }

        if (m_nameText) {
            std::string name = getAssetDisplayName(m_assetHandle, "None");
            m_nameText->text(name);
            m_nameText->color(m_assetHandle != 0 ? editor::EditorColors::TextPrimary : editor::EditorColors::TextDisabled);
        }

        if (m_pathText) {
            m_pathText->text(getAssetSubText(m_assetHandle, m_allowedType));
        }

        if (m_clearBtn) {
            m_clearBtn->visibility(m_assetHandle != 0 ? Engivix::UI::EVisibility::Visible : Engivix::UI::EVisibility::Hidden);
        }
    }

    void openQuickAssetPicker() {
        using namespace Engivix::UI;
        auto menu = CreateRef<SMenu>();

        // 1. None (Clear) Option
        menu->addItem("None (Clear)", [this]() {
            setAsset(0, "");
        }, "x");

        // 2. All registered assets of m_allowedType
        auto assets = AssetRegistry::GetAssetsOfType(m_allowedType);
        if (m_allowedType == AssetType::Mesh) {
            assets.erase(std::remove_if(assets.begin(), assets.end(), [](const AssetMetadata& meta) {
                return AssetRegistry::IsRawSourceWithCookedCompanion(meta.FilePath);
            }), assets.end());
        }
        if (!assets.empty()) {
            menu->addSeparator();
        }

        std::string classIcon = getClassIcon(m_allowedType);
        for (const auto& meta : assets) {
            std::string stem = std::filesystem::path(meta.FilePath).stem().string();
            if (stem.empty()) stem = "Asset_" + std::to_string(meta.Handle);

            AssetHandle h = meta.Handle;
            std::string p = meta.FilePath;

            menu->addItem(stem, [this, h, p]() {
                setAsset(h, p);
            }, classIcon);
        }

        menu->setNativeWindowContextOverride(getNativeWindowContext());
        if (m_quickPickerBtn) {
            menu->show(m_quickPickerBtn, EPopupOrientation::Below);
        } else if (UIApplication::isSet() && UIApplication::get().getInputRouter()) {
            glm::vec2 mousePos = UIApplication::get().getInputRouter()->getLastMousePosition();
            menu->show(mousePos, nullptr);
        }
    }

private:
    AssetType m_allowedType = AssetType::Mesh;
    AssetHandle m_assetHandle = 0;
    std::string m_slotName;
    EditorUI* m_editor = nullptr;
    EDropHighlightState m_dropState = EDropHighlightState::Normal;

    FOnAssetChanged m_onAssetChanged;

    Ref<Engivix::UI::SBorder> m_containerBorder;
    Ref<Engivix::UI::SBorder> m_accentStripBorder;
    Ref<SThumbnailPreview> m_thumbnail;
    Ref<Engivix::UI::STextBlock> m_nameText;
    Ref<Engivix::UI::STextBlock> m_pathText;
    Ref<Engivix::UI::STextBlock> m_statusBadge;

    Ref<Engivix::UI::SButton> m_useSelectedBtn;
    Ref<Engivix::UI::SButton> m_browseBtn;
    Ref<Engivix::UI::SButton> m_quickPickerBtn;
    Ref<Engivix::UI::SButton> m_clearBtn;
};

} // namespace Engivix