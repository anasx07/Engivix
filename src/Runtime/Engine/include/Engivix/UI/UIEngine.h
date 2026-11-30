#pragma once
#include "Engivix/Core.h"
#include "Engivix/Core/Ref.h"
#include "Engivix/Core/RefCounted.h"
#include "Engivix/Scene/Components.h"
#include <memory>
#include <string>
#include <functional>
#include <glm/glm.hpp>

namespace Engivix::UI {
    class SWidget;
    enum class EFocusDirection;
}

namespace Engivix {

    class Scene;
    class IGUIWidget;

    class ENGIVIX_API UIEngine {
    public:
        /**
         * Parses a JSON string and creates a EngivixUI widget hierarchy wrapped in IGUI.
         */
        static Ref<IGUIWidget> CreateWidgetFromJSON(const std::string& json);

        /**
         * Loads a .igui asset file and creates a EngivixUI widget hierarchy wrapped in IGUI.
         */
        static Ref<IGUIWidget> CreateWidgetFromFile(const std::string& filePath);

        /**
         * Resolves the active root widget for a UIComponent, lazily inflating from SerializedUI or AssetPath if needed.
         */
        static Ref<Engivix::UI::SWidget> ResolveRootWidget(UIComponent& ui);

        /**
         * Calculates resolution-independent canvas scale factor.
         */
        static float CalculateCanvasScale(EUICanvasScaleMode mode,
                                          const glm::vec2& currentSize,
                                          const glm::vec2& refSize,
                                          EUIScreenMatchMode matchMode = EUIScreenMatchMode::MatchWidthOrHeight,
                                          float match = 0.5f);

        /**
         * Converts screen coordinates to virtual canvas coordinates.
         */
        static glm::vec2 ScreenToVirtualCanvas(const glm::vec2& screenPos, float canvasScale);

        /**
         * Converts virtual canvas coordinates to screen coordinates.
         */
        static glm::vec2 VirtualCanvasToScreen(const glm::vec2& canvasPos, float canvasScale);

        /**
         * Renders all UIComponents in the given scene.
         */
        static void Render(std::shared_ptr<Scene> scene, uint32_t viewportWidth, uint32_t viewportHeight);
        static void Render(Scene* scene, uint32_t viewportWidth, uint32_t viewportHeight);

        /**
         * Renders 3D World-Space UI components onto scene quads/billboards.
         */
        static void RenderWorldSpaceUI(std::shared_ptr<Scene> scene, const glm::mat4& viewProjection, const glm::vec3& cameraPosition);

        /**
         * Updates all active UI widgets in the scene (for data binding/animations).
         */
        static void Update(std::shared_ptr<Scene> scene, float deltaTime);
        static void Update(Scene* scene, float deltaTime);

        /**
         * Navigates UI focus (Gamepad D-pad / Left Stick / Arrow keys).
         */
        static bool NavigateFocus(Scene* scene, Engivix::UI::EFocusDirection direction);
        static bool NavigateFocus(std::shared_ptr<Scene> scene, Engivix::UI::EFocusDirection direction);

        /**
         * Submits / clicks currently focused UI widget (Gamepad A / Enter).
         */
        static bool SubmitFocused(Scene* scene);
        static bool SubmitFocused(std::shared_ptr<Scene> scene);

        /**
         * Explicitly moves keyboard/gamepad UI focus to a named widget inside the scene UI.
         */
        static bool SetFocus(Scene* scene, const std::string& widgetName);
        static bool SetFocus(std::shared_ptr<Scene> scene, const std::string& widgetName);

        /**
         * Returns the name of the currently focused IGUI widget in the scene (or empty string).
         */
        static std::string GetFocusedWidgetName(Scene* scene);

        // Scene Widget Lookup & Property Helpers (shared by Lua and Blueprints)
        static Ref<IGUIWidget> FindSceneWidget(Scene* scene, const std::string& widgetName, entt::entity preferredEntity = entt::null);
        static bool SetWidgetVisible(Scene* scene, const std::string& widgetName, const std::string& visibility, entt::entity preferredEntity = entt::null);
        static bool IsWidgetVisible(Scene* scene, const std::string& widgetName, entt::entity preferredEntity = entt::null);
        static bool SetWidgetText(Scene* scene, const std::string& widgetName, const std::string& text, entt::entity preferredEntity = entt::null);
        static bool SetWidgetValue(Scene* scene, const std::string& widgetName, float value, entt::entity preferredEntity = entt::null);
        static float GetWidgetValue(Scene* scene, const std::string& widgetName, entt::entity preferredEntity = entt::null);
        static bool NavigateFocusDirection(Scene* scene, const std::string& directionName);

        // Data Binding
        static void RegisterFloatBinding(const std::string& path, std::function<float()> getter);
        static void RegisterStringBinding(const std::string& path, std::function<std::string()> getter);
        static void RegisterEntityFloatBinding(uint32_t entityID, const std::string& path, std::function<float()> getter);
        static void RegisterEntityStringBinding(uint32_t entityID, const std::string& path, std::function<std::string()> getter);
        static float EvaluateFloatBinding(const std::string& path);
        static std::string EvaluateStringBinding(const std::string& path);
        static bool EvaluateBoolBinding(const std::string& path, bool& outHasBinding);

        // Evaluation Context (Entity-scoped binding resolution)
        static void SetCurrentEntityContext(Scene* scene, entt::entity entity);
        static void ClearCurrentEntityContext();

        // Event Binding
        static void TriggerEvent(const std::string& eventName);
    };

}
