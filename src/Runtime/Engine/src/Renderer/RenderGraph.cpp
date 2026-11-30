#include "Engivix/Renderer/RenderGraph.h"
#include "Engivix/Renderer/GraphicsAPI.h"
#include "Engivix/Renderer/RenderCommand.h"
#include "Engivix/Core/Log.h"
#include <algorithm>
#include <queue>
#include <set>
#include <mutex>
#include <utility>

namespace Engivix {

    RenderGraphResourcePool& RenderGraphResourcePool::Get() {
        static RenderGraphResourcePool instance;
        return instance;
    }

    std::pair<uint32_t, uint32_t> RenderGraphResourcePool::Lease(const RGTextureDesc& desc, uint32_t frameIndex) {
        std::lock_guard<std::mutex> lock(m_Mutex);

        for (auto& entry : m_Pool) {
            if (!entry.InUse && IsCompatible(entry.Desc, desc)) {
                entry.InUse = true;
                entry.LastFrameUsed = frameIndex;
                return { entry.TextureID, entry.FBO };
            }
        }

        // Create new
        Entry entry;
        entry.Desc = desc;
        entry.InUse = true;
        entry.LastFrameUsed = frameIndex;

        GraphicsAPI::CreateTextures(GL_TEXTURE_2D, 1, &entry.TextureID);
        GraphicsAPI::BindTexture(GL_TEXTURE_2D, entry.TextureID);

        if (desc.IsDepth) {
            GraphicsAPI::TexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24,
                (int)desc.Width, (int)desc.Height, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
            GraphicsAPI::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            GraphicsAPI::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            GraphicsAPI::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            GraphicsAPI::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        } else {
            GraphicsAPI::TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8,
                (int)desc.Width, (int)desc.Height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            GraphicsAPI::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            GraphicsAPI::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            GraphicsAPI::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            GraphicsAPI::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }

        GraphicsAPI::CreateFramebuffers(1, &entry.FBO);
        GraphicsAPI::BindFramebuffer(GL_FRAMEBUFFER, entry.FBO);
        if (desc.IsDepth) {
            GraphicsAPI::FramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
                GL_TEXTURE_2D, entry.TextureID, 0);
            GLenum dbNone = GL_NONE;
            GraphicsAPI::DrawBuffer(dbNone);
            GraphicsAPI::ReadBuffer(dbNone);
        } else {
            GraphicsAPI::FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                GL_TEXTURE_2D, entry.TextureID, 0);
        }
        GraphicsAPI::BindFramebuffer(GL_FRAMEBUFFER, 0);

        m_Pool.push_back(entry);
        return { entry.TextureID, entry.FBO };
    }

    void RenderGraphResourcePool::Release(uint32_t textureID, uint32_t fbo, const RGTextureDesc&) {
        std::lock_guard<std::mutex> lock(m_Mutex);
        for (auto& entry : m_Pool) {
            if (entry.TextureID == textureID && entry.FBO == fbo) {
                entry.InUse = false;
                return;
            }
        }
    }

    void RenderGraphResourcePool::Tick(uint32_t currentFrame) {
        std::lock_guard<std::mutex> lock(m_Mutex);
        const uint32_t maxAge = 60;
        // Guard against underflow if currentFrame is less than maxAge
        auto it = std::remove_if(m_Pool.begin(), m_Pool.end(), [currentFrame, maxAge](Entry& entry) {
            if (!entry.InUse && (currentFrame > entry.LastFrameUsed) && (currentFrame - entry.LastFrameUsed > maxAge)) {
                if (entry.TextureID) {
                    GraphicsAPI::DeleteTextures(1, &entry.TextureID);
                }
                if (entry.FBO) {
                    GraphicsAPI::DeleteFramebuffers(1, &entry.FBO);
                }
                return true;
            }
            return false;
        });
        m_Pool.erase(it, m_Pool.end());
    }

    void RenderGraphResourcePool::Clear() {
        std::lock_guard<std::mutex> lock(m_Mutex);
        for (auto& entry : m_Pool) {
            if (entry.TextureID) {
                GraphicsAPI::DeleteTextures(1, &entry.TextureID);
            }
            if (entry.FBO) {
                GraphicsAPI::DeleteFramebuffers(1, &entry.FBO);
            }
        }
        m_Pool.clear();
    }

    bool RenderGraphResourcePool::IsCompatible(const RGTextureDesc& a, const RGTextureDesc& b) {
        return a.Width == b.Width &&
               a.Height == b.Height &&
               a.Samples == b.Samples &&
               a.IsDepth == b.IsDepth;
    }


    RenderGraph::RenderGraph() {
        m_NextHandle = 1;
        m_BackbufferHandle = RG_INVALID_HANDLE;
    }

    void RenderGraph::Reset() {
        for (auto& [handle, res] : m_Resources) {
            if (!res.Imported && res.TransientID) {
                FreeTransientResource(res);
            }
        }
        m_Resources.clear();
        m_Passes.clear();
        m_ExecutionOrder.clear();
        m_NextHandle = 1;
        m_BackbufferHandle = RG_INVALID_HANDLE;
        m_Compiled = false;
    }

    RenderGraph::~RenderGraph() {
        for (auto& [handle, res] : m_Resources) {
            if (!res.Imported && res.TransientID) {
                FreeTransientResource(res);
            }
        }
    }

    RGHandle RenderGraph::ImportTexture(const std::string& name, uint32_t externalID, uint32_t width, uint32_t height) {
        RGHandle h = m_NextHandle++;
        RGResource res;
        res.Name = name;
        res.Type = RGResourceType::Texture;
        res.Imported = true;
        res.ExternalID = externalID;
        res.Desc.Width = width;
        res.Desc.Height = height;
        m_Resources[h] = res;

        if (externalID == 0) {
            m_BackbufferHandle = h;
        }
        return h;
    }

    RGHandle RenderGraph::CreateTexture(const std::string& name, const RGTextureDesc& desc) {
        RGHandle h = m_NextHandle++;
        RGResource res;
        res.Name = name;
        res.Type = RGResourceType::Texture;
        res.Imported = false;
        res.Desc = desc;
        m_Resources[h] = res;
        return h;
    }

    void RenderGraph::AddPass(const RGPass& pass) {
        m_Passes.push_back(pass);
    }

    void RenderGraph::FindResourceLifetimes() {
        for (auto& [handle, res] : m_Resources) {
            res.FirstUsePass = ~0u;
            res.LastUsePass = 0;
        }
        for (uint32_t execIdx = 0; execIdx < m_ExecutionOrder.size(); ++execIdx) {
            uint32_t passIdx = m_ExecutionOrder[execIdx];
            const auto& pass = m_Passes[passIdx];
            for (auto h : pass.Reads) {
                auto& res = GetResource(h);
                res.FirstUsePass = std::min(res.FirstUsePass, execIdx);
                res.LastUsePass = std::max(res.LastUsePass, execIdx);
            }
            for (auto h : pass.Writes) {
                auto& res = GetResource(h);
                res.FirstUsePass = std::min(res.FirstUsePass, execIdx);
                res.LastUsePass = std::max(res.LastUsePass, execIdx);
            }
        }
    }

    std::vector<uint32_t> RenderGraph::TopologicalSort() {
        size_t N = m_Passes.size();
        if (N == 0) return {};

        std::vector<std::set<uint32_t>> adjacency(N);
        std::vector<int> inDegree(N, 0);

        // Build edges based on RAW, WAR, and WAW hazard dependencies
        for (size_t i = 0; i < N; ++i) {
            const auto& passI = m_Passes[i];
            for (size_t j = i + 1; j < N; ++j) {
                const auto& passJ = m_Passes[j];
                bool depends = false;

                // 1. RAW: i writes, j reads
                for (auto wh : passI.Writes) {
                    for (auto rh : passJ.Reads) {
                        if (wh == rh) {
                            depends = true;
                            break;
                        }
                    }
                    if (depends) break;
                }

                // 2. WAR: i reads, j writes
                if (!depends) {
                    for (auto rh : passI.Reads) {
                        for (auto wh : passJ.Writes) {
                            if (rh == wh) {
                                depends = true;
                                break;
                            }
                        }
                        if (depends) break;
                    }
                }

                // 3. WAW: i writes, j writes
                if (!depends) {
                    for (auto whI : passI.Writes) {
                        for (auto whJ : passJ.Writes) {
                            if (whI == whJ) {
                                depends = true;
                                break;
                            }
                        }
                        if (depends) break;
                    }
                }

                if (depends) {
                    if (adjacency[i].insert((uint32_t)j).second) {
                        inDegree[j]++;
                    }
                }
            }
        }

        // Kahn's algorithm
        std::queue<uint32_t> q;
        for (size_t i = 0; i < N; ++i) {
            if (inDegree[i] == 0) q.push((uint32_t)i);
        }

        std::vector<uint32_t> order;
        while (!q.empty()) {
            uint32_t u = q.front(); q.pop();
            order.push_back(u);
            for (uint32_t v : adjacency[u]) {
                if (--inDegree[v] == 0) q.push(v);
            }
        }

        ENG_CHECK(order.size() == N, "RenderGraph: Cycle detected in dependency graph!");

        return order;
    }

    void RenderGraph::AllocateTransientResource(RGResource& res) {
        if (res.Type != RGResourceType::Texture) return;
        if (res.TransientID != 0) return; // Already leased/allocated

        auto [textureID, fbo] = RenderGraphResourcePool::Get().Lease(res.Desc, m_CurrentFrame);
        res.TransientID = textureID;
        res.TransientFBO = fbo;
    }

    void RenderGraph::FreeTransientResource(RGResource& res) {
        if (!res.Imported && res.TransientID) {
            RenderGraphResourcePool::Get().Release(res.TransientID, res.TransientFBO, res.Desc);
            res.TransientID = 0;
            res.TransientFBO = 0;
        }
    }

    void RenderGraph::Compile() {
        if (m_Compiled) return;

        m_ExecutionOrder = TopologicalSort();
        FindResourceLifetimes();

        m_Compiled = true;
    }

    void RenderGraph::Execute(uint32_t frameIndex) {
        m_CurrentFrame = frameIndex;
        if (!m_Compiled) Compile();

        for (uint32_t execIdx = 0; execIdx < m_ExecutionOrder.size(); ++execIdx) {
            uint32_t passIdx = m_ExecutionOrder[execIdx];
            auto& pass = m_Passes[passIdx];

            // Allocate/lease transient resources whose FirstUsePass is execIdx
            for (auto h : pass.Reads) {
                auto& res = GetResource(h);
                if (!res.Imported && res.FirstUsePass == execIdx) {
                    AllocateTransientResource(res);
                }
            }
            for (auto h : pass.Writes) {
                auto& res = GetResource(h);
                if (!res.Imported && res.FirstUsePass == execIdx) {
                    AllocateTransientResource(res);
                }
            }

            // Passes manage their own framebuffer binding (transitional);
            // the graph provides topological ordering guarantees.
            // Future: graph owns FBO binding via transient resource management.
            pass.Execute(*this);

            // Free/return transient resources whose LastUsePass is execIdx
            for (auto h : pass.Reads) {
                auto& res = GetResource(h);
                if (!res.Imported && res.LastUsePass == execIdx) {
                    FreeTransientResource(res);
                }
            }
            for (auto h : pass.Writes) {
                auto& res = GetResource(h);
                if (!res.Imported && res.LastUsePass == execIdx) {
                    FreeTransientResource(res);
                }
            }
        }
    }

    uint32_t RenderGraph::GetTextureID(RGHandle handle) const {
        auto it = m_Resources.find(handle);
        if (it == m_Resources.end()) return 0;
        const auto& res = it->second;
        return res.Imported ? res.ExternalID : res.TransientID;
    }

    RGResource& RenderGraph::GetResource(RGHandle handle) {
        static RGResource s_Dummy;
        auto it = m_Resources.find(handle);
        return it != m_Resources.end() ? it->second : s_Dummy;
    }

    const RGResource& RenderGraph::GetResource(RGHandle handle) const {
        static RGResource s_Dummy;
        auto it = m_Resources.find(handle);
        return it != m_Resources.end() ? it->second : s_Dummy;
    }

    void RenderGraph::DumpGraph() const {
        ENG_CORE_INFO("=== RenderGraph ({}) passes ===", m_Passes.size());
        for (auto& [h, r] : m_Resources) {
            ENG_CORE_INFO("  Resource[{}] '{}' {} {}x{} first={} last={}",
                h, r.Name,
                r.Imported ? "imported" : "transient",
                r.Desc.Width, r.Desc.Height,
                r.FirstUsePass, r.LastUsePass);
        }
        ENG_CORE_INFO("  Execution Order:");
        for (auto idx : m_ExecutionOrder) {
            auto& pass = m_Passes[idx];
            std::string rds, wrs;
            for (auto h : pass.Reads) { auto it = m_Resources.find(h); if (it != m_Resources.end()) rds += it->second.Name + " "; }
            for (auto h : pass.Writes) { auto it = m_Resources.find(h); if (it != m_Resources.end()) wrs += it->second.Name + " "; }
            ENG_CORE_INFO("    [{}] {}  reads=[{}] writes=[{}]", idx, pass.Name, rds, wrs);
        }
    }

}
