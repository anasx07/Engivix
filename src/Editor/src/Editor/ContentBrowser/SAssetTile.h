#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "Platform/FileSystemScanner.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include "EngivixUI/Runtime/Theming/Theme.h"
#include "EngivixUI/Runtime/Widgets/Visual/SImage.h"
#include "EngivixUI/Runtime/Widgets/Visual/SIcon.h"
#include "EngivixUI/Runtime/Widgets/Visual/SAsyncImage.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SOverlay.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include <functional>
#include <memory>
#include <unordered_map>
#include <vector>
#include <mutex>
#include <algorithm>
#include "EngivixUI/Runtime/Input/InputTypes.h"
#include "ContentBrowserCommon.h"
#include "EngivixUI/Runtime/Data/Attribute.h"
#include "EngivixUI/Runtime/Core/Declarative/Declarative.h"
#include "Engivix/Core/AssetRegistry.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/TaskScheduler.h"

namespace Engivix::UI {

class ENG_EDITOR_CORE_API SAssetTile : public SCompoundWidget {
public:

    SAssetTile() = default;
    SAssetTile(const FFileEntry& file) : m_file(file) {
        RegisterTile(m_file.Path, WeakRef<SAssetTile>(this));
        construct();
    }
    virtual ~SAssetTile() override {
        UnregisterTile(m_file.Path, this);
    }

    // Default colors for file types (Deprecated: Use ContentBrowser::Colors)

    void construct() {
        m_constructed = true;
        setFocusable(true); // Make tile focusable for proper interaction state
        auto container = Engivix::UI::VStack().widget; // Standard small padding for content
        container->padding(4.0f);
        
        // Thumbnail Box
        auto thumbnailBox = Engivix::UI::Box().widget;
        thumbnailBox->heightOverride(80.0f);
        thumbnailBox->hFill().vFill();
        m_thumbnailBox = thumbnailBox;
        
        // Determine Icon/Color
        std::string iconName = "";
        std::string iconTextFallback = "FILE";
        std::string typeDisplay = "File";
        glm::vec4 color = ContentBrowser::Colors::Default;
        
        switch(m_file.Type) {
            case EFileType::Directory: 
                iconName = m_file.IsEmpty ? ContentBrowser::Icons::FolderClosedEmpty : ContentBrowser::Icons::FolderClosedFilled;
                iconTextFallback = "DIR"; typeDisplay = "Folder"; color = ContentBrowser::Colors::Directory; break;
            case EFileType::Texture:   iconName = "image";               iconTextFallback = "TEX";  typeDisplay = "Texture"; color = ContentBrowser::Colors::Texture;   break;
            case EFileType::Model:     iconName = "outliner_ob_mesh";    iconTextFallback = "SM";   typeDisplay = "Static Mesh"; color = ContentBrowser::Colors::Mesh;  break;
            case EFileType::Audio:     iconName = "outliner_ob_speaker"; iconTextFallback = "SND";  typeDisplay = "Audio"; color = ContentBrowser::Colors::Audio;     break;
            case EFileType::Script:    iconName = "file-code";           iconTextFallback = "CS";   typeDisplay = "Script"; color = ContentBrowser::Colors::Script;    break;
            case EFileType::Blueprint: iconName = "nodetree";            iconTextFallback = "BP";   typeDisplay = "Blueprint"; color = ContentBrowser::Colors::Blueprint; break;
            case EFileType::Material:  iconName = "material";            iconTextFallback = "MAT";  typeDisplay = "Material"; color = ContentBrowser::Colors::Material; break; 
            case EFileType::Scene:     iconName = "scene_data";          iconTextFallback = "MAP";  typeDisplay = "Level";    color = ContentBrowser::Colors::Blueprint; break;
            case EFileType::Prefab:    iconName = "package";             iconTextFallback = "PFB";  typeDisplay = "Prefab";   color = ContentBrowser::Colors::Blueprint; break;
            case EFileType::Animation: iconName = "action";              iconTextFallback = "ANM";  typeDisplay = "Animation"; color = glm::vec4(0.85f, 0.45f, 0.15f, 1.0f); break;
            case EFileType::Asset: {
                if (m_file.Extension == ".exui" || m_file.Extension == ".exgui" || m_file.Extension == ".exiui" || m_file.Extension == ".igui") {
                    iconName = "layout";
                    iconTextFallback = "UI";
                    typeDisplay = "UI";
                    color = ContentBrowser::Colors::Blueprint;
                    break;
                }
                // Peek into .exasset to determine type
                iconName = "file";
                iconTextFallback = "ASSET";
                typeDisplay = "Asset";
                color = ContentBrowser::Colors::Default;

                std::ifstream file(m_file.Path);
                if (file.is_open()) {
                    std::string line;
                    int linesRead = 0;
                    while (std::getline(file, line) && linesRead < 10) {
                         if (line.find("\"type\": \"Material\"") != std::string::npos) {
                             iconName = "palette";
                             iconTextFallback = "MAT";
                             typeDisplay = "Material";
                             color = ContentBrowser::Colors::Material;
                             break;
                         } else if (line.find("\"type\": \"StaticMesh\"") != std::string::npos) {
                             iconName = "box";
                             iconTextFallback = "MESH";
                             typeDisplay = "Static Mesh";
                             color = ContentBrowser::Colors::Mesh;
                             break;
                         } else if (line.find("\"type\": \"Texture\"") != std::string::npos) {
                             iconName = "image";
                             iconTextFallback = "IMG";
                             typeDisplay = "Texture";
                             color = ContentBrowser::Colors::Texture;
                             break;
                         }
                         linesRead++;
                    }
                }
                break;
            }
            default: {
                iconName = "file";
                iconTextFallback = "FILE";
                typeDisplay = "File";
                color = ContentBrowser::Colors::Default;
                break;
            }
        }

        m_waitingForThumbnail = false;
        Engivix::AssetMetadata metadata;
        bool hasMeta = Engivix::AssetRegistry::GetAssetData(m_file.Path, metadata);
        if (!hasMeta) {
            if (Engivix::AssetRegistry::ReadMetadataFromFile(m_file.Path, metadata)) {
                hasMeta = true;
                if (metadata.FilePath.empty()) {
                    metadata.FilePath = m_file.Path;
                }
                Engivix::AssetRegistry::RegisterAsset(metadata);
            }
        }

        m_asyncImage = SNew(SAsyncImage).widget;
        m_asyncImage->size(glm::vec2(80.0f, 60.0f));
        
        std::string resolvedThumbnail;
        if (hasMeta && metadata.Handle != 0) {
            resolvedThumbnail = Engivix::AssetRegistry::ResolveThumbnailPath(metadata.Handle, metadata.ThumbnailPath);
        } else if (hasMeta && !metadata.ThumbnailPath.empty()) {
            resolvedThumbnail = Engivix::AssetRegistry::ResolveThumbnailPath(0, metadata.ThumbnailPath);
        }

        if (m_file.Type == EFileType::Texture) {
            m_asyncImage->fill();
            m_asyncImage->loadAsync(m_file.Path); // Load and display texture direct preview asynchronously
        } else if (!resolvedThumbnail.empty()) {
            m_asyncImage->fill();
            m_asyncImage->loadAsync(resolvedThumbnail); // Load pre-recorded thumbnail asynchronously
        } else {
            m_asyncImage->fit();
            
            // Queue on-demand background 3D thumbnail rendering if it's a model, material, blueprint, or animation
            if (m_file.Type == EFileType::Blueprint || m_file.Type == EFileType::Material || m_file.Type == EFileType::Model || m_file.Type == EFileType::Animation || (m_file.Type == EFileType::Asset && (typeDisplay == "Material" || typeDisplay == "Static Mesh" || typeDisplay == "Animation"))) {
                m_waitingForThumbnail = true;

                if (m_onThumbnailRequest) {
                    m_onThumbnailRequest(m_file.Path);
                }
            }
        }

        if (!iconName.empty()) {
            glm::vec4 iconTint = (m_file.Type == EFileType::Directory) 
                ? ContentBrowser::Colors::Directory 
                : glm::vec4(0.85f, 0.85f, 0.88f, 0.90f);
            float iconSz = (m_file.Type == EFileType::Directory) ? 44.0f : 38.0f;
            auto icon = Engivix::UI::Icon(iconName)
                .size(iconSz)
                .color(iconTint);
            icon->scaleMode(SImage::EImageScaleMode::Center);
            m_asyncImage->placeholder(icon.widget);
        } else {
            auto iconLabel = SNew(SBox).hCenter().vCenter()[
                Engivix::UI::Label(iconTextFallback)
                    .color(glm::vec4(0.85f, 0.85f, 0.88f, 0.60f))
            ];
            m_asyncImage->placeholder(iconLabel.widget);
        }
        
        m_baseColor = color;
        
        // Thumbnail overlay with UE5 Type Badge
        auto thumbOverlay = SNew(SOverlay)
            + oSlot().fill()[ m_asyncImage ];

        if (m_file.Type != EFileType::Directory) {
            auto badgeBorder = SNew(SBorder)
                .backgroundColor(glm::vec4(0.08f, 0.08f, 0.09f, 0.90f))
                .borderColor(color * 0.9f)
                .borderThickness(1.0f)
                .cornerRadius(2.0f)
                .padding(3.0f, 1.0f)
                [
                    SNew(STextBlock).text(iconTextFallback).fontSize(8).bold().color(glm::vec4(0.92f, 0.92f, 0.92f, 1.0f))
                ];
            *thumbOverlay + oSlot().hRight().vBottom().padding(0.0f, 0.0f, 4.0f, 4.0f)[badgeBorder];
        }

        m_thumbnailBox->setContent(thumbOverlay);
        
        *container << Engivix::UI::vSlot().basis(80.0f).grow(0.0f)[m_thumbnailBox];
        
        // Filename Label
        std::string name = m_file.Name;
        if (m_file.Type == EFileType::Asset || m_file.Type == EFileType::Material || m_file.Type == EFileType::Blueprint || m_file.Type == EFileType::Animation) {
            size_t dot = name.find_last_of('.');
            if (dot != std::string::npos) name = name.substr(0, dot);
        }
        
        if (name.length() > 18) name = name.substr(0, 16) + "..";
        
        m_label = Engivix::UI::Text(name)
            .fontSize(11)
            .color(glm::vec4(0.88f, 0.88f, 0.88f, 1.0f)).widget;

        auto nameRow = Engivix::UI::HStack().spacing(2.0f).widget;
        if (m_file.IsDirty) {
            nameRow->addSlot(Engivix::UI::Box().autoHeight().vCenter().p(0, 2, 0, 0).content(Engivix::UI::Text("*").fontSize(13).bold().color(glm::vec4(1.0f, 0.8f, 0.2f, 1.0f))).widget);
        }
        nameRow->addSlot(Engivix::UI::Box().autoHeight().vCenter().content(m_label).widget);
        
        auto labelBox = Engivix::UI::Box()
            .p(2, 4, 2, 4).hFill()
            .hCenter().vCenter()
            .content(nameRow).widget;
        
        *container << Engivix::UI::vSlot().grow(1.0f).hFill()[labelBox];
        
        setContent(container);
    }
    
    virtual glm::vec2 computeDesiredSize() const override {
        if (!m_constructed) const_cast<SAssetTile*>(this)->construct();
        return { 108.0f, 132.0f };
    }

    // Fluent setter
    SAssetTile& selected(TAttribute<bool> s) { 
        m_isSelected = s; 
        return *this; 
    }
    
    virtual void onPaint(const PaintContext& context) const override {
        const auto& geo = m_geometry;
        geo.assertRenderValid();
        const auto& render = geo.getRender();
        const auto& palette = Theme::get().getPalette();

        // Standard Asset Card Rect (Industry Solution: No manual margins, renderer handles bleed)
        glm::vec4 rect = {
            render.absolutePosition.x,
            render.absolutePosition.y,
            render.size.x,
            render.size.y
        };

        bool isSelected = m_isSelected.Get();

        // UE5 Slate Asset Card Colors with smooth hover fade transition
        glm::vec4 normalBg = glm::vec4(0.095f, 0.095f, 0.10f, 1.0f);
        glm::vec4 hoverBg = glm::vec4(0.135f, 0.135f, 0.145f, 1.0f);
        glm::vec4 selectedBg = glm::vec4(0.08f, 0.16f, 0.25f, 1.0f);
        glm::vec4 baseBg = glm::mix(normalBg, hoverBg, m_hoverAlpha);
        glm::vec4 bgColor = isSelected ? selectedBg : baseBg;

        // UE5 Drop Shadow & Card Body
        FAdvancedRectEffects effects;
        effects.color = bgColor;
        effects.corners = CornerSpec(4.0f);
        effects.shadowEnabled = true;
        effects.shadowInset = false;
        effects.shadowBleed = true;
        effects.shadowBlur = isSelected ? 8.0f : 6.0f;
        effects.shadowOffset = {0.0f, 3.0f};
        effects.shadowColor = isSelected ? glm::vec4(0.0f, 0.35f, 0.8f, 0.35f) : glm::vec4(0.0f, 0.0f, 0.0f, 0.5f); 
        context.renderer.drawAdvancedRect(rect, effects);

        // Inset Thumbnail Background (darker recessed region)
        glm::vec4 thumbBgRect = { rect.x + 3.0f, rect.y + 3.0f, rect.z - 6.0f, 80.0f };
        context.renderer.drawRoundedRect(thumbBgRect, glm::vec4(0.065f, 0.065f, 0.07f, 1.0f), 3.0f);

        // UE5 Type Accent Stripe at bottom of thumbnail (3px)
        if (m_file.Type != EFileType::Directory) {
            glm::vec4 lineRect = { rect.x + 3.0f, rect.y + 83.0f - 3.0f, rect.z - 6.0f, 3.0f };
            context.renderer.drawRect(lineRect, m_baseColor);
        }
        
        // Card Border: 1px subtle dark border or UE5 Bright Blue selection outline with smooth hover fade
        if (isSelected) {
            context.renderer.drawRoundedRectOutline(rect, glm::vec4(0.0f, 0.44f, 0.88f, 1.0f), 4.0f, 1.5f);
        } else {
            glm::vec4 normalBorder = glm::vec4(0.15f, 0.15f, 0.16f, 1.0f);
            glm::vec4 hoverBorder = glm::vec4(0.24f, 0.24f, 0.26f, 1.0f);
            glm::vec4 borderColor = glm::mix(normalBorder, hoverBorder, m_hoverAlpha);
            context.renderer.drawRoundedRectOutline(rect, borderColor, 4.0f, 1.0f);
        }

        // Elevate layer for foreground content (thumbnails, icons, and text labels)
        if (context.elementList) {
            context.elementList->PushLayer(context.elementList->GetCurrentLayerId() + 1);
        }

        // Paint children (Thumbnail and Labels)
        try {
            SCompoundWidget::onPaint(context);
        } catch (const std::exception& e) {
            ENG_CORE_ERROR("[SAssetTile::onPaint] Child paint exception: {}", e.what());
        } catch (...) {
            ENG_CORE_ERROR("[SAssetTile::onPaint] Child paint unknown exception");
        }

        // ── Drawing Async Loading Spinner ──
        Engivix::AssetMetadata spinnerMeta;
        if (Engivix::AssetRegistry::GetAssetData(m_file.Path, spinnerMeta) && spinnerMeta.Handle != 0) {
            if (AssetManager::IsLoading(spinnerMeta.Handle)) {
                float progress = AssetManager::GetLoadingProgress(spinnerMeta.Handle);
                
                // Draw in top-right of the tile
                glm::vec2 circleCenter = { rect.x + rect.z - 18.0f, rect.y + 18.0f };
                float innerR = 6.0f;
                float outerR = 9.0f;
                
                // Background subtle circle
                context.renderer.drawAnnulusSector(circleCenter, innerR, outerR, 0.0f, 6.2831853f, glm::vec4(0.0f, 0.0f, 0.0f, 0.4f));
                context.renderer.drawAnnulusSector(circleCenter, innerR, outerR, 0.0f, 6.2831853f, glm::vec4(1.0f, 1.0f, 1.0f, 0.15f));
                
                // Active loading arc
                float startAngle = -1.5707963f;
                float endAngle = startAngle + progress * 6.2831853f;
                context.renderer.drawAnnulusSector(circleCenter, innerR, outerR, startAngle, endAngle, palette.Primary);
            }
        }

        if (context.elementList) {
            context.elementList->PopLayer();
        }
    }

    virtual bool needsTick() const override {
        float targetHover = (m_isHovered || isHovered()) ? 1.0f : 0.0f;
        return (std::abs(m_hoverAlpha - targetHover) > 0.005f) || m_waitingForThumbnail || SCompoundWidget::needsTick();
    }

    virtual void onTick(float deltaTime) override {
        SCompoundWidget::onTick(deltaTime);

        float targetHover = (m_isHovered || isHovered()) ? 1.0f : 0.0f;
        if (std::abs(m_hoverAlpha - targetHover) > 0.005f) {
            m_hoverAlpha = std::lerp(m_hoverAlpha, targetHover, std::min(1.0f, deltaTime * 18.0f));
            invalidate(EInvalidateReason::Paint, false);
        } else {
            m_hoverAlpha = targetHover;
        }

        if (m_waitingForThumbnail) {
            m_thumbnailPollTimer += deltaTime;
            if (m_thumbnailPollTimer >= 0.5f) {
                m_thumbnailPollTimer = 0.0f;
                Engivix::AssetMetadata meta;
                bool found = Engivix::AssetRegistry::GetAssetData(m_file.Path, meta);
                if (!found) {
                    if (Engivix::AssetRegistry::ReadMetadataFromFile(m_file.Path, meta)) {
                        found = true;
                        if (meta.FilePath.empty()) meta.FilePath = m_file.Path;
                        Engivix::AssetRegistry::RegisterAsset(meta);
                    }
                }
                if (found) {
                    std::string resolved = Engivix::AssetRegistry::ResolveThumbnailPath(meta.Handle, meta.ThumbnailPath);
                    if (!resolved.empty()) {
                        m_waitingForThumbnail = false;
                        if (m_asyncImage) {
                            m_asyncImage->fill();
                            m_asyncImage->loadAsync(resolved);
                            invalidate(EInvalidateReason::Paint, false);
                        }
                    }
                }
            }
        }
    }
    
    virtual void onMouseEnter(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override { 
        SCompoundWidget::onMouseEnter(myGeometry, mouseEvent);
        m_isHovered = true; 
        setHovered(true);
        invalidate(EInvalidateReason::Paint, false); 
    }
    virtual void onMouseLeave(const FMouseEvent& mouseEvent) override { 
        SCompoundWidget::onMouseLeave(mouseEvent);
        m_isHovered = false; 
        setHovered(false);
        invalidate(EInvalidateReason::Paint, false); 
    }
    
    // Interaction Callbacks
    using FOnClicked = std::function<void()>;
    using FOnDoubleClicked = std::function<void()>;
    using FOnRightClicked = std::function<void()>;
    using FOnDragDetected = std::function<std::shared_ptr<FDragDropOperation>(const FDragDropEvent&)>;
    
    using FOnThumbnailRequest = std::function<void(const std::string&)>;
    using FOnAssetMoved = std::function<void(const std::string& oldPath, const std::string& newPath)>;
    
    // Fluent callback setters (void setOnX() removed for API consistency)
    SAssetTile& onClicked(FOnClicked cb) { m_onClicked = cb; return *this; }
    SAssetTile& onDoubleClicked(FOnDoubleClicked cb) { m_onDoubleClicked = cb; return *this; }
    SAssetTile& onRightClicked(FOnRightClicked cb) { m_onRightClicked = cb; return *this; }
    SAssetTile& onDragDetected(FOnDragDetected cb) { m_onDragDetected = cb; return *this; }
    SAssetTile& onThumbnailRequest(FOnThumbnailRequest cb) {
        m_onThumbnailRequest = cb;
        if (m_waitingForThumbnail && m_onThumbnailRequest) {
            m_onThumbnailRequest(m_file.Path);
        }
        return *this;
    }
    SAssetTile& onAssetMoved(FOnAssetMoved cb) { m_onAssetMoved = cb; return *this; }

    SAssetTile& entry(const FFileEntry& file) {
        m_file = file;
        RegisterTile(m_file.Path, WeakRef<SAssetTile>(this));
        construct();
        return *this;
    }

    SAssetTile& thumbnailProvider(std::function<std::string(const FFileEntry&)> provider) {
        m_thumbnailProvider = provider;
        if (m_thumbnailProvider && m_asyncImage) {
            std::string provUrl = m_thumbnailProvider(m_file);
            if (!provUrl.empty()) {
                m_asyncImage->url(provUrl);
            }
        }
        return *this;
    }

    virtual std::shared_ptr<FDragDropOperation> onDragDetected(const FDragDropEvent& event) override {
        if (m_onDragDetected) return m_onDragDetected(event);
        return SCompoundWidget::onDragDetected(event);
    }

    virtual bool canAcceptDrop(const FDragDropEvent& event) const override {
        if (!m_file.IsDirectory) return false;

        auto op = event.operation;
        if (!op || !op->isPayloadType<std::string>()) return false;

        std::string srcPath = op->getPayload<std::string>();
        if (srcPath.empty()) return false;

        if (srcPath == m_file.Path) return false;
        std::error_code ec;
        auto rel = std::filesystem::proximate(m_file.Path, srcPath, ec);
        if (!ec && !rel.empty() && rel.string().find("..") == std::string::npos) return false;

        return true;
    }

    virtual bool onDrop(const FDragDropEvent& event) override {
        if (!m_file.IsDirectory) return false;

        auto op = event.operation;
        if (!op || !op->isPayloadType<std::string>()) return false;

        std::string srcPath = op->getPayload<std::string>();
        if (srcPath.empty()) return false;

        std::filesystem::path src(srcPath);
        std::filesystem::path targetDir(m_file.Path);
        std::filesystem::path destPath = targetDir / src.filename();

        if (src == destPath) return false;

        if (m_onAssetMoved) {
            m_onAssetMoved(src.string(), destPath.string());
            return true;
        }

        return false;
    }
    
    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (mouseEvent.button == EKeys::LeftMouseButton) { // Left Click
            m_isPressed = true;
            if (m_onClicked) m_onClicked();
            return FReply::Handled().capture();
        } else if (mouseEvent.button == EKeys::RightMouseButton) { // Right Click
             if (m_onRightClicked) m_onRightClicked();
             return FReply::Handled();
        }
        return FReply::Unhandled();
    }
    
    virtual FReply onMouseButtonDoubleClick(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (mouseEvent.button == EKeys::LeftMouseButton) { // Left Double Click
            if (m_onDoubleClicked) {
                m_onDoubleClicked();
                return FReply::Handled();
            }
        }
        return FReply::Unhandled();
    }
    
    virtual FReply onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (mouseEvent.button == EKeys::LeftMouseButton && m_isPressed) {
            m_isPressed = false;
            return FReply::Handled().release();
        }
        return FReply::Unhandled();
    }

    virtual void onMouseCaptureLost() override {
        m_isPressed = false;
        SCompoundWidget::onMouseCaptureLost();
    }

    // Intercept hit testing to ensure the Tile itself is the interactive agent
    virtual Ref<SWidget> hitTestChildren(const glm::vec2& point) override {
        if (getVisibility() != EVisibility::Visible) return nullptr;
        if (containsPoint(point)) {
            return shared_from_this();
        }
        return nullptr;
    }

    const std::string& getAssetPath() const { return m_file.Path; }
    const FFileEntry& getFileEntry() const { return m_file; }

    void setThumbnailPath(const std::string& path) {
        m_waitingForThumbnail = false;
        m_thumbnailPollTimer = 0.0f;
        if (m_asyncImage) {
            m_asyncImage->fill();
            m_asyncImage->invalidateCache();
            m_asyncImage->loadAsync(path);
            invalidate(EInvalidateReason::Paint, false);
        }
    }

    void invalidateThumbnail() {
        m_waitingForThumbnail = true;
        m_thumbnailPollTimer = 0.0f;
        if (m_asyncImage) {
            m_asyncImage->invalidateCache();
        }
        invalidate(EInvalidateReason::Paint, false);
        if (m_onThumbnailRequest) {
            m_onThumbnailRequest(m_file.Path);
        }
    }

    bool isWaitingForThumbnail() const { return m_waitingForThumbnail; }

    static inline std::unordered_map<std::string, std::vector<WeakRef<SAssetTile>>> s_ActiveTiles;
    static inline std::mutex s_ActiveTilesMutex;

    static void RegisterTile(const std::string& path, const WeakRef<SAssetTile>& tile) {
        if (path.empty() || tile.IsExpired()) return;
        std::string norm = Engivix::AssetRegistry::CanonicalizePath(path);
        std::lock_guard<std::mutex> lock(s_ActiveTilesMutex);
        auto& list = s_ActiveTiles[norm];
        auto tileRef = tile.Lock();
        if (!tileRef) return;
        for (const auto& existing : list) {
            if (existing.Lock() == tileRef) return;
        }
        list.push_back(tile);
    }

    static void UnregisterTile(const std::string& path, SAssetTile* tilePtr) {
        if (path.empty() || !tilePtr) return;
        std::string norm = Engivix::AssetRegistry::CanonicalizePath(path);
        std::lock_guard<std::mutex> lock(s_ActiveTilesMutex);
        auto it = s_ActiveTiles.find(norm);
        if (it != s_ActiveTiles.end()) {
            for (auto itTile = it->second.begin(); itTile != it->second.end(); ) {
                auto block = itTile->GetBlock();
                if (!block || block->Target.load(std::memory_order_relaxed) == tilePtr || block->Target.load(std::memory_order_relaxed) == nullptr) {
                    itTile = it->second.erase(itTile);
                } else {
                    ++itTile;
                }
            }
            if (it->second.empty()) {
                s_ActiveTiles.erase(it);
            }
        }
    }

    static void InvalidateTile(const std::string& path) {
        if (path.empty()) return;
        std::string norm = Engivix::AssetRegistry::CanonicalizePath(path);
        std::lock_guard<std::mutex> lock(s_ActiveTilesMutex);
        for (auto it = s_ActiveTiles.begin(); it != s_ActiveTiles.end(); ) {
            if (it->first == norm || (it->first.length() > norm.length() && it->first.ends_with("/" + norm)) || (norm.length() > it->first.length() && norm.ends_with("/" + it->first))) {
                for (auto itTile = it->second.begin(); itTile != it->second.end(); ) {
                    if (auto tile = itTile->Lock()) {
                        tile->invalidateThumbnail();
                        ++itTile;
                    } else {
                        itTile = it->second.erase(itTile);
                    }
                }
            }
            if (it->second.empty()) {
                it = s_ActiveTiles.erase(it);
            } else {
                ++it;
            }
        }
    }

    static void UpdateTileThumbnail(const std::string& assetPath, const std::string& thumbnailPath) {
        if (assetPath.empty()) return;
        std::string norm = Engivix::AssetRegistry::CanonicalizePath(assetPath);
        std::string resolved = Engivix::AssetRegistry::ResolveThumbnailPath(0, thumbnailPath);
        if (resolved.empty()) resolved = thumbnailPath;
        SAsyncImage::InvalidateTexture(resolved);

        std::lock_guard<std::mutex> lock(s_ActiveTilesMutex);
        for (auto it = s_ActiveTiles.begin(); it != s_ActiveTiles.end(); ) {
            if (it->first == norm || (it->first.length() > norm.length() && it->first.ends_with("/" + norm)) || (norm.length() > it->first.length() && norm.ends_with("/" + it->first))) {
                for (auto itTile = it->second.begin(); itTile != it->second.end(); ) {
                    if (auto tile = itTile->Lock()) {
                        tile->setThumbnailPath(resolved);
                        tile->invalidate(EInvalidateReason::Paint, false);
                        ++itTile;
                    } else {
                        itTile = it->second.erase(itTile);
                    }
                }
            }
            if (it->second.empty()) {
                it = s_ActiveTiles.erase(it);
            } else {
                ++it;
            }
        }
    }
    
    // Add needsTick to ensure attributing updates work if using bound attributes? 
    // Usually invalidation is enough. But we will bind to selection state.

private:
    FFileEntry m_file;
    TAttribute<bool> m_isSelected = false;
    bool m_constructed = false;
    bool m_isHovered = false;
    float m_hoverAlpha = 0.0f;
    bool m_isPressed = false;
    bool m_waitingForThumbnail = false;
    float m_thumbnailPollTimer = 0.5f;
    glm::vec4 m_baseColor{0.5f, 0.5f, 0.5f, 1.0f};
    
    Ref<SBox> m_thumbnailBox;
    Ref<SAsyncImage> m_asyncImage;
    Ref<STextBlock> m_label;
    std::function<std::string(const FFileEntry&)> m_thumbnailProvider;
    
    FOnClicked m_onClicked;
    FOnDoubleClicked m_onDoubleClicked;
    FOnRightClicked m_onRightClicked;
    FOnDragDetected m_onDragDetected;
    FOnThumbnailRequest m_onThumbnailRequest;
    FOnAssetMoved m_onAssetMoved;
};

} // namespace Engivix::UI






