#include "Engivix/Crowd/VATAnimationData.h"
#include "Engivix/Crowd/CrowdComponents.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Renderer/Mesh.h"
#include "Engivix/Animation/SkeletalAnimation.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Core/VFS.h"
#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>

namespace Engivix {

    namespace {
        // Fast deterministic LCG for reproducible crowd seating & color variation.
        inline float NextFloat01(uint32_t& state) {
            state = state * 1664525u + 1013904223u;
            return static_cast<float>((state >> 8) & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
        }
    }

    VATClipTexture VATBaker::BakeFromKeyframes(
        const std::vector<glm::vec3>& bindPosePositions,
        const std::vector<std::vector<glm::vec3>>& framePositions,
        float durationSeconds
    ) {
        VATClipTexture tex{};
        if (bindPosePositions.empty() || framePositions.empty()) {
            return tex;
        }

        const uint32_t vertexCount = static_cast<uint32_t>(bindPosePositions.size());
        const uint32_t frameCount = static_cast<uint32_t>(framePositions.size());
        tex.VertexCount = vertexCount;
        tex.FrameCount = frameCount;
        tex.Duration = std::max(0.01f, durationSeconds);
        tex.PositionDeltas.resize(static_cast<size_t>(vertexCount) * static_cast<size_t>(frameCount), glm::vec4(0.0f));

        glm::vec3 bMin(1e9f);
        glm::vec3 bMax(-1e9f);
        for (uint32_t f = 0; f < frameCount; ++f) {
            const auto& frame = framePositions[f];
            const size_t rowOffset = static_cast<size_t>(f) * vertexCount;
            for (uint32_t v = 0; v < vertexCount; ++v) {
                const glm::vec3 pos = (v < frame.size()) ? frame[v] : bindPosePositions[v];
                const glm::vec3 delta = pos - bindPosePositions[v];
                tex.PositionDeltas[rowOffset + v] = glm::vec4(delta, 0.0f);
                bMin = glm::min(bMin, delta);
                bMax = glm::max(bMax, delta);
            }
        }
        tex.BoundsMin = bMin;
        tex.BoundsMax = bMax;
        return tex;
    }

    VATClipTexture VATBaker::BakeFromSkeletalClip(
        const Ref<Mesh>& mesh,
        const Ref<AnimationClip>& clip,
        uint32_t frameCount
    ) {
        VATClipTexture tex{};
        if (!mesh || !clip || frameCount == 0) {
            return tex;
        }
        const auto& vertices = mesh->GetVertices();
        auto skeleton = mesh->GetSkeleton();
        if (vertices.empty() || !skeleton) {
            ENG_CORE_WARN("[VATBaker] BakeFromSkeletalClip requires a non-empty rigged mesh with a skeleton.");
            return tex;
        }

        const uint32_t vertexCount = static_cast<uint32_t>(vertices.size());
        const float durationSec = std::max(0.05f, clip->GetDurationInSeconds());
        const float dt = (frameCount > 1) ? (durationSec / static_cast<float>(frameCount)) : 0.0f;

        std::vector<glm::vec3> bindPose(vertexCount);
        for (uint32_t v = 0; v < vertexCount; ++v) {
            bindPose[v] = vertices[v].Position;
        }

        std::vector<std::vector<glm::vec3>> frames(frameCount, std::vector<glm::vec3>(vertexCount));
        Animator animator(skeleton);
        animator.PlayAnimation(clip, true);

        for (uint32_t f = 0; f < frameCount; ++f) {
            if (f > 0) {
                animator.UpdateAnimation(dt);
            } else {
                animator.UpdateAnimation(0.0f);
            }
            const auto& boneMats = animator.GetFinalBoneMatrices();
            auto& outFrame = frames[f];
            for (uint32_t v = 0; v < vertexCount; ++v) {
                const Vertex& vert = vertices[v];
                glm::vec4 skinned(0.0f);
                float totalWeight = 0.0f;
                for (int bi = 0; bi < MAX_BONE_INFLUENCE; ++bi) {
                    const int id = vert.BoneIDs[bi];
                    const float w = vert.BoneWeights[bi];
                    if (id >= 0 && w > 0.0f && static_cast<size_t>(id) < boneMats.size()) {
                        skinned += (boneMats[static_cast<size_t>(id)] * glm::vec4(vert.Position, 1.0f)) * w;
                        totalWeight += w;
                    }
                }
                if (totalWeight > 1e-4f) {
                    outFrame[v] = glm::vec3(skinned) / totalWeight;
                } else {
                    outFrame[v] = vert.Position;
                }
            }
        }

        return BakeFromKeyframes(bindPose, frames, durationSec);
    }

    namespace {
        struct ExvatHeader {
            char Magic[4] = { 'E', 'X', 'V', 'T' };
            uint32_t Version = 1;
            uint32_t VertexCount = 0;
            uint32_t FrameCount = 0;
            float Duration = 1.0f;
            float BoundsMin[3] = { 0.0f, 0.0f, 0.0f };
            float BoundsMax[3] = { 0.0f, 0.0f, 0.0f };
        };
    }

    bool VATBaker::SaveExvat(const std::string& filepath, const VATClipTexture& texture) {
        if (filepath.empty() || !texture.IsValid()) {
            return false;
        }
        std::filesystem::path p(filepath);
        if (p.has_parent_path()) {
            std::error_code ec;
            std::filesystem::create_directories(p.parent_path(), ec);
        }

        std::ofstream out(filepath, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            ENG_CORE_WARN("[VATBaker] Failed to open '{}' for writing.", filepath);
            return false;
        }

        ExvatHeader h{};
        h.VertexCount = texture.VertexCount;
        h.FrameCount = texture.FrameCount;
        h.Duration = texture.Duration;
        h.BoundsMin[0] = texture.BoundsMin.x; h.BoundsMin[1] = texture.BoundsMin.y; h.BoundsMin[2] = texture.BoundsMin.z;
        h.BoundsMax[0] = texture.BoundsMax.x; h.BoundsMax[1] = texture.BoundsMax.y; h.BoundsMax[2] = texture.BoundsMax.z;

        out.write(reinterpret_cast<const char*>(&h), sizeof(h));
        out.write(reinterpret_cast<const char*>(texture.PositionDeltas.data()),
                  static_cast<std::streamsize>(texture.PositionDeltas.size() * sizeof(glm::vec4)));
        return out.good();
    }

    bool VATBaker::LoadExvat(const std::string& filepath, VATClipTexture& outTexture) {
        outTexture = VATClipTexture{};
        if (filepath.empty()) return false;

        std::vector<uint8_t> pakBytes;
        std::ifstream in(filepath, std::ios::binary);
        const bool fromDisk = in.is_open();
        if (!fromDisk) {
            if (!VFS::Exists(filepath)) return false;
            pakBytes = VFS::ReadFile(filepath);
            if (pakBytes.size() < sizeof(ExvatHeader)) return false;
        }

        size_t cursor = 0;
        auto readBytes = [&](void* dst, size_t n) -> bool {
            if (fromDisk) {
                return static_cast<bool>(in.read(reinterpret_cast<char*>(dst), static_cast<std::streamsize>(n)));
            }
            if (cursor + n > pakBytes.size()) return false;
            std::memcpy(dst, pakBytes.data() + cursor, n);
            cursor += n;
            return true;
        };

        ExvatHeader h{};
        if (!readBytes(&h, sizeof(h))) return false;
        if (std::memcmp(h.Magic, "EXVT", 4) != 0 || h.Version != 1 || h.VertexCount == 0 || h.FrameCount == 0) {
            ENG_CORE_WARN("[VATBaker] Invalid .exvat header in '{}'.", filepath);
            return false;
        }

        const size_t totalEntries = static_cast<size_t>(h.VertexCount) * static_cast<size_t>(h.FrameCount);
        outTexture.VertexCount = h.VertexCount;
        outTexture.FrameCount = h.FrameCount;
        outTexture.Duration = std::max(0.01f, h.Duration);
        outTexture.BoundsMin = glm::vec3(h.BoundsMin[0], h.BoundsMin[1], h.BoundsMin[2]);
        outTexture.BoundsMax = glm::vec3(h.BoundsMax[0], h.BoundsMax[1], h.BoundsMax[2]);
        outTexture.PositionDeltas.resize(totalEntries);
        if (!readBytes(outTexture.PositionDeltas.data(), totalEntries * sizeof(glm::vec4))) {
            outTexture = VATClipTexture{};
            return false;
        }
        return true;
    }

    glm::vec3 VATBaker::SamplePositionDelta(
        const VATClipTexture& texture,
        uint32_t vertexIndex,
        float normalizedTime
    ) {
        if (!texture.IsValid() || vertexIndex >= texture.VertexCount) {
            return glm::vec3(0.0f);
        }

        // Wrap normalizedTime into [0, 1)
        float t = normalizedTime - std::floor(normalizedTime);
        if (t < 0.0f) t += 1.0f;

        const float fIdx = t * static_cast<float>(texture.FrameCount);
        const uint32_t f0 = static_cast<uint32_t>(std::floor(fIdx)) % texture.FrameCount;
        const uint32_t f1 = (f0 + 1u) % texture.FrameCount;
        const float frac = fIdx - std::floor(fIdx);

        const glm::vec3 d0 = glm::vec3(texture.PositionDeltas[static_cast<size_t>(f0) * texture.VertexCount + vertexIndex]);
        const glm::vec3 d1 = glm::vec3(texture.PositionDeltas[static_cast<size_t>(f1) * texture.VertexCount + vertexIndex]);
        return glm::mix(d0, d1, frac);
    }

    uint32_t CrowdBatchBuilder::BuildFromScene(
        Scene* scene,
        float elapsedTime,
        uint32_t clipFrameCount,
        std::vector<VATInstanceData>& outInstances
    ) {
        outInstances.clear();
        if (!scene) return 0;

        auto& reg = scene->GetRegistry();
        auto view = reg.view<CrowdAgentComponent, TransformComponent>();
        outInstances.reserve(view.size_hint());

        const float safeFrames = static_cast<float>(std::max<uint32_t>(1u, clipFrameCount));
        uint32_t count = 0;

        for (auto entity : view) {
            const auto& agent = view.get<CrowdAgentComponent>(entity);
            if (!agent.Active) continue;

            const auto& tc = view.get<TransformComponent>(entity);
            VATInstanceData inst{};
            inst.WorldTransform = scene->GetRenderTransform(entity);

            // Deterministic per-entity phase offset so agents never animate in robotic unison
            const uint32_t id = static_cast<uint32_t>(entity);
            const float phase = static_cast<float>((id * 2654435761u) & 0xFFFFu) / 65536.0f;
            const float speed = (agent.State == CrowdAgentState::Idle) ? 0.5f : 1.0f;
            inst.AnimParams = glm::vec4(std::fmod(phase + elapsedTime * speed, 1.0f), speed, 0.0f, safeFrames);
            inst.TintColor = glm::vec4(1.0f, 1.0f, 1.0f, 1.0f);
            outInstances.push_back(inst);
            ++count;
        }
        return count;
    }

    void CrowdBatchBuilder::GenerateStadiumCrowdGrid(
        uint32_t targetCount,
        const glm::vec3& pitchCenter,
        float innerRadius,
        float rowSpacing,
        float rowHeightStep,
        uint32_t rows,
        uint32_t clipFrameCount,
        std::vector<VATInstanceData>& outInstances,
        uint32_t seed
    ) {
        outInstances.clear();
        if (targetCount == 0 || rows == 0) return;
        outInstances.reserve(targetCount);

        const uint32_t perRow = (targetCount + rows - 1u) / rows;
        const float safeFrames = static_cast<float>(std::max<uint32_t>(1u, clipFrameCount));
        uint32_t rng = seed;

        constexpr float kTwoPi = 6.28318530718f;
        const glm::vec3 palette[4] = {
            { 0.90f, 0.22f, 0.24f }, // Home Red
            { 0.18f, 0.45f, 0.92f }, // Away Blue
            { 0.95f, 0.85f, 0.25f }, // Gold Scarf
            { 0.92f, 0.92f, 0.95f }  // White Shirt
        };

        for (uint32_t r = 0; r < rows && outInstances.size() < targetCount; ++r) {
            const float radius = innerRadius + static_cast<float>(r) * rowSpacing;
            const float y = pitchCenter.y + static_cast<float>(r) * rowHeightStep;
            const uint32_t rowCount = std::min<uint32_t>(perRow, targetCount - static_cast<uint32_t>(outInstances.size()));

            for (uint32_t i = 0; i < rowCount; ++i) {
                const float angle = (static_cast<float>(i) / static_cast<float>(rowCount)) * kTwoPi;
                const float jitterR = (NextFloat01(rng) - 0.5f) * 0.25f;
                const glm::vec3 pos(
                    pitchCenter.x + std::cos(angle) * (radius + jitterR),
                    y,
                    pitchCenter.z + std::sin(angle) * (radius + jitterR)
                );

                // Face inward toward pitch center
                const float yaw = std::atan2(pitchCenter.x - pos.x, pitchCenter.z - pos.z);
                const float scale = 0.92f + NextFloat01(rng) * 0.18f;
                glm::mat4 world = glm::translate(glm::mat4(1.0f), pos);
                world = glm::rotate(world, yaw, glm::vec3(0.0f, 1.0f, 0.0f));
                world = glm::scale(world, glm::vec3(scale));

                const uint32_t colorIdx = static_cast<uint32_t>(NextFloat01(rng) * 4.0f) % 4u;
                const float shade = 0.85f + NextFloat01(rng) * 0.30f;

                VATInstanceData inst{};
                inst.WorldTransform = world;
                inst.AnimParams = glm::vec4(NextFloat01(rng), 0.8f + NextFloat01(rng) * 0.45f, 0.0f, safeFrames);
                inst.TintColor = glm::vec4(palette[colorIdx] * shade, 1.0f);
                outInstances.push_back(inst);
            }
        }
    }

}
