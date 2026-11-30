#pragma once

#include "VulkanUITypes.h"
#include <unordered_map>
#include <list>
#include <memory>
#include "EngivixUI/Runtime/Core/Utilities/UILogger.h"
#include "EngivixUI/Runtime/Core/Utilities/AssetTracker.h"
#include "RHI/Descriptors/RhiDescriptorPool.h"
#include "RHI/Descriptors/RhiDescriptorSet.h"

namespace Engivix::UI {

using namespace cwrhi;

class VulkanUITextureCache {
public:
    VulkanUITextureCache() = default;
    ~VulkanUITextureCache() { shutdown(); }

    void setExternalDescriptorPool(cwrhi::RhiDescriptorPool* pool) { m_externalDescriptorPool = pool; }

    bool init(RhiDevice* device, std::string* outError) {
        m_device = device;

        if (!createWhiteTexture()) {
            if (outError) *outError = "Failed to create white texture resource";
            return false;
        }

        DescriptorSetLayoutCreateInfo descLayoutInfo;
        descLayoutInfo.flags = DescriptorBindingFlags::None; // Explicitly no bindless
        descLayoutInfo.bindings.push_back(
            DescriptorBinding::CombinedImageSampler(0, ShaderStage::Fragment)
        );
        auto descResult = RhiDescriptorSetLayout::create(m_device, descLayoutInfo);
        if (!descResult) return false;
        m_descriptorLayout = std::move(*descResult);

        if (!m_externalDescriptorPool) {
            auto poolInfo = DescriptorPoolCreateInfo::Standard(5000);
            poolInfo.allowFreeDescriptorSet = true;
            poolInfo.enableBindlessSupport = true; // Fix Vulkan descriptor allocation error
            auto poolResult = RhiDescriptorPool::create(m_device, poolInfo);
            if (!poolResult) return false;
            m_descriptorPool = std::move(*poolResult);
        }

        SamplerCreateInfo samplerInfo;
        samplerInfo.magFilter = Filter::Linear;
        samplerInfo.minFilter = Filter::Linear;
        samplerInfo.mipmapMode = Filter::Linear;
        samplerInfo.addressModeU = AddressMode::ClampToEdge;
        samplerInfo.addressModeV = AddressMode::ClampToEdge;
        samplerInfo.minLod = 0.0f;
        samplerInfo.maxLod = 16.0f;
        samplerInfo.anisotropyEnable = true; 
        samplerInfo.maxAnisotropy = 8.0f;
        samplerInfo.mipLodBias = 0.0f;
        
        auto samplerResult = RhiSampler::create(device, samplerInfo);
        if (!samplerResult) {
            if (outError) *outError = "Failed to create texture sampler";
            return false;
        }
        m_sampler = std::move(*samplerResult);

        DescriptorSetLayoutCreateInfo emptyLayoutInfo; 
        auto emptyLayoutRes = RhiDescriptorSetLayout::create(m_device, emptyLayoutInfo);
        if (emptyLayoutRes) {
            m_emptyDescriptorLayout = std::move(*emptyLayoutRes);
            cwrhi::RhiDescriptorPool* poolToUse = m_externalDescriptorPool ? m_externalDescriptorPool : m_descriptorPool.get();
            auto emptySetRes = poolToUse->allocate(m_emptyDescriptorLayout.get());
            if (emptySetRes) {
                m_emptyDescriptorSet = std::move(*emptySetRes);
            }
        }

        if (m_descriptorLayout) {
            cwrhi::RhiDescriptorPool* poolToUse = m_externalDescriptorPool ? m_externalDescriptorPool : m_descriptorPool.get();
            if (poolToUse) {
                auto setResult = poolToUse->allocate(m_descriptorLayout.get());
                if (setResult) {
                    m_whiteDescriptorSet = std::move(*setResult);
                    m_whiteDescriptorSet->updateCombinedImageSampler(0, m_whiteTexture.get(), m_sampler.get());
                }
            }
        }

        return true;
    }

    void shutdown() {
        clearCache();
        m_textureSets.clear();
        m_whiteDescriptorSet.reset();
        m_emptyDescriptorSet.reset();
        m_emptyDescriptorLayout.reset();
        m_sampler.reset();
        m_descriptorPool.reset();
        m_descriptorLayout.reset();
        m_whiteTexture.reset();
    }

    void prepareTextures(RhiCommandBuffer* cmd, const std::vector<VulkanDrawCommand>* layerBuckets, size_t layerCount) {
        if (!cmd) return;
        
        if (m_whiteTexture && m_whiteTexture->getCurrentLayout() != ImageLayout::ShaderReadOnly) {
            cmd->imageBarrier(m_whiteTexture.get(),
                              PipelineStage::TopOfPipe, PipelineStage::FragmentShader,
                              AccessFlags::None, AccessFlags::ShaderRead,
                              m_whiteTexture->getCurrentLayout(), ImageLayout::ShaderReadOnly,
                              0, m_whiteTexture->getMipLevels(), 0, m_whiteTexture->getArrayLayers());
            m_whiteTexture->setCurrentLayout(ImageLayout::ShaderReadOnly);
        }

        for (size_t i = 0; i < layerCount; ++i) {
            const auto& bucket = layerBuckets[i];
            for (const auto& dc : bucket) {
                 if (dc.texture) {
                    // Start of Validation Fix
                    if (dc.texture->getCurrentLayout() == ImageLayout::ColorAttachment) {
                        // Trust implicit transition from RenderPass
                        dc.texture->setCurrentLayout(ImageLayout::ShaderReadOnly);
                    }
                    else if (dc.texture->getCurrentLayout() != ImageLayout::ShaderReadOnly) {
                        cmd->imageBarrier(dc.texture,
                                          PipelineStage::TopOfPipe, PipelineStage::FragmentShader,
                                          AccessFlags::None, AccessFlags::ShaderRead,
                                          dc.texture->getCurrentLayout(), ImageLayout::ShaderReadOnly,
                                          0, dc.texture->getMipLevels(), 0, dc.texture->getArrayLayers());
                        dc.texture->setCurrentLayout(ImageLayout::ShaderReadOnly);
                    }
                    // End of Validation Fix
                }
            }
        }
    }

    void invalidateBinding() { m_currentTexture = nullptr; }

    bool bindTexture(RhiCommandBuffer* cmd, RhiPipelineLayout* layout, RhiTexture* texture) {
        RhiTexture* resolvedTexture = texture ? texture : m_whiteTexture.get();

        // 1. Validate Texture View
        if (!resolvedTexture || !resolvedTexture->getDefaultView()) {
            resolvedTexture = m_whiteTexture.get();
        }

        // 2. Check if already bound
        if (resolvedTexture == m_currentTexture) return true;

        if (resolvedTexture == m_whiteTexture.get() && m_whiteDescriptorSet && m_whiteDescriptorSet->getNative()) {
             std::vector<void*> sets = { m_whiteDescriptorSet->getNative() };
             cmd->bindDescriptorSets(PipelineBindPoint::Graphics, layout, 0, sets, {});
             m_currentTexture = resolvedTexture;
             return true;
        }

        auto it = m_textureSets.find(resolvedTexture);
        void* currentView = resolvedTexture->getDefaultView();

        // 2. Validation Check: If view changed (recreated), invalidate cache
        if (it != m_textureSets.end() && it->second.textureView != currentView) {
             m_lruList.erase(it->second.lruIterator); // Remove from LRU
             if (it->second.descriptorSet) {
                 auto sharedSet = std::make_shared<std::unique_ptr<cwrhi::RhiDescriptorSet>>(std::move(it->second.descriptorSet));
                 m_device->pushToDeletionQueueDeferred([sharedSet]() { sharedSet->reset(); });
             }
             m_textureSets.erase(it);
             it = m_textureSets.end();
        }

        // 3. Cache Miss: Create new set
        if (it == m_textureSets.end()) {
            // Eviction Policy: LRU
            if (m_textureSets.size() >= 512) {
                // Remove Least Recently Used (Back of list)
                RhiTexture* lruTexture = m_lruList.back();
                auto evictIt = m_textureSets.find(lruTexture);
                if (evictIt != m_textureSets.end()) {
                    if (evictIt->second.descriptorSet) {
                         auto sharedSet = std::make_shared<std::unique_ptr<cwrhi::RhiDescriptorSet>>(std::move(evictIt->second.descriptorSet));
                         m_device->pushToDeletionQueueDeferred([sharedSet]() { sharedSet->reset(); });
                    }
                    m_textureSets.erase(evictIt);
                }
                m_lruList.pop_back();
            }

            cwrhi::RhiDescriptorPool* poolToUse = m_externalDescriptorPool ? m_externalDescriptorPool : m_descriptorPool.get();
            auto setResult = poolToUse->allocate(m_descriptorLayout.get());
            if (setResult) {
                auto set = std::move(*setResult);
                set->updateCombinedImageSampler(0, resolvedTexture, m_sampler.get());
                
                // Add to LRU (Front)
                m_lruList.push_front(resolvedTexture);
                
                CachedDescriptorSet cached;
                cached.descriptorSet = std::move(set);
                cached.textureView = currentView;
                cached.lruIterator = m_lruList.begin();
                
                m_textureSets[resolvedTexture] = std::move(cached);
                it = m_textureSets.find(resolvedTexture);
            }
        } 
        else {
            // 4. Cache Hit: Move to Front (Most Recently Used)
            m_lruList.splice(m_lruList.begin(), m_lruList, it->second.lruIterator);
            it->second.lruIterator = m_lruList.begin();
        }

        if (it != m_textureSets.end() && it->second.descriptorSet && it->second.descriptorSet->getNative()) {
            std::vector<void*> sets = { it->second.descriptorSet->getNative() };
            cmd->bindDescriptorSets(PipelineBindPoint::Graphics, layout, 0, sets, {});
            m_currentTexture = resolvedTexture;
            return true;
        }

        // Fallback
        if (m_whiteDescriptorSet && m_whiteDescriptorSet->getNative()) {
             std::vector<void*> sets = { m_whiteDescriptorSet->getNative() };
             cmd->bindDescriptorSets(PipelineBindPoint::Graphics, layout, 0, sets, {});
             m_currentTexture = m_whiteTexture.get();
             return true;
        }

        return false;
    }

    void clearCache() {
        for (auto& entry : m_textureSets) {
            if (entry.second.descriptorSet) {
                auto sharedSet = std::make_shared<std::unique_ptr<cwrhi::RhiDescriptorSet>>(std::move(entry.second.descriptorSet));
                m_device->pushToDeletionQueueDeferred([sharedSet]() { sharedSet->reset(); });
            }
        }
        m_textureSets.clear();
        m_lruList.clear();
    }

    void bindEmptySets(RhiCommandBuffer* cmd, RhiPipelineLayout* layout) {
        if (m_emptyDescriptorSet && m_emptyDescriptorSet->getNative()) {
            std::vector<void*> emptySets = { m_emptyDescriptorSet->getNative() };
            cmd->bindDescriptorSets(PipelineBindPoint::Graphics, layout, 1, emptySets, {}); 
            cmd->bindDescriptorSets(PipelineBindPoint::Graphics, layout, 2, emptySets, {}); 
        }
    }

    cwrhi::RhiDescriptorSetLayout* getDescriptorLayout() const { return m_descriptorLayout.get(); }
    cwrhi::RhiDescriptorSetLayout* getEmptyDescriptorLayout() const { return m_emptyDescriptorLayout.get(); }
    cwrhi::RhiSampler* getSampler() const { return m_sampler.get(); }
    cwrhi::SharedHandle<cwrhi::RhiTexture> getWhiteTexture() const { return m_whiteTexture; }
    
    void resetState() {
        m_currentTexture = nullptr;
        // Logic removed: We no longer clear cache on size > 512. LRU handles eviction.
    }

private:
    bool createWhiteTexture() {
        static constexpr uint8_t white[4] = {255, 255, 255, 255};
        TextureCreateInfo texInfo;
        texInfo.width = 1; texInfo.height = 1;
        texInfo.format = Format::RGBA8_UNORM;
        texInfo.usage = TextureUsage::Sampled | TextureUsage::TransferDst;
        texInfo.debugName = "UIWhiteTexture";
        texInfo.initialData = white;
        auto texResult = RhiTexture::create(m_device, texInfo);
        if (!texResult) return false;
        m_whiteTexture = SharedHandle<RhiTexture>(std::move(*texResult));
        FAssetTracker::WhitePlaceholderTexture = m_whiteTexture;
        return true;
    }

    cwrhi::RhiDevice* m_device = nullptr;
    cwrhi::SharedHandle<cwrhi::RhiTexture> m_whiteTexture;
    cwrhi::Handle<cwrhi::RhiSampler> m_sampler;
    cwrhi::Handle<cwrhi::RhiDescriptorSetLayout> m_descriptorLayout;
    cwrhi::Handle<cwrhi::RhiDescriptorPool> m_descriptorPool;
    cwrhi::RhiDescriptorPool* m_externalDescriptorPool = nullptr;
    cwrhi::Handle<cwrhi::RhiDescriptorSetLayout> m_emptyDescriptorLayout;
    cwrhi::Handle<cwrhi::RhiDescriptorSet> m_emptyDescriptorSet;
    std::unique_ptr<cwrhi::RhiDescriptorSet> m_whiteDescriptorSet;

    struct CachedDescriptorSet {
        std::unique_ptr<cwrhi::RhiDescriptorSet> descriptorSet;
        void* textureView = nullptr;
        std::list<cwrhi::RhiTexture*>::iterator lruIterator; 
    };
    std::unordered_map<cwrhi::RhiTexture*, CachedDescriptorSet> m_textureSets;
    std::list<cwrhi::RhiTexture*> m_lruList;
    cwrhi::RhiTexture* m_currentTexture = nullptr;
};

} // namespace Engivix::UI




