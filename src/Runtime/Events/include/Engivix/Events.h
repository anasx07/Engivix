#pragma once

#include <memory>
#include <string>
#include <vector>
#include "Engivix/Core/KeyCodes.h"

namespace Engivix {

    class IPlatformWindow;

    enum class EventPriority : int {
        Low = 0,
        Normal = 1,
        High = 2,
        Critical = 3
    };

    enum class EventType {
        None = 0,
        WindowClose, WindowResize, WindowDrop,
        KeyPressed, KeyReleased, KeyTyped,
        MouseMoved, MouseButtonPressed, MouseButtonReleased, MouseScrolled,
        SceneLoaded, EntityCreated, EntityDestroyed,
        UIWidget, UIValueChanged, UISelectionChanged,
        CommandHistoryChanged, PacketBroadcast, SceneDelta
    };

    enum class EventCategory {
        None = 0,
        Application = 1 << 0,
        Input       = 1 << 1,
        Keyboard    = 1 << 2,
        Mouse       = 1 << 3,
        MouseButton = 1 << 4,
        Scene       = 1 << 5,
        Entity      = 1 << 6,
        UI          = 1 << 7
    };

    [[nodiscard]] constexpr EventCategory operator|(EventCategory a, EventCategory b) noexcept {
        return static_cast<EventCategory>(static_cast<int>(a) | static_cast<int>(b));
    }

    [[nodiscard]] constexpr EventCategory operator&(EventCategory a, EventCategory b) noexcept {
        return static_cast<EventCategory>(static_cast<int>(a) & static_cast<int>(b));
    }

    #define EVENT_CLASS_TYPE(type) static EventType GetStaticType() { return EventType::type; }\
                                   virtual EventType GetEventType() const override { return GetStaticType(); }\
                                   virtual const char* GetName() const override { return #type; }

    #define EVENT_CLASS_BOILERPLATE(type) \
        EVENT_CLASS_TYPE(type) \
        virtual std::unique_ptr<Event> Clone() const override { return std::make_unique<type##Event>(*this); }

    struct Event
    {
        double Timestamp = 0.0;
        bool Handled = false;
        IPlatformWindow* Window = nullptr;

        virtual ~Event() = default;
        virtual EventType GetEventType() const = 0;
        virtual const char* GetName() const = 0;
        virtual EventCategory GetCategoryFlags() const = 0;
        virtual std::unique_ptr<Event> Clone() const = 0;
        virtual EventPriority GetPriority() const { return EventPriority::Normal; }
    };

    class EventDispatcher
    {
    public:
        EventDispatcher(Event& event)
            : m_Event(event)
        {
        }

        template<typename T, typename F>
        bool Dispatch(const F& func)
        {
            if (m_Event.GetEventType() == T::GetStaticType())
            {
                m_Event.Handled |= func(static_cast<T&>(m_Event));
                return true;
            }
            return false;
        }
    private:
        Event& m_Event;
    };

    struct KeyPressedEvent : public Event
    {
        KeyPressedEvent(KeyCode code, InputMod mods)
            : Code(code), Mods(mods) {}

        KeyCode Code;
        InputMod Mods;

        EVENT_CLASS_BOILERPLATE(KeyPressed)

        virtual EventCategory GetCategoryFlags() const override { return EventCategory::Input | EventCategory::Keyboard; }
    };

    struct KeyReleasedEvent : public Event
    {
        KeyReleasedEvent(KeyCode code, InputMod mods)
            : Code(code), Mods(mods) {}

        KeyCode Code;
        InputMod Mods;

        EVENT_CLASS_BOILERPLATE(KeyReleased)

        virtual EventCategory GetCategoryFlags() const override { return EventCategory::Input | EventCategory::Keyboard; }
    };

    struct MouseMovedEvent : public Event
    {
        MouseMovedEvent(float x, float y)
            : X(x), Y(y) {}

        float X, Y;

        EVENT_CLASS_BOILERPLATE(MouseMoved)

        virtual EventCategory GetCategoryFlags() const override { return EventCategory::Input | EventCategory::Mouse; }
    };

    struct MouseButtonPressedEvent : public Event
    {
        MouseButtonPressedEvent(KeyCode button, InputMod mods)
            : Button(button), Mods(mods) {}

        KeyCode Button;
        InputMod Mods;

        EVENT_CLASS_BOILERPLATE(MouseButtonPressed)

        virtual EventCategory GetCategoryFlags() const override { return EventCategory::Input | EventCategory::Mouse | EventCategory::MouseButton; }
    };

    struct MouseButtonReleasedEvent : public Event
    {
        MouseButtonReleasedEvent(KeyCode button, InputMod mods)
            : Button(button), Mods(mods) {}

        KeyCode Button;
        InputMod Mods;

        EVENT_CLASS_BOILERPLATE(MouseButtonReleased)

        virtual EventCategory GetCategoryFlags() const override { return EventCategory::Input | EventCategory::Mouse | EventCategory::MouseButton; }
    };

    struct MouseScrolledEvent : public Event
    {
        MouseScrolledEvent(float xOffset, float yOffset)
            : XOffset(xOffset), YOffset(yOffset) {}

        float XOffset, YOffset;

        EVENT_CLASS_BOILERPLATE(MouseScrolled)

        virtual EventCategory GetCategoryFlags() const override { return EventCategory::Input | EventCategory::Mouse; }
    };

    struct KeyTypedEvent : public Event
    {
        KeyTypedEvent(unsigned int character)
            : Character(character) {}

        unsigned int Character;

        EVENT_CLASS_BOILERPLATE(KeyTyped)

        virtual EventCategory GetCategoryFlags() const override { return EventCategory::Input | EventCategory::Keyboard; }
    };

    struct WindowCloseEvent : public Event
    {
        WindowCloseEvent() = default;

        EVENT_CLASS_BOILERPLATE(WindowClose)

        virtual EventCategory GetCategoryFlags() const override { return EventCategory::Application; }
        virtual EventPriority GetPriority() const override { return EventPriority::Critical; }
    };

    struct WindowResizeEvent : public Event
    {
        WindowResizeEvent(uint32_t width, uint32_t height)
            : Width(width), Height(height) {}

        uint32_t Width, Height;

        EVENT_CLASS_BOILERPLATE(WindowResize)

        virtual EventCategory GetCategoryFlags() const override { return EventCategory::Application; }
    };

    struct WindowDropEvent : public Event
    {
        WindowDropEvent(const std::vector<std::string>& paths)
            : Paths(paths) {}

        std::vector<std::string> Paths;

        EVENT_CLASS_BOILERPLATE(WindowDrop)

        virtual EventCategory GetCategoryFlags() const override { return EventCategory::Application; }
    };

    struct UIWidgetEvent : public Event
    {
        UIWidgetEvent(const std::string& widgetId, const std::string& action)
            : WidgetId(widgetId), Action(action) {}

        std::string WidgetId;
        std::string Action;

        EVENT_CLASS_BOILERPLATE(UIWidget)

        virtual EventCategory GetCategoryFlags() const override { return EventCategory::UI; }
    };

    struct UIValueChangedEvent : public Event
    {
        UIValueChangedEvent(const std::string& widgetId, const std::string& value)
            : WidgetId(widgetId), Value(value) {}

        std::string WidgetId;
        std::string Value;

        EVENT_CLASS_BOILERPLATE(UIValueChanged)

        virtual EventCategory GetCategoryFlags() const override { return EventCategory::UI; }
    };

    struct UISelectionChangedEvent : public Event
    {
        UISelectionChangedEvent(const std::string& sourceId, const std::string& selectedItem)
            : SourceId(sourceId), SelectedItem(selectedItem) {}

        std::string SourceId;
        std::string SelectedItem;

        EVENT_CLASS_BOILERPLATE(UISelectionChanged)

        virtual EventCategory GetCategoryFlags() const override { return EventCategory::UI; }
    };

    struct CommandHistoryChangedEvent : public Event
    {
        CommandHistoryChangedEvent() = default;

        EVENT_CLASS_BOILERPLATE(CommandHistoryChanged)

        virtual EventCategory GetCategoryFlags() const override { return EventCategory::Application; }
    };

}
