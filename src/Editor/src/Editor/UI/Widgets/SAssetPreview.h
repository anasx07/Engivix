#pragma once

#include "Editor/Viewport/SViewportWidget.h"
#include "Editor/Viewport/AssetViewportClient.h"

namespace Engivix {

class SAssetPreview : public SViewportWidget {
public:
    SAssetPreview() : SAssetPreview(std::shared_ptr<AssetViewportClient>(nullptr)) {}
    explicit SAssetPreview(std::shared_ptr<AssetViewportClient> customClient) {
        m_AssetClient = customClient ? customClient : std::make_shared<AssetViewportClient>();
        
        Engivix::FramebufferSpecification spec;
        spec.Width = 512;
        spec.Height = 512;
        spec.Attachments = { Engivix::FramebufferTextureFormat::RGBA8, Engivix::FramebufferTextureFormat::Depth };
        auto fb = Engivix::Framebuffer::Create(spec);

        construct(m_AssetClient, fb);
    }
    explicit SAssetPreview(bool deferConstruct) {
        if (!deferConstruct) {
            m_AssetClient = std::make_shared<AssetViewportClient>();
            
            Engivix::FramebufferSpecification spec;
            spec.Width = 512;
            spec.Height = 512;
            spec.Attachments = { Engivix::FramebufferTextureFormat::RGBA8, Engivix::FramebufferTextureFormat::Depth };
            auto fb = Engivix::Framebuffer::Create(spec);

            construct(m_AssetClient, fb);
        }
    }

    // --- Configuration (Forwarded to Client) ---
    SAssetPreview& mesh(AssetHandle h)          { m_AssetClient->mesh(h); return *this; }
    SAssetPreview& blueprint(AssetHandle h)     { m_AssetClient->blueprint(h); return *this; }
    SAssetPreview& liveBlueprint(Ref<BlueprintAsset> bp) { m_AssetClient->liveBlueprint(bp); return *this; }
    SAssetPreview& material(const MaterialData& m) { m_AssetClient->material(m); return *this; }
    SAssetPreview& materialHandle(AssetHandle h) { m_AssetClient->materialHandle(h); return *this; }
    SAssetPreview& shaderHandle(AssetHandle sh) { m_AssetClient->shaderHandle(sh); return *this; }
    AssetHandle getShaderHandle() const { return m_AssetClient ? m_AssetClient->getShaderHandle() : AssetHandle(0); }
    SAssetPreview& animate(bool a = true)      { m_AssetClient->animate(a); return *this; }
    SAssetPreview& previewSize(int sz) {
        if (sz > 0) {
            auto fb = GetFramebuffer();
            if (fb) {
                fb->Resize((uint32_t)sz, (uint32_t)sz);
            }
            if (m_AssetClient) {
                m_AssetClient->OnViewportResized((uint32_t)sz, (uint32_t)sz);
            }
        }
        return *this;
    }
    SAssetPreview& backgroundColor(const glm::vec4& c) { m_AssetClient->backgroundColor(c); return *this; }
    SAssetPreview& cameraDistance(float d)      { m_AssetClient->cameraDistance(d); return *this; }
    SAssetPreview& meshScale(float s)           { m_AssetClient->meshScale(s); return *this; }
    SAssetPreview& drawGrid(bool b = true)      { m_AssetClient->drawGrid(b); return *this; }
    SAssetPreview& drawGridOnly(bool b = true)  { m_AssetClient->drawGridOnly(b); return *this; }
    SAssetPreview& highlightedComponentName(const std::string& name) { m_AssetClient->highlightedComponentName(name); return *this; }

    // Primitive selection & Toolbar controls
    void setPreviewPrimitive(EPreviewPrimitiveType type) { if (m_AssetClient) m_AssetClient->SetPreviewPrimitive(type); }
    EPreviewPrimitiveType getPreviewPrimitive() const { return m_AssetClient ? m_AssetClient->GetPreviewPrimitive() : EPreviewPrimitiveType::Sphere; }
    void toggleGrid() { if (m_AssetClient) m_AssetClient->SetDrawGrid(!m_AssetClient->IsDrawGrid()); }
    bool isGridEnabled() const { return m_AssetClient ? m_AssetClient->IsDrawGrid() : false; }
    void toggleAnimate() { if (m_AssetClient) m_AssetClient->SetAnimate(!m_AssetClient->IsAnimate()); }
    bool isAnimateEnabled() const { return m_AssetClient ? m_AssetClient->IsAnimate() : false; }
    void resetCamera() { if (m_AssetClient) m_AssetClient->ResetCamera(); }

    std::shared_ptr<AssetViewportClient> getClient() const { return m_AssetClient; }
    MaterialData& getMaterial() { return m_AssetClient->getMaterial(); }

    // --- Legacy convenience aliases ---
    void setAlbedo(const glm::vec4& c)     { m_AssetClient->setAlbedo(c); }
    void setMetallic(float v)              { m_AssetClient->setMetallic(v); }
    void setRoughness(float v)             { m_AssetClient->setRoughness(v); }
    void setAlbedoMap(AssetHandle h)       { m_AssetClient->setAlbedoMap(h); }
    void setNormalMap(AssetHandle h)       { m_AssetClient->setNormalMap(h); }
    void setScalarParam(const std::string& n, float v)   { m_AssetClient->setScalarParam(n, v); }
    void setColorParam(const std::string& n, const glm::vec4& v) { m_AssetClient->setColorParam(n, v); }
    void setTextureParam(const std::string& n, AssetHandle h)   { m_AssetClient->setTextureParam(n, h); }

    virtual void onTick(float dt) override { SViewportWidget::onTick(dt); }

protected:
    std::shared_ptr<AssetViewportClient> m_AssetClient;
};

}
