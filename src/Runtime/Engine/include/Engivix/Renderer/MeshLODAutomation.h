#pragma once

#include "Engivix/Core.h"
#include "Engivix/Scene/Entity.h"
#include <string>
#include <vector>

namespace Engivix {

    class ENGIVIX_API MeshLODAutomation {
    public:
        static bool GenerateAndAssign(
            Entity entity,
            const std::string& meshPath,
            const std::vector<float>& ratios = { 0.60f, 0.35f, 0.15f },
            const std::vector<float>& distances = { 15.0f, 35.0f, 60.0f }
        );
    };

}
