#pragma once

#include "Engivix/Core.h"
#include <memory>
#include <string>
#include <glm/glm.hpp>
#include "EngivixUI/Runtime/Core/Base/SWidget.h"

namespace Engivix {
    class EditorUI;
    class ENG_EDITOR_CORE_API PrimitivesPanel {
    public:
        static Ref<Engivix::UI::SWidget> Build(EditorUI* editor);
        static void SpawnActorAt(const std::string& actorId, const glm::vec3& spawnPos, EditorUI* editor);
    };
}
