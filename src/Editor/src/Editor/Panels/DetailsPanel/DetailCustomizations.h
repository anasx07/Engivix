#pragma once

#include "Engivix/Core.h"
#include <cmath>
#include <algorithm>
#include <memory>
#include <utility>
#include <vector>
#include <string>
#include "IDetailCustomization.h"
#include "DetailsPanel.h"
#include "Editor/EditorUI.h"
#include "Editor/UI/Widgets/EditorCommonWidgets.h"
#include "Engivix/Application.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/CommandHistory.h"
#include "Engivix/Scene/SceneCommands.h"
#include "Engivix/Scene/ComponentReflection.h"
#include "EngivixUI/Runtime/Widgets/Input/SNumberField.h"
#include "EngivixUI/Runtime/Widgets/Input/SCheckbox.h"
#include "EngivixUI/Runtime/Widgets/Input/SEditableText.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"

namespace Engivix {

    namespace DetailEditUtils {
        inline std::shared_ptr<Scene> ResolveScene(const std::weak_ptr<Scene>& weakScene) {
            if (auto s = weakScene.lock()) return s;
            if (Application::HasInstance() && Service<SceneManager>::IsRegistered()) {
                return Application::Get().GetActiveScene();
            }
            return nullptr;
        }

        template<typename Component>
        struct MultiEditSession {
            bool Active = false;
            std::vector<std::pair<entt::entity, Component>> Baselines;

            void CaptureIfIdle(const std::shared_ptr<Scene>& scene, const std::vector<entt::entity>& entities) {
                if (Active || !scene) return;
                Baselines.clear();
                Baselines.reserve(entities.size());
                auto& reg = scene->GetRegistry();
                for (entt::entity e : entities) {
                    if (reg.valid(e) && reg.all_of<Component>(e)) {
                        Baselines.emplace_back(e, reg.get<Component>(e));
                    }
                }
                Active = true;
            }

            void CommitAndReset(const std::shared_ptr<Scene>& scene, const std::string& description) {
                if (!Active || !scene) {
                    Active = false;
                    Baselines.clear();
                    return;
                }
                auto& reg = scene->GetRegistry();
                std::vector<std::shared_ptr<ICommand>> cmds;
                cmds.reserve(Baselines.size());
                for (const auto& [e, oldComp] : Baselines) {
                    if (reg.valid(e) && reg.all_of<Component>(e)) {
                        const auto& newComp = reg.get<Component>(e);
                        cmds.push_back(std::make_shared<ComponentReplaceCommand<Component>>(scene, e, oldComp, newComp));
                    }
                }
                Active = false;
                Baselines.clear();
                if (cmds.size() == 1) {
                    CommandHistory::ExecuteCommand(cmds[0]);
                } else if (cmds.size() > 1) {
                    CommandHistory::ExecuteCommand(std::make_shared<CompositeCommand>(std::move(cmds), description));
                }
            }
        };
    }

    class ENG_EDITOR_CORE_API TransformCustomization : public IDetailCustomization {
    public:
        void CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
        void CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
    };

    class ENG_EDITOR_CORE_API TagCustomization : public IDetailCustomization {
    public:
        void CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
        void CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
    };

    class ENG_EDITOR_CORE_API MeshRendererCustomization : public IDetailCustomization {
    public:
        void CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
        void CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
    };

    class ENG_EDITOR_CORE_API SkeletalMeshCustomization : public IDetailCustomization {
    public:
        void CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
    };

    class ENG_EDITOR_CORE_API AnimatorCustomization : public IDetailCustomization {
    public:
        void CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
    };

    class ENG_EDITOR_CORE_API SocketAttachmentCustomization : public IDetailCustomization {
    public:
        void CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
    };

    class ENG_EDITOR_CORE_API VATCrowdCustomization : public IDetailCustomization {
    public:
        void CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
    };

    class ENG_EDITOR_CORE_API RibbonTrailCustomization : public IDetailCustomization {
    public:
        void CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
    };

    class ENG_EDITOR_CORE_API VehicleAudioCustomization : public IDetailCustomization {
    public:
        void CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
    };

    class ENG_EDITOR_CORE_API ParticleEmitterCustomization : public IDetailCustomization {
    public:
        void CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
    };

    class ENG_EDITOR_CORE_API SpriteRendererCustomization : public IDetailCustomization {
    public:
        void CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
        void CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
    };

    class ENG_EDITOR_CORE_API DirectionalLightCustomization : public IDetailCustomization {
    public:
        void CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
        void CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
    };

    class ENG_EDITOR_CORE_API PointLightCustomization : public IDetailCustomization {
    public:
        void CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
        void CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
    };

    class ENG_EDITOR_CORE_API CameraCustomization : public IDetailCustomization {
    public:
        void CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
        void CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
    };

    class ENG_EDITOR_CORE_API Rigidbody2DCustomization : public IDetailCustomization {
    public:
        void CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
        void CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
    };

    class ENG_EDITOR_CORE_API CapsuleColliderCustomization : public IDetailCustomization {
    public:
        void CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
        void CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
    };

    class ENG_EDITOR_CORE_API BoxColliderCustomization : public IDetailCustomization {
    public:
        void CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
        void CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
    };

    class ENG_EDITOR_CORE_API SphereColliderCustomization : public IDetailCustomization {
    public:
        void CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
        void CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
    };

    class ENG_EDITOR_CORE_API RigidbodyCustomization : public IDetailCustomization {
    public:
        void CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
        void CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
    };

    class ENG_EDITOR_CORE_API NativeScriptCustomization : public IDetailCustomization {
    public:
        void CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
        void CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
    };

    class ENG_EDITOR_CORE_API SkySphereCustomization : public IDetailCustomization {
    public:
        void CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
        void CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
    };

    class ENG_EDITOR_CORE_API PostProcessVolumeCustomization : public IDetailCustomization {
    public:
        void CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
        void CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
    };

    class ENG_EDITOR_CORE_API ReflectionProbeCustomization : public IDetailCustomization {
    public:
        void CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
        void CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
    };

    class ENG_EDITOR_CORE_API UICustomization : public IDetailCustomization {
    public:
        void CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
        void CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
    };

    class ENG_EDITOR_CORE_API BlueprintCustomization : public IDetailCustomization {
    public:
        void CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
        void CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
    };

    class ENG_EDITOR_CORE_API AttributeSetCustomization : public IDetailCustomization {
    public:
        void CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
        void CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
    };

    class ENG_EDITOR_CORE_API AudioSourceCustomization : public IDetailCustomization {
    public:
        void CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
        void CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content) override;
    };

    // Helper for adding the "Add Component" button
    class ENG_EDITOR_CORE_API AddComponentCustomization {
    public:
        static void Draw(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> content);
        static void ShowMenu(Entity entity, EditorUI* editor, Ref<Engivix::UI::SWidget> anchor = nullptr);
    };

    class VehicleCustomization : public IDetailCustomization {
    public:
        void CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) override;
    };

    class ENG_EDITOR_CORE_API VehicleAICustomization : public IDetailCustomization {
    public:
        void CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) override;
    };

    class ENG_EDITOR_CORE_API PlayerStartCustomization : public IDetailCustomization {
    public:
        void CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) override;
    };

    class ENG_EDITOR_CORE_API RoadSplineCustomization : public IDetailCustomization {
    public:
        void CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) override;
        static int s_SelectedPointIndex;
        static entt::entity s_SelectedSplineEntity;
    };

    class ENG_EDITOR_CORE_API WorldStreamingCustomization : public IDetailCustomization {
    public:
        void CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) override;
    };

    template<typename Component>
    class GenericReflectionCustomization : public IDetailCustomization {
    public:
        void CustomizeDetails(Entity entity, EditorUI* editorUI, Ref<Engivix::UI::SVerticalBox> content) override {
            Scene* rawScene = entity ? entity.GetScene() : nullptr;
            std::shared_ptr<Scene> scenePtr;
            if (rawScene) {
                if (Application::HasInstance() && Service<SceneManager>::IsRegistered()) {
                    if (auto active = Application::Get().GetActiveScene(); active.get() == rawScene) {
                        scenePtr = active;
                    }
                }
                if (!scenePtr) {
                    scenePtr = std::shared_ptr<Scene>(rawScene, [](Scene*) {});
                }
            }
            CustomizeDetailsImpl({ entity.GetHandle() }, scenePtr, editorUI, content);
        }

        void CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editorUI, Ref<Engivix::UI::SVerticalBox> content) override {
            CustomizeDetailsImpl(entities, scene, editorUI, content);
        }

    private:
        inline std::string PrettifyIdentifier(std::string_view raw, bool stripComponentSuffix = false) {
            std::string_view s = raw;
            if (stripComponentSuffix && s.size() > 9 && s.ends_with("Component")) {
                s.remove_suffix(9);
            }
            if (s.empty()) return std::string(raw);

            std::string out;
            out.reserve(s.size() + 6);
            for (size_t i = 0; i < s.size(); ++i) {
                const char c = s[i];
                if (c == '_') {
                    if (!out.empty() && out.back() != ' ') out.push_back(' ');
                    continue;
                }
                if (i > 0) {
                    const unsigned char prev = static_cast<unsigned char>(s[i - 1]);
                    const unsigned char curr = static_cast<unsigned char>(c);
                    const unsigned char next = (i + 1 < s.size()) ? static_cast<unsigned char>(s[i + 1]) : 0;
                    const bool prevLowerOrDigit = std::islower(prev) || std::isdigit(prev);
                    const bool currUpper = std::isupper(curr);
                    const bool nextLower = next != 0 && std::islower(next);
                    if ((prevLowerOrDigit && currUpper) || (std::isupper(prev) && currUpper && nextLower)) {
                        if (!out.empty() && out.back() != ' ') out.push_back(' ');
                    }
                }
                if (out.empty()) {
                    out.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
                } else {
                    out.push_back(c);
                }
            }
            return out;
        }

        template<typename FieldType>
        static bool AreFieldValuesEqual(const FieldType& a, const FieldType& b) {
            if constexpr (std::is_same_v<FieldType, float> || std::is_same_v<FieldType, double>) {
                return std::abs(static_cast<double>(a) - static_cast<double>(b)) <= 1e-4;
            } else if constexpr (std::is_same_v<FieldType, glm::vec2> || std::is_same_v<FieldType, glm::vec3> || std::is_same_v<FieldType, glm::vec4>) {
                return glm::length(a - b) <= 1e-4f;
            } else if constexpr (requires(const FieldType& x, const FieldType& y) { static_cast<bool>(x == y); }) {
                return a == b;
            } else {
                return true;
            }
        }

        void CustomizeDetailsImpl(const std::vector<entt::entity>& rawEntities, std::shared_ptr<Scene> scene, EditorUI* editorUI, Ref<Engivix::UI::SVerticalBox> content) {
            using namespace Engivix::UI;
            std::weak_ptr<Scene> weakScene = scene;
            auto activeScene = DetailEditUtils::ResolveScene(weakScene);
            if (!activeScene) return;

            auto& reg = activeScene->GetRegistry();
            std::vector<entt::entity> validEntities;
            validEntities.reserve(rawEntities.size());
            for (entt::entity e : rawEntities) {
                if (reg.valid(e) && reg.all_of<Component>(e)) {
                    validEntities.push_back(e);
                }
            }
            if (validEntities.empty()) return;

            const bool isMulti = validEntities.size() > 1;
            const auto& firstComp = reg.get<Component>(validEntities.front());
            const Component defaultComp{};
            bool isPrefabOverride = false;
            if (!isMulti && reg.all_of<PrefabComponent>(validEntities.front())) {
                const auto& pf = reg.get<PrefabComponent>(validEntities.front());
                isPrefabOverride = pf.OverriddenComponents.contains(Component::GetTypeName());
            }
            auto fieldsContainer = SNew(SVerticalBox).spacing(6);

            bool isExpert = DetailsPanel::IsExpertMode(Component::GetTypeName());
            bool hasAdvancedFields = false;

            auto applyFieldLive = [](const std::shared_ptr<Scene>& s, const std::vector<entt::entity>& ids, const auto& fn) {
                auto& r = s->GetRegistry();
                for (entt::entity e : ids) {
                    if (r.valid(e) && r.all_of<Component>(e)) {
                        fn(r.get<Component>(e));
                        r.patch<Component>(e);
                    }
                }
            };

            Reflect::ForEachField<Component>([&](auto& field) {
                if (field.IsAdvanced) {
                    hasAdvancedFields = true;
                    if (!isExpert) return;
                }

                using FieldType = typename std::decay_t<decltype(field)>::ValueType;
                std::string fieldName = field.Name;
                std::string prettyFieldName = PrettifyIdentifier(fieldName, false);

                bool isMixed = false;
                if (isMulti) {
                    const auto& baselineVal = firstComp.*(field.Member);
                    for (size_t i = 1; i < validEntities.size(); ++i) {
                        const auto& otherVal = reg.get<Component>(validEntities[i]).*(field.Member);
                        if (!AreFieldValuesEqual(baselineVal, otherVal)) {
                            isMixed = true;
                            break;
                        }
                    }
                }

                auto fieldRow = SNew(SHorizontalBox);
                const bool isFieldModified = isPrefabOverride && !AreFieldValuesEqual(firstComp.*(field.Member), defaultComp.*(field.Member));
                std::string labelStr = isMixed ? (prettyFieldName + " *") : prettyFieldName;
                glm::vec4 labelColor = isMixed
                    ? glm::vec4(0.95f, 0.75f, 0.25f, 1.0f)
                    : (isFieldModified ? glm::vec4(0.35f, 0.72f, 1.0f, 1.0f) : editor::EditorColors::TextSecondary);
                auto labelWidget = Text(labelStr).fontSize(11).color(labelColor);
                if (isFieldModified) labelWidget.bold();
                labelWidget.widget->tooltip(isMixed
                    ? (fieldName + " (multiple values across selected entities)")
                    : (isFieldModified
                        ? (std::string(Component::GetTypeName()) + "." + fieldName + " (Prefab override)")
                        : (std::string(Component::GetTypeName()) + "." + fieldName)));
                fieldRow->addSlot(labelWidget).vCenter().basis(132.0f).grow(0.0f);

                if (field.IsReadOnly) {
                    if (isMixed) {
                        fieldRow->addSlot(Text("<Multiple Values>").fontSize(11).color(glm::vec4(0.95f, 0.75f, 0.25f, 1.0f))).vCenter().fill();
                    }
                    else if constexpr (std::is_same_v<FieldType, float> || std::is_same_v<FieldType, double>) {
                        fieldRow->addSlot(Text(std::to_string(firstComp.*(field.Member))).fontSize(11).color(editor::EditorColors::TextSecondary)).vCenter().fill();
                    }
                    else if constexpr (std::is_same_v<FieldType, bool>) {
                        fieldRow->addSlot(Text((firstComp.*(field.Member)) ? "True" : "False").fontSize(11).color(editor::EditorColors::TextSecondary)).vCenter().fill();
                    }
                    else if constexpr (std::is_same_v<FieldType, std::string>) {
                        fieldRow->addSlot(Text(firstComp.*(field.Member)).fontSize(11).color(editor::EditorColors::TextSecondary)).vCenter().fill();
                    }
                    else {
                        fieldRow->addSlot(Text("<ReadOnly>").fontSize(11).color(editor::EditorColors::TextSecondary)).vCenter().fill();
                    }
                }
                else if constexpr (std::is_same_v<FieldType, float>) {
                    auto session = std::make_shared<DetailEditUtils::MultiEditSession<Component>>();
                    float currentVal = firstComp.*(field.Member);
                    auto numField = SNew(SNumberField).value(currentVal)
                        .min(field.Min).max(field.Max)
                        .onValueChanged([weakScene, validEntities, applyFieldLive, session, member = field.Member](float v) {
                            if (auto s = DetailEditUtils::ResolveScene(weakScene)) {
                                session->CaptureIfIdle(s, validEntities);
                                applyFieldLive(s, validEntities, [&](Component& c) { c.*member = v; });
                            }
                        })
                        .onValueCommitted([weakScene, validEntities, applyFieldLive, session, member = field.Member, fieldName](float v) {
                            if (auto s = DetailEditUtils::ResolveScene(weakScene)) {
                                session->CaptureIfIdle(s, validEntities);
                                applyFieldLive(s, validEntities, [&](Component& c) { c.*member = v; });
                                session->CommitAndReset(s, std::string("Edit ") + Component::GetTypeName() + "." + fieldName);
                            }
                        });
                    fieldRow->addSlot(numField).fill();
                }
                else if constexpr (std::is_same_v<FieldType, double>) {
                    auto session = std::make_shared<DetailEditUtils::MultiEditSession<Component>>();
                    double currentVal = firstComp.*(field.Member);
                    auto numField = SNew(SNumberField).value(static_cast<float>(currentVal))
                        .min(field.Min).max(field.Max)
                        .onValueChanged([weakScene, validEntities, applyFieldLive, session, member = field.Member](float v) {
                            if (auto s = DetailEditUtils::ResolveScene(weakScene)) {
                                session->CaptureIfIdle(s, validEntities);
                                applyFieldLive(s, validEntities, [&](Component& c) { c.*member = static_cast<double>(v); });
                            }
                        })
                        .onValueCommitted([weakScene, validEntities, applyFieldLive, session, member = field.Member, fieldName](float v) {
                            if (auto s = DetailEditUtils::ResolveScene(weakScene)) {
                                session->CaptureIfIdle(s, validEntities);
                                applyFieldLive(s, validEntities, [&](Component& c) { c.*member = static_cast<double>(v); });
                                session->CommitAndReset(s, std::string("Edit ") + Component::GetTypeName() + "." + fieldName);
                            }
                        });
                    fieldRow->addSlot(numField).fill();
                }
                else if constexpr (std::is_same_v<FieldType, int> || std::is_same_v<FieldType, int32_t>) {
                    auto session = std::make_shared<DetailEditUtils::MultiEditSession<Component>>();
                    int currentVal = firstComp.*(field.Member);
                    auto numField = SNew(SNumberField).value(static_cast<float>(currentVal))
                        .min(field.Min).max(field.Max)
                        .onValueChanged([weakScene, validEntities, applyFieldLive, session, member = field.Member](float v) {
                            if (auto s = DetailEditUtils::ResolveScene(weakScene)) {
                                session->CaptureIfIdle(s, validEntities);
                                applyFieldLive(s, validEntities, [&](Component& c) { c.*member = static_cast<FieldType>(std::round(v)); });
                            }
                        })
                        .onValueCommitted([weakScene, validEntities, applyFieldLive, session, member = field.Member, fieldName](float v) {
                            if (auto s = DetailEditUtils::ResolveScene(weakScene)) {
                                session->CaptureIfIdle(s, validEntities);
                                applyFieldLive(s, validEntities, [&](Component& c) { c.*member = static_cast<FieldType>(std::round(v)); });
                                session->CommitAndReset(s, std::string("Edit ") + Component::GetTypeName() + "." + fieldName);
                            }
                        }).widget;
                    numField->type(SNumberField::EType::Integer);
                    fieldRow->addSlot(numField).fill();
                }
                else if constexpr (std::is_same_v<FieldType, uint32_t> || std::is_same_v<FieldType, uint64_t>) {
                    auto session = std::make_shared<DetailEditUtils::MultiEditSession<Component>>();
                    FieldType currentVal = firstComp.*(field.Member);
                    auto numField = SNew(SNumberField).value(static_cast<float>(currentVal))
                        .min(std::max(0.0f, field.Min)).max(field.Max)
                        .onValueChanged([weakScene, validEntities, applyFieldLive, session, member = field.Member](float v) {
                            if (auto s = DetailEditUtils::ResolveScene(weakScene)) {
                                session->CaptureIfIdle(s, validEntities);
                                applyFieldLive(s, validEntities, [&](Component& c) { c.*member = static_cast<FieldType>(std::max(0.0f, std::round(v))); });
                            }
                        })
                        .onValueCommitted([weakScene, validEntities, applyFieldLive, session, member = field.Member, fieldName](float v) {
                            if (auto s = DetailEditUtils::ResolveScene(weakScene)) {
                                session->CaptureIfIdle(s, validEntities);
                                applyFieldLive(s, validEntities, [&](Component& c) { c.*member = static_cast<FieldType>(std::max(0.0f, std::round(v))); });
                                session->CommitAndReset(s, std::string("Edit ") + Component::GetTypeName() + "." + fieldName);
                            }
                        }).widget;
                    numField->type(SNumberField::EType::Integer);
                    fieldRow->addSlot(numField).fill();
                }
                else if constexpr (std::is_same_v<FieldType, bool>) {
                    bool currentVal = firstComp.*(field.Member);
                    auto checkbox = SNew(SCheckbox).isChecked(currentVal)
                        .onChanged([weakScene, validEntities, applyFieldLive, member = field.Member, fieldName](bool b) {
                            if (auto s = DetailEditUtils::ResolveScene(weakScene)) {
                                DetailEditUtils::MultiEditSession<Component> session;
                                session.CaptureIfIdle(s, validEntities);
                                applyFieldLive(s, validEntities, [&](Component& c) { c.*member = b; });
                                session.CommitAndReset(s, std::string("Toggle ") + Component::GetTypeName() + "." + fieldName);
                            }
                        });
                    fieldRow->addSlot(checkbox).autoWidth().vCenter();
                }
                else if constexpr (std::is_same_v<FieldType, std::string>) {
                    std::string displayVal = isMixed ? std::string("<Multiple Values>") : (firstComp.*(field.Member));
                    auto textInput = SNew(SEditableText).text(displayVal)
                        .onTextCommitted([weakScene, validEntities, applyFieldLive, member = field.Member, fieldName](const std::string& txt) {
                            if (txt == "<Multiple Values>") return;
                            if (auto s = DetailEditUtils::ResolveScene(weakScene)) {
                                DetailEditUtils::MultiEditSession<Component> session;
                                session.CaptureIfIdle(s, validEntities);
                                applyFieldLive(s, validEntities, [&](Component& c) { c.*member = txt; });
                                session.CommitAndReset(s, std::string("Edit ") + Component::GetTypeName() + "." + fieldName);
                            }
                        });
                    fieldRow->addSlot(textInput).fill();
                }
                else if constexpr (std::is_same_v<FieldType, glm::vec2> || std::is_same_v<FieldType, glm::vec3> || std::is_same_v<FieldType, glm::vec4>) {
                    FieldType currentVal = firstComp.*(field.Member);
                    auto vecLayout = SNew(SHorizontalBox).spacing(4);
                    auto addComponentField = [&](const std::string& label, float val, int axisIdx) {
                        auto session = std::make_shared<DetailEditUtils::MultiEditSession<Component>>();
                        vecLayout->addSlot(Text(label).fontSize(10).color(editor::EditorColors::TextSecondary)).vCenter().autoWidth().p(2);
                        vecLayout->addSlot(
                            SNew(SNumberField).value(val)
                            .min(field.Min).max(field.Max)
                            .onValueChanged([weakScene, validEntities, applyFieldLive, session, member = field.Member, axisIdx](float v) {
                                if (auto s = DetailEditUtils::ResolveScene(weakScene)) {
                                    session->CaptureIfIdle(s, validEntities);
                                    applyFieldLive(s, validEntities, [&](Component& c) { (c.*member)[axisIdx] = v; });
                                }
                            })
                            .onValueCommitted([weakScene, validEntities, applyFieldLive, session, member = field.Member, axisIdx, fieldName](float v) {
                                if (auto s = DetailEditUtils::ResolveScene(weakScene)) {
                                    session->CaptureIfIdle(s, validEntities);
                                    applyFieldLive(s, validEntities, [&](Component& c) { (c.*member)[axisIdx] = v; });
                                    session->CommitAndReset(s, std::string("Edit ") + Component::GetTypeName() + "." + fieldName);
                                }
                            })
                        ).fill().p(2);
                    };
                    addComponentField("X", currentVal.x, 0);
                    addComponentField("Y", currentVal.y, 1);
                    if constexpr (std::is_same_v<FieldType, glm::vec3> || std::is_same_v<FieldType, glm::vec4>) {
                        addComponentField("Z", currentVal.z, 2);
                    }
                    if constexpr (std::is_same_v<FieldType, glm::vec4>) {
                        addComponentField("W", currentVal.w, 3);
                    }
                    fieldRow->addSlot(vecLayout).fill();
                }
                else if constexpr (std::is_same_v<FieldType, AssetHandle>) {
                    AssetHandle currentVal = firstComp.*(field.Member);
                    std::string handleStr = isMixed ? std::string("<Mixed>") : std::to_string(static_cast<uint64_t>(currentVal));
                    auto textInput = SNew(SEditableText).text(handleStr)
                        .onTextCommitted([weakScene, validEntities, applyFieldLive, member = field.Member, fieldName](const std::string& txt) {
                            if (txt == "<Mixed>") return;
                            uint64_t parsed = 0;
                            try {
                                parsed = std::stoull(txt);
                            } catch (...) {
                                return;
                            }
                            if (auto s = DetailEditUtils::ResolveScene(weakScene)) {
                                DetailEditUtils::MultiEditSession<Component> session;
                                session.CaptureIfIdle(s, validEntities);
                                applyFieldLive(s, validEntities, [&](Component& c) { c.*member = AssetHandle(parsed); });
                                session.CommitAndReset(s, std::string("Edit ") + Component::GetTypeName() + "." + fieldName);
                            }
                        });
                    fieldRow->addSlot(textInput).fill();
                }

                *fieldsContainer << vSlot().autoHeight().padding(0, 2)[ fieldRow ];
            });

            if (hasAdvancedFields) {
                auto toggleBtn = SNew(SButton)
                    .text(isExpert ? "Hide Expert Settings" : "Show Expert Settings")
                    .padding(6, 3)
                    .color(isExpert ? glm::vec4(0.18f, 0.40f, 0.25f, 1.0f) : glm::vec4(0.20f, 0.22f, 0.25f, 1.0f))
                    .onClicked([editorUI, isExpert]() {
                        DetailsPanel::SetExpertMode(Component::GetTypeName(), !isExpert);
                        DetailsPanel::Refresh(editorUI);
                    });
                *fieldsContainer << vSlot().autoHeight().padding(0, 4)[ toggleBtn ];
            }

            std::string headerTitle = PrettifyIdentifier(Component::GetTypeName(), true);
            if (isMulti) {
                headerTitle += " (" + std::to_string(validEntities.size()) + " selected)";
            } else if (isPrefabOverride) {
                headerTitle += " [Override]";
            }
            const glm::vec4 headerColor = isPrefabOverride ? glm::vec4(0.35f, 0.72f, 1.0f, 1.0f) : editor::EditorColors::TextPrimary;

            *content << 
                SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)
                [
                    SNew(SVerticalBox).spacing(8)
                    + vSlot().autoHeight().padding(0, 0, 8, 0)[
                        Text(headerTitle).bold().fontSize(13).color(headerColor)
                    ]
                    + vSlot().autoHeight()[ fieldsContainer ]
                ]
            ;
        }
    };

}
