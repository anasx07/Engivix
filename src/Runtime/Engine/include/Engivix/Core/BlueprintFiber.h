#pragma once
#include "Engivix/Core.h"
#include "Engivix/Core/BlueprintIR.h"
#include "Engivix/Core/BlueprintCallStack.h"
#include "Engivix/Core/BlueprintTimeline.h"
#include "Engivix/Core/BlueprintEventDispatcher.h"
#include "Engivix/Scene/Entity.h"
#include <entt/entity/fwd.hpp>
#include <vector>
#include <memory>
#include <string>
#include <unordered_map>
#include <random>
#include <functional>

namespace Engivix {

    class Scene;

    enum class EFiberStatus : uint8_t {
        Ready,
        Running,
        Suspended, // Waiting for Latent Action (e.g. TimerDelay, Timeline, Async task)
        Completed,
        Yielded,
        Faulted
    };

    struct IRCallFrame {
        uint32_t CallerNodeIdx = kInvalidIRIndex;
        uint32_t ReturnNodeIdx = kInvalidIRIndex;
        uint16_t ReturnPinIdx = kInvalidIRPinIndex;
        uint32_t EntryNodeIdx = kInvalidIRIndex;
        std::string FunctionName;
        std::vector<BPVariant> LocalVarSlots;
        std::vector<BPVariant> SavedOutputPinValues;
    };

    enum class IRLoopKind : uint8_t { For, While, ForEach };

    struct IRLoopFrame {
        IRLoopKind Kind = IRLoopKind::For;
        uint32_t LoopNodeIdx = kInvalidIRIndex;
        int CurrentIndex = 0;
        int LastIndex = 0;
        std::shared_ptr<BPArray> Array;
        size_t CallStackDepth = 0;
        bool IsCompleted = false;
    };

    struct IRSequenceBranch {
        uint32_t NodeIdx = kInvalidIRIndex;
        uint16_t NextOutputPinIdx = 0;
        size_t CallStackDepth = 0;
        size_t LoopStackDepth = 0;
    };

    struct IRECSQueryFrame {
        uint32_t NodeIdx = kInvalidIRIndex;
        std::vector<entt::entity> Entities;
        size_t CurrentIndex = 0;
        bool Completed = false;
        bool IsParallel = false;
    };

    struct ExecutionContext {
        uint64_t FiberId = 0;
        EFiberStatus Status = EFiberStatus::Ready;
        uint32_t CurrentNodeIdx = kInvalidIRIndex;
        uint16_t EntryPinIdx = 0;

        // Isolated stacks: prevents cross-branch or cross-fiber state pollution
        std::vector<IRCallFrame> CallStack;
        std::vector<IRLoopFrame> LoopStack;
        std::vector<IRSequenceBranch> SequenceStack;
        std::vector<IRECSQueryFrame> ECSQueryStack;

        // Connected Scene (Official EnTT ECS)
        Scene* ActiveScene = nullptr;
        entt::entity CurrentECSEntity = entt::null;

        // Instance variable storage (indexed by uint16_t dense slot index)
        std::vector<BPVariant> InstanceVarSlots;

        // Local variable storage for current function or local scope
        std::vector<BPVariant> LocalVarSlots;

        // Pure evaluation cache & Exec node output storage
        std::vector<BPVariant> PureCache;
        std::vector<BPVariant> OutputPinValues;
        std::vector<uint32_t> OutputPinEpoch;
        uint32_t CurrentEvalEpoch = 1;
        float DeltaTime = 0.016f;

        // Per-node stateful flow tracking
        struct DoOnceState { bool Closed = false; bool Initialized = false; };
        struct GateState { bool IsOpen = true; bool Initialized = false; };
        struct FlipFlopState { bool IsA = true; };
        struct DoNState { int Counter = 0; };
        struct MultiGateState { int CurrentIndex = 0; bool Initialized = false; std::vector<bool> Taken; };
        struct FiberTimer {
            int Handle = 0;
            BPDelegate Delegate;
            float Time = 0.0f;
            float RemainingTime = 0.0f;
            bool Looping = false;
        };

        std::unordered_map<uint32_t, DoOnceState> DoOnceStates;
        std::unordered_map<uint32_t, GateState> GateStates;
        std::unordered_map<uint32_t, FlipFlopState> FlipFlopStates;
        std::unordered_map<uint32_t, DoNState> DoNStates;
        std::unordered_map<uint32_t, MultiGateState> MultiGateStates;
        std::unordered_map<uint32_t, TimelineRuntimeState> Timelines;
        std::vector<FiberTimer> ActiveTimers;
        int NextTimerHandle = 1;
        std::unordered_map<std::string, BlueprintEventDispatcher> LocalDispatchers;
        std::unordered_map<std::string, BPVariant> LastReturnValues;
        std::mt19937 Rng{std::random_device{}()};

        // Movable & copyable state
        ExecutionContext() = default;
        ExecutionContext(ExecutionContext&&) noexcept = default;
        ExecutionContext& operator=(ExecutionContext&&) noexcept = default;
        ExecutionContext(const ExecutionContext&) = default;
        ExecutionContext& operator=(const ExecutionContext&) = default;

        // Owner Entity
        Entity OwnerEntity;

        // Latent action delay timer
        float RemainingDelay = 0.0f;
        std::string FaultMessage;
        struct DelayedBranch {
            uint32_t DelayNodeIdx = kInvalidIRIndex;
            uint32_t ResumeNodeIdx = kInvalidIRIndex;
            uint16_t ResumePinIdx = 0;
            float RemainingDelay = 0.0f;
        };
        std::vector<DelayedBranch> PendingDelays;

        // Debugger state
        bool IsExecuting = false;
        bool IsPaused = false;
        bool StepMode = false;
        bool StopRequested = false;
        bool SkipPauseOnEntry = false;
        uint32_t ActiveNodeIdx = kInvalidIRIndex;
        uint32_t PausedNodeIdx = kInvalidIRIndex;

        // Latent Ability Task state (GAS 2.0)
        enum class ELatentTaskType : uint8_t { None, Delay, InputRelease, Overlap, Montage };
        ELatentTaskType LatentTaskType = ELatentTaskType::None;
        KeyCode LatentInputKey = KeyCode::Unknown;
        std::string LatentMontageName;
        float LatentMontageRemainingTime = 0.0f;
        Entity LatentOverlapTarget;
        Entity LatentOverlappedEntity;
        bool LatentConditionMet = false;

        // Debug trace / execution log
        using LogCallback = std::function<void(const std::string&, bool, bool, glm::vec4, float, const std::string&)>;
        using NodeTraceCallback = std::function<void(const std::string& nodeId, const std::string& nodeTitle)>;
        std::vector<std::string> ExecutionLog;
        std::vector<BPVariant> EventArgs;
        std::function<void(const std::string&)> OnPrintLog;
        LogCallback OnDetailedPrintLog;
        NodeTraceCallback OnNodeTrace;

        void Log(const std::string& msg) {
            ExecutionLog.push_back(msg);
            if (OnPrintLog) {
                OnPrintLog(msg);
            }
        }
    };

    class ENGIVIX_API BlueprintFiberVM {
    public:
        static constexpr size_t kMaxCallStackDepth = 250;
        static constexpr uint32_t kMaxInstructionsPerStep = 50000;

        // Returns true if all nodes in ir are natively supported by BlueprintFiberVM
        static bool SupportsGraph(const CompiledBlueprintIR& ir);

        // Initializes a fresh execution context with dense variable slots pre-allocated
        static ExecutionContext CreateContext(
            const CompiledBlueprintIR& ir,
            Entity ownerEntity = {},
            Scene* activeScene = nullptr
        );

        // Executes an event by name using O(1) Event Entry Jump Table
        static EFiberStatus ExecuteEvent(
            ExecutionContext& ctx,
            const CompiledBlueprintIR& ir,
            const std::string& eventType,
            const std::vector<BPVariant>& args = {}
        );

        // Executes a fiber from a starting IRNode index
        static EFiberStatus ExecuteFiber(
            ExecutionContext& ctx,
            const CompiledBlueprintIR& ir,
            uint32_t startNodeIdx,
            uint16_t startPinIdx = 0
        );

        // Advances a fiber by deltaTime; resumes suspended fibers if timer expires
        static EFiberStatus StepFiber(
            ExecutionContext& ctx,
            const CompiledBlueprintIR& ir,
            float deltaTime
        );

        // Variable, flow, and debugger helpers
        static void SetVariable(ExecutionContext& ctx, const CompiledBlueprintIR& ir, const std::string& name, const BPVariant& value);
        static BPVariant GetVariable(const ExecutionContext& ctx, const CompiledBlueprintIR& ir, const std::string& name, const BPVariant& defaultVal = 0.0f);
        static void ResetFlowStates(ExecutionContext& ctx);
        static void Resume(ExecutionContext& ctx, const CompiledBlueprintIR& ir);
        static void StepNext(ExecutionContext& ctx, const CompiledBlueprintIR& ir);
        static void Stop(ExecutionContext& ctx);

        // Entity, FiberId & shared event dispatcher registry for Fiber contexts
        static void RegisterContext(Entity entity, ExecutionContext* ctx, const CompiledBlueprintIR* ir);
        static void RegisterFiberContext(ExecutionContext* ctx, const CompiledBlueprintIR* ir);
        static void UnregisterFiberContext(uint64_t fiberId);
        static void UnregisterContext(Entity entity);
        static bool GetContextForEntity(Entity entity, ExecutionContext*& outCtx, const CompiledBlueprintIR*& outIr);
        static bool GetContextForFiberId(uint64_t fiberId, ExecutionContext*& outCtx, const CompiledBlueprintIR*& outIr);
        static void BindEvent(ExecutionContext& ctx, const std::string& dispatcherName, const BPDelegate& delegate);
        static void UnbindEvent(ExecutionContext& ctx, const std::string& dispatcherName, const BPDelegate& delegate);
        static void BroadcastEvent(ExecutionContext& ctx, const CompiledBlueprintIR& ir, const std::string& dispatcherName);
        static void BindSharedEvent(const std::string& dispatcherName, const BPDelegate& delegate);
        static void UnbindSharedEvent(const std::string& dispatcherName, const BPDelegate& delegate);
        static void ClearSharedDispatchers();

        // Evaluates an input pin against the flat IR and fiber cache
        static BPVariant EvaluateInputPin(
            ExecutionContext& ctx,
            const CompiledBlueprintIR& ir,
            const IRNode* node,
            uint16_t pinIdx,
            std::vector<bool>& visitedNodes
        );

        // Evaluates an input pin by name convenience
        static BPVariant EvaluateInputPin(
            ExecutionContext& ctx,
            const CompiledBlueprintIR& ir,
            const IRNode* node,
            const std::string& pinName
        );

        // Evaluates an input pin by name convenience with visited set
        static BPVariant EvaluateInputPin(
            ExecutionContext& ctx,
            const CompiledBlueprintIR& ir,
            const IRNode* node,
            const std::string& pinName,
            std::vector<bool>& visitedNodes
        );

    private:
        static BPVariant EvaluatePureNode(
            ExecutionContext& ctx,
            const CompiledBlueprintIR& ir,
            const IRNode* node,
            uint16_t evalOutputPinIdx,
            std::vector<bool>& visitedNodes
        );
    };

}
