#pragma once

#include "Engivix/Core.h"
#include <string>

namespace Engivix {

    class Scene;
    class Skeleton;
    struct FootIKComponent;

    class ENGIVIX_API FootIKSystem {
    public:
        /**
         * Updates Foot IK for all entities in the scene that have FootIKComponent and AnimatorComponent.
         * Casts raycasts down to ground, resolves stair/slope heights, dips pelvis, and updates bone matrices.
         */
        static void Update(Scene* scene, float deltaTime);

        /**
         * Automatically detects and resolves Pelvis, Hip, Knee, and Foot bone names
         * for Mixamo, Unreal Engine, Unity, and Blender/Rigify skeleton naming conventions.
         */
        static bool AutoResolveBones(FootIKComponent& ikComp, const Skeleton& skeleton);
    };

} // namespace Engivix
