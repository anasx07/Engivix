#pragma once

#include "Engivix/Core.h"
#include "Engivix/Core/Ref.h"
#include "Engivix/Core/Asset.h"
#include <string>
#include <vector>
#include <utility>
#include <glm/glm.hpp>

namespace Engivix {

    class AnimationClip;
    class Skeleton;

    struct BlendSample2D {
        glm::vec2 Position = glm::vec2(0.0f); // (X = Direction [-180, 180], Y = Speed [0, Max])
        Ref<AnimationClip> Animation = nullptr;
        std::string AnimationPath = "";
        float PlaybackRate = 1.0f;
    };

    struct BlendTriangle {
        int Indices[3] = { -1, -1, -1 };
    };

    struct BlendWeightedSample {
        int SampleIndex = -1;
        float Weight = 0.0f;
    };

    class ENGIVIX_API BlendSpace2D : public Asset {
    public:
        BlendSpace2D() = default;
        ~BlendSpace2D() override = default;

        std::string Name = "NewBlendSpace2D";
        std::string FilePath = "";

        // Axis configuration
        std::string XAxisName = "Direction";
        float XMin = -180.0f;
        float XMax = 180.0f;
        bool XWrap = true; // Angle wrapping for direction [-180, 180]

        std::string YAxisName = "Speed";
        float YMin = 0.0f;
        float YMax = 10.0f;

        std::vector<BlendSample2D> Samples;
        std::vector<BlendTriangle> Triangles;

        // Sample management
        int AddSample(const glm::vec2& position, Ref<AnimationClip> clip, const std::string& path = "", float playbackRate = 1.0f);
        void AddSampleWrapped(float directionAngle, float speed, Ref<AnimationClip> clip, const std::string& path = "", float playbackRate = 1.0f);
        bool RemoveSample(int index);
        void ClearSamples();

        // Triangle management
        void AddTriangle(int i0, int i1, int i2);
        void ClearTriangles();

        /**
         * Automatically constructs Delaunay triangulation across all 2D samples.
         */
        void AutoTriangulate();

        /**
         * Evaluates barycentric weights for an input coordinate (X = Direction, Y = Speed).
         * Returns active samples with non-zero weights summing strictly to 1.0.
         */
        std::vector<BlendWeightedSample> EvaluateWeights(const glm::vec2& input) const;
        std::vector<BlendWeightedSample> EvaluateWeights(float direction, float speed) const {
            return EvaluateWeights(glm::vec2(direction, speed));
        }

        // Serialization
        bool SaveToFile(const std::string& filepath) const;
        bool LoadFromFile(const std::string& filepath, Ref<Skeleton> skeleton = nullptr);
        static Ref<BlendSpace2D> CreateFromFile(const std::string& filepath, Ref<Skeleton> skeleton = nullptr);
    };

} // namespace Engivix
