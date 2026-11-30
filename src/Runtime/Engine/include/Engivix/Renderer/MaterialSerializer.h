#pragma once
#include "Engivix/Core/Ref.h"
#include "Engivix/Core/RefCounted.h"
#include "Engivix/Renderer/Material.h"
#include <nlohmann/json.hpp>
#include <string>

namespace Engivix::UI { class Graph; }

namespace Engivix {

    class ENGIVIX_API MaterialSerializer {
    public:
        static constexpr uint32_t CURRENT_MATERIAL_COMPILER_VERSION = 3;

        static void Serialize(const std::string& filePath, const Ref<MaterialAsset>& material, const Engivix::UI::Graph* graph = nullptr);
        static bool Deserialize(const std::string& filePath, Ref<MaterialAsset>& material, Engivix::UI::Graph* graph = nullptr);

        static bool Deserialize(const std::string& filePath, std::shared_ptr<MaterialAsset>& material, Engivix::UI::Graph* graph = nullptr) {
            Ref<MaterialAsset> refMat = material ? material.get() : nullptr;
            bool result = Deserialize(filePath, refMat, graph);
            if (result && refMat) {
                if (!material || material.get() != refMat.GetPtr()) {
                    refMat->Reference();
                    material = std::shared_ptr<MaterialAsset>(refMat.GetPtr(), [](MaterialAsset* p) {
                        if (p && p->Unreference()) delete p;
                    });
                }
            }
            return result;
        }
    };

}
