#pragma once
#include "Engivix/Core.h"
#include "Engivix/UI/IGUI.h"
#include <string>
#include <memory>

namespace Engivix {

    class ENGIVIX_API IGUISerializer {
    public:
        static std::string Serialize(Ref<IGUIWidget> root);
        static Ref<IGUIWidget> Deserialize(const std::string& jsonStr);
    };

}