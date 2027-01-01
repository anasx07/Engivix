#pragma once
#include "Engivix/Core.h"
#include "Engivix/Core/Memory.h"
#include "Engivix/Core/Ref.h"
#include "Engivix/Core/RefCounted.h"
#include "Engivix/Core/MulticastDelegate.h"
#include "Engivix/Core/UUID.h"
#include <entt/entt.hpp>
#include <glm/glm.hpp>
#include <unordered_map>
#include <string>
#include <vector>
#include <functional>
#include <tuple>
#include <type_traits>
#include <memory>

#include "Engivix/Scene/SceneState.h"
#include "Engivix/Scene/SceneEvents.h"

namespace Engivix::UI {
    class SWidget;
}

namespace Engivix {

    struct AnimNotifyEvent;

    // ── Bevy-Style Functional Systems Helpers ──

    struct ENGIVIX_API TimeResource {
        float DeltaTime = 0.016f;
    };

    template<typename T>
    struct Res {
        const T* Pointer = nullptr;
        const T* operator->() const { return Pointer; }
        const T& operator*() const { return *Pointer; }
        explicit operator bool() const { return Pointer != nullptr; }
    };

    template<typename T>
    struct ResMut {
        T* Pointer = nullptr;
        T* operator->() const { return Pointer; }
        T& operator*() const { return *Pointer; }
        explicit operator bool() const { return Pointer != nullptr; }
    };

    template<typename T>
    struct Added {
        using Type = T;
    };

    template<typename T>
    struct Changed {
        using Type = T;
    };

    template<typename T>
    struct IsAdded : std::false_type {};

    template<typename T>
    struct IsAdded<Added<T>> : std::true_type {};

    template<typename T>
    struct IsChanged : std::false_type {};

    template<typename T>
    struct IsChanged<Changed<T>> : std::true_type {};

    template<typename T>
    struct Exclude {
        using Type = T;
    };

    template<typename... Types>
    struct Or {
        using TupleType = std::tuple<Types...>;
    };

    template<typename T>
    struct IsExclude : std::false_type {};

    template<typename T>
    struct IsExclude<Exclude<T>> : std::true_type {};

    template<typename T>
    struct IsOr : std::false_type {};

    template<typename... Types>
    struct IsOr<Or<Types...>> : std::true_type {};

    template<typename T>
    struct BaseComponent {
        using Type = T;
    };

    template<typename T>
    struct BaseComponent<Exclude<T>> {
        using Type = T;
    };

    template<typename... Types>
    struct BaseComponent<Or<Types...>> {
        using Type = void;
    };

    template<typename T>
    struct BaseComponent<Added<T>> {
        using Type = T;
    };

    template<typename T>
    struct BaseComponent<Changed<T>> {
        using Type = T;
    };

    template<typename T>
    using BaseComponent_t = typename BaseComponent<T>::Type;

    template<typename GetsTuple, typename ExcludesTuple>
    struct ViewTypeHelper;

    template<typename... Gets, typename... Excludes>
    struct ViewTypeHelper<std::tuple<Gets...>, std::tuple<Excludes...>> {
        using Type = entt::view<entt::get_t<Gets...>, entt::exclude_t<Excludes...>>;
    };

    template<typename T>
    struct GetExcludeType {
        using Type = void;
    };

    template<typename T>
    struct GetExcludeType<Exclude<T>> {
        using Type = T;
    };

    template<typename... Components>
    struct PartitionComponents;

    template<>
    struct PartitionComponents<> {
        using Gets = std::tuple<>;
        using Excludes = std::tuple<>;
    };

    template<typename Head, typename... Tail>
    struct PartitionComponents<Head, Tail...> {
        using Sub = PartitionComponents<Tail...>;

        using Gets = std::conditional_t<
            !IsExclude<Head>::value && !IsOr<Head>::value,
            decltype(std::tuple_cat(std::declval<std::tuple<BaseComponent_t<Head>>>(), std::declval<typename Sub::Gets>())),
            typename Sub::Gets
        >;

        using Excludes = std::conditional_t<
            IsExclude<Head>::value,
            decltype(std::tuple_cat(std::declval<std::tuple<typename GetExcludeType<Head>::Type>>(), std::declval<typename Sub::Excludes>())),
            typename Sub::Excludes
        >;
    };

    template<typename... Components>
    using BuildViewType_t = typename ViewTypeHelper<
        typename PartitionComponents<Components...>::Gets,
        typename PartitionComponents<Components...>::Excludes
    >::Type;

    struct ComponentChangeState {
        std::vector<uint32_t> AddedFrame;
        std::vector<uint32_t> ChangedFrame;
    };

    struct ChangeTracker {
        uint32_t CurrentFrame = 1;
        std::unordered_map<entt::id_type, ComponentChangeState> States;
        std::unordered_set<entt::id_type> TrackedTypes;

        void Clear() {
            CurrentFrame++;
            if (CurrentFrame == 0) {
                CurrentFrame = 1;
                for (auto& [id, state] : States) {
                    std::fill(state.AddedFrame.begin(), state.AddedFrame.end(), 0);
                    std::fill(state.ChangedFrame.begin(), state.ChangedFrame.end(), 0);
                }
            }
        }
    };

    template<typename T>
    inline void OnComponentConstruct(entt::registry& registry, entt::entity entity) {
        if (auto* tracker = registry.ctx().find<ChangeTracker>()) {
            auto& state = tracker->States[entt::type_hash<T>::value()];
            auto idx = static_cast<size_t>(entt::to_entity(entity));
            if (idx >= state.AddedFrame.size()) {
                state.AddedFrame.resize(idx + 1024, 0);
                state.ChangedFrame.resize(idx + 1024, 0);
            }
            state.AddedFrame[idx] = tracker->CurrentFrame;
            state.ChangedFrame[idx] = tracker->CurrentFrame;
        }
    }

    template<typename T>
    inline void OnComponentUpdate(entt::registry& registry, entt::entity entity) {
        if (auto* tracker = registry.ctx().find<ChangeTracker>()) {
            auto& state = tracker->States[entt::type_hash<T>::value()];
            auto idx = static_cast<size_t>(entt::to_entity(entity));
            if (idx >= state.ChangedFrame.size()) {
                state.ChangedFrame.resize(idx + 1024, 0);
            }
            state.ChangedFrame[idx] = tracker->CurrentFrame;
        }
    }

    template<typename T>
    inline void InitializeChangeTracking(entt::registry& registry) {
        if (!registry.ctx().contains<ChangeTracker>()) {
            registry.ctx().emplace<ChangeTracker>();
        }
        auto& tracker = registry.ctx().get<ChangeTracker>();
        entt::id_type typeId = entt::type_hash<T>::value();
        if (tracker.TrackedTypes.find(typeId) == tracker.TrackedTypes.end()) {
            registry.on_construct<T>().template connect<&OnComponentConstruct<T>>();
            registry.on_update<T>().template connect<&OnComponentUpdate<T>>();
            tracker.TrackedTypes.insert(typeId);
        }
    }

    template<typename... Types>
    inline bool CheckOrFilterInternal(entt::registry& registry, entt::entity entity, std::tuple<Types...>*) {
        return (registry.all_of<std::remove_const_t<BaseComponent_t<Types>>>(entity) || ...);
    }

    template<typename Comp>
    inline bool CheckOrFilter(entt::registry& registry, entt::entity entity) {
        using TupleType = typename Comp::TupleType;
        return CheckOrFilterInternal(registry, entity, (TupleType*)nullptr);
    }

    template<typename Comp>
    struct FilterCache {
        static constexpr bool NeedsState = IsAdded<Comp>::value || IsChanged<Comp>::value;
        const ComponentChangeState* State = nullptr;
        uint32_t CurrentFrame = 0;

        void Init(entt::registry* reg) {
            if constexpr (NeedsState) {
                if (reg) {
                    if (auto* tracker = reg->ctx().find<ChangeTracker>()) {
                        CurrentFrame = tracker->CurrentFrame;
                        using T = typename Comp::Type;
                        auto typeId = entt::type_hash<T>::value();
                        auto it = tracker->States.find(typeId);
                        if (it != tracker->States.end()) {
                            State = &it->second;
                        }
                    }
                }
            }
        }

        bool Check(entt::registry* reg, entt::entity entity) const {
            if constexpr (IsExclude<Comp>::value) {
                return true;
            } else if constexpr (IsOr<Comp>::value) {
                return CheckOrFilter<Comp>(*reg, entity);
            } else if constexpr (IsAdded<Comp>::value) {
                if (!State) return false;
                auto idx = static_cast<size_t>(entt::to_entity(entity));
                return idx < State->AddedFrame.size() && State->AddedFrame[idx] == CurrentFrame;
            } else if constexpr (IsChanged<Comp>::value) {
                if (!State) return false;
                auto idx = static_cast<size_t>(entt::to_entity(entity));
                return idx < State->ChangedFrame.size() && State->ChangedFrame[idx] == CurrentFrame;
            } else {
                return true;
            }
        }
    };

    template<typename Comp>
    inline bool CheckFilter(entt::registry& registry, entt::entity entity) {
        FilterCache<Comp> cache;
        cache.Init(&registry);
        return cache.Check(&registry, entity);
    }

    template<typename... Components>
    struct FilteredEach {
        using ViewType = BuildViewType_t<Components...>;
        using EachType = decltype(std::declval<ViewType>().each());
        using UnderlyingIterator = decltype(std::declval<EachType>().begin());
        
        struct Iterator {
            UnderlyingIterator Current;
            UnderlyingIterator End;
            entt::registry* Registry = nullptr;
            std::tuple<FilterCache<Components>...> Caches;

            auto operator*() const {
                return *Current;
            }

            Iterator& operator++() {
                ++Current;
                AdvanceToNextValid();
                return *this;
            }

            bool operator!=(const Iterator& other) const {
                return Current != other.Current;
            }

            void AdvanceToNextValid() {
                while (Current != End) {
                    entt::entity entity = std::get<0>(*Current);
                    bool matches = std::apply([&](const auto&... cache) {
                        return (cache.Check(Registry, entity) && ...);
                    }, Caches);
                    if (matches) {
                        break;
                    }
                    ++Current;
                }
            }
        };

        UnderlyingIterator ItBegin;
        UnderlyingIterator ItEnd;
        entt::registry* Registry = nullptr;
        std::tuple<FilterCache<Components>...> Caches;

        FilteredEach(UnderlyingIterator begin, UnderlyingIterator end, entt::registry* registry)
            : ItBegin(begin), ItEnd(end), Registry(registry) {
            std::apply([registry](auto&... cache) {
                (cache.Init(registry), ...);
            }, Caches);
        }

        Iterator begin() const {
            Iterator it{ ItBegin, ItEnd, Registry, Caches };
            it.AdvanceToNextValid();
            return it;
        }

        Iterator end() const {
            return Iterator{ ItEnd, ItEnd, Registry, Caches };
        }
    };

    template<typename... Components>
    struct Query {
        using ViewType = BuildViewType_t<Components...>;
        ViewType View;
        entt::registry* Registry = nullptr;

        auto each() const {
            auto eachView = View.each();
            return FilteredEach<Components...>{ eachView.begin(), eachView.end(), Registry };
        }
    };

    struct IEventBuffer {
        virtual ~IEventBuffer() = default;
        virtual void Update() = 0;
    };

    template<typename T>
    struct EventInstance {
        T EventData;
        uint32_t Id;
    };

    template<typename T>
    struct EventBuffer : public IEventBuffer {
        std::vector<EventInstance<T>> Current;
        std::vector<EventInstance<T>> Previous;
        uint32_t NextId = 0;

        void Send(const T& event) {
            Current.push_back({ event, NextId++ });
        }

        void Send(T&& event) {
            Current.push_back({ std::move(event), NextId++ });
        }

        virtual void Update() override {
            Previous = std::move(Current);
            Current.clear();
        }
    };

    struct EventRegistry {
        EventRegistry() = default;
        ~EventRegistry() = default;

        // Move-only type because of unique_ptr
        EventRegistry(const EventRegistry&) = delete;
        EventRegistry& operator=(const EventRegistry&) = delete;
        EventRegistry(EventRegistry&&) noexcept = default;
        EventRegistry& operator=(EventRegistry&&) noexcept = default;

        std::unordered_map<entt::id_type, std::unique_ptr<IEventBuffer>> Buffers;
        std::unordered_map<void*, std::unordered_map<entt::id_type, uint32_t>> SystemReaderStates;

        template<typename T>
        EventBuffer<T>& GetBuffer() {
            auto typeId = entt::type_hash<T>::value();
            auto it = Buffers.find(typeId);
            if (it == Buffers.end()) {
                auto buffer = std::make_unique<EventBuffer<T>>();
                auto* ptr = buffer.get();
                Buffers[typeId] = std::move(buffer);
                return *ptr;
            }
            return static_cast<EventBuffer<T>&>(*it->second);
        }

        void UpdateAll() {
            for (auto& [id, buf] : Buffers) {
                buf->Update();
            }
        }
    };

    template<typename T>
    struct EventWriter {
        EventBuffer<T>* Buffer = nullptr;

        void Send(const T& event) {
            if (Buffer) Buffer->Send(event);
        }

        void Send(T&& event) {
            if (Buffer) Buffer->Send(std::move(event));
        }
    };

    template<typename T>
    struct EventReader {
        const EventBuffer<T>* Buffer = nullptr;
        mutable uint32_t* LastReadId = nullptr;

        struct Iterator {
            const EventBuffer<T>* Buffer = nullptr;
            size_t Index = 0;
            bool InCurrent = false;
            uint32_t LastReadId = 0;

            const T& operator*() const {
                return InCurrent ? Buffer->Current[Index].EventData : Buffer->Previous[Index].EventData;
            }

            const T* operator->() const {
                return &(InCurrent ? Buffer->Current[Index].EventData : Buffer->Previous[Index].EventData);
            }

            Iterator& operator++() {
                Advance();
                return *this;
            }

            bool operator!=(const Iterator& other) const {
                return InCurrent != other.InCurrent || Index != other.Index;
            }

            void Advance() {
                if (!InCurrent) {
                    Index++;
                    while (Index < Buffer->Previous.size()) {
                        if (Buffer->Previous[Index].Id >= LastReadId) return;
                        Index++;
                    }
                    InCurrent = true;
                    Index = 0;
                } else {
                    Index++;
                }

                while (Index < Buffer->Current.size()) {
                    if (Buffer->Current[Index].Id >= LastReadId) return;
                    Index++;
                }
            }
        };

        struct Iterable {
            const EventBuffer<T>* Buffer = nullptr;
            uint32_t LastReadId = 0;
            mutable uint32_t* TargetLastReadId = nullptr;

            Iterator begin() const {
                if (!Buffer) return Iterator{};
                Iterator it{ Buffer, 0, false, LastReadId };
                while (it.Index < Buffer->Previous.size()) {
                    if (Buffer->Previous[it.Index].Id >= LastReadId) return it;
                    it.Index++;
                }
                it.InCurrent = true;
                it.Index = 0;
                while (it.Index < Buffer->Current.size()) {
                    if (Buffer->Current[it.Index].Id >= LastReadId) return it;
                    it.Index++;
                }
                return it;
            }

            Iterator end() const {
                if (!Buffer) return Iterator{};
                return Iterator{ Buffer, Buffer->Current.size(), true, LastReadId };
            }

            ~Iterable() {
                if (Buffer && TargetLastReadId) {
                    uint32_t maxId = LastReadId;
                    if (!Buffer->Previous.empty()) maxId = std::max(maxId, Buffer->Previous.back().Id + 1);
                    if (!Buffer->Current.empty()) maxId = std::max(maxId, Buffer->Current.back().Id + 1);
                    *TargetLastReadId = maxId;
                }
            }
        };

        Iterable Read() const {
            return Iterable{ Buffer, LastReadId ? *LastReadId : 0, LastReadId };
        }
    };

    struct TimerHandle {
        uint64_t Id = 0;
        explicit operator bool() const { return Id != 0; }
        bool operator==(const TimerHandle& o) const { return Id == o.Id; }
    };

    struct Timer {
        uint64_t Id = 0;
        float Rate = 0.0f;
        float Remaining = 0.0f;
        bool Loop = false;
        bool Paused = false;
        std::function<void()> Callback;
    };

    class ENGIVIX_API TimerManager {
    public:
        TimerManager() = default;

        TimerHandle SetTimer(float rate, std::function<void()> callback, bool loop = false) {
            TimerHandle handle{ m_NextId++ };
            Timer timer{ handle.Id, rate, rate, loop, false, std::move(callback) };
            m_Timers.push_back(std::move(timer));
            return handle;
        }

        void ClearTimer(TimerHandle handle) {
            if (!handle) return;
            m_Timers.erase(std::remove_if(m_Timers.begin(), m_Timers.end(), [handle](const Timer& t) {
                return t.Id == handle.Id;
            }), m_Timers.end());
        }

        void PauseTimer(TimerHandle handle) {
            for (auto& t : m_Timers) {
                if (t.Id == handle.Id) {
                    t.Paused = true;
                    break;
                }
            }
        }

        void ResumeTimer(TimerHandle handle) {
            for (auto& t : m_Timers) {
                if (t.Id == handle.Id) {
                    t.Paused = false;
                    break;
                }
            }
        }

        bool IsTimerActive(TimerHandle handle) const {
            for (const auto& t : m_Timers) {
                if (t.Id == handle.Id) return true;
            }
            return false;
        }

        float GetTimerRemaining(TimerHandle handle) const {
            for (const auto& t : m_Timers) {
                if (t.Id == handle.Id) return t.Remaining;
            }
            return 0.0f;
        }

        void Tick(float deltaTime) {
            FrameVector<Timer> activeTimers(m_Timers.begin(), m_Timers.end());
            FrameVector<uint64_t> clearedIds;

            for (auto& t : activeTimers) {
                if (std::find_if(m_Timers.begin(), m_Timers.end(), [&t](const Timer& actual) { return actual.Id == t.Id; }) == m_Timers.end()) {
                    continue;
                }

                if (t.Paused) continue;

                t.Remaining -= deltaTime;
                if (t.Remaining <= 0.0f) {
                    if (t.Callback) {
                        t.Callback();
                    }

                    if (t.Loop) {
                        for (auto& actual : m_Timers) {
                            if (actual.Id == t.Id) {
                                actual.Remaining = actual.Rate;
                                break;
                            }
                        }
                    } else {
                        clearedIds.push_back(t.Id);
                    }
                } else {
                    for (auto& actual : m_Timers) {
                        if (actual.Id == t.Id) {
                            actual.Remaining = t.Remaining;
                            break;
                        }
                    }
                }
            }

            for (uint64_t id : clearedIds) {
                m_Timers.erase(std::remove_if(m_Timers.begin(), m_Timers.end(), [id](const Timer& actual) {
                    return actual.Id == id;
                }), m_Timers.end());
            }
        }

    private:
        std::vector<Timer> m_Timers;
        uint64_t m_NextId = 1;
    };

    // ────── Parallel System Scheduler & Thread Safety Analysis ──────

    struct SystemAccess {
        bool WritesWorld = false;
        std::unordered_set<entt::id_type> ReadResources;
        std::unordered_set<entt::id_type> WriteResources;
        std::unordered_set<entt::id_type> ReadComponents;
        std::unordered_set<entt::id_type> WriteComponents;
    };

    template<typename... Ts>
    struct Read {};

    template<typename... Ts>
    struct Write {};

    template<typename AccessList>
    struct TypedAccessExtractor;

    template<typename... Ts>
    struct TypedAccessExtractor<Read<Ts...>> {
        static void ExtractReads(SystemAccess& access) {
            (access.ReadComponents.insert(entt::type_hash<std::remove_cv_t<Ts>>::value()), ...);
        }
    };

    template<typename... Ts>
    struct TypedAccessExtractor<Write<Ts...>> {
        static void ExtractWrites(SystemAccess& access) {
            (access.WriteComponents.insert(entt::type_hash<std::remove_cv_t<Ts>>::value()), ...);
        }
    };

    template<typename Param>
    struct AccessExtractor {
        static void Extract(SystemAccess& access) {
            if constexpr (std::is_same_v<std::decay_t<Param>, entt::registry&> || std::is_same_v<std::decay_t<Param>, entt::registry>) {
                access.WritesWorld = true;
            }
        }
    };

    template<typename T>
    struct AccessExtractor<Res<T>> {
        static void Extract(SystemAccess& access) {
            access.ReadResources.insert(entt::type_hash<T>::value());
        }
    };

    template<typename T>
    struct AccessExtractor<ResMut<T>> {
        static void Extract(SystemAccess& access) {
            access.WriteResources.insert(entt::type_hash<T>::value());
        }
    };

    template<typename Comp>
    struct ComponentAccessExtractor {
        static void Extract(SystemAccess& access) {
            using Base = BaseComponent_t<Comp>;
            if constexpr (std::is_const_v<Base>) {
                access.ReadComponents.insert(entt::type_hash<std::remove_const_t<Base>>::value());
            } else {
                access.WriteComponents.insert(entt::type_hash<Base>::value());
            }
        }
    };

    template<typename T>
    struct ComponentAccessExtractor<Exclude<T>> {
        static void Extract(SystemAccess& access) {
            access.ReadComponents.insert(entt::type_hash<std::remove_const_t<T>>::value());
        }
    };

    template<typename... Types>
    struct ComponentAccessExtractor<Or<Types...>> {
        static void Extract(SystemAccess& access) {
            (ComponentAccessExtractor<Types>::Extract(access), ...);
        }
    };

    template<typename... Components>
    struct AccessExtractor<Query<Components...>> {
        static void Extract(SystemAccess& access) {
            (ComponentAccessExtractor<Components>::Extract(access), ...);
        }
    };

    template<typename T>
    struct AccessExtractor<EventReader<T>> {
        static void Extract(SystemAccess& access) {
            access.ReadResources.insert(entt::type_hash<EventBuffer<T>>::value());
        }
    };

    template<typename T>
    struct AccessExtractor<EventWriter<T>> {
        static void Extract(SystemAccess& access) {
            access.WriteResources.insert(entt::type_hash<EventBuffer<T>>::value());
        }
    };

    inline bool SetsOverlap(const std::unordered_set<entt::id_type>& s1, const std::unordered_set<entt::id_type>& s2) {
        for (auto x : s1) {
            if (s2.count(x) > 0) return true;
        }
        return false;
    }

    inline bool SystemsCompatible(const SystemAccess& a, const SystemAccess& b) {
        if (a.WritesWorld || b.WritesWorld) return false;
        if (SetsOverlap(a.WriteResources, b.ReadResources) || SetsOverlap(a.WriteResources, b.WriteResources)) return false;
        if (SetsOverlap(b.WriteResources, a.ReadResources) || SetsOverlap(b.WriteResources, a.WriteResources)) return false;
        if (SetsOverlap(a.WriteComponents, b.ReadComponents) || SetsOverlap(a.WriteComponents, b.WriteComponents)) return false;
        if (SetsOverlap(b.WriteComponents, a.ReadComponents) || SetsOverlap(b.WriteComponents, a.WriteComponents)) return false;
        return true;
    }

    // System Parameter Resolvers
    template<typename T>
    struct SystemArgResolver;

    template<>
    struct SystemArgResolver<entt::registry&> {
        static entt::registry& Resolve(entt::registry& registry, void* = nullptr) {
            return registry;
        }
    };

    template<typename T>
    struct SystemArgResolver<Res<T>> {
        static Res<T> Resolve(entt::registry& registry, void* = nullptr) {
            Res<T> r;
            if (registry.ctx().contains<T>()) {
                r.Pointer = &registry.ctx().get<T>();
            } else if (registry.ctx().contains<T*>()) {
                r.Pointer = registry.ctx().get<T*>();
            }
            return r;
        }
    };

    template<typename T>
    struct SystemArgResolver<ResMut<T>> {
        static ResMut<T> Resolve(entt::registry& registry, void* = nullptr) {
            ResMut<T> r;
            if (registry.ctx().contains<T>()) {
                r.Pointer = &registry.ctx().get<T>();
            } else if (registry.ctx().contains<T*>()) {
                r.Pointer = registry.ctx().get<T*>();
            }
            return r;
        }
    };

    template<typename T>
    struct ChangeTrackingInitializer {
        static void Init(entt::registry&) {}
    };

    template<typename T>
    struct ChangeTrackingInitializer<Added<T>> {
        static void Init(entt::registry& registry) {
            InitializeChangeTracking<T>(registry);
        }
    };

    template<typename T>
    struct ChangeTrackingInitializer<Changed<T>> {
        static void Init(entt::registry& registry) {
            InitializeChangeTracking<T>(registry);
        }
    };

    template<typename... Gets, typename... Excludes>
    inline auto GetEnTTViewHelper(entt::registry& registry, std::tuple<Gets...>*, std::tuple<Excludes...>*) {
        return registry.view<Gets...>(entt::exclude<Excludes...>);
    }

    template<typename... Components>
    inline auto GetEnTTView(entt::registry& registry) {
        using Partition = PartitionComponents<Components...>;
        using GetsTuple = typename Partition::Gets;
        using ExcludesTuple = typename Partition::Excludes;
        return GetEnTTViewHelper(registry, (GetsTuple*)nullptr, (ExcludesTuple*)nullptr);
    }

    template<typename... Components>
    struct SystemArgResolver<Query<Components...>> {
        static Query<Components...> Resolve(entt::registry& registry, void* = nullptr) {
            (ChangeTrackingInitializer<Components>::Init(registry), ...);
            return Query<Components...>{ GetEnTTView<Components...>(registry), &registry };
        }
    };

    template<typename T>
    struct SystemArgResolver<EventWriter<T>> {
        static EventWriter<T> Resolve(entt::registry& registry, void* = nullptr) {
            if (!registry.ctx().contains<EventRegistry>()) {
                registry.ctx().emplace<EventRegistry>();
            }
            auto& eventReg = registry.ctx().get<EventRegistry>();
            auto& buffer = eventReg.template GetBuffer<T>();
            return EventWriter<T>{ &buffer };
        }
    };

    template<typename T>
    struct SystemArgResolver<EventReader<T>> {
        static EventReader<T> Resolve(entt::registry& registry, void* systemPtr = nullptr) {
            if (!registry.ctx().contains<EventRegistry>()) {
                registry.ctx().emplace<EventRegistry>();
            }
            auto& eventReg = registry.ctx().get<EventRegistry>();
            auto& buffer = eventReg.template GetBuffer<T>();
            
            uint32_t* lastReadIdPtr = nullptr;
            if (systemPtr) {
                lastReadIdPtr = &eventReg.SystemReaderStates[systemPtr][entt::type_hash<T>::value()];
            }
            return EventReader<T>{ &buffer, lastReadIdPtr };
        }
    };

    template<typename T>
    struct SystemChangeTrackingInitializer {
        static void Init(entt::registry&) {}
    };

    template<typename... Components>
    struct SystemChangeTrackingInitializer<Query<Components...>> {
        static void Init(entt::registry& registry) {
            (ChangeTrackingInitializer<Components>::Init(registry), ...);
        }
    };

    // Function Signature Traits
    template<typename T>
    struct FunctionTraits;

    template<typename ClassType, typename ReturnType, typename... Args>
    struct FunctionTraits<ReturnType(ClassType::*)(Args...) const> {
        using ArgsTuple = std::tuple<Args...>;
        static constexpr size_t ArgCount = sizeof...(Args);
    };

    template<typename ClassType, typename ReturnType, typename... Args>
    struct FunctionTraits<ReturnType(ClassType::*)(Args...)> {
        using ArgsTuple = std::tuple<Args...>;
        static constexpr size_t ArgCount = sizeof...(Args);
    };

    template<typename T>
    struct FunctionTraits : public FunctionTraits<decltype(&T::operator())> {};

    // System Invocation Wrapper
    template<typename Func, typename ArgsTuple, size_t... Is>
    inline void InvokeSystemInternal(Func& func, entt::registry& registry, std::index_sequence<Is...>) {
        func(SystemArgResolver<std::decay_t<std::tuple_element_t<Is, ArgsTuple>>>::Resolve(registry, &func)...);
    }

    struct SystemEntry {
        std::function<void(entt::registry&)> SystemFunc;
        std::vector<std::function<bool(entt::registry&)>> RunConditions;
        std::string Name;
        std::vector<std::string> RunAfter;
        std::vector<std::string> RunBefore;
        SystemAccess Access;
        std::vector<size_t> PredecessorIndices;
    };

    struct SystemBatch {
        std::vector<size_t> SystemIndices;
    };

    struct ENGIVIX_API SystemConfig {
        SystemEntry* Entry = nullptr;

        SystemConfig& RunIf(std::function<bool(entt::registry&)> condition) {
            if (Entry) {
                Entry->RunConditions.push_back(std::move(condition));
            }
            return *this;
        }

        SystemConfig& OnlyInState(SceneState state);

        SystemConfig& WithName(const std::string& name) {
            if (Entry) Entry->Name = name;
            return *this;
        }

        SystemConfig& Named(const std::string& name) {
            return WithName(name);
        }

        SystemConfig& After(const std::string& other) {
            if (Entry) Entry->RunAfter.push_back(other);
            return *this;
        }

        SystemConfig& Before(const std::string& other) {
            if (Entry) Entry->RunBefore.push_back(other);
            return *this;
        }
    };

    struct OnTimer {
        float Interval = 0.0f;
        mutable float Accumulator = 0.0f;

        OnTimer(float interval) : Interval(interval) {}

        bool operator()(entt::registry& registry) const {
            if (registry.ctx().contains<TimeResource>()) {
                float dt = registry.ctx().get<TimeResource>().DeltaTime;
                Accumulator += dt;
                if (Accumulator >= Interval) {
                    Accumulator -= Interval;
                    return true;
                }
            }
            return false;
        }
    };

    class Entity;
    class PhysicsWorld;
    class IGUIWidget;

    enum class EBlendFunction {
        Linear = 0,
        Cubic,
        EaseIn,
        EaseOut
    };

    class ENGIVIX_API Scene
    {
    public:
        Scene();
        ~Scene();

        uint64_t GetInstanceId() const { return m_InstanceId; }

        static bool IsSceneActive(const Scene* scene);

        static std::shared_ptr<Scene> Copy(std::shared_ptr<Scene> other);
        Entity DuplicateEntity(Entity entity);
        void CopyEntityTo(Entity src, Entity dst);

        Entity CreateEntity();
        Entity CreateEntity(const std::string& name);
        Entity CreateEntityWithUUID(UUID uuid, const std::string& name = std::string());
        Entity CreateEntityFromPrefab(const std::string& prefabPath);
        void DestroyEntity(Entity entity);
        void ClearEntities();
        
        Entity FindEntityByTag(const std::string& tag);
        std::vector<Entity> FindEntitiesByTag(const std::string& tag);
        Entity FindEntityByUUID(UUID uuid);
        void SetEntityTag(Entity entity, const std::string& newTag);
        void RegisterEntityUUID(UUID uuid, entt::entity handle);
        void UnregisterEntityUUID(UUID uuid);

        void ParentEntity(Entity child, Entity parent);
        void UnparentEntity(Entity entity);
        
        struct SceneAssetReference {
            entt::entity EntityID{ entt::null };
            std::string EntityName;
            std::string ComponentName;
        };

        std::vector<SceneAssetReference> FindAssetReferences(AssetHandle handle) const;
        void ReplaceAssetReferences(AssetHandle oldHandle, AssetHandle newHandle);
        void FixupAssetReferences(const std::string& oldPath, const std::string& newPath);
        void RebuildBlueprintInstances(Entity entity);
        void RebuildPrefabInstances();
        void UpdateSkyTransitions(float deltaTime);
        bool IsSkyEnabled() const;
        void SetSkyEnabled(bool enabled);
        void SetViewTargetWithBlend(Entity targetCamera, float blendTime = 1.0f, EBlendFunction blendType = EBlendFunction::Cubic);
        void TriggerCameraShake(float intensity, float duration = 0.28f);
        bool IsCameraShaking() const;
        glm::vec3 GetCameraShakeOffset() const;
        
        void OnRuntimeStart();
        void OnRuntimeStop();

        // UE5-style PlayerStart lookup & runtime spawn/respawn
        Entity FindPlayerStart(int playerIndex = 0, const std::string& startTag = "");
        Entity FindPrimaryPlayerEntity(const std::string& explicitTag = "");
        bool RespawnAtPlayerStart(Entity playerEntity, const std::string& startTag = "", int playerIndex = 0);

        void SetPaused(bool paused);
        bool IsPaused() const;

        void SetOnEntityCreatedCallback(const std::function<void(Entity)>& callback);
        void SetOnEntityDestroyedCallback(const std::function<void(Entity)>& callback);
        
        // ────── Bevy-Style Functional Systems ──────
        template<typename Func>
        SystemConfig AddSystem(Func&& func) {
            using Traits = FunctionTraits<std::decay_t<Func>>;
            using ArgsTuple = typename Traits::ArgsTuple;
            constexpr size_t ArgCount = Traits::ArgCount;
            
            // Initialize change tracking immediately on system registration for all query arguments
            []<typename... Args>(entt::registry& reg, std::tuple<Args...>*) {
                (SystemChangeTrackingInitializer<std::decay_t<Args>>::Init(reg), ...);
            }(m_Registry, (ArgsTuple*)nullptr);

            SystemEntry entry;
            entry.SystemFunc = [func = std::forward<Func>(func)](entt::registry& registry) mutable {
                InvokeSystemInternal<std::decay_t<Func>, ArgsTuple>(
                    func, 
                    registry, 
                    std::make_index_sequence<ArgCount>{}
                );
            };

            // Extract parameter thread safety accesses at runtime registration
            []<typename... Args>(SystemAccess& access, std::tuple<Args...>*) {
                (AccessExtractor<std::decay_t<Args>>::Extract(access), ...);
            }(entry.Access, (ArgsTuple*)nullptr);

            return RegisterSystemInternal(std::move(entry));
        }

        // Bevy-style compile-time typed Read/Write system registration.
        // Uses entt::type_hash<T>::value() (zero strings, zero dummy query parameters).
        // Example: scene->AddTypedSystem<Read<TransformComponent>, Write<VelocityComponent>>([](entt::registry& reg) { ... });
        template<typename Reads, typename Writes, typename Func>
        SystemConfig AddTypedSystem(Func&& func) {
            SystemEntry entry;
            entry.SystemFunc = [func = std::forward<Func>(func)](entt::registry& registry) mutable {
                if constexpr (std::is_invocable_v<Func&, entt::registry&>) {
                    func(registry);
                } else {
                    func();
                }
            };

            TypedAccessExtractor<Reads>::ExtractReads(entry.Access);
            TypedAccessExtractor<Writes>::ExtractWrites(entry.Access);

            return RegisterSystemInternal(std::move(entry));
        }

        size_t GetSystemCount() const;

        void UpdateRuntime(float deltaTime);
        float GetInterpolationAlpha() const;
        void RenderRuntime();
        void OnUpdateRuntime(float deltaTime);
        void OnUpdateEditor(float deltaTime, const glm::mat4& viewMatrix, const glm::mat4& projectionMatrix);
        void MarkTransformDirty(entt::entity entity);
        void MarkSceneTransformDirty();
        bool IsSceneTransformDirty() const;
        void ClearSceneTransformDirty();
        uint64_t GetTransformRevision() const;
        glm::mat4 GetWorldTransform(entt::entity entity);
        glm::mat4 GetRenderTransform(entt::entity entity);
        glm::mat4 GetInterpolatedWorldTransform(entt::entity entity, float alpha);

        void OnViewportResize(uint32_t width, uint32_t height);
        uint32_t GetViewportWidth() const;
        uint32_t GetViewportHeight() const;
        entt::registry& GetRegistry() { return m_Registry; }
        const entt::registry& GetRegistry() const { return m_Registry; }
        std::recursive_mutex& GetRegistryMutex() const { return m_RegistryMutex; }
        glm::mat4 GetViewProjection() const;
        glm::mat4 GetViewMatrix() const;
        glm::mat4 GetProjectionMatrix() const;
        bool UpdateCameras(); // Returns true if an active scene camera was found
        void UpdateCameraSpringArms(float deltaTime);
        bool HasPrimaryCamera() const;

        TimerManager& GetTimerManager();
        PhysicsWorld* GetPhysicsWorld();
        void RenderScene(const glm::mat4& view, const glm::mat4& projection, const glm::mat4& unjitteredProjection = glm::mat4(1.0f), bool drawGrid = true);
        struct ScreenMessage {
            std::string Key;
            std::string Text;
            glm::vec4 Color;
            float TimeRemaining;
        };
        void AddScreenMessage(const std::string& key, float timeToDisplay, const glm::vec4& color, const std::string& message);
        const std::vector<ScreenMessage>& GetScreenMessages() const;

        void SetAllowSpiralOfDeathClamp(bool allow);
        bool IsSpiralOfDeathClampAllowed() const;

        void PrecomputeWorldTransforms();
        void PrecomputeRenderTransforms(float alpha);
        void UpdateSocketAttachments();

    private:
        struct Impl;
        std::unique_ptr<Impl> m_Impl;
        uint64_t m_InstanceId = 0;

        entt::registry m_Registry;
        mutable std::recursive_mutex m_RegistryMutex;

        SystemConfig RegisterSystemInternal(SystemEntry&& entry);

        friend class Entity;
        friend class SceneSerializer;
        friend class PrefabSerializer;
        friend class ScriptableEntity;
    };
}
