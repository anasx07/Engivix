#include "Engivix/UI/UIEngine.h"
#include "Engivix/UI/IGUI.h"
#include "Engivix/UI/IGUISerializer.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Application.h"
#include "Engivix/Renderer/Renderer2D.h"
#include "Engivix/Renderer/RenderCommand.h"
#include "Engivix/Renderer/Framebuffer.h"
#include "Engivix/Renderer/GraphicsAPI.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include "EngivixUI/Runtime/Core/Interfaces/IUIRenderer.h"
#include "EngivixUI/Runtime/Core/Base/SWidget.h"
#include "EngivixUI/Runtime/Core/Geometry/Geometry.h"
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Input/InputRouter.h"
#include "Engivix/Scene/ScriptableEntity.h"
#include "Engivix/Core/Service.h"
#include "Engivix/Input.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/GAS/GAS.h"
#include "Engivix/Gameplay/Combat/CombatComponent.h"
#include <glm/gtc/matrix_transform.hpp>
#include <memory>
#include <fstream>
#include <sstream>
#include <unordered_map>
#include <cmath>
#include <algorithm>

namespace Engivix {

    static Scene* s_CurrentContextScene = nullptr;
    static entt::entity s_CurrentContextEntity = entt::null;
    static std::unordered_map<std::string, std::function<float()>> s_FloatBindings;
    static std::unordered_map<std::string, std::function<std::string()>> s_StringBindings;
    static std::unordered_map<uint64_t, std::function<float()>> s_EntityFloatBindings;
    static std::unordered_map<uint64_t, std::function<std::string()>> s_EntityStringBindings;

    namespace {
        struct EntityContextGuard {
            Scene* PrevScene;
            entt::entity PrevEntity;
            EntityContextGuard(Scene* scene, entt::entity entity)
                : PrevScene(s_CurrentContextScene), PrevEntity(s_CurrentContextEntity) {
                s_CurrentContextScene = scene;
                s_CurrentContextEntity = entity;
            }
            ~EntityContextGuard() {
                s_CurrentContextScene = PrevScene;
                s_CurrentContextEntity = PrevEntity;
            }
        };
    }

    void UIEngine::SetCurrentEntityContext(Scene* scene, entt::entity entity) {
        s_CurrentContextScene = scene;
        s_CurrentContextEntity = entity;
    }

    void UIEngine::ClearCurrentEntityContext() {
        s_CurrentContextScene = nullptr;
        s_CurrentContextEntity = entt::null;
    }

    void UIEngine::RegisterFloatBinding(const std::string& path, std::function<float()> getter) {
        s_FloatBindings[path] = getter;
    }

    void UIEngine::RegisterStringBinding(const std::string& path, std::function<std::string()> getter) {
        s_StringBindings[path] = getter;
    }

    void UIEngine::RegisterEntityFloatBinding(uint32_t entityID, const std::string& path, std::function<float()> getter) {
        uint64_t key = (static_cast<uint64_t>(entityID) << 32) ^ std::hash<std::string>{}(path);
        s_EntityFloatBindings[key] = getter;
    }

    void UIEngine::RegisterEntityStringBinding(uint32_t entityID, const std::string& path, std::function<std::string()> getter) {
        uint64_t key = (static_cast<uint64_t>(entityID) << 32) ^ std::hash<std::string>{}(path);
        s_EntityStringBindings[key] = getter;
    }

    float UIEngine::EvaluateFloatBinding(const std::string& path) {
        // 1. Check entity-specific registered binding
        if (s_CurrentContextScene && s_CurrentContextEntity != entt::null) {
            uint64_t key = (static_cast<uint64_t>(s_CurrentContextEntity) << 32) ^ std::hash<std::string>{}(path);
            auto it = s_EntityFloatBindings.find(key);
            if (it != s_EntityFloatBindings.end() && it->second) {
                return it->second();
            }

            // 2. Contextual component auto-resolution (Single Source of Truth)
            if (s_CurrentContextScene->GetRegistry().valid(s_CurrentContextEntity)) {
                if (s_CurrentContextScene->GetRegistry().all_of<AttributeSetComponent>(s_CurrentContextEntity)) {
                    const auto& attrs = s_CurrentContextScene->GetRegistry().get<AttributeSetComponent>(s_CurrentContextEntity);
                    if (path == "Player.HealthRatio" || path == "Self.HealthRatio" || path == "HealthRatio") {
                        float maxH = attrs.GetCurrentValue("MaxHealth");
                        return maxH > 0.0f ? std::clamp(attrs.GetCurrentValue("Health") / maxH, 0.0f, 1.0f) : 0.0f;
                    }
                    if (path == "Player.StaminaRatio" || path == "Self.StaminaRatio" || path == "StaminaRatio") {
                        float maxS = attrs.GetCurrentValue("MaxStamina");
                        return maxS > 0.0f ? std::clamp(attrs.GetCurrentValue("Stamina") / maxS, 0.0f, 1.0f) : 0.0f;
                    }
                    auto attrIt = attrs.Attributes.find(path);
                    if (attrIt != attrs.Attributes.end()) {
                        return attrIt->second.CurrentValue;
                    }
                }
                if (s_CurrentContextScene->GetRegistry().all_of<CombatComponent>(s_CurrentContextEntity)) {
                    const auto& combat = s_CurrentContextScene->GetRegistry().get<CombatComponent>(s_CurrentContextEntity);
                    if (path == "Player.HealthRatio" || path == "Self.HealthRatio" || path == "HealthRatio") {
                        return combat.MaxHealth > 0.0f ? std::clamp(combat.Health / combat.MaxHealth, 0.0f, 1.0f) : 0.0f;
                    }
                }
            }
        }

        // 3. Fallback to global binding
        auto it = s_FloatBindings.find(path);
        if (it != s_FloatBindings.end() && it->second) return it->second();
        return 0.0f;
    }

    std::string UIEngine::EvaluateStringBinding(const std::string& path) {
        if (s_CurrentContextScene && s_CurrentContextEntity != entt::null) {
            uint64_t key = (static_cast<uint64_t>(s_CurrentContextEntity) << 32) ^ std::hash<std::string>{}(path);
            auto it = s_EntityStringBindings.find(key);
            if (it != s_EntityStringBindings.end() && it->second) {
                return it->second();
            }

            if (s_CurrentContextScene->GetRegistry().valid(s_CurrentContextEntity)) {
                if (s_CurrentContextScene->GetRegistry().all_of<AttributeSetComponent>(s_CurrentContextEntity)) {
                    const auto& attrs = s_CurrentContextScene->GetRegistry().get<AttributeSetComponent>(s_CurrentContextEntity);
                    if (path == "Player.HealthText" || path == "Self.HealthText") {
                        return std::to_string(static_cast<int>(attrs.GetCurrentValue("Health"))) + " / " +
                               std::to_string(static_cast<int>(attrs.GetCurrentValue("MaxHealth")));
                    }
                    if (path == "Player.StaminaText" || path == "Self.StaminaText") {
                        return std::to_string(static_cast<int>(attrs.GetCurrentValue("Stamina"))) + " / " +
                               std::to_string(static_cast<int>(attrs.GetCurrentValue("MaxStamina")));
                    }
                }
            }
        }

        auto it = s_StringBindings.find(path);
        if (it != s_StringBindings.end() && it->second) return it->second();
        return "";
    }

    bool UIEngine::EvaluateBoolBinding(const std::string& path, bool& outHasBinding) {
        outHasBinding = false;
        if (path.empty()) return true;

        auto parseBoolStr = [](std::string v, bool& parsed) -> bool {
            std::transform(v.begin(), v.end(), v.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (v == "true" || v == "1" || v == "visible" || v == "yes") { parsed = true; return true; }
            if (v == "false" || v == "0" || v == "collapsed" || v == "hidden" || v == "no" || v.empty()) { parsed = false; return true; }
            return false;
        };

        if (s_CurrentContextScene && s_CurrentContextEntity != entt::null) {
            uint64_t key = (static_cast<uint64_t>(s_CurrentContextEntity) << 32) ^ std::hash<std::string>{}(path);
            if (auto it = s_EntityFloatBindings.find(key); it != s_EntityFloatBindings.end() && it->second) {
                outHasBinding = true;
                return it->second() >= 0.5f;
            }
            if (auto it = s_EntityStringBindings.find(key); it != s_EntityStringBindings.end() && it->second) {
                outHasBinding = true;
                bool b = false;
                parseBoolStr(it->second(), b);
                return b;
            }
        }

        if (auto it = s_FloatBindings.find(path); it != s_FloatBindings.end() && it->second) {
            outHasBinding = true;
            return it->second() >= 0.5f;
        }
        if (auto it = s_StringBindings.find(path); it != s_StringBindings.end() && it->second) {
            outHasBinding = true;
            bool b = false;
            parseBoolStr(it->second(), b);
            return b;
        }
        return false;
    }

    void UIEngine::TriggerEvent(const std::string& eventName) {
        Scene* targetScene = s_CurrentContextScene;
        if (!targetScene && Service<SceneManager>::IsRegistered()) {
            if (auto appScene = Service<SceneManager>::Get().GetActiveScene()) {
                targetScene = appScene.get();
            }
        }
        if (!targetScene && Application::HasInstance()) {
            if (auto appScene = Application::Get().GetActiveScene()) {
                targetScene = appScene.get();
            }
        }
        if (targetScene) {
            auto view = targetScene->GetRegistry().view<NativeScriptComponent>();
            std::vector<entt::entity> entities;
            entities.reserve(view.size());
            for (auto entity : view) {
                entities.push_back(entity);
            }
            for (auto entity : entities) {
                if (!targetScene->GetRegistry().valid(entity) ||
                    !targetScene->GetRegistry().all_of<NativeScriptComponent>(entity)) {
                    continue;
                }
                auto& nsc = targetScene->GetRegistry().get<NativeScriptComponent>(entity);
                if (nsc.Instance) {
                    nsc.Instance->CallMethod(eventName);
                }
            }
        }
    }

    static Engivix::UI::FInputRouter* GetUIInputRouter() {
        if (Engivix::UI::UIApplication::isSet()) {
            if (auto* router = Engivix::UI::UIApplication::get().getInputRouter()) {
                return router;
            }
        }
        static Engivix::UI::FInputRouter s_FallbackRouter;
        return &s_FallbackRouter;
    }

    static void CollectSceneFocusableRecursive(const Ref<Engivix::UI::SWidget>& widget, std::vector<Ref<Engivix::UI::SWidget>>& out) {
        if (!widget || !widget->isVisible() || !widget->isEnabled()) return;
        if (widget->getVisibility() == Engivix::UI::EVisibility::HitTestInvisible) return;
        if (widget->isFocusable() && widget->isInteractive()) {
            out.push_back(widget);
        }
        widget->onVisitChildren([&](Ref<Engivix::UI::SWidget> child) {
            CollectSceneFocusableRecursive(child, out);
        });
    }

    static void CollectSceneFocusable(Scene* scene,
                                      std::vector<Ref<Engivix::UI::SWidget>>& outFocusable,
                                      std::vector<Ref<Engivix::UI::SWidget>>& outRoots) {
        if (!scene) return;
        auto view = scene->GetRegistry().view<UIComponent>();
        for (auto entity : view) {
            auto& ui = view.get<UIComponent>(entity);
            if (ui.Space == EUISpace::WorldSpace) continue;
            Ref<Engivix::UI::SWidget> root = UIEngine::ResolveRootWidget(ui);
            if (!root || !root->isVisible()) continue;
            outRoots.push_back(root);
            CollectSceneFocusableRecursive(root, outFocusable);
        }
    }

    static bool WidgetContainsTarget(const Ref<Engivix::UI::SWidget>& widget, const Ref<Engivix::UI::SWidget>& target) {
        if (!widget || !target) return false;
        if (widget == target) return true;
        bool found = false;
        widget->onVisitChildren([&](Ref<Engivix::UI::SWidget> child) {
            if (!found && WidgetContainsTarget(child, target)) {
                found = true;
            }
        });
        return found;
    }

    static std::string FindIGUINameBySWidget(const Ref<IGUIWidget>& igui, const Ref<Engivix::UI::SWidget>& target) {
        if (!igui || !target) return "";
        if (igui->GetUIWidget() == target) return igui->GetName();
        for (const auto& child : igui->GetChildren()) {
            std::string found = FindIGUINameBySWidget(child, target);
            if (!found.empty()) return found;
        }
        return "";
    }

    struct UIMenuNavTracker {
        Scene* LastScene = nullptr;
        bool WasCursorLocked = true;
        bool HasLastMousePos = false;
        glm::vec2 LastMousePos{ 0.0f, 0.0f };
        bool PrevUp[InputState::MAX_GAMEPADS]{};
        bool PrevDown[InputState::MAX_GAMEPADS]{};
        bool PrevLeft[InputState::MAX_GAMEPADS]{};
        bool PrevRight[InputState::MAX_GAMEPADS]{};
        bool PrevSubmit[InputState::MAX_GAMEPADS]{};
        int PrevStickDir[InputState::MAX_GAMEPADS]{};
        float StickRepeatTimer[InputState::MAX_GAMEPADS]{};
    };
    static UIMenuNavTracker s_MenuNavTracker;

    void UIEngine::Update(Scene* scene, float deltaTime) {
        if (!scene) return;
        const float safeDeltaTime = (std::isfinite(deltaTime) && deltaTime >= 0.0f) ? deltaTime : 0.0f;
        auto view = scene->GetRegistry().view<UIComponent>();
        for (auto entity : view) {
            auto& ui = view.get<UIComponent>(entity);
            if (!ui.IGUIRoot && (!ui.SerializedUI.empty() || !ui.AssetPath.empty())) {
                ResolveRootWidget(ui);
            }
            if (ui.IGUIRoot) {
                EntityContextGuard ctxGuard(scene, entity);
                auto root = static_pointer_cast<IGUIWidget>(ui.IGUIRoot);
                root->Update(safeDeltaTime);
            }
        }

        // Poll Keyboard (headless fallback) & Gamepad menu navigation when cursor is unlocked and interactive widgets are visible
        auto* router = GetUIInputRouter();
        if (!router) return;

        static thread_local std::vector<Ref<Engivix::UI::SWidget>> focusable;
        static thread_local std::vector<Ref<Engivix::UI::SWidget>> roots;
        struct ScratchClearGuard {
            ~ScratchClearGuard() { focusable.clear(); roots.clear(); }
        } scratchGuard;
        focusable.clear();
        roots.clear();
        CollectSceneFocusable(scene, focusable, roots);

        const bool cursorLocked = Input::IsCursorLocked();
        if (s_MenuNavTracker.LastScene != scene || s_MenuNavTracker.WasCursorLocked != cursorLocked) {
            for (int gp = 0; gp < InputState::MAX_GAMEPADS; ++gp) {
                s_MenuNavTracker.StickRepeatTimer[gp] = 0.0f;
            }
            s_MenuNavTracker.LastScene = scene;
            s_MenuNavTracker.WasCursorLocked = cursorLocked;
            s_MenuNavTracker.HasLastMousePos = false;
        }

        if (cursorLocked || focusable.empty()) {
            s_MenuNavTracker.HasLastMousePos = false;
            if (auto current = router->getFocusedWidget()) {
                for (const auto& root : roots) {
                    if (WidgetContainsTarget(root, current)) {
                        router->clearFocus();
                        break;
                    }
                }
                if (cursorLocked && router->getFocusedWidget() && !router->getFocusedWidget()->isVisible()) {
                    router->clearFocus();
                }
            }
            for (int gp = 0; gp < InputState::MAX_GAMEPADS; ++gp) {
                if (!Input::IsGamepadConnected(gp)) {
                    s_MenuNavTracker.PrevUp[gp] = false;
                    s_MenuNavTracker.PrevDown[gp] = false;
                    s_MenuNavTracker.PrevLeft[gp] = false;
                    s_MenuNavTracker.PrevRight[gp] = false;
                    s_MenuNavTracker.PrevSubmit[gp] = false;
                    s_MenuNavTracker.PrevStickDir[gp] = 0;
                } else {
                    s_MenuNavTracker.PrevUp[gp] = Input::IsGamepadButtonPressed(gp, static_cast<int>(GamepadButton::DPadUp));
                    s_MenuNavTracker.PrevDown[gp] = Input::IsGamepadButtonPressed(gp, static_cast<int>(GamepadButton::DPadDown));
                    s_MenuNavTracker.PrevLeft[gp] = Input::IsGamepadButtonPressed(gp, static_cast<int>(GamepadButton::DPadLeft));
                    s_MenuNavTracker.PrevRight[gp] = Input::IsGamepadButtonPressed(gp, static_cast<int>(GamepadButton::DPadRight));
                    s_MenuNavTracker.PrevSubmit[gp] = Input::IsGamepadButtonPressed(gp, static_cast<int>(GamepadButton::A));
                    s_MenuNavTracker.PrevStickDir[gp] = 0;
                }
            }
            return;
        }

        // Auto-focus first visible focusable widget (e.g. when MainMenu or PausePanel opens)
        auto currentFocused = router->getFocusedWidget();
        if (!currentFocused || !currentFocused->isVisible() || !currentFocused->isEnabled() ||
            std::find(focusable.begin(), focusable.end(), currentFocused) == focusable.end()) {
            router->setFocus(focusable.front(), Engivix::UI::EFocusCause::Keyboard);
        }

        // Sync focus to hovered scene UI button/control when the mouse moves onto it
        const glm::vec2 mousePos = router->getLastMousePosition();
        if (!s_MenuNavTracker.HasLastMousePos) {
            s_MenuNavTracker.LastMousePos = mousePos;
            s_MenuNavTracker.HasLastMousePos = true;
        } else if (glm::length(mousePos - s_MenuNavTracker.LastMousePos) > 0.5f) {
            s_MenuNavTracker.LastMousePos = mousePos;
            if (!router->isConsumingTextInput() && !router->getCapturedWidget() && !router->isDragging()) {
                Ref<Engivix::UI::SWidget> hoveredFocusable = nullptr;
                for (Ref<Engivix::UI::SWidget> w = router->getHoveredWidget(); w; w = w->getParent()) {
                    if (std::find(focusable.begin(), focusable.end(), w) != focusable.end()) {
                        hoveredFocusable = w;
                        break;
                    }
                }
                if (hoveredFocusable && hoveredFocusable != router->getFocusedWidget()) {
                    router->setFocus(hoveredFocusable, Engivix::UI::EFocusCause::Keyboard);
                }
            }
        }

        // Gamepad D-Pad, Left Stick, and A-button navigation (active in both live window & headless tests)
        for (int gp = 0; gp < InputState::MAX_GAMEPADS; ++gp) {
            if (!Input::IsGamepadConnected(gp)) {
                s_MenuNavTracker.PrevUp[gp] = false;
                s_MenuNavTracker.PrevDown[gp] = false;
                s_MenuNavTracker.PrevLeft[gp] = false;
                s_MenuNavTracker.PrevRight[gp] = false;
                s_MenuNavTracker.PrevSubmit[gp] = false;
                s_MenuNavTracker.PrevStickDir[gp] = 0;
                s_MenuNavTracker.StickRepeatTimer[gp] = 0.0f;
                continue;
            }

            const bool dUp = Input::IsGamepadButtonPressed(gp, static_cast<int>(GamepadButton::DPadUp));
            const bool dDown = Input::IsGamepadButtonPressed(gp, static_cast<int>(GamepadButton::DPadDown));
            const bool dLeft = Input::IsGamepadButtonPressed(gp, static_cast<int>(GamepadButton::DPadLeft));
            const bool dRight = Input::IsGamepadButtonPressed(gp, static_cast<int>(GamepadButton::DPadRight));
            const bool btnA = Input::IsGamepadButtonPressed(gp, static_cast<int>(GamepadButton::A));

            if (dUp && !s_MenuNavTracker.PrevUp[gp]) NavigateFocus(scene, Engivix::UI::EFocusDirection::Up);
            if (dDown && !s_MenuNavTracker.PrevDown[gp]) NavigateFocus(scene, Engivix::UI::EFocusDirection::Down);
            if (dLeft && !s_MenuNavTracker.PrevLeft[gp]) NavigateFocus(scene, Engivix::UI::EFocusDirection::Left);
            if (dRight && !s_MenuNavTracker.PrevRight[gp]) NavigateFocus(scene, Engivix::UI::EFocusDirection::Right);

            s_MenuNavTracker.PrevUp[gp] = dUp;
            s_MenuNavTracker.PrevDown[gp] = dDown;
            s_MenuNavTracker.PrevLeft[gp] = dLeft;
            s_MenuNavTracker.PrevRight[gp] = dRight;

            // Left Stick analog navigation (GLFW LeftY: -1 is Up, +1 is Down)
            const float lx = Input::GetGamepadAxis(gp, static_cast<int>(GamepadAxis::LeftX));
            const float ly = Input::GetGamepadAxis(gp, static_cast<int>(GamepadAxis::LeftY));
            constexpr float deadzone = 0.55f;
            int stickDir = 0;
            if (std::abs(lx) > deadzone || std::abs(ly) > deadzone) {
                if (std::abs(ly) >= std::abs(lx)) {
                    stickDir = (ly < 0.0f) ? 1 : 2;
                } else {
                    stickDir = (lx < 0.0f) ? 3 : 4;
                }
            }

            bool triggerStick = false;
            if (stickDir != 0) {
                if (stickDir != s_MenuNavTracker.PrevStickDir[gp]) {
                    triggerStick = true;
                    s_MenuNavTracker.StickRepeatTimer[gp] = 0.32f;
                } else {
                    s_MenuNavTracker.StickRepeatTimer[gp] -= std::max(0.0f, deltaTime);
                    if (s_MenuNavTracker.StickRepeatTimer[gp] <= 0.0f) {
                        triggerStick = true;
                        s_MenuNavTracker.StickRepeatTimer[gp] = 0.16f;
                    }
                }
            } else {
                s_MenuNavTracker.StickRepeatTimer[gp] = 0.0f;
            }
            s_MenuNavTracker.PrevStickDir[gp] = stickDir;

            if (triggerStick) {
                switch (stickDir) {
                    case 1: NavigateFocus(scene, Engivix::UI::EFocusDirection::Up); break;
                    case 2: NavigateFocus(scene, Engivix::UI::EFocusDirection::Down); break;
                    case 3: NavigateFocus(scene, Engivix::UI::EFocusDirection::Left); break;
                    case 4: NavigateFocus(scene, Engivix::UI::EFocusDirection::Right); break;
                }
            }

            const bool pressedAJustNow = btnA && !s_MenuNavTracker.PrevSubmit[gp];
            s_MenuNavTracker.PrevSubmit[gp] = btnA;
            if (pressedAJustNow) {
                SubmitFocused(scene);
                return;
            }
        }

        // Keyboard fallback polling when UIBackend window event loop isn't active (e.g. headless playtest/tests)
        if (Input::IsHeadlessMode() || !Engivix::UI::UIApplication::isSet()) {
            if (Input::IsKeyJustPressed(KeyCode::Up)) NavigateFocus(scene, Engivix::UI::EFocusDirection::Up);
            if (Input::IsKeyJustPressed(KeyCode::Down)) NavigateFocus(scene, Engivix::UI::EFocusDirection::Down);
            if (Input::IsKeyJustPressed(KeyCode::Left)) NavigateFocus(scene, Engivix::UI::EFocusDirection::Left);
            if (Input::IsKeyJustPressed(KeyCode::Right)) NavigateFocus(scene, Engivix::UI::EFocusDirection::Right);
            if (Input::IsKeyJustPressed(KeyCode::Tab)) {
                const bool shiftHeld = Input::IsKeyPressed(KeyCode::LeftShift) || Input::IsKeyPressed(KeyCode::RightShift);
                NavigateFocus(scene, shiftHeld ? Engivix::UI::EFocusDirection::Up : Engivix::UI::EFocusDirection::Down);
            }
            if (Input::IsKeyJustPressed(KeyCode::Enter) || Input::IsKeyJustPressed(KeyCode::KpEnter)) {
                SubmitFocused(scene);
            }
        }
    }

    void UIEngine::Update(std::shared_ptr<Scene> scene, float deltaTime) {
        Update(scene.get(), deltaTime);
    }

    Ref<IGUIWidget> UIEngine::CreateWidgetFromJSON(const std::string& json) {
        if (json.empty() || json == "{}") return nullptr;

        auto iguiRoot = IGUISerializer::Deserialize(json);
        if (iguiRoot) {
            iguiRoot->Build();
            return iguiRoot;
        }

        return nullptr;
    }

    Ref<IGUIWidget> UIEngine::CreateWidgetFromFile(const std::string& filePath) {
        std::ifstream file(filePath);
        if (!file.is_open()) {
            std::string resolved = VFS::Resolve(filePath);
            if (!resolved.empty()) {
                file.open(resolved);
            }
        }
        if (file.is_open()) {
            std::stringstream ss;
            ss << file.rdbuf();
            return CreateWidgetFromJSON(ss.str());
        }

        if (VFS::Exists(filePath)) {
            std::vector<uint8_t> bytes = VFS::ReadFile(filePath);
            if (!bytes.empty()) {
                return CreateWidgetFromJSON(std::string(bytes.begin(), bytes.end()));
            }
        }
        return nullptr;
    }

    Ref<Engivix::UI::SWidget> UIEngine::ResolveRootWidget(UIComponent& ui) {
        if (!ui.IGUIRoot) {
            if (!ui.AssetPath.empty()) {
                ui.IGUIRoot = UIEngine::CreateWidgetFromFile(ui.AssetPath);
            }
            if (!ui.IGUIRoot && !ui.SerializedUI.empty()) {
                ui.IGUIRoot = UIEngine::CreateWidgetFromJSON(ui.SerializedUI);
            }
        }

        Ref<Engivix::UI::SWidget> root = nullptr;
        if (ui.IGUIRoot) {
            root = ui.IGUIRoot->GetUIWidget();
            if (!root) {
                root = ui.IGUIRoot->Build();
            }
            if (root) {
                ui.RootWidget = (void*)root.get();
            }
        } else if (ui.RootWidget) {
            try {
                auto* rawWidget = static_cast<Engivix::UI::SWidget*>(ui.RootWidget);
                if (rawWidget) {
                    root = rawWidget->shared_from_this();
                }
            } catch (const std::bad_weak_ptr& e) {
                ENG_CORE_WARN("UIEngine: UIComponent::RootWidget is not managed by an active Ref/shared_ptr: {0}", e.what());
                root = nullptr;
            } catch (const std::exception& e) {
                ENG_CORE_WARN("UIEngine: Exception accessing UIComponent::RootWidget: {0}", e.what());
                root = nullptr;
            } catch (...) {
                ENG_CORE_WARN("UIEngine: Unknown exception accessing UIComponent::RootWidget");
                root = nullptr;
            }
        }
        return root;
    }

    float UIEngine::CalculateCanvasScale(EUICanvasScaleMode mode,
                                        const glm::vec2& currentSize,
                                        const glm::vec2& refSize,
                                        EUIScreenMatchMode matchMode,
                                        float match) {
        if (mode == EUICanvasScaleMode::ConstantPixelSize) {
            return 1.0f;
        }

        if (!std::isfinite(refSize.x) || !std::isfinite(refSize.y) ||
            !std::isfinite(currentSize.x) || !std::isfinite(currentSize.y) ||
            refSize.x <= 1.0f || refSize.y <= 1.0f || currentSize.x <= 1.0f || currentSize.y <= 1.0f) {
            return 1.0f;
        }

        float scale = 1.0f;
        if (matchMode == EUIScreenMatchMode::Expand) {
            scale = std::min(currentSize.x / refSize.x, currentSize.y / refSize.y);
        } else if (matchMode == EUIScreenMatchMode::Shrink) {
            scale = std::max(currentSize.x / refSize.x, currentSize.y / refSize.y);
        } else {
            // MatchWidthOrHeight via logarithmic blend (Unity / Unreal Slate curve standard)
            float logW = std::log2(std::max(0.001f, currentSize.x / refSize.x));
            float logH = std::log2(std::max(0.001f, currentSize.y / refSize.y));
            float logScale = glm::mix(logW, logH, glm::clamp(match, 0.0f, 1.0f));
            scale = std::exp2(logScale);
        }

        return glm::clamp(scale, 0.05f, 20.0f);
    }

    glm::vec2 UIEngine::ScreenToVirtualCanvas(const glm::vec2& screenPos, float canvasScale) {
        if (!std::isfinite(canvasScale) || canvasScale <= 0.0001f) return screenPos;
        return screenPos / canvasScale;
    }

    glm::vec2 UIEngine::VirtualCanvasToScreen(const glm::vec2& canvasPos, float canvasScale) {
        return canvasPos * canvasScale;
    }

    void UIEngine::Render(Scene* scene, uint32_t viewportWidth, uint32_t viewportHeight) {
        if (!scene) return;

        auto view = scene->GetRegistry().view<UIComponent>();
        if (view.empty()) return;

        if (!Engivix::UI::UIApplication::isSet()) return;
        auto* renderer = Engivix::UI::UIApplication::get().getUIRenderer();
        if (!renderer) return;

        glm::vec2 screenSize = { (float)viewportWidth, (float)viewportHeight };
        if (screenSize.x <= 0.0f || screenSize.y <= 0.0f) return;

        for (auto entity : view) {
            auto& ui = view.get<UIComponent>(entity);
            if (ui.Space == EUISpace::WorldSpace) continue;

            Ref<Engivix::UI::SWidget> root = ResolveRootWidget(ui);
            if (!root) continue;

            float canvasScale = CalculateCanvasScale(ui.ScaleMode, screenSize, ui.ReferenceResolution, ui.ScreenMatchMode, ui.MatchWidthOrHeight);
            glm::vec2 virtualSize = screenSize / canvasScale;

            glm::mat4 projection = glm::ortho(0.0f, virtualSize.x, virtualSize.y, 0.0f, -1.0f, 1.0f);
            renderer->setViewport(screenSize.x, screenSize.y);
            renderer->setDPIScale(canvasScale);
            renderer->beginFrame(projection);

            Engivix::UI::Geometry rootGeom({0, 0}, virtualSize);
            rootGeom.render.scale = canvasScale;
            renderer->DrawTree(root, rootGeom);

            renderer->endFrame();
        }
    }

    void UIEngine::Render(std::shared_ptr<Scene> scene, uint32_t viewportWidth, uint32_t viewportHeight) {
        if (!scene) return;

        // 1. Render WorldSpace UI components
        RenderWorldSpaceUI(scene, scene->GetViewProjection(), glm::vec3(0.0f));

        // 2. Render ScreenSpace UI components
        Render(scene.get(), viewportWidth, viewportHeight);
    }

    void UIEngine::RenderWorldSpaceUI(std::shared_ptr<Scene> scene, const glm::mat4& viewProjection, const glm::vec3& cameraPosition) {
        (void)cameraPosition;
        if (!scene) return;

        auto view = scene->GetRegistry().view<TransformComponent, UIComponent>();
        if (view.begin() == view.end()) return;

        if (!Engivix::UI::UIApplication::isSet()) return;
        auto* renderer = Engivix::UI::UIApplication::get().getUIRenderer();
        if (!renderer) return;

        bool hasWorldUI = false;
        for (auto entity : view) {
            if (view.get<UIComponent>(entity).Space == EUISpace::WorldSpace) {
                hasWorldUI = true;
                break;
            }
        }
        if (!hasWorldUI) return;

        for (auto entity : view) {
            auto& ui = view.get<UIComponent>(entity);
            if (ui.Space != EUISpace::WorldSpace) continue;

            Ref<Engivix::UI::SWidget> root = ResolveRootWidget(ui);
            if (!root) continue;

            const float rawW = std::isfinite(ui.RenderTargetResolution.x) ? ui.RenderTargetResolution.x : 512.0f;
            const float rawH = std::isfinite(ui.RenderTargetResolution.y) ? ui.RenderTargetResolution.y : 512.0f;
            uint32_t fbW = static_cast<uint32_t>(std::clamp(rawW, 32.0f, 4096.0f));
            uint32_t fbH = static_cast<uint32_t>(std::clamp(rawH, 32.0f, 4096.0f));

            if (!ui.WorldSpaceFBO || ui.WorldSpaceFBO->GetSpecification().Width != fbW || ui.WorldSpaceFBO->GetSpecification().Height != fbH) {
                FramebufferSpecification spec;
                spec.Width = fbW;
                spec.Height = fbH;
                spec.Attachments = { FramebufferTextureFormat::RGBA8 };
                ui.WorldSpaceFBO = std::make_shared<Framebuffer>(spec);
            }

            GLint prevFBO = 0;
            GLint prevVP[4] = { 0, 0, 0, 0 };
            GraphicsAPI::GetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFBO);
            GraphicsAPI::GetIntegerv(GL_VIEWPORT, prevVP);

            // Render UI tree to offscreen FBO
            ui.WorldSpaceFBO->Bind();
            RenderCommand::SetViewport(0, 0, fbW, fbH);
            RenderCommand::SetClearColor({ 0.0f, 0.0f, 0.0f, 0.0f });
            RenderCommand::Clear();

            glm::vec2 rtSize = { (float)fbW, (float)fbH };
            glm::mat4 fboProj = glm::ortho(0.0f, rtSize.x, rtSize.y, 0.0f, -1.0f, 1.0f);

            renderer->setViewport(rtSize.x, rtSize.y);
            renderer->setDPIScale(1.0f);
            renderer->beginFrame(fboProj);

            Engivix::UI::Geometry rtGeom({0, 0}, rtSize);
            rtGeom.render.scale = 1.0f;
            renderer->DrawTree(root, rtGeom);

            renderer->endFrame();

            // Restore previous target FBO and Viewport!
            GraphicsAPI::BindFramebuffer(GL_FRAMEBUFFER, static_cast<uint32_t>(prevFBO));
            RenderCommand::SetViewport(prevVP[0], prevVP[1], prevVP[2], prevVP[3]);

            // Draw 3D quad in world space with Depth Test enabled
            RenderCommand::SetDepthTest(true);
            RenderCommand::SetDepthMask(false);
            Renderer2D::BeginScene(viewProjection);
            Renderer2D::UIQuadParams params;
            params.UVRect = glm::vec4(0.0f, 1.0f, 1.0f, -1.0f); // Invert Y for OpenGL texture
            glm::vec3 worldPos = glm::vec3(scene->GetWorldTransform(entity)[3]) + ui.WorldOffset;
            Renderer2D::DrawUIQuad(worldPos, ui.WorldSize, ui.WorldSpaceFBO->GetColorAttachmentRendererID(0), glm::vec4(1.0f), params);
            Renderer2D::EndScene();
            RenderCommand::SetDepthMask(true);
        }
    }

    bool UIEngine::NavigateFocus(Scene* scene, Engivix::UI::EFocusDirection direction) {
        if (!scene) return false;
        auto* router = GetUIInputRouter();
        if (!router) return false;

        auto current = router->getFocusedWidget();
        Ref<Engivix::UI::SWidget> firstValidRoot = nullptr;
        auto view = scene->GetRegistry().view<UIComponent>();
        for (auto entity : view) {
            auto& ui = view.get<UIComponent>(entity);
            if (ui.Space == EUISpace::WorldSpace) continue;
            Ref<Engivix::UI::SWidget> root = ResolveRootWidget(ui);
            if (!root || !root->isVisible()) continue;

            std::vector<Ref<Engivix::UI::SWidget>> focusable;
            CollectSceneFocusableRecursive(root, focusable);
            if (focusable.empty()) continue;

            if (current && std::find(focusable.begin(), focusable.end(), current) != focusable.end()) {
                router->navigateFocus(direction, root);
                return true;
            }
            if (!firstValidRoot) {
                firstValidRoot = root;
            }
        }

        if (firstValidRoot) {
            router->navigateFocus(direction, firstValidRoot);
            return true;
        }
        return false;
    }

    bool UIEngine::NavigateFocus(std::shared_ptr<Scene> scene, Engivix::UI::EFocusDirection direction) {
        return NavigateFocus(scene.get(), direction);
    }

    bool UIEngine::SubmitFocused(Scene* scene) {
        if (!scene) return false;
        auto* router = GetUIInputRouter();
        if (!router) return false;

        auto focused = router->getFocusedWidget();
        if (focused && focused->isVisible() && focused->isEnabled()) {
            EntityContextGuard ctxGuard(scene, entt::null);
            return focused->onSubmit();
        }
        return false;
    }

    bool UIEngine::SubmitFocused(std::shared_ptr<Scene> scene) {
        return SubmitFocused(scene.get());
    }

    bool UIEngine::SetFocus(Scene* scene, const std::string& widgetName) {
        if (!scene || widgetName.empty()) return false;
        auto* router = GetUIInputRouter();
        if (!router) return false;

        auto view = scene->GetRegistry().view<UIComponent>();
        for (auto entity : view) {
            auto& ui = view.get<UIComponent>(entity);
            if (ui.Space == EUISpace::WorldSpace) continue;
            ResolveRootWidget(ui);
            if (!ui.IGUIRoot) continue;

            Ref<IGUIWidget> igui = (ui.IGUIRoot->GetName() == widgetName)
                ? ui.IGUIRoot
                : ui.IGUIRoot->FindChild(widgetName);
            if (igui) {
                Ref<Engivix::UI::SWidget> widget = igui->GetUIWidget();
                if (widget && widget->isVisible() && widget->isEnabled() && widget->isFocusable()) {
                    router->setFocus(widget, Engivix::UI::EFocusCause::Keyboard);
                    return true;
                }
            }
        }
        return false;
    }

    bool UIEngine::SetFocus(std::shared_ptr<Scene> scene, const std::string& widgetName) {
        return SetFocus(scene.get(), widgetName);
    }

    std::string UIEngine::GetFocusedWidgetName(Scene* scene) {
        if (!scene) return "";
        auto* router = GetUIInputRouter();
        if (!router) return "";
        auto focused = router->getFocusedWidget();
        if (!focused) return "";

        auto view = scene->GetRegistry().view<UIComponent>();
        for (auto entity : view) {
            auto& ui = view.get<UIComponent>(entity);
            if (!ui.IGUIRoot) continue;
            std::string found = FindIGUINameBySWidget(ui.IGUIRoot, focused);
            if (!found.empty()) return found;
        }
        return "";
    }

    Ref<IGUIWidget> UIEngine::FindSceneWidget(Scene* scene, const std::string& widgetName, entt::entity preferredEntity) {
        if (!scene || widgetName.empty()) return nullptr;
        auto findInRoot = [&](Ref<IGUIWidget> root) -> Ref<IGUIWidget> {
            if (!root) return nullptr;
            if (root->GetName() == widgetName) return root;
            return root->FindChild(widgetName);
        };

        auto& reg = scene->GetRegistry();
        if (preferredEntity != entt::null) {
            if (reg.valid(preferredEntity) && reg.all_of<UIComponent>(preferredEntity)) {
                auto& ui = reg.get<UIComponent>(preferredEntity);
                if (!ui.IGUIRoot) ResolveRootWidget(ui);
                if (auto found = findInRoot(ui.IGUIRoot)) return found;
            }
            return nullptr;
        }

        for (auto e : reg.view<UIComponent>()) {
            auto& ui = reg.get<UIComponent>(e);
            if (!ui.IGUIRoot) ResolveRootWidget(ui);
            if (auto found = findInRoot(ui.IGUIRoot)) return found;
        }
        return nullptr;
    }

    bool UIEngine::SetWidgetVisible(Scene* scene, const std::string& widgetName, const std::string& visibility, entt::entity preferredEntity) {
        auto widget = FindSceneWidget(scene, widgetName, preferredEntity);
        if (!widget) return false;
        widget->SetVisibility(visibility.empty() ? "Visible" : visibility);
        return true;
    }

    bool UIEngine::IsWidgetVisible(Scene* scene, const std::string& widgetName, entt::entity preferredEntity) {
        auto widget = FindSceneWidget(scene, widgetName, preferredEntity);
        return widget && widget->IsVisible();
    }

    bool UIEngine::SetWidgetText(Scene* scene, const std::string& widgetName, const std::string& text, entt::entity preferredEntity) {
        auto widget = FindSceneWidget(scene, widgetName, preferredEntity);
        if (!widget) return false;
        if (auto txt = dynamic_pointer_cast<IGUIText>(widget)) {
            txt->SetText(text);
            return true;
        }
        if (auto btn = dynamic_pointer_cast<IGUIButton>(widget)) {
            btn->SetLabel(text);
            return true;
        }
        return false;
    }

    bool UIEngine::SetWidgetValue(Scene* scene, const std::string& widgetName, float value, entt::entity preferredEntity) {
        auto widget = FindSceneWidget(scene, widgetName, preferredEntity);
        if (!widget) return false;
        if (auto slider = dynamic_pointer_cast<IGUISlider>(widget)) {
            slider->SetValue(value);
            return true;
        }
        if (auto bar = dynamic_pointer_cast<IGUIProgressBar>(widget)) {
            bar->SetValue(value);
            return true;
        }
        return false;
    }

    float UIEngine::GetWidgetValue(Scene* scene, const std::string& widgetName, entt::entity preferredEntity) {
        auto widget = FindSceneWidget(scene, widgetName, preferredEntity);
        if (auto slider = dynamic_pointer_cast<IGUISlider>(widget)) return slider->GetValue();
        if (auto bar = dynamic_pointer_cast<IGUIProgressBar>(widget)) return bar->GetValue();
        return 0.0f;
    }

    bool UIEngine::NavigateFocusDirection(Scene* scene, const std::string& directionName) {
        if (!scene) return false;
        std::string lower = directionName;
        std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        Engivix::UI::EFocusDirection dir = Engivix::UI::EFocusDirection::Down;
        if (lower == "up") dir = Engivix::UI::EFocusDirection::Up;
        else if (lower == "left") dir = Engivix::UI::EFocusDirection::Left;
        else if (lower == "right") dir = Engivix::UI::EFocusDirection::Right;
        return NavigateFocus(scene, dir);
    }

}
