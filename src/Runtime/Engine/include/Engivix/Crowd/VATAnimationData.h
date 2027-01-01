#pragma once

#include "Engivix/Core.h"
#include "Engivix/Core/Ref.h"
#include <cstdint>
#include <glm/glm.hpp>
#include <string>
#include <vector>

namespace Engivix {

    class Scene;
    class Mesh;
    class AnimationClip;

    // Vertex Animation Texture (VAT) Instanced Crowd System
    // (Frostbite FC26 / UE5 MassEntity standard).
    // Renders thousands of animated crowd spectators in a SINGLE instanced GPU draw call
    // with zero per-agent CPU skinning or AnimatorComponent overhead.

    struct ENGIVIX_API VATClipTexture {
        uint32_t VertexCount = 0;   // Texture width
        uint32_t FrameCount = 0;    // Texture height
        float Duration = 1.0f;      // Clip length in seconds
        glm::vec3 BoundsMin{ 0.0f };
        glm::vec3 BoundsMax{ 0.0f };
        // Row-major [frame * VertexCount + vertex], storing delta position (xyz) + padding (w)
        std::vector<glm::vec4> PositionDeltas;

        bool IsValid() const noexcept {
            return VertexCount > 0 && FrameCount > 0 &&
                   PositionDeltas.size() == static_cast<size_t>(VertexCount) * static_cast<size_t>(FrameCount);
        }
    };

    // 96-byte GPU-friendly per-instance payload for instanced VAT rendering.
    struct alignas(16) ENGIVIX_API VATInstanceData {
        glm::mat4 WorldTransform{ 1.0f };
        // x = phaseOffset (0..1), y = playSpeed, z = clipRowStart, w = clipFrameCount
        glm::vec4 AnimParams{ 0.0f, 1.0f, 0.0f, 1.0f };
        // rgb = jersey/crowd tint, a = brightness scale
        glm::vec4 TintColor{ 1.0f, 1.0f, 1.0f, 1.0f };
    };

    class ENGIVIX_API VATBaker {
    public:
        // Bakes per-frame vertex positions relative to bindPosePositions into a VATClipTexture.
        static VATClipTexture BakeFromKeyframes(
            const std::vector<glm::vec3>& bindPosePositions,
            const std::vector<std::vector<glm::vec3>>& framePositions,
            float durationSeconds
        );

        // Bakes a real rigged Mesh + AnimationClip into a VATClipTexture by evaluating
        // the Animator across frameCount evenly spaced timestamps.
        static VATClipTexture BakeFromSkeletalClip(
            const Ref<Mesh>& mesh,
            const Ref<AnimationClip>& clip,
            uint32_t frameCount = 30
        );

        // Compact binary .exvat serialization ("EXVT" magic, v1 header + raw RGBA32F deltas).
        static bool SaveExvat(const std::string& filepath, const VATClipTexture& texture);
        static bool LoadExvat(const std::string& filepath, VATClipTexture& outTexture);

        // CPU bilinear frame interpolation matching EngineContent/Shaders/NVRHI/VATCrowd.hlsl.
        static glm::vec3 SamplePositionDelta(
            const VATClipTexture& texture,
            uint32_t vertexIndex,
            float normalizedTime
        );
    };

    class ENGIVIX_API CrowdBatchBuilder {
    public:
        // Gathers all active CrowdAgentComponent + TransformComponent entities in a Scene
        // into a flat GPU instance buffer suitable for 1 instanced draw call.
        static uint32_t BuildFromScene(
            Scene* scene,
            float elapsedTime,
            uint32_t clipFrameCount,
            std::vector<VATInstanceData>& outInstances
        );

        // Procedurally generates tiered stadium spectator seating rows facing pitchCenter,
        // with randomized cheering phase offsets and team jersey tints (e.g. 10,000 fans).
        static void GenerateStadiumCrowdGrid(
            uint32_t targetCount,
            const glm::vec3& pitchCenter,
            float innerRadius,
            float rowSpacing,
            float rowHeightStep,
            uint32_t rows,
            uint32_t clipFrameCount,
            std::vector<VATInstanceData>& outInstances,
            uint32_t seed = 1337u
        );
    };

}
