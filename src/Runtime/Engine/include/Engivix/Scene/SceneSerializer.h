#pragma once
#include "Engivix/Core.h"
#include "Engivix/Scene/Scene.h"
#include <string>
#include <memory>

namespace Engivix {

    class ENGIVIX_API SceneSerializer
    {
    public:
        SceneSerializer(const std::shared_ptr<Scene>& scene);

        void Serialize(const std::string& filepath);
        bool Deserialize(const std::string& filepath);

    private:
        std::shared_ptr<Scene> m_Scene;
    };

}
