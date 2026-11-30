#pragma once
#include "Editor/EditorUI.h"
#include "Engivix/Scene/Entity.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"

namespace Engivix {
    class ComponentDrawers {
    public:
        static void DrawTransform(Entity entity, EditorUI* editor, std::shared_ptr<Engivix::UI::SVerticalBox> detailsContent);
        static void DrawTransformMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, std::shared_ptr<Engivix::UI::SVerticalBox> detailsContent);
        static void DrawTag(Entity entity, EditorUI* editor, std::shared_ptr<Engivix::UI::SVerticalBox> detailsContent);
        static void DrawMeshRenderer(Entity entity, EditorUI* editor, std::shared_ptr<Engivix::UI::SVerticalBox> detailsContent);
        static void DrawSpriteRenderer(Entity entity, EditorUI* editor, std::shared_ptr<Engivix::UI::SVerticalBox> detailsContent);
        static void DrawDirectionalLight(Entity entity, EditorUI* editor, std::shared_ptr<Engivix::UI::SVerticalBox> detailsContent);
        static void DrawPointLight(Entity entity, EditorUI* editor, std::shared_ptr<Engivix::UI::SVerticalBox> detailsContent);
        static void DrawCamera(Entity entity, EditorUI* editor, std::shared_ptr<Engivix::UI::SVerticalBox> detailsContent);
        static void DrawRigidbody2D(Entity entity, EditorUI* editor, std::shared_ptr<Engivix::UI::SVerticalBox> detailsContent);
        static void DrawCapsuleCollider(Entity entity, EditorUI* editor, std::shared_ptr<Engivix::UI::SVerticalBox> detailsContent);
        static void DrawRigidbody(Entity entity, EditorUI* editor, std::shared_ptr<Engivix::UI::SVerticalBox> detailsContent);
        static void DrawNativeScript(Entity entity, EditorUI* editor, std::shared_ptr<Engivix::UI::SVerticalBox> detailsContent);
        static void DrawSkySphere(Entity entity, EditorUI* editor, std::shared_ptr<Engivix::UI::SVerticalBox> detailsContent);
        static void DrawReflectionProbe(Entity entity, EditorUI* editor, std::shared_ptr<Engivix::UI::SVerticalBox> detailsContent);
        static void DrawUI(Entity entity, EditorUI* editor, std::shared_ptr<Engivix::UI::SVerticalBox> detailsContent);
        static void DrawBlueprint(Entity entity, EditorUI* editor, std::shared_ptr<Engivix::UI::SVerticalBox> detailsContent);
        static void DrawAddComponentButton(Entity entity, EditorUI* editor, std::shared_ptr<Engivix::UI::SVerticalBox> detailsContent);
    };
}
