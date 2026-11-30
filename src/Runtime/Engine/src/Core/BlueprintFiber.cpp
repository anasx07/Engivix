#include "Engivix/Core/BlueprintFiber.h"
#include "Engivix/Core/TaskScheduler.h"
#include "Engivix/Audio/AudioMixer.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/ComponentRegistry.h"
#include "Engivix/Input.h"
#include "Engivix/GAS/GAS.h"
#include "Engivix/GAS/GameplayCueManager.h"
#include "Engivix/Animation/SkeletalAnimation.h"
#include "Engivix/Physics/PhysicsWorld.h"
#include "Engivix/Gameplay/CharacterMovementComponent.h"
#include "Engivix/GameplayTags/GameplayTag.h"
#include "Engivix/GameplayTags/GameplayTagContainer.h"
#include "Engivix/GameplayTags/GameplayTagsManager.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/BlueprintAsset.h"
#include "Engivix/UI/UIEngine.h"
#include "Gameplay/GameplayRuntimeHelpers.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <sstream>
#include <string_view>

namespace Engivix {

    namespace {
        struct FiberRegistryEntry {
            ExecutionContext* Context = nullptr;
            const CompiledBlueprintIR* IR = nullptr;
        };
        std::unordered_map<Entity, FiberRegistryEntry, EntityHasher> s_EntityToFiber;
        std::unordered_map<uint64_t, FiberRegistryEntry> s_IdToFiber;
        std::recursive_mutex s_EntityToFiberMutex;
        std::unordered_map<std::string, BlueprintEventDispatcher> s_FiberSharedDispatchers;
        std::recursive_mutex s_FiberSharedDispatchersMutex;
        std::atomic<uint64_t> s_NextFiberId{1};
    }

    static inline float VariantToFloat(const BPVariant& v) { return BPVariantToFloat(v); }
    static inline int VariantToInt(const BPVariant& v) { return BPVariantToInt(v); }
    static inline bool VariantToBool(const BPVariant& v) { return BPVariantToBool(v); }
    static inline std::string VariantToString(const BPVariant& v) { return BPVariantToDisplayString(v); }
    static inline glm::vec2 VariantToVec2(const BPVariant& v) { return BPVariantToVec2(v); }
    static inline glm::vec3 VariantToVec3(const BPVariant& v) { return BPVariantToVec3(v); }
    static inline glm::vec4 VariantToVec4(const BPVariant& v, const glm::vec4& fallback = glm::vec4(1.0f)) {
        if (auto* v4 = std::get_if<glm::vec4>(&v)) return *v4;
        if (auto* v3 = std::get_if<glm::vec3>(&v)) return glm::vec4(*v3, fallback.a);
        return fallback;
    }

    static entt::entity ResolveUITargetHandle(
        ExecutionContext& ctx,
        const CompiledBlueprintIR& ir,
        const IRNode* node,
        Scene* scene,
        std::vector<bool>* visitedNodes = nullptr
    ) {
        if (!scene) return entt::null;
        const auto* targetPin = ir.FindInputPin(node, "Target");
        if (targetPin && targetPin->HasLink()) {
            BPVariant targetVar = visitedNodes
                ? BlueprintFiberVM::EvaluateInputPin(ctx, ir, node, targetPin->PinIdx, *visitedNodes)
                : BlueprintFiberVM::EvaluateInputPin(ctx, ir, node, targetPin->Name);
            if (auto* ent = std::get_if<Entity>(&targetVar)) {
                entt::entity h = ent->GetHandle();
                return scene->GetRegistry().valid(h) ? h : entt::null;
            }
            return entt::null;
        }
        if (ctx.OwnerEntity && ctx.OwnerEntity.IsValid() && ctx.OwnerEntity.HasComponent<UIComponent>()) {
            return ctx.OwnerEntity.GetHandle();
        }
        return entt::null;
    }

    static void SetOutputPinValue(ExecutionContext& ctx, const CompiledBlueprintIR& ir, const IRNode* node, const std::string& pinName, const BPVariant& val) {
        if (!node) return;
        const auto* pin = ir.FindOutputPin(node, pinName);
        if (!pin) return;
        uint32_t globalOutIdx = node->OutputPinOffset + pin->PinIdx;
        if (globalOutIdx >= ctx.OutputPinValues.size()) {
            ctx.OutputPinValues.resize(ir.OutputPins.size(), 0.0f);
        }
        if (globalOutIdx < ctx.OutputPinValues.size()) {
            ctx.OutputPinValues[globalOutIdx] = val;
        }
        ctx.LastReturnValues[node->OriginalNodeId + "_" + pinName] = val;
    }

    static bool IsDataPin(const IRPin* p) {
        return p && p->Type != Pins::Exec && p->Type != "Execution" && p->Type != "exec" && p->Type != "Exec";
    }

    static bool AdvanceFromStacks(ExecutionContext& ctx, const CompiledBlueprintIR& ir) {
        if (!ctx.LoopStack.empty() && ctx.LoopStack.back().CallStackDepth == ctx.CallStack.size()) {
            ctx.CurrentNodeIdx = ctx.LoopStack.back().LoopNodeIdx;
            ctx.EntryPinIdx = 0;
            return true;
        }
        if (!ctx.ECSQueryStack.empty()) {
            ctx.CurrentNodeIdx = ctx.ECSQueryStack.back().NodeIdx;
            ctx.EntryPinIdx = 0;
            return true;
        }
        while (!ctx.SequenceStack.empty() && ctx.SequenceStack.back().CallStackDepth == ctx.CallStack.size()) {
            auto branch = ctx.SequenceStack.back();
            ctx.SequenceStack.pop_back();
            const auto* seqNode = ir.GetNode(branch.NodeIdx);
            if (seqNode) {
                const auto* branchPin = ir.GetOutputPin(seqNode, branch.NextOutputPinIdx);
                if (branchPin && branchPin->HasLink()) {
                    ctx.CurrentNodeIdx = branchPin->PrimaryLink.TargetNodeIdx;
                    ctx.EntryPinIdx = branchPin->PrimaryLink.TargetPinIdx;
                    return true;
                }
            }
        }
        if (!ctx.CallStack.empty()) {
            auto frame = std::move(ctx.CallStack.back());
            ctx.CallStack.pop_back();
            ctx.LocalVarSlots = std::move(frame.LocalVarSlots);
            if (!frame.SavedOutputPinValues.empty()) {
                ctx.OutputPinValues = std::move(frame.SavedOutputPinValues);
            }
            while (!ctx.LoopStack.empty() && ctx.LoopStack.back().CallStackDepth > ctx.CallStack.size()) {
                ctx.LoopStack.pop_back();
            }
            while (!ctx.SequenceStack.empty() && ctx.SequenceStack.back().CallStackDepth > ctx.CallStack.size()) {
                ctx.SequenceStack.pop_back();
            }
            ctx.CurrentNodeIdx = frame.ReturnNodeIdx;
            ctx.EntryPinIdx = frame.ReturnPinIdx;
            return ctx.CurrentNodeIdx != kInvalidIRIndex || !ctx.CallStack.empty() || !ctx.LoopStack.empty() || !ctx.SequenceStack.empty();
        }
        ctx.CurrentNodeIdx = kInvalidIRIndex;
        return false;
    }

    static const IRPin* FindExecOutputPin(const CompiledBlueprintIR& ir, const IRNode* node, const std::string& preferredName = "") {
        if (!node) return nullptr;
        if (!preferredName.empty()) {
            const auto* pin = ir.FindOutputPin(node, preferredName);
            if (pin && pin->HasLink()) return pin;
        }
        static const char* kExecNames[] = { "Output", "Then", "Completed", "Exec", "Flow" };
        for (const char* name : kExecNames) {
            const auto* pin = ir.FindOutputPin(node, name);
            if (pin && pin->HasLink()) return pin;
        }
        for (uint16_t i = 0; i < node->OutputPinCount; ++i) {
            const auto* pin = ir.GetOutputPin(node, i);
            if (pin && pin->HasLink() && (pin->Type == Pins::Exec || pin->Type == "Execution")) {
                return pin;
            }
        }
        // Fallback: first linked output pin
        for (uint16_t i = 0; i < node->OutputPinCount; ++i) {
            const auto* pin = ir.GetOutputPin(node, i);
            if (pin && pin->HasLink()) return pin;
        }
        return nullptr;
    }

    static std::string NormalizeECSComponentName(std::string raw) {
        size_t ns = raw.rfind("::");
        if (ns != std::string::npos) raw = raw.substr(ns + 2);
        if (raw == "Position" || raw == "Transform") return "TransformComponent";
        if (raw == "Velocity") return "VelocityComponent";
        return raw;
    }

    template<typename T>
    static bool MatchesComponentTypeName(std::string_view queryName) {
        std::string full(entt::type_name<T>::value());
        size_t ns = full.rfind("::");
        std::string_view shortName = (ns != std::string_view::npos) ? std::string_view(full).substr(ns + 2) : std::string_view(full);
        if (shortName == queryName) return true;
        if (shortName.ends_with("Component")) {
            std::string_view stripped = shortName.substr(0, shortName.size() - 9);
            if (stripped == queryName) return true;
        }
        return false;
    }

    static const entt::basic_sparse_set<entt::entity>* ResolveComponentStorage(const entt::registry& reg, const std::string& rawName) {
        std::string name = NormalizeECSComponentName(rawName);
        const entt::basic_sparse_set<entt::entity>* found = nullptr;
        ForEachComponent(AllComponents{}, [&]<typename T>() {
            if (!found && MatchesComponentTypeName<T>(name)) {
                found = reg.storage(entt::type_id<T>().hash());
            }
        });
        if (found) return found;

        std::string poolKey = "EngivixECSTag::" + name;
        return reg.storage(entt::hashed_string{ poolKey.c_str() }.value());
    }

    static bool HasNamedComponent(const entt::registry& reg, entt::entity entity, const std::string& rawName) {
        if (!reg.valid(entity)) return false;
        const auto* storage = ResolveComponentStorage(reg, rawName);
        return storage && storage->contains(entity);
    }

    static void AddNamedComponent(entt::registry& reg, entt::entity entity, const std::string& rawName) {
        if (!reg.valid(entity)) return;
        std::string name = NormalizeECSComponentName(rawName);
        bool handled = false;
        ForEachComponent(AllComponents{}, [&]<typename T>() {
            if (!handled && MatchesComponentTypeName<T>(name)) {
                (void)reg.get_or_emplace<T>(entity);
                handled = true;
            }
        });
        if (!handled) {
            std::string poolKey = "EngivixECSTag::" + name;
            auto& pool = reg.storage<uint8_t>(entt::hashed_string{ poolKey.c_str() }.value());
            if (!pool.contains(entity)) {
                pool.emplace(entity, uint8_t{ 1 });
            }
        }
    }

    static entt::entity EntityFromVariant(const BPVariant& v, Scene* scene) {
        if (!scene) return entt::null;
        const auto& reg = scene->GetRegistry();
        if (auto* ent = std::get_if<Entity>(&v)) {
            entt::entity h = ent->GetHandle();
            return reg.valid(h) ? h : entt::null;
        }
        uint32_t rawId = 0;
        bool hasId = false;
        if (auto* i = std::get_if<int>(&v); i && *i >= 0) {
            rawId = static_cast<uint32_t>(*i);
            hasId = true;
        } else if (auto* f = std::get_if<float>(&v); f && *f >= 0.0f) {
            rawId = static_cast<uint32_t>(*f);
            hasId = true;
        }
        if (hasId) {
            entt::entity candidate = static_cast<entt::entity>(rawId);
            if (reg.valid(candidate)) {
                return candidate;
            }
        }
        return entt::null;
    }

    static Entity ResolveFiberTargetEntity(
        ExecutionContext& ctx,
        const CompiledBlueprintIR& ir,
        const IRNode* node,
        std::vector<bool>* visitedNodes = nullptr
    ) {
        Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : (ctx.OwnerEntity ? ctx.OwnerEntity.GetScene() : nullptr);
        const auto* targetPin = ir.FindInputPin(node, "Target");
        if (targetPin && targetPin->HasLink()) {
            BPVariant targetVar = visitedNodes
                ? BlueprintFiberVM::EvaluateInputPin(ctx, ir, node, targetPin->PinIdx, *visitedNodes)
                : BlueprintFiberVM::EvaluateInputPin(ctx, ir, node, targetPin->Name);
            entt::entity h = EntityFromVariant(targetVar, scene);
            if (h != entt::null && scene) return Entity(h, scene);
        }
        if (ctx.CurrentECSEntity != entt::null && scene && scene->GetRegistry().valid(ctx.CurrentECSEntity)) {
            return Entity(ctx.CurrentECSEntity, scene);
        }
        return ctx.OwnerEntity;
    }

    static BPVariant EvaluatePinAlias(
        ExecutionContext& ctx,
        const CompiledBlueprintIR& ir,
        const IRNode* node,
        const char* primaryName,
        const char* secondaryName,
        std::vector<bool>& visitedNodes
    ) {
        if (ir.FindInputPin(node, primaryName)) {
            return BlueprintFiberVM::EvaluateInputPin(ctx, ir, node, primaryName, visitedNodes);
        }
        if (secondaryName && ir.FindInputPin(node, secondaryName)) {
            return BlueprintFiberVM::EvaluateInputPin(ctx, ir, node, secondaryName, visitedNodes);
        }
        return 0.0f;
    }

    static bool IsEventEntryNode(const IRNode& node) {
        const std::string& t = node.OriginalNodeType;
        if (!t.empty()) {
            if (t.rfind("event_", 0) == 0 || t.rfind("AnimNotify_", 0) == 0) return true;
        }
        return node.Title == "Begin Play" || node.Title == "Tick" || node.Title == "End Play";
    }

    static Entity ResolveSceneEntity(const ExecutionContext& ctx, const CompiledBlueprintIR& ir, const IRNode* node, const std::string& targetPinName = "Target") {
        if (!ctx.OwnerEntity) return {};
        const auto* targetPin = ir.FindInputPin(node, targetPinName);
        if (targetPin && targetPin->HasLink()) {
            // Note: callers needing Target pin evaluate it explicitly; if unlinked, use OwnerEntity
        }
        return ctx.OwnerEntity;
    }

    bool BlueprintFiberVM::SupportsGraph(const CompiledBlueprintIR& ir) {
        if (ir.Nodes.empty()) return true;
        for (const auto& node : ir.Nodes) {
            if (IsEventEntryNode(node)) continue;
            if (node.NodeType == ENodeType::Unknown) {
                ENG_CORE_WARN("BlueprintFiberVM::SupportsGraph rejected Unknown node '{}' (OriginalNodeType='{}')", node.Title, node.OriginalNodeType);
                return false;
            }
        }
        return true;
    }

    ExecutionContext BlueprintFiberVM::CreateContext(
        const CompiledBlueprintIR& ir,
        Entity ownerEntity,
        Scene* activeScene
    ) {
        ExecutionContext ctx;
        ctx.FiberId = s_NextFiberId.fetch_add(1, std::memory_order_relaxed);
        ctx.OwnerEntity = ownerEntity;
        ctx.ActiveScene = activeScene ? activeScene : ownerEntity.GetScene();
        ctx.InstanceVarSlots = ir.DefaultVariableValues;
        ctx.PureCache.resize(ir.Nodes.size(), 0.0f);
        ctx.OutputPinValues.resize(ir.OutputPins.size(), 0.0f);
        ctx.OutputPinEpoch.resize(ir.OutputPins.size(), 0);
        return ctx;
    }

    EFiberStatus BlueprintFiberVM::ExecuteEvent(
        ExecutionContext& ctx,
        const CompiledBlueprintIR& ir,
        const std::string& eventType,
        const std::vector<BPVariant>& args
    ) {
        ctx.EventArgs = args;
        if (eventType == "event_tick" && !args.empty()) {
            ctx.DeltaTime = VariantToFloat(args[0]);
        }
        uint32_t entryNodeIdx = ir.FindEventEntry(eventType);
        if (entryNodeIdx == kInvalidIRIndex) {
            ctx.Status = EFiberStatus::Completed;
            return ctx.Status;
        }

        return ExecuteFiber(ctx, ir, entryNodeIdx, 0);
    }

    EFiberStatus BlueprintFiberVM::ExecuteFiber(
        ExecutionContext& ctx,
        const CompiledBlueprintIR& ir,
        uint32_t startNodeIdx,
        uint16_t startPinIdx
    ) {
        ctx.CurrentNodeIdx = startNodeIdx;
        ctx.EntryPinIdx = startPinIdx;
        ctx.Status = EFiberStatus::Running;
        ctx.IsExecuting = true;
        ctx.IsPaused = false;
        ctx.PausedNodeIdx = kInvalidIRIndex;
        ctx.StopRequested = false;

        if (ctx.PureCache.size() < ir.Nodes.size()) {
            ctx.PureCache.resize(ir.Nodes.size(), 0.0f);
        }
        if (ctx.OutputPinValues.size() < ir.OutputPins.size()) {
            ctx.OutputPinValues.resize(ir.OutputPins.size(), 0.0f);
        }
        if (ctx.OutputPinEpoch.size() < ir.OutputPins.size()) {
            ctx.OutputPinEpoch.resize(ir.OutputPins.size(), 0);
        }

        if (ctx.CurrentNodeIdx == kInvalidIRIndex) {
            AdvanceFromStacks(ctx, ir);
        }

        uint32_t instructionsExecuted = 0;

        while (ctx.CurrentNodeIdx != kInvalidIRIndex && ctx.Status == EFiberStatus::Running) {
            if (ctx.StopRequested) {
                ctx.Status = EFiberStatus::Completed;
                ctx.ActiveNodeIdx = kInvalidIRIndex;
                ctx.IsExecuting = false;
                return ctx.Status;
            }
            if (++instructionsExecuted > kMaxInstructionsPerStep) {
                ctx.Status = EFiberStatus::Faulted;
                ctx.FaultMessage = "Instruction limit exceeded (potential infinite loop)";
                ctx.ActiveNodeIdx = kInvalidIRIndex;
                ctx.IsExecuting = false;
                return ctx.Status;
            }

            if (++ctx.CurrentEvalEpoch >= 0xFFFFFFF0u) {
                std::fill(ctx.OutputPinEpoch.begin(), ctx.OutputPinEpoch.end(), 0);
                ctx.CurrentEvalEpoch = 1;
            }

            const auto* node = ir.GetNode(ctx.CurrentNodeIdx);
            if (!node) {
                ctx.CurrentNodeIdx = kInvalidIRIndex;
                break;
            }

            ctx.ActiveNodeIdx = node->NodeIdx;
            if (ctx.OnNodeTrace) {
                ctx.OnNodeTrace(node->OriginalNodeId, node->Title);
            }
            if (ctx.SkipPauseOnEntry) {
                ctx.SkipPauseOnEntry = false;
            } else if (node->HasBreakpoint || ctx.StepMode) {
                ctx.IsPaused = true;
                ctx.PausedNodeIdx = node->NodeIdx;
                ctx.Status = EFiberStatus::Suspended;
                ctx.IsExecuting = false;
                return ctx.Status;
            }

            uint32_t nextNodeIdx = kInvalidIRIndex;
            uint16_t nextPinIdx = 0;

            switch (node->NodeType) {
                case ENodeType::PrintString: {
                    std::vector<bool> psVisited(ir.Nodes.size(), false);
                    std::string msg = VariantToString(EvaluatePinAlias(ctx, ir, node, "In String", "InString", psVisited));
                    ctx.Log(msg);
                    if (ctx.OnDetailedPrintLog) {
                        bool toScreen = ir.FindInputPin(node, "PrintToScreen") ? VariantToBool(EvaluateInputPin(ctx, ir, node, "PrintToScreen")) : true;
                        bool toLog = ir.FindInputPin(node, "PrintToLog") ? VariantToBool(EvaluateInputPin(ctx, ir, node, "PrintToLog")) : true;
                        glm::vec4 color(0.0f, 0.85f, 1.0f, 1.0f);
                        if (ir.FindInputPin(node, "TextColor")) {
                            BPVariant cv = EvaluateInputPin(ctx, ir, node, "TextColor");
                            if (auto* v4 = std::get_if<glm::vec4>(&cv)) color = *v4;
                        }
                        float duration = ir.FindInputPin(node, "Duration") ? VariantToFloat(EvaluateInputPin(ctx, ir, node, "Duration")) : 2.0f;
                        std::string key = ir.FindInputPin(node, "Key") ? VariantToString(EvaluateInputPin(ctx, ir, node, "Key")) : "";
                        ctx.OnDetailedPrintLog(msg, toScreen, toLog, color, duration, key);
                    }
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) {
                        nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx;
                        nextPinIdx = execOut->PrimaryLink.TargetPinIdx;
                    }
                    break;
                }

                case ENodeType::SetVar: {
                    if (node->VarSlotIdx != kInvalidIRVarSlot && node->VarSlotIdx < ctx.InstanceVarSlots.size()) {
                        BPVariant val = EvaluateInputPin(ctx, ir, node, "Value");
                        ctx.InstanceVarSlots[node->VarSlotIdx] = val;
                    }
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) {
                        nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx;
                        nextPinIdx = execOut->PrimaryLink.TargetPinIdx;
                    }
                    break;
                }

                case ENodeType::SetLocalVar: {
                    BPVariant val = EvaluateInputPin(ctx, ir, node, "Value");
                    if (node->VarSlotIdx != kInvalidIRVarSlot && node->VarSlotIdx < ctx.LocalVarSlots.size()) {
                        ctx.LocalVarSlots[node->VarSlotIdx] = val;
                    } else if (node->VarSlotIdx != kInvalidIRVarSlot && node->VarSlotIdx < ctx.InstanceVarSlots.size()) {
                        ctx.InstanceVarSlots[node->VarSlotIdx] = val;
                    }
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) {
                        nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx;
                        nextPinIdx = execOut->PrimaryLink.TargetPinIdx;
                    }
                    break;
                }

                case ENodeType::Branch: {
                    bool condition = VariantToBool(EvaluateInputPin(ctx, ir, node, "Condition"));
                    const auto* outPin = ir.FindOutputPin(node, condition ? "True" : "False");
                    if (outPin && outPin->HasLink()) {
                        nextNodeIdx = outPin->PrimaryLink.TargetNodeIdx;
                        nextPinIdx = outPin->PrimaryLink.TargetPinIdx;
                    }
                    break;
                }

                case ENodeType::ForLoop:
                case ENodeType::ForLoopWithBreak: {
                    const auto* entryP = ir.GetInputPin(node, ctx.EntryPinIdx);
                    bool isBreakEntry = (entryP && entryP->Name == "Break");

                    IRLoopFrame* currentFrame = nullptr;
                    for (auto& frame : ctx.LoopStack) {
                        if (frame.LoopNodeIdx == node->NodeIdx) {
                            currentFrame = &frame;
                            break;
                        }
                    }

                    if (isBreakEntry) {
                        if (currentFrame) currentFrame->IsCompleted = true;
                    } else if (!currentFrame) {
                        int firstIdx = VariantToInt(EvaluateInputPin(ctx, ir, node, "FirstIndex"));
                        int lastIdx  = VariantToInt(EvaluateInputPin(ctx, ir, node, "LastIndex"));
                        ctx.LoopStack.push_back({ IRLoopKind::For, node->NodeIdx, firstIdx, lastIdx, nullptr, ctx.CallStack.size(), false });
                        currentFrame = &ctx.LoopStack.back();
                    }

                    if (currentFrame && !currentFrame->IsCompleted && currentFrame->CurrentIndex <= currentFrame->LastIndex) {
                        if (node->NodeIdx < ctx.PureCache.size()) {
                            ctx.PureCache[node->NodeIdx] = currentFrame->CurrentIndex;
                        }
                        SetOutputPinValue(ctx, ir, node, "Index", currentFrame->CurrentIndex);
                        currentFrame->CurrentIndex++;

                        const auto* bodyPin = ir.FindOutputPin(node, "LoopBody");
                        if (bodyPin && bodyPin->HasLink()) {
                            nextNodeIdx = bodyPin->PrimaryLink.TargetNodeIdx;
                            nextPinIdx = bodyPin->PrimaryLink.TargetPinIdx;
                        }
                    } else {
                        for (auto it = ctx.LoopStack.rbegin(); it != ctx.LoopStack.rend(); ++it) {
                            if (it->LoopNodeIdx == node->NodeIdx) {
                                ctx.LoopStack.erase(std::next(it).base(), ctx.LoopStack.end());
                                break;
                            }
                        }

                        const auto* compPin = ir.FindOutputPin(node, "Completed");
                        if (compPin && compPin->HasLink()) {
                            nextNodeIdx = compPin->PrimaryLink.TargetNodeIdx;
                            nextPinIdx = compPin->PrimaryLink.TargetPinIdx;
                        }
                    }
                    break;
                }

                case ENodeType::WhileLoop:
                case ENodeType::WhileLoopWithBreak: {
                    const auto* entryP = ir.GetInputPin(node, ctx.EntryPinIdx);
                    bool isBreakEntry = (entryP && entryP->Name == "Break");

                    IRLoopFrame* currentFrame = nullptr;
                    for (auto& frame : ctx.LoopStack) {
                        if (frame.LoopNodeIdx == node->NodeIdx) {
                            currentFrame = &frame;
                            break;
                        }
                    }

                    if (isBreakEntry) {
                        if (currentFrame) currentFrame->IsCompleted = true;
                    } else if (!currentFrame) {
                        ctx.LoopStack.push_back({ IRLoopKind::While, node->NodeIdx, 0, 0, nullptr, ctx.CallStack.size(), false });
                        currentFrame = &ctx.LoopStack.back();
                    }

                    bool cond = false;
                    if (currentFrame && !currentFrame->IsCompleted) {
                        cond = VariantToBool(EvaluateInputPin(ctx, ir, node, "Condition"));
                    }

                    if (cond) {
                        currentFrame->CurrentIndex++;
                        const auto* bodyPin = ir.FindOutputPin(node, "LoopBody");
                        if (bodyPin && bodyPin->HasLink()) {
                            nextNodeIdx = bodyPin->PrimaryLink.TargetNodeIdx;
                            nextPinIdx = bodyPin->PrimaryLink.TargetPinIdx;
                        }
                    } else {
                        for (auto it = ctx.LoopStack.rbegin(); it != ctx.LoopStack.rend(); ++it) {
                            if (it->LoopNodeIdx == node->NodeIdx) {
                                ctx.LoopStack.erase(std::next(it).base(), ctx.LoopStack.end());
                                break;
                            }
                        }
                        const auto* compPin = ir.FindOutputPin(node, "Completed");
                        if (compPin && compPin->HasLink()) {
                            nextNodeIdx = compPin->PrimaryLink.TargetNodeIdx;
                            nextPinIdx = compPin->PrimaryLink.TargetPinIdx;
                        }
                    }
                    break;
                }

                case ENodeType::ArrayForEach: {
                    IRLoopFrame* currentFrame = nullptr;
                    for (auto& frame : ctx.LoopStack) {
                        if (frame.LoopNodeIdx == node->NodeIdx) {
                            currentFrame = &frame;
                            break;
                        }
                    }

                    if (!currentFrame) {
                        BPVariant arrVar = EvaluateInputPin(ctx, ir, node, "Array");
                        std::shared_ptr<BPArray> arr;
                        if (auto* aPtr = std::get_if<std::shared_ptr<BPArray>>(&arrVar)) arr = *aPtr;
                        int lastIdx = (arr && !arr->elements.empty()) ? static_cast<int>(std::min<size_t>(arr->elements.size(), 5000)) - 1 : -1;
                        ctx.LoopStack.push_back({ IRLoopKind::ForEach, node->NodeIdx, 0, lastIdx, arr, ctx.CallStack.size(), false });
                        currentFrame = &ctx.LoopStack.back();
                    }

                    if (currentFrame && !currentFrame->IsCompleted && currentFrame->Array &&
                        currentFrame->CurrentIndex <= currentFrame->LastIndex &&
                        currentFrame->CurrentIndex >= 0 &&
                        static_cast<size_t>(currentFrame->CurrentIndex) < currentFrame->Array->elements.size()) {
                        int curIdx = currentFrame->CurrentIndex;
                        const BPVariant& elem = currentFrame->Array->elements[static_cast<size_t>(curIdx)];
                        SetOutputPinValue(ctx, ir, node, "ArrayElement", elem);
                        SetOutputPinValue(ctx, ir, node, "Item", elem);
                        SetOutputPinValue(ctx, ir, node, "ArrayIndex", curIdx);
                        SetOutputPinValue(ctx, ir, node, "Index", curIdx);
                        currentFrame->CurrentIndex++;

                        const auto* bodyPin = ir.FindOutputPin(node, "LoopBody");
                        if (bodyPin && bodyPin->HasLink()) {
                            nextNodeIdx = bodyPin->PrimaryLink.TargetNodeIdx;
                            nextPinIdx = bodyPin->PrimaryLink.TargetPinIdx;
                        }
                    } else {
                        ctx.LoopStack.erase(
                            std::remove_if(ctx.LoopStack.begin(), ctx.LoopStack.end(),
                                [&](const IRLoopFrame& f) { return f.LoopNodeIdx == node->NodeIdx; }),
                            ctx.LoopStack.end()
                        );
                        const auto* compPin = ir.FindOutputPin(node, "Completed");
                        if (compPin && compPin->HasLink()) {
                            nextNodeIdx = compPin->PrimaryLink.TargetNodeIdx;
                            nextPinIdx = compPin->PrimaryLink.TargetPinIdx;
                        }
                    }
                    break;
                }

                case ENodeType::Sequence: {
                    std::vector<std::pair<std::string, uint32_t>> thenPins;
                    for (uint16_t i = 0; i < node->OutputPinCount; ++i) {
                        const auto* outPin = ir.GetOutputPin(node, i);
                        if (outPin && outPin->HasLink() && (outPin->Type == Pins::Exec || outPin->Type == "Execution" || outPin->Name.rfind("Then", 0) == 0)) {
                            thenPins.push_back({ outPin->Name, i });
                        }
                    }
                    std::sort(thenPins.begin(), thenPins.end(), [](const auto& a, const auto& b) {
                        int idxA = 0, idxB = 0;
                        if (sscanf(a.first.c_str(), "Then %d", &idxA) == 1 && sscanf(b.first.c_str(), "Then %d", &idxB) == 1) return idxA < idxB;
                        if (sscanf(a.first.c_str(), "Then_%d", &idxA) == 1 && sscanf(b.first.c_str(), "Then_%d", &idxB) == 1) return idxA < idxB;
                        return a.second < b.second;
                    });

                    if (!thenPins.empty()) {
                        for (size_t i = thenPins.size() - 1; i >= 1; --i) {
                            ctx.SequenceStack.push_back({ node->NodeIdx, static_cast<uint16_t>(thenPins[i].second), ctx.CallStack.size(), ctx.LoopStack.size() });
                        }
                        const auto* firstPin = ir.GetOutputPin(node, static_cast<uint16_t>(thenPins[0].second));
                        if (firstPin && firstPin->HasLink()) {
                            nextNodeIdx = firstPin->PrimaryLink.TargetNodeIdx;
                            nextPinIdx = firstPin->PrimaryLink.TargetPinIdx;
                        }
                    }
                    break;
                }

                case ENodeType::TimerDelay: {
                    float duration = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Duration"));
                    const auto* execOut = FindExecOutputPin(ir, node, "Completed");
                    uint32_t resumeIdx = (execOut && execOut->HasLink()) ? execOut->PrimaryLink.TargetNodeIdx : kInvalidIRIndex;
                    uint16_t resumePin = (execOut && execOut->HasLink()) ? execOut->PrimaryLink.TargetPinIdx : 0;

                    if (!ctx.SequenceStack.empty() && ctx.SequenceStack.back().CallStackDepth == ctx.CallStack.size()) {
                        ctx.PendingDelays.push_back({ node->NodeIdx, resumeIdx, resumePin, std::max(0.0f, duration) });
                        nextNodeIdx = kInvalidIRIndex;
                        break;
                    }

                    ctx.CurrentNodeIdx = resumeIdx;
                    ctx.EntryPinIdx = resumePin;
                    ctx.RemainingDelay = std::max(0.0f, duration);
                    ctx.LatentTaskType = ExecutionContext::ELatentTaskType::Delay;
                    ctx.Status = EFiberStatus::Suspended;
                    ctx.IsExecuting = false;
                    return ctx.Status;
                }

                case ENodeType::GasWaitDelay: {
                    float duration = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Duration"));
                    const auto* execOut = FindExecOutputPin(ir, node, "Completed");
                    if (!execOut) execOut = FindExecOutputPin(ir, node, "Out");
                    if (execOut && execOut->HasLink()) {
                        ctx.CurrentNodeIdx = execOut->PrimaryLink.TargetNodeIdx;
                        ctx.EntryPinIdx = execOut->PrimaryLink.TargetPinIdx;
                    } else {
                        ctx.CurrentNodeIdx = kInvalidIRIndex;
                    }

                    ctx.RemainingDelay = std::max(0.0f, duration);
                    ctx.LatentTaskType = ExecutionContext::ELatentTaskType::Delay;
                    ctx.Status = EFiberStatus::Suspended;
                    return ctx.Status;
                }

                case ENodeType::GasWaitInputRelease: {
                    int32_t keyInt = VariantToInt(EvaluateInputPin(ctx, ir, node, "Key"));
                    const auto* execOut = FindExecOutputPin(ir, node, "OnRelease");
                    if (!execOut) execOut = FindExecOutputPin(ir, node, "Out");
                    if (execOut && execOut->HasLink()) {
                        ctx.CurrentNodeIdx = execOut->PrimaryLink.TargetNodeIdx;
                        ctx.EntryPinIdx = execOut->PrimaryLink.TargetPinIdx;
                    } else {
                        ctx.CurrentNodeIdx = kInvalidIRIndex;
                    }

                    ctx.LatentInputKey = static_cast<KeyCode>(keyInt);
                    ctx.LatentTaskType = ExecutionContext::ELatentTaskType::InputRelease;
                    ctx.Status = EFiberStatus::Suspended;
                    return ctx.Status;
                }

                case ENodeType::GasWaitOverlap: {
                    float timeout = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Timeout"));
                    const auto* execOut = FindExecOutputPin(ir, node, "OnOverlap");
                    if (!execOut) execOut = FindExecOutputPin(ir, node, "Out");
                    if (execOut && execOut->HasLink()) {
                        ctx.CurrentNodeIdx = execOut->PrimaryLink.TargetNodeIdx;
                        ctx.EntryPinIdx = execOut->PrimaryLink.TargetPinIdx;
                    } else {
                        ctx.CurrentNodeIdx = kInvalidIRIndex;
                    }

                    ctx.RemainingDelay = (timeout > 0.0f) ? timeout : 5.0f;
                    ctx.LatentConditionMet = false;
                    ctx.LatentTaskType = ExecutionContext::ELatentTaskType::Overlap;
                    ctx.Status = EFiberStatus::Suspended;
                    return ctx.Status;
                }

                case ENodeType::GasPlayMontageAndWait: {
                    std::string montageName = VariantToString(EvaluateInputPin(ctx, ir, node, "MontageName"));
                    float duration = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Duration"));
                    float rate = VariantToFloat(EvaluateInputPin(ctx, ir, node, "PlayRate"));
                    if (rate <= 0.0f) rate = 1.0f;
                    if (duration <= 0.0f) duration = 1.0f;

                    const auto* execOut = FindExecOutputPin(ir, node, "OnCompleted");
                    if (!execOut) execOut = FindExecOutputPin(ir, node, "Out");
                    if (execOut && execOut->HasLink()) {
                        ctx.CurrentNodeIdx = execOut->PrimaryLink.TargetNodeIdx;
                        ctx.EntryPinIdx = execOut->PrimaryLink.TargetPinIdx;
                    } else {
                        ctx.CurrentNodeIdx = kInvalidIRIndex;
                    }

                    ctx.LatentMontageName = montageName;
                    ctx.LatentMontageRemainingTime = duration / rate;
                    ctx.LatentTaskType = ExecutionContext::ELatentTaskType::Montage;
                    ctx.Status = EFiberStatus::Suspended;
                    return ctx.Status;
                }

                case ENodeType::GasExecuteCue: {
                    std::string cueTagStr = VariantToString(EvaluateInputPin(ctx, ir, node, "CueTag"));
                    float mag = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Magnitude"));
                    if (mag <= 0.0f) mag = 1.0f;

                    GameplayCueParameters params(ctx.OwnerEntity);
                    params.Magnitude = mag;
                    GameplayCueManager::Get().ExecuteGameplayCue(ctx.OwnerEntity, cueTagStr, params);

                    const auto* execOut = FindExecOutputPin(ir, node, "Out");
                    if (execOut && execOut->HasLink()) {
                        nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx;
                        nextPinIdx = execOut->PrimaryLink.TargetPinIdx;
                    }
                    break;
                }

                case ENodeType::EcsQuery: {
                    IRECSQueryFrame* currentFrame = nullptr;
                    for (auto& frame : ctx.ECSQueryStack) {
                        if (frame.NodeIdx == node->NodeIdx) {
                            currentFrame = &frame;
                            break;
                        }
                    }

                    if (!currentFrame) {
                        std::string incStr = VariantToString(EvaluateInputPin(ctx, ir, node, "Includes"));
                        if (incStr.empty()) incStr = node->CustomIdentifier;
                        std::string excStr = VariantToString(EvaluateInputPin(ctx, ir, node, "Excludes"));
                        bool isParallel = VariantToBool(EvaluateInputPin(ctx, ir, node, "Parallel"));

                        auto splitComps = [](const std::string& s) {
                            std::vector<std::string> elems;
                            std::stringstream ss(s);
                            std::string item;
                            while (std::getline(ss, item, ',')) {
                                size_t start = item.find_first_not_of(" \t\r\n");
                                if (start != std::string::npos) {
                                    size_t end = item.find_last_not_of(" \t\r\n");
                                    elems.push_back(item.substr(start, end - start + 1));
                                }
                            }
                            return elems;
                        };

                        auto includes = splitComps(incStr);
                        auto excludes = splitComps(excStr);

                        Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : ctx.OwnerEntity.GetScene();
                        std::vector<entt::entity> entities;

                        if (scene) {
                            const auto& reg = scene->GetRegistry();
                            std::vector<const entt::basic_sparse_set<entt::entity>*> incPools;
                            incPools.reserve(includes.size());
                            bool missingRequiredPool = false;
                            for (const auto& incName : includes) {
                                const auto* pool = ResolveComponentStorage(reg, incName);
                                if (!pool || pool->empty()) {
                                    missingRequiredPool = true;
                                    break;
                                }
                                incPools.push_back(pool);
                            }

                            if (!missingRequiredPool) {
                                std::vector<const entt::basic_sparse_set<entt::entity>*> excPools;
                                excPools.reserve(excludes.size());
                                for (const auto& excName : excludes) {
                                    if (const auto* pool = ResolveComponentStorage(reg, excName); pool && !pool->empty()) {
                                        excPools.push_back(pool);
                                    }
                                }

                                auto passesFilters = [&](entt::entity e, const entt::basic_sparse_set<entt::entity>* skipPool) {
                                    for (const auto* p : incPools) {
                                        if (p != skipPool && !p->contains(e)) return false;
                                    }
                                    for (const auto* p : excPools) {
                                        if (p->contains(e)) return false;
                                    }
                                    return true;
                                };

                                if (!incPools.empty()) {
                                    const auto* smallest = *std::min_element(incPools.begin(), incPools.end(),
                                        [](const auto* a, const auto* b) { return a->size() < b->size(); });
                                    entities.reserve(smallest->size());
                                    for (entt::entity e : *smallest) {
                                        if (passesFilters(e, smallest)) {
                                            entities.push_back(e);
                                        }
                                    }
                                } else {
                                    if (const auto* entityPool = reg.storage<entt::entity>()) {
                                        for (entt::entity e : *entityPool) {
                                            if (reg.valid(e) && passesFilters(e, nullptr)) {
                                                entities.push_back(e);
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        auto entitiesArr = std::make_shared<BPArray>();
                        entitiesArr->elements.reserve(entities.size());
                        for (entt::entity e : entities) {
                            entitiesArr->elements.push_back(Entity(e, scene));
                        }
                        SetOutputPinValue(ctx, ir, node, "Entities", entitiesArr);

                        ctx.ECSQueryStack.push_back({ node->NodeIdx, std::move(entities), 0, false, isParallel });
                        currentFrame = &ctx.ECSQueryStack.back();
                    }

                    if (currentFrame->IsParallel) {
                        const auto* bodyPin = ir.FindOutputPin(node, "LoopBody");
                        if (!currentFrame->Entities.empty() && bodyPin && bodyPin->HasLink()) {
                            uint32_t bodyNodeIdx = bodyPin->PrimaryLink.TargetNodeIdx;
                            uint16_t bodyPinIdx = bodyPin->PrimaryLink.TargetPinIdx;
                            uint32_t batchSize = VariantToInt(EvaluateInputPin(ctx, ir, node, "BatchSize"));
                            if (batchSize == 0) batchSize = 256;

                            const auto& allEntities = currentFrame->Entities;

                            if (TaskScheduler::Get().IsRunning() && TaskScheduler::Get().GetActiveWorkerCount() > 0) {
                                TaskScheduler::Get().ParallelFor(
                                    static_cast<uint32_t>(allEntities.size()),
                                    batchSize,
                                    [&ctx, &ir, bodyNodeIdx, bodyPinIdx, &allEntities, node](uint32_t startIdx, uint32_t batchCount) {
                                        ExecutionContext workerCtx = ctx;
                                        workerCtx.ECSQueryStack.clear();
                                        workerCtx.LoopStack.clear();
                                        workerCtx.SequenceStack.clear();

                                        for (uint32_t i = 0; i < batchCount; ++i) {
                                            uint32_t entityIdx = startIdx + i;
                                            entt::entity ent = allEntities[entityIdx];
                                            workerCtx.CurrentECSEntity = ent;
                                            std::fill(workerCtx.PureCache.begin(), workerCtx.PureCache.end(), 0.0f);
                                            if (node->NodeIdx < workerCtx.PureCache.size()) {
                                                workerCtx.PureCache[node->NodeIdx] = static_cast<int>(entt::to_integral(ent));
                                            }
                                            workerCtx.Status = EFiberStatus::Running;
                                            BlueprintFiberVM::ExecuteFiber(workerCtx, ir, bodyNodeIdx, bodyPinIdx);
                                        }
                                    }
                                );
                            } else {
                                for (size_t i = 0; i < allEntities.size(); ++i) {
                                    entt::entity ent = allEntities[i];
                                    ctx.CurrentECSEntity = ent;
                                    std::fill(ctx.PureCache.begin(), ctx.PureCache.end(), 0.0f);
                                    if (node->NodeIdx < ctx.PureCache.size()) {
                                        ctx.PureCache[node->NodeIdx] = static_cast<int>(entt::to_integral(ent));
                                    }
                                    BlueprintFiberVM::ExecuteFiber(ctx, ir, bodyNodeIdx, bodyPinIdx);
                                }
                            }
                        }

                        ctx.CurrentECSEntity = entt::null;
                        ctx.ECSQueryStack.erase(
                            std::remove_if(ctx.ECSQueryStack.begin(), ctx.ECSQueryStack.end(),
                                [&](const IRECSQueryFrame& f) { return f.NodeIdx == node->NodeIdx; }),
                            ctx.ECSQueryStack.end()
                        );

                        const auto* compPin = ir.FindOutputPin(node, "Completed");
                        if (compPin && compPin->HasLink()) {
                            nextNodeIdx = compPin->PrimaryLink.TargetNodeIdx;
                            nextPinIdx = compPin->PrimaryLink.TargetPinIdx;
                        }
                    } else {
                        // Sequential Iteration over snapshotted entities
                        if (currentFrame->CurrentIndex < currentFrame->Entities.size()) {
                            entt::entity ent = currentFrame->Entities[currentFrame->CurrentIndex];
                            ctx.CurrentECSEntity = ent;
                            std::fill(ctx.PureCache.begin(), ctx.PureCache.end(), 0.0f);
                            if (node->NodeIdx < ctx.PureCache.size()) {
                                ctx.PureCache[node->NodeIdx] = static_cast<int>(entt::to_integral(ent));
                            }

                            currentFrame->CurrentIndex++;

                            const auto* bodyPin = ir.FindOutputPin(node, "LoopBody");
                            if (bodyPin && bodyPin->HasLink()) {
                                nextNodeIdx = bodyPin->PrimaryLink.TargetNodeIdx;
                                nextPinIdx = bodyPin->PrimaryLink.TargetPinIdx;
                            }
                        } else {
                            ctx.CurrentECSEntity = entt::null;
                            ctx.ECSQueryStack.erase(
                                std::remove_if(ctx.ECSQueryStack.begin(), ctx.ECSQueryStack.end(),
                                    [&](const IRECSQueryFrame& f) { return f.NodeIdx == node->NodeIdx; }),
                                ctx.ECSQueryStack.end()
                            );

                            const auto* compPin = ir.FindOutputPin(node, "Completed");
                            if (compPin && compPin->HasLink()) {
                                nextNodeIdx = compPin->PrimaryLink.TargetNodeIdx;
                                nextPinIdx = compPin->PrimaryLink.TargetPinIdx;
                            }
                        }
                    }
                    break;
                }

                case ENodeType::EntitySetComponent: {
                    Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : ctx.OwnerEntity.GetScene();
                    entt::entity ent = entt::null;
                    const auto* targetPin = ir.FindInputPin(node, "Target");
                    if (targetPin && targetPin->HasLink()) {
                        BPVariant targetVar = EvaluateInputPin(ctx, ir, node, "Target");
                        ent = EntityFromVariant(targetVar, scene);
                    } else if (ctx.CurrentECSEntity != entt::null) {
                        ent = ctx.CurrentECSEntity;
                    } else if (ctx.OwnerEntity && ctx.OwnerEntity.IsValid()) {
                        ent = ctx.OwnerEntity.GetHandle();
                    }

                    std::string compName = VariantToString(EvaluateInputPin(ctx, ir, node, "CompName"));
                    if (compName.empty()) {
                        compName = node->CustomIdentifier;
                    }

                    if (scene && ent != entt::null && !compName.empty()) {
                        AddNamedComponent(scene->GetRegistry(), ent, compName);
                    }

                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) {
                        nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx;
                        nextPinIdx = execOut->PrimaryLink.TargetPinIdx;
                    }
                    break;
                }

                case ENodeType::EntitySetLocation: {
                    BPVariant locVar = EvaluateInputPin(ctx, ir, node, "Location");
                    glm::vec3 loc(0.0f);
                    if (auto* v3 = std::get_if<glm::vec3>(&locVar)) loc = *v3;
                    else if (auto* v2 = std::get_if<glm::vec2>(&locVar)) loc = glm::vec3(v2->x, v2->y, 0.0f);

                    Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : ctx.OwnerEntity.GetScene();
                    const auto* targetPin = ir.FindInputPin(node, "Target");
                    entt::entity ent = entt::null;
                    if (targetPin && targetPin->HasLink()) {
                        BPVariant targetVar = EvaluateInputPin(ctx, ir, node, "Target");
                        ent = EntityFromVariant(targetVar, scene);
                    } else if (ctx.CurrentECSEntity != entt::null) {
                        ent = ctx.CurrentECSEntity;
                    } else if (ctx.OwnerEntity && ctx.OwnerEntity.IsValid()) {
                        ent = ctx.OwnerEntity.GetHandle();
                    }

                    if (scene && ent != entt::null && scene->GetRegistry().valid(ent)) {
                        if (auto* tc = scene->GetRegistry().try_get<TransformComponent>(ent)) {
                            tc->Translation = loc;
                            tc->SetDirty();
                        }
                    }

                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) {
                        nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx;
                        nextPinIdx = execOut->PrimaryLink.TargetPinIdx;
                    }
                    break;
                }

                case ENodeType::EntitySetRotation: {
                    glm::vec3 rot = VariantToVec3(EvaluateInputPin(ctx, ir, node, "Rotation"));
                    Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node);
                    if (targetEnt && targetEnt.IsValid() && targetEnt.HasComponent<TransformComponent>()) {
                        auto& tc = targetEnt.GetComponent<TransformComponent>();
                        tc.SetRotation(glm::radians(rot));
                        tc.SetDirty();
                    }
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) {
                        nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx;
                        nextPinIdx = execOut->PrimaryLink.TargetPinIdx;
                    }
                    break;
                }

                case ENodeType::EntitySetScale: {
                    glm::vec3 scale = VariantToVec3(EvaluateInputPin(ctx, ir, node, "Scale"));
                    Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node);
                    if (targetEnt && targetEnt.IsValid() && targetEnt.HasComponent<TransformComponent>()) {
                        auto& tc = targetEnt.GetComponent<TransformComponent>();
                        tc.Scale = scale;
                        tc.SetDirty();
                    }
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) {
                        nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx;
                        nextPinIdx = execOut->PrimaryLink.TargetPinIdx;
                    }
                    break;
                }

                case ENodeType::EntitySpawn: {
                    std::string bpName = VariantToString(EvaluateInputPin(ctx, ir, node, "BlueprintName"));
                    glm::vec3 loc = VariantToVec3(EvaluateInputPin(ctx, ir, node, "Location"));
                    Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : (ctx.OwnerEntity ? ctx.OwnerEntity.GetScene() : nullptr);
                    Entity spawned;
                    if (scene) {
                        spawned = scene->CreateEntity();
                        if (spawned) {
                            spawned.GetComponent<TransformComponent>().Translation = loc;
                            spawned.GetComponent<TransformComponent>().SetDirty();
                            if (!bpName.empty()) {
                                auto& bc = spawned.AddComponent<BlueprintComponent>();
                                bc.BlueprintName = bpName;
                            }
                        }
                    }
                    SetOutputPinValue(ctx, ir, node, "SpawnedEntity", spawned);
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) {
                        nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx;
                        nextPinIdx = execOut->PrimaryLink.TargetPinIdx;
                    }
                    break;
                }

                case ENodeType::EntityDestroy: {
                    Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node);
                    if (targetEnt && targetEnt.IsValid()) {
                        Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : targetEnt.GetScene();
                        if (scene) scene->DestroyEntity(targetEnt);
                    }
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) {
                        nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx;
                        nextPinIdx = execOut->PrimaryLink.TargetPinIdx;
                    }
                    break;
                }

                case ENodeType::TimerSet: {
                    float time = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Time"));
                    bool looping = VariantToBool(EvaluateInputPin(ctx, ir, node, "Looping"));
                    BPVariant delegateVar = EvaluateInputPin(ctx, ir, node, "Event");
                    int handle = 0;
                    if (auto* del = std::get_if<BPDelegate>(&delegateVar)) {
                        ExecutionContext::FiberTimer timer;
                        timer.Handle = ctx.NextTimerHandle++;
                        timer.Delegate = *del;
                        timer.Time = time;
                        timer.RemainingTime = time;
                        timer.Looping = looping;
                        ctx.ActiveTimers.push_back(std::move(timer));
                        handle = ctx.ActiveTimers.back().Handle;
                    }
                    SetOutputPinValue(ctx, ir, node, "Handle", handle);
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) {
                        nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx;
                        nextPinIdx = execOut->PrimaryLink.TargetPinIdx;
                    }
                    break;
                }

                case ENodeType::TimerClear: {
                    int handle = VariantToInt(EvaluateInputPin(ctx, ir, node, "Handle"));
                    for (auto it = ctx.ActiveTimers.begin(); it != ctx.ActiveTimers.end(); ++it) {
                        if (it->Handle == handle) {
                            ctx.ActiveTimers.erase(it);
                            break;
                        }
                    }
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) {
                        nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx;
                        nextPinIdx = execOut->PrimaryLink.TargetPinIdx;
                    }
                    break;
                }

                case ENodeType::CharacterMove: {
                    Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node);
                    glm::vec3 velocity = VariantToVec3(EvaluateInputPin(ctx, ir, node, "Velocity"));
                    float dt = VariantToFloat(EvaluateInputPin(ctx, ir, node, "DeltaTime"));
                    if (dt == 0.0f) dt = ctx.DeltaTime;
                    if (targetEnt && targetEnt.IsValid()) {
                        Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : targetEnt.GetScene();
                        if (scene && scene->GetPhysicsWorld()) {
                            scene->GetPhysicsWorld()->MoveCharacter(static_cast<uint32_t>(targetEnt.GetHandle()), velocity, dt);
                        }
                    }
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) {
                        nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx;
                        nextPinIdx = execOut->PrimaryLink.TargetPinIdx;
                    }
                    break;
                }

                case ENodeType::CharacterJump: {
                    Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node);
                    float jumpSpeed = VariantToFloat(EvaluateInputPin(ctx, ir, node, "JumpSpeed"));
                    if (targetEnt && targetEnt.IsValid()) {
                        Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : targetEnt.GetScene();
                        if (scene && scene->GetPhysicsWorld()) {
                            scene->GetPhysicsWorld()->JumpCharacter(static_cast<uint32_t>(targetEnt.GetHandle()), jumpSpeed);
                        }
                    }
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) {
                        nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx;
                        nextPinIdx = execOut->PrimaryLink.TargetPinIdx;
                    }
                    break;
                }

                case ENodeType::CharacterSprint: {
                    Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node);
                    bool wantsSprint = VariantToBool(EvaluateInputPin(ctx, ir, node, "WantsSprint"));
                    bool isMoving = VariantToBool(EvaluateInputPin(ctx, ir, node, "IsMoving"));
                    float walkSpeed = VariantToFloat(EvaluateInputPin(ctx, ir, node, "WalkSpeed"));
                    float sprintSpeed = VariantToFloat(EvaluateInputPin(ctx, ir, node, "SprintSpeed"));
                    float drainRate = VariantToFloat(EvaluateInputPin(ctx, ir, node, "DrainRate"));
                    float regenRate = VariantToFloat(EvaluateInputPin(ctx, ir, node, "RegenRate"));
                    float dt = VariantToFloat(EvaluateInputPin(ctx, ir, node, "DeltaTime"));
                    if (dt <= 0.0f) dt = ctx.DeltaTime > 0.0f ? ctx.DeltaTime : 0.016f;

                    float maxStamina = 100.0f;
                    float currentStamina = 100.0f;

                    if (ir.FindVariableSlot("MaxStamina") != kInvalidIRVarSlot) {
                        maxStamina = VariantToFloat(GetVariable(ctx, ir, "MaxStamina", 100.0f));
                    } else if (targetEnt && targetEnt.IsValid() && targetEnt.HasComponent<AttributeSetComponent>()) {
                        maxStamina = targetEnt.GetComponent<AttributeSetComponent>().GetCurrentValue("MaxStamina");
                        if (maxStamina <= 0.0f) maxStamina = 100.0f;
                    }

                    if (ir.FindVariableSlot("Stamina") != kInvalidIRVarSlot) {
                        currentStamina = VariantToFloat(GetVariable(ctx, ir, "Stamina", 100.0f));
                    } else if (targetEnt && targetEnt.IsValid() && targetEnt.HasComponent<AttributeSetComponent>()) {
                        currentStamina = targetEnt.GetComponent<AttributeSetComponent>().GetCurrentValue("Stamina");
                    }

                    bool canSprint = wantsSprint && isMoving && currentStamina > 0.0f;
                    bool isSprinting = false;
                    float currentSpeed = walkSpeed;

                    if (canSprint) {
                        currentStamina -= drainRate * dt;
                        if (currentStamina <= 0.0f) {
                            currentStamina = 0.0f;
                            isSprinting = false;
                            currentSpeed = walkSpeed;
                        } else {
                            isSprinting = true;
                            currentSpeed = sprintSpeed;
                        }
                    } else {
                        isSprinting = false;
                        currentSpeed = walkSpeed;
                        currentStamina = std::min(maxStamina, currentStamina + regenRate * dt);
                    }

                    float staminaRatio = maxStamina > 0.0f ? (currentStamina / maxStamina) : 0.0f;
                    SetVariable(ctx, ir, "Stamina", currentStamina);

                    if (targetEnt && targetEnt.IsValid()) {
                        if (targetEnt.HasComponent<AttributeSetComponent>()) {
                            targetEnt.GetComponent<AttributeSetComponent>().SetBaseValue("Stamina", currentStamina);
                        }
                        if (targetEnt.HasComponent<PlayerControllerComponent>()) {
                            auto& pctrl = targetEnt.GetComponent<PlayerControllerComponent>();
                            pctrl.IsSprinting = isSprinting;
                            pctrl.MoveSpeed = currentSpeed;
                        }
                    }

                    SetOutputPinValue(ctx, ir, node, "CurrentSpeed", currentSpeed);
                    SetOutputPinValue(ctx, ir, node, "IsSprinting", isSprinting);
                    SetOutputPinValue(ctx, ir, node, "Stamina", currentStamina);
                    SetOutputPinValue(ctx, ir, node, "StaminaRatio", staminaRatio);

                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) {
                        nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx;
                        nextPinIdx = execOut->PrimaryLink.TargetPinIdx;
                    }
                    break;
                }

                case ENodeType::AddControllerYawInput:
                case ENodeType::AddControllerPitchInput: {
                    float val = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Val"));
                    Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node);
                    if (targetEnt && targetEnt.IsValid()) {
                        if (targetEnt.HasComponent<CameraSpringArmComponent>()) {
                            auto& arm = targetEnt.GetComponent<CameraSpringArmComponent>();
                            if (node->NodeType == ENodeType::AddControllerYawInput) {
                                arm.Yaw += val;
                            } else {
                                arm.Pitch = std::clamp(arm.Pitch + val, arm.MinPitch, arm.MaxPitch);
                            }
                        } else if (targetEnt.HasComponent<TransformComponent>()) {
                            auto& tc = targetEnt.GetComponent<TransformComponent>();
                            if (node->NodeType == ENodeType::AddControllerYawInput) {
                                tc.Rotation.y += glm::radians(val);
                            } else {
                                tc.Rotation.x += glm::radians(val);
                            }
                            tc.SetDirty();
                        }
                    }
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) {
                        nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx;
                        nextPinIdx = execOut->PrimaryLink.TargetPinIdx;
                    }
                    break;
                }

                case ENodeType::AnimPlay: {
                    Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node);
                    std::string animPath = VariantToString(EvaluateInputPin(ctx, ir, node, "AnimationPath"));
                    bool loop = VariantToBool(EvaluateInputPin(ctx, ir, node, "Loop"));
                    float speed = VariantToFloat(EvaluateInputPin(ctx, ir, node, "PlaybackSpeed"));
                    if (speed <= 0.0f) speed = 1.0f;
                    if (targetEnt && targetEnt.IsValid() && targetEnt.HasComponent<AnimatorComponent>()) {
                        auto& anim = targetEnt.GetComponent<AnimatorComponent>();
                        anim.PlaybackSpeed = speed;
                        anim.IsLooping = loop;
                        anim.IsPlaying = true;
                        if (!animPath.empty()) {
                            anim.CurrentAnimationPath = animPath;
                        }
                    }
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) {
                        nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx;
                        nextPinIdx = execOut->PrimaryLink.TargetPinIdx;
                    }
                    break;
                }

                case ENodeType::AnimCrossFade: {
                    Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node);
                    std::string targetPath = VariantToString(EvaluateInputPin(ctx, ir, node, "AnimationPath"));
                    bool loop = VariantToBool(EvaluateInputPin(ctx, ir, node, "Loop"));
                    if (targetEnt && targetEnt.IsValid() && targetEnt.HasComponent<AnimatorComponent>()) {
                        auto& anim = targetEnt.GetComponent<AnimatorComponent>();
                        anim.TargetAnimationPath = targetPath;
                        anim.IsPlaying = true;
                        anim.IsLooping = loop;
                    }
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) {
                        nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx;
                        nextPinIdx = execOut->PrimaryLink.TargetPinIdx;
                    }
                    break;
                }

                case ENodeType::AnimSetBlendSpace: {
                    Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node);
                    float factor = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Factor"));
                    if (targetEnt && targetEnt.IsValid() && targetEnt.HasComponent<AnimatorComponent>()) {
                        auto& anim = targetEnt.GetComponent<AnimatorComponent>();
                        anim.BlendWeight = factor;
                        if (anim.RuntimeAnimator) anim.RuntimeAnimator->SetBlendSpaceFactor(factor);
                    }
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) {
                        nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx;
                        nextPinIdx = execOut->PrimaryLink.TargetPinIdx;
                    }
                    break;
                }

                case ENodeType::AnimSetBlendSpace2D: {
                    Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node);
                    float direction = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Direction"));
                    float speed = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Speed"));
                    if (targetEnt && targetEnt.IsValid() && targetEnt.HasComponent<AnimatorComponent>()) {
                        targetEnt.GetComponent<AnimatorComponent>().SetBlendSpace2DPosition(direction, speed);
                    }
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) {
                        nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx;
                        nextPinIdx = execOut->PrimaryLink.TargetPinIdx;
                    }
                    break;
                }

                case ENodeType::DoOnce: {
                    auto& state = ctx.DoOnceStates[node->NodeIdx];
                    const auto* entryP = ir.GetInputPin(node, ctx.EntryPinIdx);
                    if (entryP && entryP->Name == "Reset") {
                        state.Closed = false;
                        break;
                    }
                    if (!state.Initialized) {
                        state.Initialized = true;
                        state.Closed = VariantToBool(EvaluateInputPin(ctx, ir, node, "StartClosed"));
                    }
                    if (!state.Closed) {
                        state.Closed = true;
                        const auto* compPin = ir.FindOutputPin(node, "Completed");
                        if (compPin && compPin->HasLink()) {
                            nextNodeIdx = compPin->PrimaryLink.TargetNodeIdx;
                            nextPinIdx = compPin->PrimaryLink.TargetPinIdx;
                        }
                    }
                    break;
                }

                case ENodeType::FlipFlop: {
                    auto& state = ctx.FlipFlopStates[node->NodeIdx];
                    bool currentIsA = state.IsA;
                    state.IsA = !state.IsA;
                    SetOutputPinValue(ctx, ir, node, "IsA", currentIsA);
                    const auto* outPin = ir.FindOutputPin(node, currentIsA ? "A" : "B");
                    if (outPin && outPin->HasLink()) {
                        nextNodeIdx = outPin->PrimaryLink.TargetNodeIdx;
                        nextPinIdx = outPin->PrimaryLink.TargetPinIdx;
                    }
                    break;
                }

                case ENodeType::Gate: {
                    auto& state = ctx.GateStates[node->NodeIdx];
                    if (!state.Initialized) {
                        state.Initialized = true;
                        state.IsOpen = !VariantToBool(EvaluateInputPin(ctx, ir, node, "StartClosed"));
                    }
                    const auto* entryP = ir.GetInputPin(node, ctx.EntryPinIdx);
                    std::string pinName = entryP ? entryP->Name : "Enter";
                    if (pinName == "Open") state.IsOpen = true;
                    else if (pinName == "Close") state.IsOpen = false;
                    else if (pinName == "Toggle") state.IsOpen = !state.IsOpen;
                    else if (state.IsOpen) {
                        const auto* exitPin = ir.FindOutputPin(node, "Exit");
                        if (exitPin && exitPin->HasLink()) {
                            nextNodeIdx = exitPin->PrimaryLink.TargetNodeIdx;
                            nextPinIdx = exitPin->PrimaryLink.TargetPinIdx;
                        }
                    }
                    break;
                }

                case ENodeType::DoN: {
                    auto& state = ctx.DoNStates[node->NodeIdx];
                    const auto* entryP = ir.GetInputPin(node, ctx.EntryPinIdx);
                    if (entryP && entryP->Name == "Reset") {
                        state.Counter = 0;
                        SetOutputPinValue(ctx, ir, node, "Counter", 0);
                        break;
                    }
                    int n = VariantToInt(EvaluateInputPin(ctx, ir, node, "N"));
                    if (state.Counter < n) {
                        state.Counter++;
                        SetOutputPinValue(ctx, ir, node, "Counter", state.Counter);
                        const auto* exitPin = ir.FindOutputPin(node, "Exit");
                        if (exitPin && exitPin->HasLink()) {
                            nextNodeIdx = exitPin->PrimaryLink.TargetNodeIdx;
                            nextPinIdx = exitPin->PrimaryLink.TargetPinIdx;
                        }
                    }
                    break;
                }

                case ENodeType::RetriggerableDelay: {
                    float duration = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Duration"));
                    const auto* execOut = FindExecOutputPin(ir, node, "Completed");
                    uint32_t resumeIdx = (execOut && execOut->HasLink()) ? execOut->PrimaryLink.TargetNodeIdx : kInvalidIRIndex;
                    uint16_t resumePin = (execOut && execOut->HasLink()) ? execOut->PrimaryLink.TargetPinIdx : 0;

                    if (!ctx.SequenceStack.empty() && ctx.SequenceStack.back().CallStackDepth == ctx.CallStack.size()) {
                        bool updated = false;
                        for (auto& db : ctx.PendingDelays) {
                            if (db.DelayNodeIdx == node->NodeIdx) {
                                db.RemainingDelay = std::max(0.0f, duration);
                                db.ResumeNodeIdx = resumeIdx;
                                db.ResumePinIdx = resumePin;
                                updated = true;
                                break;
                            }
                        }
                        if (!updated) {
                            ctx.PendingDelays.push_back({ node->NodeIdx, resumeIdx, resumePin, std::max(0.0f, duration) });
                        }
                        nextNodeIdx = kInvalidIRIndex;
                        break;
                    }

                    ctx.CurrentNodeIdx = resumeIdx;
                    ctx.EntryPinIdx = resumePin;
                    ctx.RemainingDelay = std::max(0.0f, duration);
                    ctx.LatentTaskType = ExecutionContext::ELatentTaskType::Delay;
                    ctx.Status = EFiberStatus::Suspended;
                    ctx.IsExecuting = false;
                    return ctx.Status;
                }

                case ENodeType::IsValid: {
                    BPVariant val = EvaluateInputPin(ctx, ir, node, "Input");
                    bool valid = false;
                    if (auto* ent = std::get_if<Entity>(&val)) valid = ent->IsValid();
                    else if (auto* ptr = std::get_if<std::shared_ptr<void>>(&val)) valid = (*ptr != nullptr);
                    else if (auto* arr = std::get_if<std::shared_ptr<BPArray>>(&val)) valid = (*arr != nullptr);
                    const auto* outPin = ir.FindOutputPin(node, valid ? "IsValid" : "IsNotValid");
                    if (outPin && outPin->HasLink()) {
                        nextNodeIdx = outPin->PrimaryLink.TargetNodeIdx;
                        nextPinIdx = outPin->PrimaryLink.TargetPinIdx;
                    }
                    break;
                }

                case ENodeType::MultiGate: {
                    auto& state = ctx.MultiGateStates[node->NodeIdx];
                    std::vector<std::pair<std::string, uint16_t>> outPins;
                    for (uint16_t i = 0; i < node->OutputPinCount; ++i) {
                        const auto* p = ir.GetOutputPin(node, i);
                        if (p && (p->Type == Pins::Exec || p->Type == "Execution" || p->Name.rfind("Out", 0) == 0)) {
                            outPins.push_back({ p->Name, i });
                        }
                    }
                    std::sort(outPins.begin(), outPins.end(), [](const auto& a, const auto& b) {
                        int idxA = 0, idxB = 0;
                        if (sscanf(a.first.c_str(), "Out %d", &idxA) == 1 && sscanf(b.first.c_str(), "Out %d", &idxB) == 1) return idxA < idxB;
                        if (sscanf(a.first.c_str(), "Out_%d", &idxA) == 1 && sscanf(b.first.c_str(), "Out_%d", &idxB) == 1) return idxA < idxB;
                        return a.second < b.second;
                    });
                    int pinCount = static_cast<int>(outPins.size());
                    if (pinCount == 0) break;

                    const auto* entryP = ir.GetInputPin(node, ctx.EntryPinIdx);
                    if (entryP && entryP->Name == "Reset") {
                        int startIndex = VariantToInt(EvaluateInputPin(ctx, ir, node, "StartIndex"));
                        state.CurrentIndex = std::clamp(startIndex, 0, std::max(0, pinCount - 1));
                        state.Taken.assign(pinCount, false);
                        state.Initialized = true;
                        break;
                    }
                    if (!state.Initialized) {
                        int startIndex = VariantToInt(EvaluateInputPin(ctx, ir, node, "StartIndex"));
                        state.CurrentIndex = std::clamp(startIndex, 0, std::max(0, pinCount - 1));
                        state.Taken.assign(pinCount, false);
                        state.Initialized = true;
                    }
                    if (static_cast<int>(state.Taken.size()) != pinCount) {
                        state.Taken.assign(pinCount, false);
                    }

                    bool isRandom = VariantToBool(EvaluateInputPin(ctx, ir, node, "IsRandom"));
                    bool loop = VariantToBool(EvaluateInputPin(ctx, ir, node, "Loop"));
                    int chosenIndex = -1;
                    if (isRandom) {
                        std::vector<int> available;
                        for (int i = 0; i < pinCount; ++i) {
                            if (!state.Taken[i]) available.push_back(i);
                        }
                        if (available.empty()) {
                            if (loop) {
                                std::fill(state.Taken.begin(), state.Taken.end(), false);
                                for (int i = 0; i < pinCount; ++i) available.push_back(i);
                            } else {
                                break;
                            }
                        }
                        std::uniform_int_distribution<int> dist(0, static_cast<int>(available.size()) - 1);
                        chosenIndex = available[dist(ctx.Rng)];
                        state.Taken[chosenIndex] = true;
                        state.CurrentIndex = chosenIndex;
                    } else {
                        if (state.CurrentIndex >= pinCount) {
                            if (loop) {
                                state.CurrentIndex = 0;
                                std::fill(state.Taken.begin(), state.Taken.end(), false);
                            } else {
                                break;
                            }
                        }
                        chosenIndex = state.CurrentIndex;
                        state.Taken[chosenIndex] = true;
                        state.CurrentIndex++;
                    }
                    SetOutputPinValue(ctx, ir, node, "Index", chosenIndex);
                    const auto* chosenPin = ir.GetOutputPin(node, outPins[chosenIndex].second);
                    if (chosenPin && chosenPin->HasLink()) {
                        nextNodeIdx = chosenPin->PrimaryLink.TargetNodeIdx;
                        nextPinIdx = chosenPin->PrimaryLink.TargetPinIdx;
                    }
                    break;
                }

                case ENodeType::Timeline: {
                    const auto* entryP = ir.GetInputPin(node, ctx.EntryPinIdx);
                    std::string pinName = entryP ? entryP->Name : "Play";
                    auto& state = ctx.Timelines[node->NodeIdx];
                    state.NodeId = node->OriginalNodeId;
                    state.Length = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Length"));
                    if (state.Length <= 0.0f) state.Length = 5.0f;
                    state.IsLooping = VariantToBool(EvaluateInputPin(ctx, ir, node, "Loop"));
                    if (state.FloatCurve.Keyframes.empty()) {
                        state.FloatCurve.Name = "Value";
                        state.FloatCurve.Keyframes = { {0.0f, 0.0f}, {state.Length, 1.0f} };
                    }
                    if (pinName == "Play") state.Play();
                    else if (pinName == "PlayFromStart") state.PlayFromStart();
                    else if (pinName == "Stop") state.Stop();
                    else if (pinName == "Reverse") state.Reverse();
                    else if (pinName == "ReverseFromStart") state.ReverseFromStart();
                    else if (pinName == "SetNewTime") state.SetNewTime(VariantToFloat(EvaluateInputPin(ctx, ir, node, "NewTime")));
                    break;
                }

                case ENodeType::ArrayAdd: {
                    BPVariant arrVar = EvaluateInputPin(ctx, ir, node, "Array");
                    BPVariant item = EvaluateInputPin(ctx, ir, node, "Item");
                    int index = -1;
                    if (auto* arrPtr = std::get_if<std::shared_ptr<BPArray>>(&arrVar); arrPtr && *arrPtr) {
                        index = static_cast<int>((*arrPtr)->elements.size());
                        (*arrPtr)->elements.push_back(std::move(item));
                    }
                    SetOutputPinValue(ctx, ir, node, "Index", index);
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) {
                        nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx;
                        nextPinIdx = execOut->PrimaryLink.TargetPinIdx;
                    }
                    break;
                }

                case ENodeType::ArrayRemove: {
                    BPVariant arrVar = EvaluateInputPin(ctx, ir, node, "Array");
                    int idx = VariantToInt(EvaluateInputPin(ctx, ir, node, "Index"));
                    bool success = false;
                    if (auto* arrPtr = std::get_if<std::shared_ptr<BPArray>>(&arrVar); arrPtr && *arrPtr) {
                        auto& elems = (*arrPtr)->elements;
                        if (idx >= 0 && idx < static_cast<int>(elems.size())) {
                            elems.erase(elems.begin() + idx);
                            success = true;
                        }
                    }
                    SetOutputPinValue(ctx, ir, node, "Success", success);
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) {
                        nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx;
                        nextPinIdx = execOut->PrimaryLink.TargetPinIdx;
                    }
                    break;
                }

                case ENodeType::ArraySet: {
                    BPVariant arrVar = EvaluateInputPin(ctx, ir, node, "Array");
                    int idx = VariantToInt(EvaluateInputPin(ctx, ir, node, "Index"));
                    BPVariant item = EvaluateInputPin(ctx, ir, node, "Item");
                    if (auto* arrPtr = std::get_if<std::shared_ptr<BPArray>>(&arrVar); arrPtr && *arrPtr) {
                        auto& elems = (*arrPtr)->elements;
                        if (idx >= 0 && idx < static_cast<int>(elems.size())) {
                            elems[idx] = std::move(item);
                        }
                    }
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) {
                        nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx;
                        nextPinIdx = execOut->PrimaryLink.TargetPinIdx;
                    }
                    break;
                }

                case ENodeType::ArrayClear: {
                    BPVariant arrVar = EvaluateInputPin(ctx, ir, node, "Array");
                    if (auto* arrPtr = std::get_if<std::shared_ptr<BPArray>>(&arrVar); arrPtr && *arrPtr) {
                        (*arrPtr)->elements.clear();
                    }
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) {
                        nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx;
                        nextPinIdx = execOut->PrimaryLink.TargetPinIdx;
                    }
                    break;
                }

                case ENodeType::GasCommitAbility: {
                    std::string costAttrStr = VariantToString(EvaluateInputPin(ctx, ir, node, "CostAttribute"));
                    float costVal = VariantToFloat(EvaluateInputPin(ctx, ir, node, "CostValue"));
                    std::string cooldownTag = VariantToString(EvaluateInputPin(ctx, ir, node, "CooldownTag"));
                    float cooldownDur = VariantToFloat(EvaluateInputPin(ctx, ir, node, "CooldownDuration"));

                    Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node);
                    bool success = false;
                    if (targetEnt && targetEnt.IsValid() && targetEnt.HasComponent<AttributeSetComponent>() && targetEnt.HasComponent<AbilitySystemComponent>()) {
                        auto& attrs = targetEnt.GetComponent<AttributeSetComponent>();
                        bool onCooldown = false;
                        if (!cooldownTag.empty() && targetEnt.HasComponent<GameplayTagComponent>()) {
                            onCooldown = targetEnt.GetComponent<GameplayTagComponent>().HasTag(cooldownTag);
                        }
                        float currentVal = attrs.GetCurrentValue(costAttrStr);
                        if (!onCooldown && currentVal >= costVal) {
                            attrs.SetBaseValue(costAttrStr, attrs.GetBaseValue(costAttrStr) - costVal);
                            if (cooldownDur > 0.0f && !cooldownTag.empty()) {
                                GameplayEffectSpec cdSpec;
                                cdSpec.Duration = cooldownDur;
                                cdSpec.GrantedTags.push_back(cooldownTag);
                                ApplyGameplayEffect(targetEnt, cdSpec);
                            }
                            success = true;
                        }
                    }
                    SetOutputPinValue(ctx, ir, node, "Success", success);
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) {
                        nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx;
                        nextPinIdx = execOut->PrimaryLink.TargetPinIdx;
                    }
                    break;
                }

                case ENodeType::GasApplyEffect: {
                    Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node);
                    std::string attrStr = VariantToString(EvaluateInputPin(ctx, ir, node, "Attribute"));
                    float modifierVal = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Value"));
                    float duration = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Duration"));
                    std::string tag = VariantToString(EvaluateInputPin(ctx, ir, node, "GrantedTag"));
                    if (targetEnt && targetEnt.IsValid() && targetEnt.HasComponent<AbilitySystemComponent>() && targetEnt.HasComponent<AttributeSetComponent>()) {
                        GameplayEffectSpec spec;
                        spec.Duration = duration;
                        if (!tag.empty()) spec.GrantedTags.push_back(tag);
                        spec.Modifiers.push_back({ attrStr, AttributeModifier::ModifierType::FlatAdd, modifierVal });
                        ApplyGameplayEffect(targetEnt, spec);
                    }
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) {
                        nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx;
                        nextPinIdx = execOut->PrimaryLink.TargetPinIdx;
                    }
                    break;
                }

                case ENodeType::GasAddTag: {
                    Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node);
                    std::string tag = VariantToString(EvaluateInputPin(ctx, ir, node, "Tag"));
                    if (targetEnt && targetEnt.IsValid() && targetEnt.HasComponent<GameplayTagComponent>()) {
                        targetEnt.GetComponent<GameplayTagComponent>().AddTag(tag);
                    }
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) {
                        nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx;
                        nextPinIdx = execOut->PrimaryLink.TargetPinIdx;
                    }
                    break;
                }

                case ENodeType::GasRemoveTag: {
                    Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node);
                    std::string tag = VariantToString(EvaluateInputPin(ctx, ir, node, "Tag"));
                    if (targetEnt && targetEnt.IsValid() && targetEnt.HasComponent<GameplayTagComponent>()) {
                        targetEnt.GetComponent<GameplayTagComponent>().RemoveTag(tag);
                    }
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) {
                        nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx;
                        nextPinIdx = execOut->PrimaryLink.TargetPinIdx;
                    }
                    break;
                }

                case ENodeType::FunctionEntry:
                case ENodeType::CustomEvent: {
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) {
                        nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx;
                        nextPinIdx = execOut->PrimaryLink.TargetPinIdx;
                    }
                    break;
                }

                case ENodeType::FunctionCall: {
                    std::string funcName = !node->CustomIdentifier.empty() ? node->CustomIdentifier : node->Title;
                    uint32_t entryIdx = ir.FindEventEntry("function_" + funcName);
                    if (entryIdx != kInvalidIRIndex && ctx.CallStack.size() < kMaxCallStackDepth) {
                        std::vector<std::pair<std::string, BPVariant>> args;
                        for (uint16_t i = 0; i < node->InputPinCount; ++i) {
                            const auto* inPin = ir.GetInputPin(node, i);
                            if (inPin && inPin->Type != Pins::Exec && inPin->Type != "Execution" && inPin->Type != "exec" && inPin->Type != "Exec") {
                                std::vector<bool> visited(ir.Nodes.size(), false);
                                args.emplace_back(inPin->Name, EvaluateInputPin(ctx, ir, node, i, visited));
                            }
                        }

                        const auto* execOut = FindExecOutputPin(ir, node);
                        uint32_t retNode = execOut && execOut->HasLink() ? execOut->PrimaryLink.TargetNodeIdx : kInvalidIRIndex;
                        uint16_t retPin = execOut && execOut->HasLink() ? execOut->PrimaryLink.TargetPinIdx : kInvalidIRPinIndex;

                        IRCallFrame frame;
                        frame.CallerNodeIdx = node->NodeIdx;
                        frame.ReturnNodeIdx = retNode;
                        frame.ReturnPinIdx = retPin;
                        frame.EntryNodeIdx = entryIdx;
                        frame.FunctionName = funcName;
                        frame.LocalVarSlots = std::move(ctx.LocalVarSlots);
                        frame.SavedOutputPinValues = ctx.OutputPinValues;
                        ctx.CallStack.push_back(std::move(frame));

                        auto fnIt = ir.Functions.find(funcName);
                        if (fnIt != ir.Functions.end()) {
                            ctx.LocalVarSlots = fnIt->second.DefaultLocalValues;
                        } else {
                            ctx.LocalVarSlots.clear();
                        }

                        if (const auto* entryNode = ir.GetNode(entryIdx)) {
                            std::vector<uint16_t> entryDataPins;
                            for (uint16_t j = 0; j < entryNode->OutputPinCount; ++j) {
                                const auto* ep = ir.GetOutputPin(entryNode, j);
                                if (IsDataPin(ep)) entryDataPins.push_back(j);
                            }
                            for (size_t aIdx = 0; aIdx < args.size(); ++aIdx) {
                                SetOutputPinValue(ctx, ir, entryNode, args[aIdx].first, args[aIdx].second);
                                if (aIdx < entryDataPins.size()) {
                                    if (const auto* posPin = ir.GetOutputPin(entryNode, entryDataPins[aIdx])) {
                                        if (posPin->Name != args[aIdx].first) {
                                            SetOutputPinValue(ctx, ir, entryNode, posPin->Name, args[aIdx].second);
                                        }
                                    }
                                }
                            }
                        }

                        nextNodeIdx = entryIdx;
                        nextPinIdx = 0;
                    } else {
                        const auto* execOut = FindExecOutputPin(ir, node);
                        if (execOut && execOut->HasLink()) {
                            nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx;
                            nextPinIdx = execOut->PrimaryLink.TargetPinIdx;
                        }
                    }
                    break;
                }

                case ENodeType::FunctionReturn: {
                    std::vector<std::pair<std::string, BPVariant>> retVals;
                    for (uint16_t i = 0; i < node->InputPinCount; ++i) {
                        const auto* inPin = ir.GetInputPin(node, i);
                        if (inPin && inPin->Type != Pins::Exec && inPin->Type != "Execution" && inPin->Type != "exec" && inPin->Type != "Exec") {
                            std::vector<bool> visited(ir.Nodes.size(), false);
                            retVals.emplace_back(inPin->Name, EvaluateInputPin(ctx, ir, node, i, visited));
                        }
                    }

                    if (!ctx.CallStack.empty()) {
                        IRCallFrame frame = std::move(ctx.CallStack.back());
                        ctx.CallStack.pop_back();
                        ctx.LocalVarSlots = std::move(frame.LocalVarSlots);
                        if (!frame.SavedOutputPinValues.empty()) {
                            ctx.OutputPinValues = std::move(frame.SavedOutputPinValues);
                        }

                        if (frame.CallerNodeIdx != kInvalidIRIndex) {
                            if (const auto* callerNode = ir.GetNode(frame.CallerNodeIdx)) {
                                std::vector<uint16_t> callerDataPins;
                                for (uint16_t j = 0; j < callerNode->OutputPinCount; ++j) {
                                    const auto* cp = ir.GetOutputPin(callerNode, j);
                                    if (IsDataPin(cp)) callerDataPins.push_back(j);
                                }
                                for (size_t rIdx = 0; rIdx < retVals.size(); ++rIdx) {
                                    SetOutputPinValue(ctx, ir, callerNode, retVals[rIdx].first, retVals[rIdx].second);
                                    if (rIdx < callerDataPins.size()) {
                                        if (const auto* posPin = ir.GetOutputPin(callerNode, callerDataPins[rIdx])) {
                                            if (posPin->Name != retVals[rIdx].first) {
                                                SetOutputPinValue(ctx, ir, callerNode, posPin->Name, retVals[rIdx].second);
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        while (!ctx.LoopStack.empty() && ctx.LoopStack.back().CallStackDepth > ctx.CallStack.size()) {
                            ctx.LoopStack.pop_back();
                        }
                        while (!ctx.SequenceStack.empty() && ctx.SequenceStack.back().CallStackDepth > ctx.CallStack.size()) {
                            ctx.SequenceStack.pop_back();
                        }

                        nextNodeIdx = frame.ReturnNodeIdx;
                        nextPinIdx = frame.ReturnPinIdx;
                    }
                    break;
                }

                case ENodeType::CallCustomEvent: {
                    std::string eventName = VariantToString(EvaluateInputPin(ctx, ir, node, "EventName"));
                    if (eventName.empty()) eventName = node->CustomIdentifier;
                    uint32_t evIdx = ir.FindEventEntry("customevent_" + eventName);
                    if (evIdx != kInvalidIRIndex && ctx.CallStack.size() < kMaxCallStackDepth) {
                        std::vector<std::pair<std::string, BPVariant>> args;
                        for (uint16_t i = 0; i < node->InputPinCount; ++i) {
                            const auto* inPin = ir.GetInputPin(node, i);
                            if (IsDataPin(inPin) && inPin->Name != "EventName") {
                                std::vector<bool> visited(ir.Nodes.size(), false);
                                args.emplace_back(inPin->Name, EvaluateInputPin(ctx, ir, node, i, visited));
                            }
                        }

                        if (const auto* evNode = ir.GetNode(evIdx)) {
                            std::vector<uint16_t> evDataPins;
                            for (uint16_t j = 0; j < evNode->OutputPinCount; ++j) {
                                const auto* ep = ir.GetOutputPin(evNode, j);
                                if (IsDataPin(ep)) evDataPins.push_back(j);
                            }
                            for (size_t aIdx = 0; aIdx < args.size(); ++aIdx) {
                                SetOutputPinValue(ctx, ir, evNode, args[aIdx].first, args[aIdx].second);
                                if (aIdx < evDataPins.size()) {
                                    if (const auto* posPin = ir.GetOutputPin(evNode, evDataPins[aIdx])) {
                                        if (posPin->Name != args[aIdx].first) {
                                            SetOutputPinValue(ctx, ir, evNode, posPin->Name, args[aIdx].second);
                                        }
                                    }
                                }
                            }
                        }

                        const auto* execOut = FindExecOutputPin(ir, node);
                        IRCallFrame frame;
                        frame.CallerNodeIdx = node->NodeIdx;
                        frame.ReturnNodeIdx = (execOut && execOut->HasLink()) ? execOut->PrimaryLink.TargetNodeIdx : kInvalidIRIndex;
                        frame.ReturnPinIdx = (execOut && execOut->HasLink()) ? execOut->PrimaryLink.TargetPinIdx : kInvalidIRPinIndex;
                        frame.EntryNodeIdx = evIdx;
                        frame.FunctionName = "custom_event_" + eventName;
                        frame.LocalVarSlots = std::move(ctx.LocalVarSlots);
                        ctx.CallStack.push_back(std::move(frame));
                        ctx.LocalVarSlots.clear();
                        nextNodeIdx = evIdx;
                        nextPinIdx = 0;
                    } else {
                        const auto* execOut = FindExecOutputPin(ir, node);
                        if (execOut && execOut->HasLink()) {
                            nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx;
                            nextPinIdx = execOut->PrimaryLink.TargetPinIdx;
                        }
                    }
                    break;
                }

                case ENodeType::BindEvent: {
                    std::string dispatcherName = VariantToString(EvaluateInputPin(ctx, ir, node, "EventName"));
                    BPVariant delVar = EvaluateInputPin(ctx, ir, node, "Event");
                    if (auto* del = std::get_if<BPDelegate>(&delVar)) {
                        BindEvent(ctx, dispatcherName, *del);
                    }
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) {
                        nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx;
                        nextPinIdx = execOut->PrimaryLink.TargetPinIdx;
                    }
                    break;
                }

                case ENodeType::UnbindEvent: {
                    std::string dispatcherName = VariantToString(EvaluateInputPin(ctx, ir, node, "EventName"));
                    BPVariant delVar = EvaluateInputPin(ctx, ir, node, "Event");
                    if (auto* del = std::get_if<BPDelegate>(&delVar)) {
                        UnbindEvent(ctx, dispatcherName, *del);
                    }
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) {
                        nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx;
                        nextPinIdx = execOut->PrimaryLink.TargetPinIdx;
                    }
                    break;
                }

                case ENodeType::CallEventDispatcher: {
                    std::string dispatcherName = VariantToString(EvaluateInputPin(ctx, ir, node, "EventName"));
                    BroadcastEvent(ctx, ir, dispatcherName);
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) {
                        nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx;
                        nextPinIdx = execOut->PrimaryLink.TargetPinIdx;
                    }
                    break;
                }

                // --- Audio & Mixer Buses ---
                case ENodeType::AudioPlay2D: {
                    Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : ctx.OwnerEntity.GetScene();
                    std::string path = VariantToString(EvaluateInputPin(ctx, ir, node, "SoundPath"));
                    float volume = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Volume"));
                    bool loop = VariantToBool(EvaluateInputPin(ctx, ir, node, "Loop"));
                    std::string busName = VariantToString(EvaluateInputPin(ctx, ir, node, "Bus"));
                    Entity audioEnt{};
                    if (scene && !path.empty()) {
                        audioEnt = scene->CreateEntity("BlueprintAudio2D");
                        auto& asc = audioEnt.AddComponent<AudioSourceComponent>();
                        asc.SoundPath = GameplayHelpers::ResolveProjectPath(path);
                        asc.Bus = AudioMixer::ParseAudioBus(busName.empty() ? "SFX" : busName);
                        asc.Volume = std::clamp(volume, 0.0f, 1.0f);
                        asc.IsLooping = loop;
                        asc.Is3D = false;
                        asc.IsPlaying = true;
                        asc.CurrentVolume = AudioMixer::Get().ComputeSourceGain(asc);
                    }
                    SetOutputPinValue(ctx, ir, node, "AudioEntity", audioEnt);
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) { nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx; nextPinIdx = execOut->PrimaryLink.TargetPinIdx; }
                    break;
                }

                case ENodeType::AudioPlayAt: {
                    Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : ctx.OwnerEntity.GetScene();
                    std::string path = VariantToString(EvaluateInputPin(ctx, ir, node, "SoundPath"));
                    glm::vec3 loc = VariantToVec3(EvaluateInputPin(ctx, ir, node, "Location"));
                    float volume = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Volume"));
                    float minDist = VariantToFloat(EvaluateInputPin(ctx, ir, node, "MinDistance"));
                    float maxDist = VariantToFloat(EvaluateInputPin(ctx, ir, node, "MaxDistance"));
                    std::string busName = VariantToString(EvaluateInputPin(ctx, ir, node, "Bus"));
                    Entity audioEnt{};
                    if (scene && !path.empty()) {
                        audioEnt = scene->CreateEntity("BlueprintAudio3D");
                        audioEnt.GetComponent<TransformComponent>().Translation = loc;
                        auto& asc = audioEnt.AddComponent<AudioSourceComponent>();
                        asc.SoundPath = GameplayHelpers::ResolveProjectPath(path);
                        asc.Bus = AudioMixer::ParseAudioBus(busName.empty() ? "SFX" : busName);
                        asc.Volume = std::clamp(volume, 0.0f, 1.0f);
                        asc.MinDistance = std::max(0.01f, minDist);
                        asc.MaxDistance = std::max(asc.MinDistance, maxDist);
                        asc.Is3D = true;
                        asc.IsPlaying = true;
                        asc.CurrentVolume = AudioMixer::Get().ComputeSourceGain(asc);
                    }
                    SetOutputPinValue(ctx, ir, node, "AudioEntity", audioEnt);
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) { nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx; nextPinIdx = execOut->PrimaryLink.TargetPinIdx; }
                    break;
                }

                case ENodeType::AudioPlayMusic: {
                    Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : ctx.OwnerEntity.GetScene();
                    std::string path = VariantToString(EvaluateInputPin(ctx, ir, node, "SoundPath"));
                    float volume = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Volume"));
                    bool loop = VariantToBool(EvaluateInputPin(ctx, ir, node, "Loop"));
                    float fadeIn = std::max(0.0f, VariantToFloat(EvaluateInputPin(ctx, ir, node, "FadeIn")));
                    bool crossfade = VariantToBool(EvaluateInputPin(ctx, ir, node, "Crossfade"));
                    Entity musicEnt{};
                    if (scene && !path.empty()) {
                        std::string resolved = GameplayHelpers::ResolveProjectPath(path);
                        uint32_t id = crossfade
                            ? AudioMixer::Get().CrossfadeMusic(scene, resolved, fadeIn, volume, loop)
                            : AudioMixer::Get().PlayMusic(scene, resolved, volume, loop, fadeIn);
                        entt::entity h = static_cast<entt::entity>(id);
                        if (scene->GetRegistry().valid(h)) musicEnt = Entity(h, scene);
                    }
                    SetOutputPinValue(ctx, ir, node, "AudioEntity", musicEnt);
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) { nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx; nextPinIdx = execOut->PrimaryLink.TargetPinIdx; }
                    break;
                }

                case ENodeType::AudioCrossfadeMusic: {
                    Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : ctx.OwnerEntity.GetScene();
                    std::string path = VariantToString(EvaluateInputPin(ctx, ir, node, "SoundPath"));
                    float fadeSec = std::max(0.0f, VariantToFloat(EvaluateInputPin(ctx, ir, node, "FadeDuration")));
                    float volume = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Volume"));
                    bool loop = VariantToBool(EvaluateInputPin(ctx, ir, node, "Loop"));
                    Entity musicEnt{};
                    if (scene && !path.empty()) {
                        uint32_t id = AudioMixer::Get().CrossfadeMusic(scene, GameplayHelpers::ResolveProjectPath(path), fadeSec, volume, loop);
                        entt::entity h = static_cast<entt::entity>(id);
                        if (scene->GetRegistry().valid(h)) musicEnt = Entity(h, scene);
                    }
                    SetOutputPinValue(ctx, ir, node, "AudioEntity", musicEnt);
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) { nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx; nextPinIdx = execOut->PrimaryLink.TargetPinIdx; }
                    break;
                }

                case ENodeType::AudioStopMusic: {
                    Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : ctx.OwnerEntity.GetScene();
                    float fadeOut = std::max(0.0f, VariantToFloat(EvaluateInputPin(ctx, ir, node, "FadeOut")));
                    if (scene) AudioMixer::Get().StopMusic(scene, fadeOut);
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) { nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx; nextPinIdx = execOut->PrimaryLink.TargetPinIdx; }
                    break;
                }

                case ENodeType::AudioPause: {
                    Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node);
                    if (targetEnt && targetEnt.IsValid() && targetEnt.HasComponent<AudioSourceComponent>()) {
                        auto& asc = targetEnt.GetComponent<AudioSourceComponent>();
                        if (asc.IsPlaying) {
                            asc.IsPaused = true;
                            asc.PausedByScene = false;
                            asc.CurrentVolume = 0.0f;
                        }
                    }
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) { nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx; nextPinIdx = execOut->PrimaryLink.TargetPinIdx; }
                    break;
                }

                case ENodeType::AudioResume: {
                    Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node);
                    if (targetEnt && targetEnt.IsValid() && targetEnt.HasComponent<AudioSourceComponent>()) {
                        auto& asc = targetEnt.GetComponent<AudioSourceComponent>();
                        asc.IsPaused = false;
                        asc.PausedByScene = false;
                        asc.CurrentVolume = AudioMixer::Get().ComputeSourceGain(asc);
                    }
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) { nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx; nextPinIdx = execOut->PrimaryLink.TargetPinIdx; }
                    break;
                }

                case ENodeType::AudioStop: {
                    Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node);
                    Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : (targetEnt ? targetEnt.GetScene() : nullptr);
                    float fadeOut = std::max(0.0f, VariantToFloat(EvaluateInputPin(ctx, ir, node, "FadeOut")));
                    if (targetEnt && targetEnt.IsValid() && scene) {
                        if (fadeOut > 0.0001f) {
                            AudioMixer::Get().FadeSourceGain(scene, static_cast<uint32_t>(targetEnt.GetHandle()), 0.0f, fadeOut, true);
                        } else if (targetEnt.HasComponent<AudioSourceComponent>()) {
                            auto& asc = targetEnt.GetComponent<AudioSourceComponent>();
                            asc.IsPlaying = false;
                            asc.IsPaused = false;
                            asc.PausedByScene = false;
                            asc.CurrentVolume = 0.0f;
                        }
                    }
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) { nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx; nextPinIdx = execOut->PrimaryLink.TargetPinIdx; }
                    break;
                }

                case ENodeType::AudioSetBusVolume: {
                    Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : ctx.OwnerEntity.GetScene();
                    std::string busName = VariantToString(EvaluateInputPin(ctx, ir, node, "Bus"));
                    float vol = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Volume"));
                    AudioMixer::Get().SetBusVolume(AudioMixer::ParseAudioBus(busName.empty() ? "SFX" : busName), vol);
                    AudioMixer::Get().RefreshSceneMix(scene);
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) { nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx; nextPinIdx = execOut->PrimaryLink.TargetPinIdx; }
                    break;
                }

                case ENodeType::AudioSetBusMuted: {
                    Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : ctx.OwnerEntity.GetScene();
                    std::string busName = VariantToString(EvaluateInputPin(ctx, ir, node, "Bus"));
                    bool muted = VariantToBool(EvaluateInputPin(ctx, ir, node, "Muted"));
                    AudioMixer::Get().SetBusMuted(AudioMixer::ParseAudioBus(busName.empty() ? "SFX" : busName), muted);
                    AudioMixer::Get().RefreshSceneMix(scene);
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) { nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx; nextPinIdx = execOut->PrimaryLink.TargetPinIdx; }
                    break;
                }

                case ENodeType::AudioPauseBus: {
                    Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : ctx.OwnerEntity.GetScene();
                    std::string busName = VariantToString(EvaluateInputPin(ctx, ir, node, "Bus"));
                    AudioMixer::Get().PauseBus(scene, AudioMixer::ParseAudioBus(busName.empty() ? "SFX" : busName));
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) { nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx; nextPinIdx = execOut->PrimaryLink.TargetPinIdx; }
                    break;
                }

                case ENodeType::AudioResumeBus: {
                    Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : ctx.OwnerEntity.GetScene();
                    std::string busName = VariantToString(EvaluateInputPin(ctx, ir, node, "Bus"));
                    AudioMixer::Get().ResumeBus(scene, AudioMixer::ParseAudioBus(busName.empty() ? "SFX" : busName));
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) { nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx; nextPinIdx = execOut->PrimaryLink.TargetPinIdx; }
                    break;
                }

                // --- UI / IGUI & Focus Navigation ---
                case ENodeType::UiSetVisible: {
                    Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : ctx.OwnerEntity.GetScene();
                    entt::entity uiTarget = ResolveUITargetHandle(ctx, ir, node, scene);
                    std::string widgetName = VariantToString(EvaluateInputPin(ctx, ir, node, "WidgetName"));
                    bool visible = VariantToBool(EvaluateInputPin(ctx, ir, node, "Visible"));
                    UIEngine::SetWidgetVisible(scene, widgetName, visible ? "Visible" : "Collapsed", uiTarget);
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) { nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx; nextPinIdx = execOut->PrimaryLink.TargetPinIdx; }
                    break;
                }

                case ENodeType::UiSetText: {
                    Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : ctx.OwnerEntity.GetScene();
                    entt::entity uiTarget = ResolveUITargetHandle(ctx, ir, node, scene);
                    std::string widgetName = VariantToString(EvaluateInputPin(ctx, ir, node, "WidgetName"));
                    std::string text = VariantToString(EvaluateInputPin(ctx, ir, node, "Text"));
                    UIEngine::SetWidgetText(scene, widgetName, text, uiTarget);
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) { nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx; nextPinIdx = execOut->PrimaryLink.TargetPinIdx; }
                    break;
                }

                case ENodeType::UiSetValue: {
                    Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : ctx.OwnerEntity.GetScene();
                    entt::entity uiTarget = ResolveUITargetHandle(ctx, ir, node, scene);
                    std::string widgetName = VariantToString(EvaluateInputPin(ctx, ir, node, "WidgetName"));
                    float value = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Value"));
                    UIEngine::SetWidgetValue(scene, widgetName, value, uiTarget);
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) { nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx; nextPinIdx = execOut->PrimaryLink.TargetPinIdx; }
                    break;
                }

                case ENodeType::UiSetFocus: {
                    Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : ctx.OwnerEntity.GetScene();
                    std::string widgetName = VariantToString(EvaluateInputPin(ctx, ir, node, "WidgetName"));
                    bool ok = scene && !widgetName.empty() && UIEngine::SetFocus(scene, widgetName);
                    SetOutputPinValue(ctx, ir, node, "Success", ok);
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) { nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx; nextPinIdx = execOut->PrimaryLink.TargetPinIdx; }
                    break;
                }

                case ENodeType::UiNavigate: {
                    Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : ctx.OwnerEntity.GetScene();
                    std::string dirName = VariantToString(EvaluateInputPin(ctx, ir, node, "Direction"));
                    bool ok = UIEngine::NavigateFocusDirection(scene, dirName);
                    SetOutputPinValue(ctx, ir, node, "Success", ok);
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) { nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx; nextPinIdx = execOut->PrimaryLink.TargetPinIdx; }
                    break;
                }

                case ENodeType::UiSubmit: {
                    Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : ctx.OwnerEntity.GetScene();
                    bool handled = scene && UIEngine::SubmitFocused(scene);
                    SetOutputPinValue(ctx, ir, node, "Handled", handled);
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) { nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx; nextPinIdx = execOut->PrimaryLink.TargetPinIdx; }
                    break;
                }

                // --- Materials & Timed Hit-Flash ---
                case ENodeType::MaterialApply: {
                    Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node);
                    Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : (targetEnt ? targetEnt.GetScene() : nullptr);
                    std::string matPath = VariantToString(EvaluateInputPin(ctx, ir, node, "MaterialPath"));
                    bool ok = (targetEnt && targetEnt.IsValid())
                        ? GameplayHelpers::ApplyMaterialToEntity(scene, targetEnt.GetHandle(), matPath)
                        : false;
                    SetOutputPinValue(ctx, ir, node, "Success", ok);
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) { nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx; nextPinIdx = execOut->PrimaryLink.TargetPinIdx; }
                    break;
                }

                case ENodeType::MaterialSetColor: {
                    Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node);
                    Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : (targetEnt ? targetEnt.GetScene() : nullptr);
                    std::string paramName = VariantToString(EvaluateInputPin(ctx, ir, node, "ParamName"));
                    glm::vec4 col = VariantToVec4(EvaluateInputPin(ctx, ir, node, "Color"));
                    if (targetEnt && targetEnt.IsValid()) {
                        GameplayHelpers::SetEntityMaterialColor(scene, targetEnt.GetHandle(), paramName, col);
                    }
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) { nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx; nextPinIdx = execOut->PrimaryLink.TargetPinIdx; }
                    break;
                }

                case ENodeType::MaterialSetScalar: {
                    Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node);
                    Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : (targetEnt ? targetEnt.GetScene() : nullptr);
                    std::string paramName = VariantToString(EvaluateInputPin(ctx, ir, node, "ParamName"));
                    float val = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Value"));
                    if (targetEnt && targetEnt.IsValid()) {
                        GameplayHelpers::SetEntityMaterialScalar(scene, targetEnt.GetHandle(), paramName, val);
                    }
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) { nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx; nextPinIdx = execOut->PrimaryLink.TargetPinIdx; }
                    break;
                }

                case ENodeType::MaterialSetHitFlash: {
                    Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node);
                    Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : (targetEnt ? targetEnt.GetScene() : nullptr);
                    float amount = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Amount"));
                    glm::vec3 col = glm::vec3(VariantToVec4(EvaluateInputPin(ctx, ir, node, "Color")));
                    const auto* colorPin = ir.FindInputPin(node, "Color");
                    const glm::vec3* colPtr = (colorPin && (colorPin->HasLink() || glm::length(col - glm::vec3(1.0f)) > 0.001f)) ? &col : nullptr;
                    if (targetEnt && targetEnt.IsValid()) {
                        GameplayHelpers::SetEntityHitFlash(scene, targetEnt.GetHandle(), amount, colPtr);
                    }
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) { nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx; nextPinIdx = execOut->PrimaryLink.TargetPinIdx; }
                    break;
                }

                case ENodeType::MaterialTriggerHitFlash: {
                    Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node);
                    Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : (targetEnt ? targetEnt.GetScene() : nullptr);
                    float duration = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Duration"));
                    float intensity = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Intensity"));
                    glm::vec3 col = glm::vec3(VariantToVec4(EvaluateInputPin(ctx, ir, node, "Color")));
                    const auto* colorPin = ir.FindInputPin(node, "Color");
                    const glm::vec3* colPtr = (colorPin && (colorPin->HasLink() || glm::length(col - glm::vec3(1.0f)) > 0.001f)) ? &col : nullptr;
                    if (targetEnt && targetEnt.IsValid()) {
                        GameplayHelpers::TriggerEntityHitFlash(scene, targetEnt.GetHandle(), duration, intensity, colPtr);
                    }
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) { nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx; nextPinIdx = execOut->PrimaryLink.TargetPinIdx; }
                    break;
                }

                // --- VFX, Camera & Lights ---
                case ENodeType::ParticleBurst: {
                    Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : ctx.OwnerEntity.GetScene();
                    std::string preset = VariantToString(EvaluateInputPin(ctx, ir, node, "Preset"));
                    glm::vec3 loc = VariantToVec3(EvaluateInputPin(ctx, ir, node, "Location"));
                    glm::vec3 col = glm::vec3(VariantToVec4(EvaluateInputPin(ctx, ir, node, "Color")));
                    int count = VariantToInt(EvaluateInputPin(ctx, ir, node, "Count"));
                    float duration = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Duration"));

                    const auto* colorPin = ir.FindInputPin(node, "Color");
                    const auto* countPin = ir.FindInputPin(node, "Count");
                    const auto* durPin = ir.FindInputPin(node, "Duration");
                    const glm::vec3* colPtr = (colorPin && (colorPin->HasLink() || glm::length(col - glm::vec3(1.0f)) > 0.001f)) ? &col : nullptr;
                    int countArg = ((countPin && countPin->HasLink()) || (count > 0 && count != 120)) ? count : -1;
                    float durArg = ((durPin && durPin->HasLink()) || (duration > 0.0f && std::abs(duration - 0.65f) > 0.001f)) ? duration : -1.0f;

                    entt::entity h = GameplayHelpers::SpawnParticleBurstInScene(scene, preset, loc, colPtr, countArg, durArg);
                    Entity emitterEnt = (scene && h != entt::null && scene->GetRegistry().valid(h)) ? Entity(h, scene) : Entity{};
                    SetOutputPinValue(ctx, ir, node, "EmitterEntity", emitterEnt);
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) { nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx; nextPinIdx = execOut->PrimaryLink.TargetPinIdx; }
                    break;
                }

                case ENodeType::CameraSetFOV: {
                    Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node);
                    float fovDeg = VariantToFloat(EvaluateInputPin(ctx, ir, node, "FOV"));
                    if (targetEnt && targetEnt.IsValid() && targetEnt.HasComponent<CameraComponent>()) {
                        targetEnt.GetComponent<CameraComponent>().PerspFOV = glm::radians(glm::clamp(fovDeg, 10.0f, 160.0f));
                    }
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) { nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx; nextPinIdx = execOut->PrimaryLink.TargetPinIdx; }
                    break;
                }

                case ENodeType::CameraShake: {
                    Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : ctx.OwnerEntity.GetScene();
                    float intensity = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Intensity"));
                    float duration = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Duration"));
                    if (scene) scene->TriggerCameraShake(intensity, duration);
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) { nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx; nextPinIdx = execOut->PrimaryLink.TargetPinIdx; }
                    break;
                }

                case ENodeType::CameraSetSpringArmAngles: {
                    Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node);
                    float yaw = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Yaw"));
                    float pitch = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Pitch"));
                    if (targetEnt && targetEnt.IsValid() && targetEnt.HasComponent<CameraSpringArmComponent>()) {
                        auto& arm = targetEnt.GetComponent<CameraSpringArmComponent>();
                        arm.Yaw = yaw;
                        arm.Pitch = glm::clamp(pitch, arm.MinPitch, arm.MaxPitch);
                    }
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) { nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx; nextPinIdx = execOut->PrimaryLink.TargetPinIdx; }
                    break;
                }

                case ENodeType::LightSetColor: {
                    Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node);
                    glm::vec3 col = glm::vec3(VariantToVec4(EvaluateInputPin(ctx, ir, node, "Color")));
                    if (targetEnt && targetEnt.IsValid()) {
                        if (targetEnt.HasComponent<PointLightComponent>()) targetEnt.GetComponent<PointLightComponent>().Color = col;
                        if (targetEnt.HasComponent<DirectionalLightComponent>()) targetEnt.GetComponent<DirectionalLightComponent>().Color = col;
                        if (targetEnt.HasComponent<SpotLightComponent>()) targetEnt.GetComponent<SpotLightComponent>().Color = col;
                    }
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) { nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx; nextPinIdx = execOut->PrimaryLink.TargetPinIdx; }
                    break;
                }

                case ENodeType::LightSetIntensity: {
                    Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node);
                    float intensity = std::max(0.0f, VariantToFloat(EvaluateInputPin(ctx, ir, node, "Intensity")));
                    if (targetEnt && targetEnt.IsValid()) {
                        if (targetEnt.HasComponent<PointLightComponent>()) targetEnt.GetComponent<PointLightComponent>().Intensity = intensity;
                        if (targetEnt.HasComponent<DirectionalLightComponent>()) targetEnt.GetComponent<DirectionalLightComponent>().Intensity = intensity;
                        if (targetEnt.HasComponent<SpotLightComponent>()) targetEnt.GetComponent<SpotLightComponent>().Intensity = intensity;
                    }
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) { nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx; nextPinIdx = execOut->PrimaryLink.TargetPinIdx; }
                    break;
                }

                case ENodeType::LightSetRadius: {
                    Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node);
                    float radius = std::max(0.1f, VariantToFloat(EvaluateInputPin(ctx, ir, node, "Radius")));
                    if (targetEnt && targetEnt.IsValid()) {
                        if (targetEnt.HasComponent<PointLightComponent>()) targetEnt.GetComponent<PointLightComponent>().Radius = radius;
                        if (targetEnt.HasComponent<SpotLightComponent>()) targetEnt.GetComponent<SpotLightComponent>().Range = radius;
                    }
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) { nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx; nextPinIdx = execOut->PrimaryLink.TargetPinIdx; }
                    break;
                }

                // --- Extended Physics & Queries ---
                case ENodeType::PhysicsAddForce: {
                    Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node);
                    Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : (targetEnt ? targetEnt.GetScene() : nullptr);
                    glm::vec3 force = VariantToVec3(EvaluateInputPin(ctx, ir, node, "Force"));
                    if (targetEnt && targetEnt.IsValid() && scene && scene->GetPhysicsWorld()) {
                        scene->GetPhysicsWorld()->AddForce(static_cast<uint32_t>(targetEnt.GetHandle()), force);
                    }
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) { nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx; nextPinIdx = execOut->PrimaryLink.TargetPinIdx; }
                    break;
                }

                case ENodeType::PhysicsAddTorque: {
                    Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node);
                    Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : (targetEnt ? targetEnt.GetScene() : nullptr);
                    glm::vec3 torque = VariantToVec3(EvaluateInputPin(ctx, ir, node, "Torque"));
                    if (targetEnt && targetEnt.IsValid() && scene && scene->GetPhysicsWorld()) {
                        scene->GetPhysicsWorld()->AddTorque(static_cast<uint32_t>(targetEnt.GetHandle()), torque);
                    }
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) { nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx; nextPinIdx = execOut->PrimaryLink.TargetPinIdx; }
                    break;
                }

                case ENodeType::PhysicsApplyImpulse: {
                    Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node);
                    Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : (targetEnt ? targetEnt.GetScene() : nullptr);
                    glm::vec3 impulse = VariantToVec3(EvaluateInputPin(ctx, ir, node, "Impulse"));
                    if (targetEnt && targetEnt.IsValid() && scene && scene->GetPhysicsWorld()) {
                        scene->GetPhysicsWorld()->AddLinearImpulse(static_cast<uint32_t>(targetEnt.GetHandle()), impulse);
                    }
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) { nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx; nextPinIdx = execOut->PrimaryLink.TargetPinIdx; }
                    break;
                }

                case ENodeType::PhysicsSetLinearVelocity: {
                    Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node);
                    Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : (targetEnt ? targetEnt.GetScene() : nullptr);
                    glm::vec3 vel = VariantToVec3(EvaluateInputPin(ctx, ir, node, "Velocity"));
                    if (targetEnt && targetEnt.IsValid() && scene && scene->GetPhysicsWorld()) {
                        uint32_t id = static_cast<uint32_t>(targetEnt.GetHandle());
                        if (targetEnt.HasComponent<CharacterControllerComponent>()) {
                            scene->GetPhysicsWorld()->SetCharacterLinearVelocity(id, vel);
                        } else {
                            scene->GetPhysicsWorld()->SetLinearVelocity(id, vel);
                        }
                    }
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) { nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx; nextPinIdx = execOut->PrimaryLink.TargetPinIdx; }
                    break;
                }

                case ENodeType::PhysicsTeleport: {
                    Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node);
                    Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : (targetEnt ? targetEnt.GetScene() : nullptr);
                    glm::vec3 loc = VariantToVec3(EvaluateInputPin(ctx, ir, node, "Location"));
                    bool resetVel = VariantToBool(EvaluateInputPin(ctx, ir, node, "ResetVelocity"));
                    if (targetEnt && targetEnt.IsValid() && scene) {
                        if (PhysicsWorld* pw = scene->GetPhysicsWorld()) {
                            pw->Teleport(static_cast<uint32_t>(targetEnt.GetHandle()), loc, resetVel);
                        } else if (targetEnt.HasComponent<TransformComponent>()) {
                            auto& tc = targetEnt.GetComponent<TransformComponent>();
                            tc.Translation = loc;
                            tc.LastCheckedTranslation = loc;
                            scene->MarkSceneTransformDirty();
                        }
                    }
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) { nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx; nextPinIdx = execOut->PrimaryLink.TargetPinIdx; }
                    break;
                }

                case ENodeType::PhysicsRaycast: {
                    Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : ctx.OwnerEntity.GetScene();
                    glm::vec3 origin = VariantToVec3(EvaluateInputPin(ctx, ir, node, "Origin"));
                    glm::vec3 dir = VariantToVec3(EvaluateInputPin(ctx, ir, node, "Direction"));
                    float distance = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Distance"));
                    uint32_t ignoreId = UINT32_MAX;
                    const auto* ignorePin = ir.FindInputPin(node, "IgnoreTarget");
                    if (ignorePin && ignorePin->HasLink()) {
                        entt::entity ignoreHandle = EntityFromVariant(EvaluateInputPin(ctx, ir, node, ignorePin->Name), scene);
                        if (ignoreHandle != entt::null) ignoreId = static_cast<uint32_t>(ignoreHandle);
                    }

                    HitResult hitResult;
                    if (scene && scene->GetPhysicsWorld()) {
                        hitResult = scene->GetPhysicsWorld()->RaycastIgnoring(origin, dir, distance, ignoreId);
                    }
                    Entity hitEnt{};
                    if (hitResult.Hit && scene && hitResult.EntityID != UINT32_MAX) {
                        entt::entity hh = static_cast<entt::entity>(hitResult.EntityID);
                        if (scene->GetRegistry().valid(hh)) hitEnt = Entity(hh, scene);
                    }
                    SetOutputPinValue(ctx, ir, node, "Hit", hitResult.Hit);
                    SetOutputPinValue(ctx, ir, node, "HitEntity", hitEnt);
                    SetOutputPinValue(ctx, ir, node, "HitLocation", hitResult.Position);
                    SetOutputPinValue(ctx, ir, node, "HitNormal", hitResult.Normal);
                    SetOutputPinValue(ctx, ir, node, "HitDistance", hitResult.Distance);
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) { nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx; nextPinIdx = execOut->PrimaryLink.TargetPinIdx; }
                    break;
                }

                case ENodeType::PhysicsOverlapSphere: {
                    Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : ctx.OwnerEntity.GetScene();
                    glm::vec3 center = VariantToVec3(EvaluateInputPin(ctx, ir, node, "Center"));
                    float radius = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Radius"));
                    auto hits = GameplayHelpers::OverlapSphereEntities(scene, center, radius);
                    auto arr = std::make_shared<BPArray>();
                    arr->elements.reserve(hits.size());
                    for (const auto& h : hits) {
                        entt::entity eh = static_cast<entt::entity>(h.EntityID);
                        if (scene && scene->GetRegistry().valid(eh)) {
                            arr->elements.push_back(Entity(eh, scene));
                        }
                    }
                    Entity firstHit = (!arr->elements.empty()) ? std::get<Entity>(arr->elements[0]) : Entity{};
                    SetOutputPinValue(ctx, ir, node, "HitEntities", arr);
                    SetOutputPinValue(ctx, ir, node, "FirstHit", firstHit);
                    SetOutputPinValue(ctx, ir, node, "Count", static_cast<int>(hits.size()));
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) { nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx; nextPinIdx = execOut->PrimaryLink.TargetPinIdx; }
                    break;
                }

                case ENodeType::PhysicsSetFriction: {
                    Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node);
                    Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : (targetEnt ? targetEnt.GetScene() : nullptr);
                    float friction = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Friction"));
                    if (targetEnt && targetEnt.IsValid() && scene && scene->GetPhysicsWorld()) {
                        scene->GetPhysicsWorld()->SetFriction(static_cast<uint32_t>(targetEnt.GetHandle()), friction);
                    }
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) { nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx; nextPinIdx = execOut->PrimaryLink.TargetPinIdx; }
                    break;
                }

                case ENodeType::PhysicsSetRestitution: {
                    Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node);
                    Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : (targetEnt ? targetEnt.GetScene() : nullptr);
                    float restitution = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Restitution"));
                    if (targetEnt && targetEnt.IsValid() && scene && scene->GetPhysicsWorld()) {
                        scene->GetPhysicsWorld()->SetRestitution(static_cast<uint32_t>(targetEnt.GetHandle()), restitution);
                    }
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) { nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx; nextPinIdx = execOut->PrimaryLink.TargetPinIdx; }
                    break;
                }

                // --- Scene, Cursor & Gamepad Input ---
                case ENodeType::SceneSetPaused: {
                    Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : ctx.OwnerEntity.GetScene();
                    bool paused = VariantToBool(EvaluateInputPin(ctx, ir, node, "Paused"));
                    if (scene) scene->SetPaused(paused);
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) { nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx; nextPinIdx = execOut->PrimaryLink.TargetPinIdx; }
                    break;
                }

                case ENodeType::SceneLoadLevel: {
                    std::string path = VariantToString(EvaluateInputPin(ctx, ir, node, "LevelPath"));
                    bool ok = GameplayHelpers::QueueSceneLevelLoad(path);
                    SetOutputPinValue(ctx, ir, node, "Success", ok);
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) { nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx; nextPinIdx = execOut->PrimaryLink.TargetPinIdx; }
                    break;
                }

                case ENodeType::InputSetCursorLocked: {
                    bool locked = VariantToBool(EvaluateInputPin(ctx, ir, node, "Locked"));
                    Input::SetCursorMode(locked ? CursorMode::Locked : CursorMode::Normal);
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) { nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx; nextPinIdx = execOut->PrimaryLink.TargetPinIdx; }
                    break;
                }

                default: {
                    const auto* execOut = FindExecOutputPin(ir, node);
                    if (execOut && execOut->HasLink()) {
                        nextNodeIdx = execOut->PrimaryLink.TargetNodeIdx;
                        nextPinIdx = execOut->PrimaryLink.TargetPinIdx;
                    }
                    break;
                }
            }

            // Resolve next node or pop stack
            if (nextNodeIdx != kInvalidIRIndex) {
                ctx.CurrentNodeIdx = nextNodeIdx;
                ctx.EntryPinIdx = nextPinIdx;
            } else if (AdvanceFromStacks(ctx, ir)) {
                continue;
            }
        }

        if (ctx.Status != EFiberStatus::Suspended) {
            ctx.Status = !ctx.PendingDelays.empty() ? EFiberStatus::Suspended : EFiberStatus::Completed;
        }
        ctx.IsExecuting = false;
        if (ctx.Status == EFiberStatus::Completed) {
            ctx.ActiveNodeIdx = kInvalidIRIndex;
        }

        return ctx.Status;
    }

    EFiberStatus BlueprintFiberVM::StepFiber(
        ExecutionContext& ctx,
        const CompiledBlueprintIR& ir,
        float deltaTime
    ) {
        ctx.DeltaTime = deltaTime;
        if (++ctx.CurrentEvalEpoch >= 0xFFFFFFF0u) {
            std::fill(ctx.OutputPinEpoch.begin(), ctx.OutputPinEpoch.end(), 0);
            ctx.CurrentEvalEpoch = 1;
        }

        // Tick deferred sibling-sequence delays
        if (!ctx.PendingDelays.empty() && !ctx.StopRequested) {
            std::vector<ExecutionContext::DelayedBranch> ready;
            for (auto& db : ctx.PendingDelays) {
                db.RemainingDelay -= deltaTime;
                if (db.RemainingDelay <= 0.0f) {
                    ready.push_back(db);
                }
            }
            ctx.PendingDelays.erase(
                std::remove_if(ctx.PendingDelays.begin(), ctx.PendingDelays.end(),
                    [](const ExecutionContext::DelayedBranch& db) { return db.RemainingDelay <= 0.0f; }),
                ctx.PendingDelays.end()
            );
            for (const auto& db : ready) {
                if (db.ResumeNodeIdx != kInvalidIRIndex) {
                    ExecuteFiber(ctx, ir, db.ResumeNodeIdx, db.ResumePinIdx);
                }
            }
        }

        // Tick active Timelines
        if (!ctx.Timelines.empty() && !ctx.StopRequested) {
            std::vector<uint32_t> timelineKeys;
            timelineKeys.reserve(ctx.Timelines.size());
            for (const auto& [nodeIdx, _] : ctx.Timelines) {
                timelineKeys.push_back(nodeIdx);
            }
            for (uint32_t tlNodeIdx : timelineKeys) {
                if (ctx.StopRequested) break;
                auto it = ctx.Timelines.find(tlNodeIdx);
                if (it == ctx.Timelines.end() || !it->second.IsPlaying) continue;

                auto& timeline = it->second;
                if (timeline.IsReversing) {
                    timeline.CurrentTime -= deltaTime;
                    if (timeline.CurrentTime <= 0.0f) {
                        if (timeline.IsLooping && timeline.Length > 0.0f) {
                            float overshoot = std::fmod(-timeline.CurrentTime, timeline.Length);
                            timeline.CurrentTime = (overshoot == 0.0f && timeline.CurrentTime != 0.0f) ? 0.0f : (timeline.Length - overshoot);
                        } else {
                            timeline.CurrentTime = 0.0f;
                            timeline.IsPlaying = false;
                        }
                    }
                } else {
                    timeline.CurrentTime += deltaTime;
                    if (timeline.CurrentTime >= timeline.Length) {
                        if (timeline.IsLooping && timeline.Length > 0.0f) {
                            timeline.CurrentTime = std::fmod(timeline.CurrentTime, timeline.Length);
                        } else {
                            timeline.CurrentTime = timeline.Length;
                            timeline.IsPlaying = false;
                        }
                    }
                }

                float evaluatedVal = timeline.FloatCurve.Evaluate(timeline.CurrentTime);
                bool stillPlaying = timeline.IsPlaying;
                const auto* tlNode = ir.GetNode(tlNodeIdx);
                if (tlNode) {
                    SetOutputPinValue(ctx, ir, tlNode, "Value", evaluatedVal);
                    SetOutputPinValue(ctx, ir, tlNode, "SequenceTime", timeline.CurrentTime);
                    SetOutputPinValue(ctx, ir, tlNode, "Direction", timeline.IsReversing ? std::string("Backward") : std::string("Forward"));

                    const auto* updatePin = ir.FindOutputPin(tlNode, "Update");
                    if (updatePin && updatePin->HasLink()) {
                        ExecuteFiber(ctx, ir, updatePin->PrimaryLink.TargetNodeIdx, updatePin->PrimaryLink.TargetPinIdx);
                    }
                    if (!stillPlaying && !ctx.StopRequested) {
                        const auto* finishedPin = ir.FindOutputPin(tlNode, "Finished");
                        if (finishedPin && finishedPin->HasLink()) {
                            ExecuteFiber(ctx, ir, finishedPin->PrimaryLink.TargetNodeIdx, finishedPin->PrimaryLink.TargetPinIdx);
                        }
                    }
                }
            }
        }

        // Tick active Timers
        if (!ctx.ActiveTimers.empty() && !ctx.StopRequested) {
            std::vector<ExecutionContext::FiberTimer> firingTimers;
            for (auto& timer : ctx.ActiveTimers) {
                timer.RemainingTime -= deltaTime;
                if (timer.RemainingTime <= 0.0f) {
                    firingTimers.push_back(timer);
                    if (timer.Looping) {
                        timer.RemainingTime = timer.Time;
                    }
                }
            }
            for (auto it = ctx.ActiveTimers.begin(); it != ctx.ActiveTimers.end(); ) {
                if (it->RemainingTime <= 0.0f && !it->Looping) {
                    it = ctx.ActiveTimers.erase(it);
                } else {
                    ++it;
                }
            }
            for (const auto& timer : firingTimers) {
                if (timer.Delegate.EventName.empty()) continue;
                ExecutionContext* targetCtx = &ctx;
                const CompiledBlueprintIR* targetIr = &ir;
                bool hasExplicitSource = (timer.Delegate.SourceFiberId != 0 || static_cast<bool>(timer.Delegate.TargetEntity));
                if (hasExplicitSource) {
                    ExecutionContext* regCtx = nullptr;
                    const CompiledBlueprintIR* regIr = nullptr;
                    if (timer.Delegate.SourceFiberId != 0 && GetContextForFiberId(timer.Delegate.SourceFiberId, regCtx, regIr)) {
                        targetCtx = regCtx;
                        targetIr = regIr;
                    } else if (timer.Delegate.TargetEntity && GetContextForEntity(timer.Delegate.TargetEntity, regCtx, regIr)) {
                        targetCtx = regCtx;
                        targetIr = regIr;
                    } else {
                        continue;
                    }
                }
                ExecuteEvent(*targetCtx, *targetIr, "customevent_" + timer.Delegate.EventName);
            }
        }

        if (ctx.Status == EFiberStatus::Suspended) {
            if (ctx.IsPaused) {
                return EFiberStatus::Suspended;
            }
            bool resume = false;
            switch (ctx.LatentTaskType) {
                case ExecutionContext::ELatentTaskType::InputRelease: {
                    if (ctx.LatentInputKey != KeyCode::Unknown && !Input::IsKeyPressed(ctx.LatentInputKey)) {
                        resume = true;
                    }
                    break;
                }
                case ExecutionContext::ELatentTaskType::Overlap: {
                    if (ctx.LatentConditionMet) {
                        resume = true;
                    } else if (ctx.RemainingDelay > 0.0f) {
                        ctx.RemainingDelay -= deltaTime;
                        if (ctx.RemainingDelay <= 0.0f) {
                            resume = true; // timeout
                        }
                    }
                    break;
                }
                case ExecutionContext::ELatentTaskType::Montage: {
                    ctx.LatentMontageRemainingTime -= deltaTime;
                    if (ctx.LatentMontageRemainingTime <= 0.0f) {
                        resume = true;
                    }
                    break;
                }
                case ExecutionContext::ELatentTaskType::Delay: {
                    ctx.RemainingDelay -= deltaTime;
                    if (ctx.RemainingDelay <= 0.0f) {
                        resume = true;
                    }
                    break;
                }
                case ExecutionContext::ELatentTaskType::None:
                default: {
                    if (ctx.PendingDelays.empty()) {
                        ctx.Status = EFiberStatus::Completed;
                    }
                    return ctx.Status;
                }
            }

            if (resume) {
                ctx.Status = EFiberStatus::Running;
                ctx.LatentTaskType = ExecutionContext::ELatentTaskType::None;
                ctx.LatentConditionMet = false;
                return ExecuteFiber(ctx, ir, ctx.CurrentNodeIdx, ctx.EntryPinIdx);
            }
            return EFiberStatus::Suspended;
        }

        if (ctx.Status == EFiberStatus::Ready) {
            return ExecuteFiber(ctx, ir, ctx.CurrentNodeIdx, ctx.EntryPinIdx);
        }

        return ctx.Status;
    }

    BPVariant BlueprintFiberVM::EvaluateInputPin(
        ExecutionContext& ctx,
        const CompiledBlueprintIR& ir,
        const IRNode* node,
        const std::string& pinName
    ) {
        if (!node) return 0.0f;
        std::vector<bool> visited(ir.Nodes.size(), false);
        return EvaluateInputPin(ctx, ir, node, pinName, visited);
    }

    BPVariant BlueprintFiberVM::EvaluateInputPin(
        ExecutionContext& ctx,
        const CompiledBlueprintIR& ir,
        const IRNode* node,
        const std::string& pinName,
        std::vector<bool>& visitedNodes
    ) {
        if (!node) return 0.0f;
        const auto* pin = ir.FindInputPin(node, pinName);
        if (!pin) return 0.0f;
        return EvaluateInputPin(ctx, ir, node, pin->PinIdx, visitedNodes);
    }

    BPVariant BlueprintFiberVM::EvaluateInputPin(
        ExecutionContext& ctx,
        const CompiledBlueprintIR& ir,
        const IRNode* node,
        uint16_t pinIdx,
        std::vector<bool>& visitedNodes
    ) {
        if (!node) return 0.0f;
        const auto* pin = ir.GetInputPin(node, pinIdx);
        if (!pin) return 0.0f;

        // 1. If pin has an incoming connection, evaluate source node
        if (pin->HasLink()) {
            const auto* srcNode = ir.GetNode(pin->PrimaryLink.TargetNodeIdx);
            if (srcNode) {
                const auto* srcPin = ir.GetOutputPin(srcNode, pin->PrimaryLink.TargetPinIdx);
                uint16_t evalTargetPinIdx = pin->PrimaryLink.TargetPinIdx;
                bool extractComponent = false;
                std::string compName;
                if (srcPin && srcPin->IsSubPin && srcPin->ParentPinIdx != kInvalidIRPinIndex) {
                    extractComponent = true;
                    compName = srcPin->Name;
                    evalTargetPinIdx = srcPin->ParentPinIdx;
                }

                auto maybeExtract = [&](const BPVariant& v) -> BPVariant {
                    if (!extractComponent) return v;
                    if (auto* v2 = std::get_if<glm::vec2>(&v)) {
                        if (compName == "X") return v2->x;
                        if (compName == "Y") return v2->y;
                    } else if (auto* v3 = std::get_if<glm::vec3>(&v)) {
                        if (compName == "X") return v3->x;
                        if (compName == "Y") return v3->y;
                        if (compName == "Z") return v3->z;
                    } else if (auto* v4 = std::get_if<glm::vec4>(&v)) {
                        if (compName == "X" || compName == "R") return v4->x;
                        if (compName == "Y" || compName == "G") return v4->y;
                        if (compName == "Z" || compName == "B") return v4->z;
                        if (compName == "W" || compName == "A") return v4->w;
                    }
                    return 0.0f;
                };

                if (srcNode->IsPure) {
                    return maybeExtract(EvaluatePureNode(ctx, ir, srcNode, evalTargetPinIdx, visitedNodes));
                } else if (srcNode->NodeType == ENodeType::ForLoop || srcNode->NodeType == ENodeType::ForLoopWithBreak) {
                    if (srcNode->NodeIdx < ctx.PureCache.size()) {
                        return maybeExtract(ctx.PureCache[srcNode->NodeIdx]);
                    }
                } else if (srcNode->NodeType == ENodeType::EcsQuery) {
                    if (srcPin) {
                        if (srcPin->Name == "Index") {
                            for (const auto& f : ctx.ECSQueryStack) {
                                if (f.NodeIdx == srcNode->NodeIdx) {
                                    return static_cast<int>(f.CurrentIndex > 0 ? f.CurrentIndex - 1 : 0);
                                }
                            }
                        } else if (srcPin->Name == "Entity" || srcPin->Name == "EntityID") {
                            for (const auto& f : ctx.ECSQueryStack) {
                                if (f.NodeIdx == srcNode->NodeIdx && f.CurrentIndex > 0 && (f.CurrentIndex - 1) < f.Entities.size()) {
                                    return static_cast<int>(entt::to_integral(f.Entities[f.CurrentIndex - 1]));
                                }
                            }
                        } else if (srcPin->Name == "Count") {
                            for (const auto& f : ctx.ECSQueryStack) {
                                if (f.NodeIdx == srcNode->NodeIdx) {
                                    return static_cast<int>(f.Entities.size());
                                }
                            }
                        }
                    }
                    if (srcNode->NodeIdx < ctx.PureCache.size()) {
                        return maybeExtract(ctx.PureCache[srcNode->NodeIdx]);
                    }
                } else if (srcNode->NodeType == ENodeType::CustomEvent && srcPin &&
                           (srcPin->Name == "Delegate" || srcPin->Type == Pins::Delegate || srcPin->Type == "Delegate")) {
                    std::string evName = !srcNode->CustomIdentifier.empty() ? srcNode->CustomIdentifier : srcNode->Title;
                    return BPDelegate(ctx.OwnerEntity, evName, ctx.FiberId);
                } else if (srcNode->OriginalNodeType == "event_tick" && srcPin && srcPin->Name == "Delta Seconds") {
                    return maybeExtract(ctx.DeltaTime);
                } else if (!ctx.EventArgs.empty() && IsEventEntryNode(*srcNode)) {
                    uint16_t dataPinCounter = 0;
                    for (uint16_t k = 0; k < srcNode->OutputPinCount; ++k) {
                        const auto* outP = ir.GetOutputPin(srcNode, k);
                        if (!outP || outP->Type == Pins::Exec || outP->Type == "Execution") continue;
                        if (k == evalTargetPinIdx) {
                            if (dataPinCounter < ctx.EventArgs.size()) {
                                return maybeExtract(ctx.EventArgs[dataPinCounter]);
                            }
                            break;
                        }
                        ++dataPinCounter;
                    }
                } else {
                    uint32_t globalOutIdx = srcNode->OutputPinOffset + evalTargetPinIdx;
                    if (globalOutIdx < ctx.OutputPinValues.size()) {
                        return maybeExtract(ctx.OutputPinValues[globalOutIdx]);
                    }
                }
            }
        }

        // 1b. If pin is split into component sub-pins, assemble vector from sub-pins
        if (pin->IsSplit) {
            float x = 0.0f, y = 0.0f, z = 0.0f, w = 0.0f;
            for (uint16_t i = 0; i < node->InputPinCount; ++i) {
                const auto* sub = ir.GetInputPin(node, i);
                if (sub && sub->IsSubPin && sub->ParentPinIdx == pin->PinIdx) {
                    float compVal = VariantToFloat(EvaluateInputPin(ctx, ir, node, i, visitedNodes));
                    if (sub->Name == "X" || sub->Name == "R") x = compVal;
                    else if (sub->Name == "Y" || sub->Name == "G") y = compVal;
                    else if (sub->Name == "Z" || sub->Name == "B") z = compVal;
                    else if (sub->Name == "W" || sub->Name == "A") w = compVal;
                }
            }
            if (pin->Type == Pins::Vector2 || pin->Type == "Vector2") return glm::vec2(x, y);
            if (pin->Type == Pins::Vector4 || pin->Type == Pins::Color || pin->Type == "Vector4" || pin->Type == "Color") return glm::vec4(x, y, z, w);
            return glm::vec3(x, y, z);
        }

        // 2. If pin is bound to a variable slot
        if (pin->VarSlotIdx != kInvalidIRVarSlot && pin->VarSlotIdx < ctx.InstanceVarSlots.size()) {
            return ctx.InstanceVarSlots[pin->VarSlotIdx];
        }

        // 3. If pre-parsed literal exists in the literal pool
        if (pin->LiteralIdx != kInvalidIRIndex) {
            const auto* lit = ir.GetLiteral(pin->LiteralIdx);
            if (lit) return *lit;
        }

        return 0.0f;
    }

    BPVariant BlueprintFiberVM::EvaluatePureNode(
        ExecutionContext& ctx,
        const CompiledBlueprintIR& ir,
        const IRNode* node,
        uint16_t evalOutputPinIdx,
        std::vector<bool>& visitedNodes
    ) {
        if (!node) return 0.0f;

        // Check if this specific pure output pin is already cached in the current evaluation epoch
        uint32_t globalOutIdx = node->OutputPinOffset + evalOutputPinIdx;
        if (globalOutIdx < ctx.OutputPinEpoch.size() && globalOutIdx < ctx.OutputPinValues.size() &&
            ctx.OutputPinEpoch[globalOutIdx] == ctx.CurrentEvalEpoch) {
            return ctx.OutputPinValues[globalOutIdx];
        }

        // Cycle guard
        if (node->NodeIdx < visitedNodes.size()) {
            if (visitedNodes[node->NodeIdx]) {
                if (globalOutIdx < ctx.OutputPinValues.size()) {
                    return ctx.OutputPinValues[globalOutIdx];
                }
                return 0.0f;
            }
            visitedNodes[node->NodeIdx] = true;
        }

        BPVariant result = 0.0f;

        switch (node->NodeType) {
            case ENodeType::GetVar: {
                if (node->VarSlotIdx != kInvalidIRVarSlot && node->VarSlotIdx < ctx.InstanceVarSlots.size()) {
                    result = ctx.InstanceVarSlots[node->VarSlotIdx];
                }
                break;
            }

            case ENodeType::GetLocalVar: {
                if (node->VarSlotIdx != kInvalidIRVarSlot && node->VarSlotIdx < ctx.LocalVarSlots.size()) {
                    result = ctx.LocalVarSlots[node->VarSlotIdx];
                } else if (node->VarSlotIdx != kInvalidIRVarSlot && node->VarSlotIdx < ctx.InstanceVarSlots.size()) {
                    result = ctx.InstanceVarSlots[node->VarSlotIdx];
                }
                break;
            }

            case ENodeType::MathAdd: {
                BPVariant a = EvaluateInputPin(ctx, ir, node, "A", visitedNodes);
                BPVariant b = EvaluateInputPin(ctx, ir, node, "B", visitedNodes);
                if (std::holds_alternative<glm::vec3>(a) || std::holds_alternative<glm::vec3>(b)) {
                    result = VariantToVec3(a) + VariantToVec3(b);
                } else if (std::holds_alternative<glm::vec2>(a) || std::holds_alternative<glm::vec2>(b)) {
                    result = VariantToVec2(a) + VariantToVec2(b);
                } else if (std::holds_alternative<std::string>(a) || std::holds_alternative<std::string>(b)) {
                    result = VariantToString(a) + VariantToString(b);
                } else if (std::holds_alternative<int>(a) && std::holds_alternative<int>(b)) {
                    result = std::get<int>(a) + std::get<int>(b);
                } else {
                    result = VariantToFloat(a) + VariantToFloat(b);
                }
                break;
            }

            case ENodeType::MathSubtract: {
                BPVariant a = EvaluateInputPin(ctx, ir, node, "A", visitedNodes);
                BPVariant b = EvaluateInputPin(ctx, ir, node, "B", visitedNodes);
                if (std::holds_alternative<glm::vec3>(a) || std::holds_alternative<glm::vec3>(b)) {
                    result = VariantToVec3(a) - VariantToVec3(b);
                } else if (std::holds_alternative<glm::vec2>(a) || std::holds_alternative<glm::vec2>(b)) {
                    result = VariantToVec2(a) - VariantToVec2(b);
                } else if (std::holds_alternative<int>(a) && std::holds_alternative<int>(b)) {
                    result = std::get<int>(a) - std::get<int>(b);
                } else {
                    result = VariantToFloat(a) - VariantToFloat(b);
                }
                break;
            }

            case ENodeType::MathMultiply: {
                BPVariant a = EvaluateInputPin(ctx, ir, node, "A", visitedNodes);
                BPVariant b = EvaluateInputPin(ctx, ir, node, "B", visitedNodes);
                if (std::holds_alternative<glm::vec3>(a) && std::holds_alternative<glm::vec3>(b)) {
                    result = std::get<glm::vec3>(a) * std::get<glm::vec3>(b);
                } else if (std::holds_alternative<glm::vec3>(a)) {
                    result = std::get<glm::vec3>(a) * VariantToFloat(b);
                } else if (std::holds_alternative<glm::vec3>(b)) {
                    result = std::get<glm::vec3>(b) * VariantToFloat(a);
                } else if (std::holds_alternative<glm::vec2>(a) && std::holds_alternative<glm::vec2>(b)) {
                    result = std::get<glm::vec2>(a) * std::get<glm::vec2>(b);
                } else if (std::holds_alternative<glm::vec2>(a)) {
                    result = std::get<glm::vec2>(a) * VariantToFloat(b);
                } else if (std::holds_alternative<glm::vec2>(b)) {
                    result = std::get<glm::vec2>(b) * VariantToFloat(a);
                } else if (std::holds_alternative<int>(a) && std::holds_alternative<int>(b)) {
                    result = std::get<int>(a) * std::get<int>(b);
                } else {
                    result = VariantToFloat(a) * VariantToFloat(b);
                }
                break;
            }

            case ENodeType::MathDivide: {
                BPVariant a = EvaluateInputPin(ctx, ir, node, "A", visitedNodes);
                BPVariant b = EvaluateInputPin(ctx, ir, node, "B", visitedNodes);
                if (std::holds_alternative<glm::vec3>(a)) {
                    float div = VariantToFloat(b);
                    result = std::abs(div) > 1e-6f ? (std::get<glm::vec3>(a) / div) : glm::vec3(0.0f);
                } else if (std::holds_alternative<glm::vec2>(a)) {
                    float div = VariantToFloat(b);
                    result = std::abs(div) > 1e-6f ? (std::get<glm::vec2>(a) / div) : glm::vec2(0.0f);
                } else if (std::holds_alternative<int>(a) && std::holds_alternative<int>(b)) {
                    int div = std::get<int>(b);
                    result = div != 0 ? (std::get<int>(a) / div) : 0;
                } else {
                    float div = VariantToFloat(b);
                    result = std::abs(div) > 1e-6f ? (VariantToFloat(a) / div) : 0.0f;
                }
                break;
            }

            case ENodeType::MathEqual: {
                result = BPVariantEquals(
                    EvaluateInputPin(ctx, ir, node, "A", visitedNodes),
                    EvaluateInputPin(ctx, ir, node, "B", visitedNodes)
                );
                break;
            }

            case ENodeType::MathNotEqual: {
                result = !BPVariantEquals(
                    EvaluateInputPin(ctx, ir, node, "A", visitedNodes),
                    EvaluateInputPin(ctx, ir, node, "B", visitedNodes)
                );
                break;
            }

            case ENodeType::MathGreater: {
                result = VariantToFloat(EvaluateInputPin(ctx, ir, node, "A", visitedNodes)) >
                         VariantToFloat(EvaluateInputPin(ctx, ir, node, "B", visitedNodes));
                break;
            }

            case ENodeType::MathLess: {
                result = VariantToFloat(EvaluateInputPin(ctx, ir, node, "A", visitedNodes)) <
                         VariantToFloat(EvaluateInputPin(ctx, ir, node, "B", visitedNodes));
                break;
            }

            case ENodeType::MathGreaterEqual: {
                result = VariantToFloat(EvaluateInputPin(ctx, ir, node, "A", visitedNodes)) >=
                         VariantToFloat(EvaluateInputPin(ctx, ir, node, "B", visitedNodes));
                break;
            }

            case ENodeType::MathLessEqual: {
                result = VariantToFloat(EvaluateInputPin(ctx, ir, node, "A", visitedNodes)) <=
                         VariantToFloat(EvaluateInputPin(ctx, ir, node, "B", visitedNodes));
                break;
            }

            case ENodeType::MathAbs: {
                result = std::abs(VariantToFloat(EvaluatePinAlias(ctx, ir, node, "Value", "A", visitedNodes)));
                break;
            }

            case ENodeType::MathNegate: {
                result = -VariantToFloat(EvaluatePinAlias(ctx, ir, node, "Value", "A", visitedNodes));
                break;
            }

            case ENodeType::MathSin: {
                result = std::sin(VariantToFloat(EvaluatePinAlias(ctx, ir, node, "Value", "A", visitedNodes)));
                break;
            }

            case ENodeType::MathCos: {
                result = std::cos(VariantToFloat(EvaluatePinAlias(ctx, ir, node, "Value", "A", visitedNodes)));
                break;
            }

            case ENodeType::MathMin: {
                result = std::min(
                    VariantToFloat(EvaluateInputPin(ctx, ir, node, "A", visitedNodes)),
                    VariantToFloat(EvaluateInputPin(ctx, ir, node, "B", visitedNodes))
                );
                break;
            }

            case ENodeType::MathMax: {
                result = std::max(
                    VariantToFloat(EvaluateInputPin(ctx, ir, node, "A", visitedNodes)),
                    VariantToFloat(EvaluateInputPin(ctx, ir, node, "B", visitedNodes))
                );
                break;
            }

            case ENodeType::MathClamp: {
                BPVariant val = EvaluateInputPin(ctx, ir, node, "Value", visitedNodes);
                if (std::holds_alternative<glm::vec3>(val)) {
                    float mn = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Min", visitedNodes));
                    float mx = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Max", visitedNodes));
                    result = glm::clamp(std::get<glm::vec3>(val), glm::vec3(mn), glm::vec3(mx));
                } else if (std::holds_alternative<int>(val)) {
                    int mn = VariantToInt(EvaluateInputPin(ctx, ir, node, "Min", visitedNodes));
                    int mx = VariantToInt(EvaluateInputPin(ctx, ir, node, "Max", visitedNodes));
                    result = std::clamp(std::get<int>(val), mn, mx);
                } else {
                    float v = VariantToFloat(val);
                    float mn = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Min", visitedNodes));
                    float mx = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Max", visitedNodes));
                    result = std::clamp(v, mn, mx);
                }
                break;
            }

            case ENodeType::MathLerp: {
                BPVariant a = EvaluateInputPin(ctx, ir, node, "A", visitedNodes);
                BPVariant b = EvaluateInputPin(ctx, ir, node, "B", visitedNodes);
                float alpha = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Alpha", visitedNodes));
                if (std::holds_alternative<glm::vec3>(a) || std::holds_alternative<glm::vec3>(b)) {
                    glm::vec3 va = VariantToVec3(a);
                    glm::vec3 vb = VariantToVec3(b);
                    result = va + (vb - va) * alpha;
                } else if (std::holds_alternative<glm::vec2>(a) || std::holds_alternative<glm::vec2>(b)) {
                    glm::vec2 va = VariantToVec2(a);
                    glm::vec2 vb = VariantToVec2(b);
                    result = va + (vb - va) * alpha;
                } else {
                    float fa = VariantToFloat(a);
                    float fb = VariantToFloat(b);
                    result = fa + (fb - fa) * alpha;
                }
                break;
            }

            case ENodeType::CastToFloat: {
                result = VariantToFloat(EvaluatePinAlias(ctx, ir, node, "Value", "In", visitedNodes));
                break;
            }

            case ENodeType::CastToInt: {
                result = VariantToInt(EvaluatePinAlias(ctx, ir, node, "Value", "In", visitedNodes));
                break;
            }

            case ENodeType::CastToString: {
                result = VariantToString(EvaluatePinAlias(ctx, ir, node, "Value", "In", visitedNodes));
                break;
            }

            case ENodeType::CastToBool: {
                result = VariantToBool(EvaluatePinAlias(ctx, ir, node, "Value", "In", visitedNodes));
                break;
            }

            case ENodeType::LogicalAnd: {
                bool a = VariantToBool(EvaluateInputPin(ctx, ir, node, "A", visitedNodes));
                bool b = VariantToBool(EvaluateInputPin(ctx, ir, node, "B", visitedNodes));
                result = (a && b);
                break;
            }

            case ENodeType::LogicalOr: {
                bool a = VariantToBool(EvaluateInputPin(ctx, ir, node, "A", visitedNodes));
                bool b = VariantToBool(EvaluateInputPin(ctx, ir, node, "B", visitedNodes));
                result = (a || b);
                break;
            }

            case ENodeType::LogicalNot: {
                bool a = VariantToBool(EvaluateInputPin(ctx, ir, node, "A", visitedNodes));
                result = !a;
                break;
            }

            case ENodeType::StringAppend: {
                std::string a = VariantToString(EvaluateInputPin(ctx, ir, node, "A", visitedNodes));
                std::string b = VariantToString(EvaluateInputPin(ctx, ir, node, "B", visitedNodes));
                result = a + b;
                break;
            }

            case ENodeType::MakeVector: {
                float x = VariantToFloat(EvaluateInputPin(ctx, ir, node, "X", visitedNodes));
                float y = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Y", visitedNodes));
                float z = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Z", visitedNodes));
                result = glm::vec3(x, y, z);
                break;
            }

            case ENodeType::BreakVector: {
                BPVariant inVal = EvaluatePinAlias(ctx, ir, node, "In", "Vector", visitedNodes);
                glm::vec3 v = VariantToVec3(inVal);

                const auto* outPin = ir.GetOutputPin(node, evalOutputPinIdx);
                if (outPin) {
                    if (outPin->Name == "X") result = v.x;
                    else if (outPin->Name == "Y") result = v.y;
                    else if (outPin->Name == "Z") result = v.z;
                }
                break;
            }

            case ENodeType::AnimGetLocomotionState: {
                Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node, &visitedNodes);
                float speed = 0.0f;
                bool isGrounded = true;
                float verticalVelocity = 0.0f;
                std::string stateName = "Idle";
                float blendFactor = 0.0f;
                bool isAirborne = false;
                bool isLanding = false;

                if (targetEnt && targetEnt.IsValid() && targetEnt.HasComponent<CharacterMovementComponent>()) {
                    auto& cmc = targetEnt.GetComponent<CharacterMovementComponent>();
                    speed = cmc.GetCurrentHorizontalSpeed();
                    isGrounded = cmc.IsGrounded;
                    verticalVelocity = cmc.Velocity.y;

                    if (cmc.SprintSpeed > cmc.WalkSpeed && speed >= 0.15f) {
                        blendFactor = std::clamp((speed - cmc.WalkSpeed) / (cmc.SprintSpeed - cmc.WalkSpeed), 0.0f, 1.0f);
                    }

                    if (!isGrounded) {
                        isAirborne = true;
                        stateName = (verticalVelocity > 0.5f) ? "JumpStart" : "InAir";
                    } else {
                        if (speed < 0.15f) stateName = "Idle";
                        else if (speed <= (cmc.WalkSpeed + 0.5f)) stateName = "Walk";
                        else stateName = "Run";
                    }
                }

                const auto* outPin = ir.GetOutputPin(node, evalOutputPinIdx);
                std::string pinName = outPin ? outPin->Name : "";
                if (pinName == "Speed") result = speed;
                else if (pinName == "IsGrounded") result = isGrounded;
                else if (pinName == "VerticalVelocity") result = verticalVelocity;
                else if (pinName == "IsAirborne") result = isAirborne;
                else if (pinName == "IsLanding") result = isLanding;
                else if (pinName == "BlendFactor") result = blendFactor;
                else result = stateName;
                break;
            }

            case ENodeType::InputKeyPressed: {
                std::string keyName = VariantToString(EvaluateInputPin(ctx, ir, node, "Key", visitedNodes));
                result = Input::IsKeyPressed(BPStringToKeyCode(keyName));
                break;
            }

            case ENodeType::InputKeyJustPressed: {
                std::string keyName = VariantToString(EvaluateInputPin(ctx, ir, node, "Key", visitedNodes));
                result = Input::IsKeyJustPressed(BPStringToKeyCode(keyName));
                break;
            }

            case ENodeType::InputMousePos: {
                result = glm::vec3(Input::GetMousePosition(), 0.0f);
                break;
            }

            case ENodeType::InputAxis: {
                std::string axis = VariantToString(EvaluateInputPin(ctx, ir, node, "AxisName", visitedNodes));
                float axisVal = 0.0f;
                if (axis == "Horizontal") {
                    if (Input::IsKeyPressed(KeyCode::D) || Input::IsKeyPressed(KeyCode::Right)) axisVal += 1.0f;
                    if (Input::IsKeyPressed(KeyCode::A) || Input::IsKeyPressed(KeyCode::Left)) axisVal -= 1.0f;
                } else if (axis == "Vertical") {
                    if (Input::IsKeyPressed(KeyCode::W) || Input::IsKeyPressed(KeyCode::Up)) axisVal += 1.0f;
                    if (Input::IsKeyPressed(KeyCode::S) || Input::IsKeyPressed(KeyCode::Down)) axisVal -= 1.0f;
                }
                result = axisVal;
                break;
            }

            case ENodeType::InputMouseDown: {
                int button = VariantToInt(EvaluateInputPin(ctx, ir, node, "Button", visitedNodes));
                result = Input::IsMouseButtonPressed(static_cast<KeyCode>(button));
                break;
            }

            case ENodeType::TimerDelta: {
                result = ctx.DeltaTime;
                break;
            }

            case ENodeType::CharacterIsSupported: {
                Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node, &visitedNodes);
                bool supported = false;
                if (targetEnt && targetEnt.IsValid()) {
                    Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : targetEnt.GetScene();
                    if (scene && scene->GetPhysicsWorld()) {
                        supported = scene->GetPhysicsWorld()->IsCharacterSupported(static_cast<uint32_t>(targetEnt.GetHandle()));
                    }
                }
                result = supported;
                break;
            }

            case ENodeType::EntityGetComponent: {
                Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : ctx.OwnerEntity.GetScene();
                entt::entity ent = entt::null;
                const auto* targetPin = ir.FindInputPin(node, "Target");
                if (targetPin && targetPin->HasLink()) {
                    BPVariant targetVar = EvaluateInputPin(ctx, ir, node, "Target", visitedNodes);
                    ent = EntityFromVariant(targetVar, scene);
                } else if (ctx.CurrentECSEntity != entt::null) {
                    ent = ctx.CurrentECSEntity;
                } else if (ctx.OwnerEntity && ctx.OwnerEntity.IsValid()) {
                    ent = ctx.OwnerEntity.GetHandle();
                }

                std::string compName = VariantToString(EvaluateInputPin(ctx, ir, node, "CompName", visitedNodes));
                if (compName.empty()) {
                    compName = node->CustomIdentifier;
                }

                if (scene && ent != entt::null && !compName.empty()) {
                    result = HasNamedComponent(scene->GetRegistry(), ent, compName);
                } else {
                    result = false;
                }
                break;
            }

            case ENodeType::EntityGetLocation: {
                Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : ctx.OwnerEntity.GetScene();
                const auto* targetPin = ir.FindInputPin(node, "Target");
                entt::entity ent = entt::null;
                if (targetPin && targetPin->HasLink()) {
                    BPVariant targetVar = EvaluateInputPin(ctx, ir, node, "Target", visitedNodes);
                    ent = EntityFromVariant(targetVar, scene);
                } else if (ctx.CurrentECSEntity != entt::null) {
                    ent = ctx.CurrentECSEntity;
                } else if (ctx.OwnerEntity && ctx.OwnerEntity.IsValid()) {
                    ent = ctx.OwnerEntity.GetHandle();
                }

                if (scene && ent != entt::null && scene->GetRegistry().valid(ent)) {
                    if (const auto* tc = scene->GetRegistry().try_get<TransformComponent>(ent)) {
                        result = tc->Translation;
                    }
                }
                break;
            }

            case ENodeType::EntityGetRotation: {
                Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node, &visitedNodes);
                if (targetEnt && targetEnt.IsValid() && targetEnt.HasComponent<TransformComponent>()) {
                    result = glm::degrees(targetEnt.GetComponent<TransformComponent>().Rotation);
                }
                break;
            }

            case ENodeType::MathPower: {
                float base = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Base", visitedNodes));
                float exp = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Exp", visitedNodes));
                result = std::pow(base, exp);
                break;
            }

            case ENodeType::MathSqrt: {
                float val = VariantToFloat(EvaluatePinAlias(ctx, ir, node, "Value", "A", visitedNodes));
                result = val >= 0.0f ? std::sqrt(val) : 0.0f;
                break;
            }

            case ENodeType::MathRandom: {
                float minV = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Min", visitedNodes));
                float maxV = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Max", visitedNodes));
                if (minV > maxV) std::swap(minV, maxV);
                std::uniform_real_distribution<float> dist(minV, maxV);
                result = dist(ctx.Rng);
                break;
            }

            case ENodeType::MathModulo: {
                int a = VariantToInt(EvaluateInputPin(ctx, ir, node, "A", visitedNodes));
                int b = VariantToInt(EvaluateInputPin(ctx, ir, node, "B", visitedNodes));
                result = (b != 0) ? (a % b) : 0;
                break;
            }

            case ENodeType::MathDotProduct: {
                result = glm::dot(
                    VariantToVec3(EvaluateInputPin(ctx, ir, node, "A", visitedNodes)),
                    VariantToVec3(EvaluateInputPin(ctx, ir, node, "B", visitedNodes))
                );
                break;
            }

            case ENodeType::MathCrossProduct: {
                result = glm::cross(
                    VariantToVec3(EvaluateInputPin(ctx, ir, node, "A", visitedNodes)),
                    VariantToVec3(EvaluateInputPin(ctx, ir, node, "B", visitedNodes))
                );
                break;
            }

            case ENodeType::VectorLength: {
                BPVariant vVar = EvaluatePinAlias(ctx, ir, node, "V", "Vector", visitedNodes);
                if (!std::holds_alternative<glm::vec3>(vVar) && !std::holds_alternative<glm::vec2>(vVar) && !std::holds_alternative<std::string>(vVar)) {
                    vVar = EvaluateInputPin(ctx, ir, node, "A", visitedNodes);
                }
                result = glm::length(VariantToVec3(vVar));
                break;
            }

            case ENodeType::VectorDistance: {
                result = glm::distance(
                    VariantToVec3(EvaluateInputPin(ctx, ir, node, "A", visitedNodes)),
                    VariantToVec3(EvaluateInputPin(ctx, ir, node, "B", visitedNodes))
                );
                break;
            }

            case ENodeType::VectorNormalize: {
                BPVariant vVar = EvaluatePinAlias(ctx, ir, node, "V", "Vector", visitedNodes);
                if (!std::holds_alternative<glm::vec3>(vVar) && !std::holds_alternative<glm::vec2>(vVar) && !std::holds_alternative<std::string>(vVar)) {
                    vVar = EvaluateInputPin(ctx, ir, node, "A", visitedNodes);
                }
                glm::vec3 v = VariantToVec3(vVar);
                float len = glm::length(v);
                result = len > 0.0001f ? (v / len) : glm::vec3(0.0f);
                break;
            }

            case ENodeType::Vector3ToVector2: {
                glm::vec3 v = VariantToVec3(EvaluateInputPin(ctx, ir, node, "Vector", visitedNodes));
                result = glm::vec2(v.x, v.y);
                break;
            }

            case ENodeType::Vector2ToVector3: {
                glm::vec2 v2 = VariantToVec2(EvaluateInputPin(ctx, ir, node, "Vector", visitedNodes));
                float z = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Z", visitedNodes));
                result = glm::vec3(v2.x, v2.y, z);
                break;
            }

            case ENodeType::MathFInterpTo: {
                float current = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Current", visitedNodes));
                float target = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Target", visitedNodes));
                float dt = VariantToFloat(EvaluateInputPin(ctx, ir, node, "DeltaTime", visitedNodes));
                float speed = VariantToFloat(EvaluateInputPin(ctx, ir, node, "InterpSpeed", visitedNodes));
                if (speed <= 0.0f) result = target;
                else {
                    float dist = target - current;
                    result = (std::abs(dist) < 1e-6f) ? target : (current + dist * glm::clamp(dt * speed, 0.0f, 1.0f));
                }
                break;
            }

            case ENodeType::MathFInterpConstantTo: {
                float current = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Current", visitedNodes));
                float target = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Target", visitedNodes));
                float dt = VariantToFloat(EvaluateInputPin(ctx, ir, node, "DeltaTime", visitedNodes));
                float speed = VariantToFloat(EvaluateInputPin(ctx, ir, node, "InterpSpeed", visitedNodes));
                float dist = target - current;
                float step = speed * dt;
                result = (std::abs(dist) <= step) ? target : (current + (dist > 0.0f ? step : -step));
                break;
            }

            case ENodeType::MathVInterpTo: {
                glm::vec3 current = VariantToVec3(EvaluateInputPin(ctx, ir, node, "Current", visitedNodes));
                glm::vec3 target = VariantToVec3(EvaluateInputPin(ctx, ir, node, "Target", visitedNodes));
                float dt = VariantToFloat(EvaluateInputPin(ctx, ir, node, "DeltaTime", visitedNodes));
                float speed = VariantToFloat(EvaluateInputPin(ctx, ir, node, "InterpSpeed", visitedNodes));
                if (speed <= 0.0f) result = target;
                else {
                    glm::vec3 dist = target - current;
                    result = (glm::dot(dist, dist) < 1e-6f) ? target : (current + dist * glm::clamp(dt * speed, 0.0f, 1.0f));
                }
                break;
            }

            case ENodeType::MathVInterpConstantTo: {
                glm::vec3 current = VariantToVec3(EvaluateInputPin(ctx, ir, node, "Current", visitedNodes));
                glm::vec3 target = VariantToVec3(EvaluateInputPin(ctx, ir, node, "Target", visitedNodes));
                float dt = VariantToFloat(EvaluateInputPin(ctx, ir, node, "DeltaTime", visitedNodes));
                float speed = VariantToFloat(EvaluateInputPin(ctx, ir, node, "InterpSpeed", visitedNodes));
                glm::vec3 dist = target - current;
                float len = glm::length(dist);
                float step = speed * dt;
                result = (len <= step || len < 1e-6f) ? target : (current + (dist / len) * step);
                break;
            }

            case ENodeType::MathMapRangeClamped:
            case ENodeType::MathMapRangeUnclamped: {
                float val = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Value", visitedNodes));
                float inA = VariantToFloat(EvaluateInputPin(ctx, ir, node, "InRangeA", visitedNodes));
                float inB = VariantToFloat(EvaluateInputPin(ctx, ir, node, "InRangeB", visitedNodes));
                float outA = VariantToFloat(EvaluateInputPin(ctx, ir, node, "OutRangeA", visitedNodes));
                float outB = VariantToFloat(EvaluateInputPin(ctx, ir, node, "OutRangeB", visitedNodes));
                float inDiff = inB - inA;
                if (std::abs(inDiff) < 1e-7f) {
                    result = outA;
                } else {
                    float alpha = (val - inA) / inDiff;
                    if (node->NodeType == ENodeType::MathMapRangeClamped) alpha = glm::clamp(alpha, 0.0f, 1.0f);
                    result = outA + alpha * (outB - outA);
                }
                break;
            }

            case ENodeType::MathNormalizeAxis: {
                float angle = std::fmod(VariantToFloat(EvaluateInputPin(ctx, ir, node, "Angle", visitedNodes)), 360.0f);
                if (angle > 180.0f) angle -= 360.0f;
                else if (angle < -180.0f) angle += 360.0f;
                result = angle;
                break;
            }

            case ENodeType::MathClampAngle: {
                float angle = std::fmod(VariantToFloat(EvaluateInputPin(ctx, ir, node, "Angle", visitedNodes)), 360.0f);
                if (angle > 180.0f) angle -= 360.0f;
                else if (angle < -180.0f) angle += 360.0f;
                float minA = VariantToFloat(EvaluateInputPin(ctx, ir, node, "MinAngle", visitedNodes));
                float maxA = VariantToFloat(EvaluateInputPin(ctx, ir, node, "MaxAngle", visitedNodes));
                result = glm::clamp(angle, minA, maxA);
                break;
            }

            case ENodeType::MathGetForwardVector: {
                glm::quat q = EulerToQuat(glm::radians(VariantToVec3(EvaluateInputPin(ctx, ir, node, "Rotation", visitedNodes))));
                result = q * glm::vec3(0.0f, 0.0f, -1.0f);
                break;
            }

            case ENodeType::MathGetRightVector: {
                glm::quat q = EulerToQuat(glm::radians(VariantToVec3(EvaluateInputPin(ctx, ir, node, "Rotation", visitedNodes))));
                result = q * glm::vec3(1.0f, 0.0f, 0.0f);
                break;
            }

            case ENodeType::MathGetUpVector: {
                glm::quat q = EulerToQuat(glm::radians(VariantToVec3(EvaluateInputPin(ctx, ir, node, "Rotation", visitedNodes))));
                result = q * glm::vec3(0.0f, 1.0f, 0.0f);
                break;
            }

            case ENodeType::MathRotateAngleAxis: {
                glm::vec3 v = VariantToVec3(EvaluateInputPin(ctx, ir, node, "InVect", visitedNodes));
                float angle = VariantToFloat(EvaluateInputPin(ctx, ir, node, "AngleDeg", visitedNodes));
                glm::vec3 axis = VariantToVec3(EvaluateInputPin(ctx, ir, node, "Axis", visitedNodes));
                axis = (glm::dot(axis, axis) < 1e-6f) ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::normalize(axis);
                result = glm::angleAxis(glm::radians(angle), axis) * v;
                break;
            }

            case ENodeType::MathVectorReflect: {
                glm::vec3 v = VariantToVec3(EvaluateInputPin(ctx, ir, node, "InVect", visitedNodes));
                glm::vec3 n = VariantToVec3(EvaluateInputPin(ctx, ir, node, "Normal", visitedNodes));
                if (glm::dot(n, n) > 1e-6f) n = glm::normalize(n);
                result = glm::reflect(v, n);
                break;
            }

            case ENodeType::MathVectorProjectOnPlane: {
                glm::vec3 v = VariantToVec3(EvaluateInputPin(ctx, ir, node, "V", visitedNodes));
                glm::vec3 n = VariantToVec3(EvaluateInputPin(ctx, ir, node, "PlaneNormal", visitedNodes));
                if (glm::dot(n, n) > 1e-6f) n = glm::normalize(n);
                result = v - glm::dot(v, n) * n;
                break;
            }

            case ENodeType::MathAtan2: {
                float y = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Y", visitedNodes));
                float x = VariantToFloat(EvaluateInputPin(ctx, ir, node, "X", visitedNodes));
                result = glm::degrees(std::atan2(y, x));
                break;
            }

            case ENodeType::MathTan: {
                result = std::tan(VariantToFloat(EvaluatePinAlias(ctx, ir, node, "Value", "A", visitedNodes)));
                break;
            }

            case ENodeType::MathAsin: {
                result = std::asin(glm::clamp(VariantToFloat(EvaluatePinAlias(ctx, ir, node, "Value", "A", visitedNodes)), -1.0f, 1.0f));
                break;
            }

            case ENodeType::MathAcos: {
                result = std::acos(glm::clamp(VariantToFloat(EvaluatePinAlias(ctx, ir, node, "Value", "A", visitedNodes)), -1.0f, 1.0f));
                break;
            }

            case ENodeType::MathDegToRad: {
                result = glm::radians(VariantToFloat(EvaluatePinAlias(ctx, ir, node, "Degrees", "A", visitedNodes)));
                break;
            }

            case ENodeType::MathRadToDeg: {
                result = glm::degrees(VariantToFloat(EvaluatePinAlias(ctx, ir, node, "Radians", "A", visitedNodes)));
                break;
            }

            case ENodeType::MathRound: {
                result = std::round(VariantToFloat(EvaluatePinAlias(ctx, ir, node, "A", "Value", visitedNodes)));
                break;
            }

            case ENodeType::MathFloor: {
                result = std::floor(VariantToFloat(EvaluatePinAlias(ctx, ir, node, "A", "Value", visitedNodes)));
                break;
            }

            case ENodeType::MathCeil: {
                result = std::ceil(VariantToFloat(EvaluatePinAlias(ctx, ir, node, "A", "Value", visitedNodes)));
                break;
            }

            case ENodeType::MathSign: {
                float a = VariantToFloat(EvaluatePinAlias(ctx, ir, node, "A", "Value", visitedNodes));
                result = (a > 0.0f) ? 1.0f : ((a < 0.0f) ? -1.0f : 0.0f);
                break;
            }

            case ENodeType::MathHypot: {
                float x = VariantToFloat(EvaluateInputPin(ctx, ir, node, "X", visitedNodes));
                float y = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Y", visitedNodes));
                result = std::hypot(x, y);
                break;
            }

            case ENodeType::StringLength: {
                result = static_cast<int>(VariantToString(EvaluateInputPin(ctx, ir, node, "String", visitedNodes)).length());
                break;
            }

            case ENodeType::StringContains: {
                std::string inStr = VariantToString(EvaluateInputPin(ctx, ir, node, "SearchIn", visitedNodes));
                std::string sub = VariantToString(EvaluateInputPin(ctx, ir, node, "Substring", visitedNodes));
                result = (inStr.find(sub) != std::string::npos);
                break;
            }

            case ENodeType::StringToString: {
                result = VariantToString(EvaluateInputPin(ctx, ir, node, "Value", visitedNodes));
                break;
            }

            case ENodeType::StringFormat: {
                std::string fmt = VariantToString(EvaluateInputPin(ctx, ir, node, "Format", visitedNodes));
                std::string arg0 = VariantToString(EvaluateInputPin(ctx, ir, node, "Arg0", visitedNodes));
                std::string arg1 = VariantToString(EvaluateInputPin(ctx, ir, node, "Arg1", visitedNodes));
                std::string res;
                for (size_t i = 0; i < fmt.length(); ) {
                    if (i + 2 < fmt.length() && fmt[i] == '{' && fmt[i + 1] == '0' && fmt[i + 2] == '}') { res += arg0; i += 3; }
                    else if (i + 2 < fmt.length() && fmt[i] == '{' && fmt[i + 1] == '1' && fmt[i + 2] == '}') { res += arg1; i += 3; }
                    else { res += fmt[i++]; }
                }
                result = res;
                break;
            }

            case ENodeType::StringSubstring: {
                std::string str = VariantToString(EvaluateInputPin(ctx, ir, node, "String", visitedNodes));
                int start = VariantToInt(EvaluateInputPin(ctx, ir, node, "Start", visitedNodes));
                int length = VariantToInt(EvaluateInputPin(ctx, ir, node, "Length", visitedNodes));
                start = std::clamp(start, 0, static_cast<int>(str.length()));
                if (length < 0 || start + length > static_cast<int>(str.length())) result = str.substr(start);
                else result = str.substr(start, length);
                break;
            }

            case ENodeType::StringSplit: {
                std::string s = VariantToString(EvaluateInputPin(ctx, ir, node, "SourceString", visitedNodes));
                std::string delim = VariantToString(EvaluateInputPin(ctx, ir, node, "Delimiter", visitedNodes));
                if (delim.empty()) delim = ",";
                size_t pos = s.find(delim);
                const auto* outPin = ir.GetOutputPin(node, evalOutputPinIdx);
                std::string pinName = outPin ? outPin->Name : "";
                if (pinName == "RightS") result = (pos != std::string::npos) ? s.substr(pos + delim.length()) : std::string("");
                else if (pinName == "Result") result = (pos != std::string::npos);
                else result = (pos != std::string::npos) ? s.substr(0, pos) : s;
                break;
            }

            case ENodeType::StringReplace: {
                std::string s = VariantToString(EvaluateInputPin(ctx, ir, node, "SourceString", visitedNodes));
                std::string from = VariantToString(EvaluateInputPin(ctx, ir, node, "From", visitedNodes));
                std::string to = VariantToString(EvaluateInputPin(ctx, ir, node, "To", visitedNodes));
                if (!from.empty()) {
                    size_t p = 0;
                    while ((p = s.find(from, p)) != std::string::npos) {
                        s.replace(p, from.length(), to);
                        p += to.length();
                    }
                }
                result = s;
                break;
            }

            case ENodeType::StringTrim: {
                std::string s = VariantToString(EvaluateInputPin(ctx, ir, node, "SourceString", visitedNodes));
                size_t start = s.find_first_not_of(" \t\r\n");
                if (start == std::string::npos) result = std::string("");
                else result = s.substr(start, s.find_last_not_of(" \t\r\n") - start + 1);
                break;
            }

            case ENodeType::StringToUpper: {
                std::string s = VariantToString(EvaluateInputPin(ctx, ir, node, "SourceString", visitedNodes));
                for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
                result = s;
                break;
            }

            case ENodeType::StringToLower: {
                std::string s = VariantToString(EvaluateInputPin(ctx, ir, node, "SourceString", visitedNodes));
                for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                result = s;
                break;
            }

            case ENodeType::StringStartsWith: {
                std::string s = VariantToString(EvaluateInputPin(ctx, ir, node, "SourceString", visitedNodes));
                std::string p = VariantToString(EvaluateInputPin(ctx, ir, node, "Prefix", visitedNodes));
                result = (s.rfind(p, 0) == 0);
                break;
            }

            case ENodeType::StringEndsWith: {
                std::string s = VariantToString(EvaluateInputPin(ctx, ir, node, "SourceString", visitedNodes));
                std::string suff = VariantToString(EvaluateInputPin(ctx, ir, node, "Suffix", visitedNodes));
                result = (suff.length() <= s.length() && s.compare(s.length() - suff.length(), suff.length(), suff) == 0);
                break;
            }

            case ENodeType::ArrayGet: {
                BPVariant arrVar = EvaluateInputPin(ctx, ir, node, "Array", visitedNodes);
                int idx = VariantToInt(EvaluateInputPin(ctx, ir, node, "Index", visitedNodes));
                if (auto* arrPtr = std::get_if<std::shared_ptr<BPArray>>(&arrVar); arrPtr && *arrPtr) {
                    if (idx >= 0 && idx < static_cast<int>((*arrPtr)->elements.size())) {
                        result = (*arrPtr)->elements[idx];
                    }
                }
                break;
            }

            case ENodeType::ArrayLength: {
                BPVariant arrVar = EvaluateInputPin(ctx, ir, node, "Array", visitedNodes);
                if (auto* arrPtr = std::get_if<std::shared_ptr<BPArray>>(&arrVar); arrPtr && *arrPtr) {
                    result = static_cast<int>((*arrPtr)->elements.size());
                } else {
                    result = 0;
                }
                break;
            }

            case ENodeType::ArrayContains: {
                BPVariant arrVar = EvaluateInputPin(ctx, ir, node, "Array", visitedNodes);
                BPVariant item = EvaluateInputPin(ctx, ir, node, "Item", visitedNodes);
                bool found = false;
                if (auto* arrPtr = std::get_if<std::shared_ptr<BPArray>>(&arrVar); arrPtr && *arrPtr) {
                    for (const auto& el : (*arrPtr)->elements) {
                        if (BPVariantEquals(el, item)) { found = true; break; }
                    }
                }
                result = found;
                break;
            }

            case ENodeType::ArrayFind: {
                BPVariant arrVar = EvaluateInputPin(ctx, ir, node, "Array", visitedNodes);
                BPVariant item = EvaluateInputPin(ctx, ir, node, "Item", visitedNodes);
                int foundIdx = -1;
                if (auto* arrPtr = std::get_if<std::shared_ptr<BPArray>>(&arrVar); arrPtr && *arrPtr) {
                    for (size_t i = 0; i < (*arrPtr)->elements.size(); ++i) {
                        if (BPVariantEquals((*arrPtr)->elements[i], item)) { foundIdx = static_cast<int>(i); break; }
                    }
                }
                result = foundIdx;
                break;
            }

            case ENodeType::ArrayReverse: {
                BPVariant arrVar = EvaluateInputPin(ctx, ir, node, "Array", visitedNodes);
                auto res = std::make_shared<BPArray>();
                if (auto* arrPtr = std::get_if<std::shared_ptr<BPArray>>(&arrVar); arrPtr && *arrPtr) {
                    res->elements = (*arrPtr)->elements;
                    std::reverse(res->elements.begin(), res->elements.end());
                }
                result = res;
                break;
            }

            case ENodeType::ArrayShuffle: {
                BPVariant arrVar = EvaluateInputPin(ctx, ir, node, "Array", visitedNodes);
                auto res = std::make_shared<BPArray>();
                if (auto* arrPtr = std::get_if<std::shared_ptr<BPArray>>(&arrVar); arrPtr && *arrPtr) {
                    res->elements = (*arrPtr)->elements;
                    std::shuffle(res->elements.begin(), res->elements.end(), ctx.Rng);
                }
                result = res;
                break;
            }

            case ENodeType::IsValidPure: {
                BPVariant val = EvaluateInputPin(ctx, ir, node, "Input", visitedNodes);
                bool valid = false;
                if (auto* ent = std::get_if<Entity>(&val)) valid = ent->IsValid();
                else if (auto* ptr = std::get_if<std::shared_ptr<void>>(&val)) valid = (*ptr != nullptr);
                else if (auto* arr = std::get_if<std::shared_ptr<BPArray>>(&val)) valid = (*arr != nullptr);
                result = valid;
                break;
            }

            case ENodeType::Select: {
                bool idx = VariantToBool(EvaluateInputPin(ctx, ir, node, "Index", visitedNodes));
                result = idx ? EvaluateInputPin(ctx, ir, node, "B", visitedNodes)
                             : EvaluateInputPin(ctx, ir, node, "A", visitedNodes);
                break;
            }

            case ENodeType::GasHasTag: {
                Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node, &visitedNodes);
                std::string tag = VariantToString(EvaluateInputPin(ctx, ir, node, "Tag", visitedNodes));
                result = (targetEnt && targetEnt.IsValid() && targetEnt.HasComponent<GameplayTagComponent>())
                    ? targetEnt.GetComponent<GameplayTagComponent>().HasTag(tag)
                    : false;
                break;
            }

            case ENodeType::MakeGameplayTag: {
                std::string tagStr = VariantToString(EvaluateInputPin(ctx, ir, node, "TagName", visitedNodes));
                if (tagStr.empty() || tagStr == "None") result = std::string("");
                else result = GameplayTagsManager::Get().RequestGameplayTag(tagStr).ToString();
                break;
            }

            case ENodeType::TagMatches: {
                std::string tagStr = VariantToString(EvaluateInputPin(ctx, ir, node, "Tag", visitedNodes));
                std::string otherStr = VariantToString(EvaluateInputPin(ctx, ir, node, "Other", visitedNodes));
                bool exact = VariantToBool(EvaluateInputPin(ctx, ir, node, "Exact", visitedNodes));
                GameplayTag tag = GameplayTagsManager::Get().RequestGameplayTag(tagStr);
                GameplayTag other = GameplayTagsManager::Get().RequestGameplayTag(otherStr);
                result = (tag.IsValid() && other.IsValid()) ? (exact ? tag.MatchesTagExact(other) : tag.MatchesTag(other)) : false;
                break;
            }

            case ENodeType::TagHasTag: {
                Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node, &visitedNodes);
                std::string tagStr = VariantToString(EvaluateInputPin(ctx, ir, node, "Tag", visitedNodes));
                bool exact = VariantToBool(EvaluateInputPin(ctx, ir, node, "Exact", visitedNodes));
                if (targetEnt && targetEnt.IsValid() && targetEnt.HasComponent<GameplayTagComponent>()) {
                    auto& comp = targetEnt.GetComponent<GameplayTagComponent>();
                    GameplayTag tag = GameplayTagsManager::Get().RequestGameplayTag(tagStr);
                    result = exact ? comp.HasTagExact(tag) : comp.HasTag(tag);
                } else {
                    result = false;
                }
                break;
            }

            case ENodeType::TagHasAny:
            case ENodeType::TagHasAll: {
                Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node, &visitedNodes);
                std::string tagsStr = VariantToString(EvaluateInputPin(ctx, ir, node, "Tags", visitedNodes));
                bool match = false;
                if (targetEnt && targetEnt.IsValid() && targetEnt.HasComponent<GameplayTagComponent>()) {
                    auto& comp = targetEnt.GetComponent<GameplayTagComponent>();
                    GameplayTagContainer queryContainer;
                    std::stringstream ss(tagsStr);
                    std::string item;
                    while (std::getline(ss, item, ',')) {
                        size_t first = item.find_first_not_of(" \t\r\n");
                        size_t last = item.find_last_not_of(" \t\r\n");
                        if (first != std::string::npos && last != std::string::npos) {
                            item = item.substr(first, last - first + 1);
                            if (!item.empty()) queryContainer.AddTag(GameplayTagsManager::Get().RequestGameplayTag(item));
                        }
                    }
                    match = (node->NodeType == ENodeType::TagHasAny) ? comp.HasAny(queryContainer) : comp.HasAll(queryContainer);
                }
                result = match;
                break;
            }

            case ENodeType::CreateEvent: {
                Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node, &visitedNodes);
                std::string eventName = VariantToString(EvaluateInputPin(ctx, ir, node, "EventName", visitedNodes));
                if (eventName.empty()) eventName = node->CustomIdentifier;
                result = BPDelegate(targetEnt.IsValid() ? targetEnt : ctx.OwnerEntity, eventName, ctx.FiberId);
                break;
            }

            case ENodeType::FunctionCall: {
                std::string funcName = !node->CustomIdentifier.empty() ? node->CustomIdentifier : node->Title;
                uint32_t entryIdx = ir.FindEventEntry("function_" + funcName);
                if (entryIdx != kInvalidIRIndex && ctx.CallStack.size() < kMaxCallStackDepth) {
                    std::vector<std::pair<std::string, BPVariant>> args;
                    for (uint16_t i = 0; i < node->InputPinCount; ++i) {
                        const auto* inPin = ir.GetInputPin(node, i);
                        if (IsDataPin(inPin)) {
                            args.emplace_back(inPin->Name, EvaluateInputPin(ctx, ir, node, i, visitedNodes));
                        }
                    }

                    uint32_t savedCurrent = ctx.CurrentNodeIdx;
                    uint16_t savedEntry = ctx.EntryPinIdx;
                    EFiberStatus savedStatus = ctx.Status;
                    bool savedExec = ctx.IsExecuting;
                    uint32_t savedActive = ctx.ActiveNodeIdx;
                    std::vector<IRCallFrame> savedCallStack = std::move(ctx.CallStack);
                    std::vector<BPVariant> savedLocals = std::move(ctx.LocalVarSlots);
                    ctx.CallStack.clear();

                    IRCallFrame frame;
                    frame.CallerNodeIdx = node->NodeIdx;
                    frame.ReturnNodeIdx = kInvalidIRIndex;
                    frame.ReturnPinIdx = kInvalidIRPinIndex;
                    frame.EntryNodeIdx = entryIdx;
                    frame.FunctionName = funcName;
                    frame.SavedOutputPinValues = ctx.OutputPinValues;
                    ctx.CallStack.push_back(std::move(frame));

                    auto fnIt = ir.Functions.find(funcName);
                    ctx.LocalVarSlots = (fnIt != ir.Functions.end()) ? fnIt->second.DefaultLocalValues : std::vector<BPVariant>{};

                    if (const auto* entryNode = ir.GetNode(entryIdx)) {
                        std::vector<uint16_t> entryDataPins;
                        for (uint16_t j = 0; j < entryNode->OutputPinCount; ++j) {
                            const auto* ep = ir.GetOutputPin(entryNode, j);
                            if (IsDataPin(ep)) entryDataPins.push_back(j);
                        }
                        for (size_t aIdx = 0; aIdx < args.size(); ++aIdx) {
                            SetOutputPinValue(ctx, ir, entryNode, args[aIdx].first, args[aIdx].second);
                            if (aIdx < entryDataPins.size()) {
                                if (const auto* posPin = ir.GetOutputPin(entryNode, entryDataPins[aIdx])) {
                                    if (posPin->Name != args[aIdx].first) {
                                        SetOutputPinValue(ctx, ir, entryNode, posPin->Name, args[aIdx].second);
                                    }
                                }
                            }
                        }
                    }

                    ExecuteFiber(ctx, ir, entryIdx, 0);

                    ctx.CallStack = std::move(savedCallStack);
                    ctx.LocalVarSlots = std::move(savedLocals);
                    ctx.CurrentNodeIdx = savedCurrent;
                    ctx.EntryPinIdx = savedEntry;
                    ctx.Status = savedStatus;
                    ctx.IsExecuting = savedExec;
                    ctx.ActiveNodeIdx = savedActive;

                    if (globalOutIdx < ctx.OutputPinValues.size()) {
                        result = ctx.OutputPinValues[globalOutIdx];
                    }
                }
                break;
            }

            case ENodeType::AudioGetBusVolume: {
                std::string busName = VariantToString(EvaluateInputPin(ctx, ir, node, "Bus", visitedNodes));
                result = AudioMixer::Get().GetBusVolume(AudioMixer::ParseAudioBus(busName.empty() ? "SFX" : busName));
                break;
            }

            case ENodeType::AudioIsBusMuted: {
                std::string busName = VariantToString(EvaluateInputPin(ctx, ir, node, "Bus", visitedNodes));
                result = AudioMixer::Get().IsBusMuted(AudioMixer::ParseAudioBus(busName.empty() ? "SFX" : busName));
                break;
            }

            case ENodeType::UiIsVisible: {
                Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : ctx.OwnerEntity.GetScene();
                entt::entity uiTarget = ResolveUITargetHandle(ctx, ir, node, scene, &visitedNodes);
                std::string widgetName = VariantToString(EvaluateInputPin(ctx, ir, node, "WidgetName", visitedNodes));
                result = UIEngine::IsWidgetVisible(scene, widgetName, uiTarget);
                break;
            }

            case ENodeType::UiGetValue: {
                Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : ctx.OwnerEntity.GetScene();
                entt::entity uiTarget = ResolveUITargetHandle(ctx, ir, node, scene, &visitedNodes);
                std::string widgetName = VariantToString(EvaluateInputPin(ctx, ir, node, "WidgetName", visitedNodes));
                result = UIEngine::GetWidgetValue(scene, widgetName, uiTarget);
                break;
            }

            case ENodeType::UiGetFocused: {
                Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : ctx.OwnerEntity.GetScene();
                result = scene ? UIEngine::GetFocusedWidgetName(scene) : std::string("");
                break;
            }

            case ENodeType::MaterialGetScalar: {
                Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node, &visitedNodes);
                Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : (targetEnt ? targetEnt.GetScene() : nullptr);
                std::string paramName = VariantToString(EvaluateInputPin(ctx, ir, node, "ParamName", visitedNodes));
                float defVal = VariantToFloat(EvaluateInputPin(ctx, ir, node, "Default", visitedNodes));
                result = (targetEnt && targetEnt.IsValid())
                    ? GameplayHelpers::GetEntityMaterialScalar(scene, targetEnt.GetHandle(), paramName, defVal)
                    : defVal;
                break;
            }

            case ENodeType::CameraGetMain: {
                Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : ctx.OwnerEntity.GetScene();
                entt::entity cam = GameplayHelpers::FindMainCameraEntity(scene);
                result = (scene && cam != entt::null && scene->GetRegistry().valid(cam)) ? Entity(cam, scene) : Entity{};
                break;
            }

            case ENodeType::PhysicsGetLinearVelocity: {
                Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node, &visitedNodes);
                Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : (targetEnt ? targetEnt.GetScene() : nullptr);
                glm::vec3 vel(0.0f);
                if (targetEnt && targetEnt.IsValid() && scene && scene->GetPhysicsWorld()) {
                    uint32_t id = static_cast<uint32_t>(targetEnt.GetHandle());
                    if (targetEnt.HasComponent<CharacterControllerComponent>()) {
                        vel = scene->GetPhysicsWorld()->GetCharacterLinearVelocity(id);
                    } else {
                        vel = scene->GetPhysicsWorld()->GetLinearVelocity(id);
                    }
                }
                result = vel;
                break;
            }

            case ENodeType::PhysicsIsGrounded: {
                Entity targetEnt = ResolveFiberTargetEntity(ctx, ir, node, &visitedNodes);
                Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : (targetEnt ? targetEnt.GetScene() : nullptr);
                result = (targetEnt && targetEnt.IsValid())
                    ? GameplayHelpers::IsEntityGrounded(scene, targetEnt.GetHandle())
                    : false;
                break;
            }

            case ENodeType::SceneIsPaused: {
                Scene* scene = ctx.ActiveScene ? ctx.ActiveScene : ctx.OwnerEntity.GetScene();
                result = scene && scene->IsPaused();
                break;
            }

            case ENodeType::InputGamepadButtonPressed: {
                int gamepadId = VariantToInt(EvaluateInputPin(ctx, ir, node, "GamepadId", visitedNodes));
                int button = VariantToInt(EvaluateInputPin(ctx, ir, node, "Button", visitedNodes));
                result = Input::IsGamepadButtonPressed(gamepadId, button);
                break;
            }

            case ENodeType::InputGamepadAxis: {
                int gamepadId = VariantToInt(EvaluateInputPin(ctx, ir, node, "GamepadId", visitedNodes));
                int axis = VariantToInt(EvaluateInputPin(ctx, ir, node, "Axis", visitedNodes));
                result = Input::GetGamepadAxis(gamepadId, axis);
                break;
            }

            case ENodeType::InputIsCursorLocked: {
                result = Input::IsCursorLocked();
                break;
            }

            default:
                break;
        }

        if (globalOutIdx >= ctx.OutputPinValues.size() || globalOutIdx >= ctx.OutputPinEpoch.size()) {
            ctx.OutputPinValues.resize(ir.OutputPins.size(), 0.0f);
            ctx.OutputPinEpoch.resize(ir.OutputPins.size(), 0);
        }
        if (globalOutIdx < ctx.OutputPinValues.size()) {
            ctx.OutputPinValues[globalOutIdx] = result;
            ctx.OutputPinEpoch[globalOutIdx] = ctx.CurrentEvalEpoch;
        }
        if (node->NodeIdx < ctx.PureCache.size()) {
            ctx.PureCache[node->NodeIdx] = result;
        }

        return result;
    }

    void BlueprintFiberVM::SetVariable(ExecutionContext& ctx, const CompiledBlueprintIR& ir, const std::string& name, const BPVariant& value) {
        uint16_t slot = ir.FindVariableSlot(name);
        if (slot != kInvalidIRVarSlot && slot < ctx.InstanceVarSlots.size()) {
            ctx.InstanceVarSlots[slot] = value;
        }
    }

    BPVariant BlueprintFiberVM::GetVariable(const ExecutionContext& ctx, const CompiledBlueprintIR& ir, const std::string& name, const BPVariant& defaultVal) {
        uint16_t slot = ir.FindVariableSlot(name);
        if (slot != kInvalidIRVarSlot && slot < ctx.InstanceVarSlots.size()) {
            return ctx.InstanceVarSlots[slot];
        }
        return defaultVal;
    }

    void BlueprintFiberVM::ResetFlowStates(ExecutionContext& ctx) {
        ctx.DoOnceStates.clear();
        ctx.GateStates.clear();
        ctx.FlipFlopStates.clear();
        ctx.DoNStates.clear();
        ctx.MultiGateStates.clear();
        ctx.Timelines.clear();
        ctx.ActiveTimers.clear();
        ctx.PendingDelays.clear();
        ctx.RemainingDelay = 0.0f;
        ctx.LatentTaskType = ExecutionContext::ELatentTaskType::None;
        ctx.LatentConditionMet = false;
        ctx.CallStack.clear();
        ctx.LoopStack.clear();
        ctx.SequenceStack.clear();
        ctx.ECSQueryStack.clear();
        ctx.IsPaused = false;
        ctx.StepMode = false;
        ctx.StopRequested = false;
        ctx.SkipPauseOnEntry = false;
        ctx.ActiveNodeIdx = kInvalidIRIndex;
        ctx.PausedNodeIdx = kInvalidIRIndex;
        ctx.Status = EFiberStatus::Ready;
    }

    void BlueprintFiberVM::Resume(ExecutionContext& ctx, const CompiledBlueprintIR& ir) {
        if (!ctx.IsPaused) return;
        ctx.IsPaused = false;
        ctx.StepMode = false;
        ctx.PausedNodeIdx = kInvalidIRIndex;
        ctx.SkipPauseOnEntry = true;
        uint32_t resumeIdx = ctx.CurrentNodeIdx;
        if (resumeIdx != kInvalidIRIndex && ir.GetNode(resumeIdx)) {
            ExecuteFiber(ctx, ir, resumeIdx, ctx.EntryPinIdx);
        }
    }

    void BlueprintFiberVM::StepNext(ExecutionContext& ctx, const CompiledBlueprintIR& ir) {
        ctx.StepMode = true;
        if (ctx.IsPaused) {
            ctx.IsPaused = false;
            ctx.PausedNodeIdx = kInvalidIRIndex;
            ctx.SkipPauseOnEntry = true;
            if (ctx.CurrentNodeIdx != kInvalidIRIndex) {
                ExecuteFiber(ctx, ir, ctx.CurrentNodeIdx, ctx.EntryPinIdx);
            }
        }
    }

    void BlueprintFiberVM::Stop(ExecutionContext& ctx) {
        ctx.StopRequested = true;
        ctx.IsPaused = false;
        ctx.IsExecuting = false;
        ctx.ActiveNodeIdx = kInvalidIRIndex;
        ctx.PausedNodeIdx = kInvalidIRIndex;
        ctx.Status = EFiberStatus::Completed;
    }

    void BlueprintFiberVM::RegisterContext(Entity entity, ExecutionContext* ctx, const CompiledBlueprintIR* ir) {
        if (!ctx) return;
        std::lock_guard lock(s_EntityToFiberMutex);
        if (ctx->FiberId != 0) {
            s_IdToFiber[ctx->FiberId] = { ctx, ir };
        }
        if (entity.GetHandle() != entt::null) {
            s_EntityToFiber[entity] = { ctx, ir };
        }
    }

    void BlueprintFiberVM::RegisterFiberContext(ExecutionContext* ctx, const CompiledBlueprintIR* ir) {
        if (!ctx || ctx->FiberId == 0) return;
        std::lock_guard lock(s_EntityToFiberMutex);
        s_IdToFiber[ctx->FiberId] = { ctx, ir };
    }

    void BlueprintFiberVM::UnregisterFiberContext(uint64_t fiberId) {
        if (fiberId == 0) return;
        std::lock_guard lock(s_EntityToFiberMutex);
        s_IdToFiber.erase(fiberId);
    }

    void BlueprintFiberVM::UnregisterContext(Entity entity) {
        if (entity.GetHandle() == entt::null) return;
        std::lock_guard lock(s_EntityToFiberMutex);
        auto it = s_EntityToFiber.find(entity);
        if (it != s_EntityToFiber.end()) {
            if (it->second.Context && it->second.Context->FiberId != 0) {
                s_IdToFiber.erase(it->second.Context->FiberId);
            }
            s_EntityToFiber.erase(it);
        }
    }

    bool BlueprintFiberVM::GetContextForEntity(Entity entity, ExecutionContext*& outCtx, const CompiledBlueprintIR*& outIr) {
        outCtx = nullptr;
        outIr = nullptr;
        if (entity.GetHandle() == entt::null) return false;
        std::lock_guard lock(s_EntityToFiberMutex);
        auto it = s_EntityToFiber.find(entity);
        if (it != s_EntityToFiber.end() && it->second.Context && it->second.IR) {
            outCtx = it->second.Context;
            outIr = it->second.IR;
            return true;
        }
        return false;
    }

    bool BlueprintFiberVM::GetContextForFiberId(uint64_t fiberId, ExecutionContext*& outCtx, const CompiledBlueprintIR*& outIr) {
        outCtx = nullptr;
        outIr = nullptr;
        if (fiberId == 0) return false;
        std::lock_guard lock(s_EntityToFiberMutex);
        auto it = s_IdToFiber.find(fiberId);
        if (it != s_IdToFiber.end() && it->second.Context && it->second.IR) {
            outCtx = it->second.Context;
            outIr = it->second.IR;
            return true;
        }
        return false;
    }

    void BlueprintFiberVM::BindEvent(ExecutionContext& ctx, const std::string& dispatcherName, const BPDelegate& delegate) {
        ctx.LocalDispatchers[dispatcherName].Bind(delegate);
        BindSharedEvent(dispatcherName, delegate);
    }

    void BlueprintFiberVM::UnbindEvent(ExecutionContext& ctx, const std::string& dispatcherName, const BPDelegate& delegate) {
        ctx.LocalDispatchers[dispatcherName].Unbind(delegate);
        UnbindSharedEvent(dispatcherName, delegate);
    }

    void BlueprintFiberVM::BindSharedEvent(const std::string& dispatcherName, const BPDelegate& delegate) {
        std::lock_guard lock(s_FiberSharedDispatchersMutex);
        s_FiberSharedDispatchers[dispatcherName].Bind(delegate);
    }

    void BlueprintFiberVM::UnbindSharedEvent(const std::string& dispatcherName, const BPDelegate& delegate) {
        std::lock_guard lock(s_FiberSharedDispatchersMutex);
        s_FiberSharedDispatchers[dispatcherName].Unbind(delegate);
    }

    void BlueprintFiberVM::ClearSharedDispatchers() {
        std::lock_guard lock(s_FiberSharedDispatchersMutex);
        s_FiberSharedDispatchers.clear();
    }

    void BlueprintFiberVM::BroadcastEvent(ExecutionContext& ctx, const CompiledBlueprintIR& ir, const std::string& dispatcherName) {
        std::vector<BPDelegate> allBindings;
        auto addUnique = [&allBindings](const BPDelegate& d) {
            for (const auto& existing : allBindings) {
                if (existing == d) return;
            }
            allBindings.push_back(d);
        };

        auto localIt = ctx.LocalDispatchers.find(dispatcherName);
        if (localIt != ctx.LocalDispatchers.end()) {
            for (const auto& d : localIt->second.GetBindings()) {
                addUnique(d);
            }
        }

        {
            std::lock_guard lock(s_FiberSharedDispatchersMutex);
            auto sharedIt = s_FiberSharedDispatchers.find(dispatcherName);
            if (sharedIt != s_FiberSharedDispatchers.end()) {
                for (const auto& d : sharedIt->second.GetBindings()) {
                    addUnique(d);
                }
            }
        }

        for (const auto& delegate : allBindings) {
            if (delegate.EventName.empty()) continue;
            ExecutionContext* targetCtx = &ctx;
            const CompiledBlueprintIR* targetIr = &ir;
            if (delegate.SourceFiberId != 0) {
                if (delegate.SourceFiberId != ctx.FiberId) {
                    ExecutionContext* regCtx = nullptr;
                    const CompiledBlueprintIR* regIr = nullptr;
                    if (GetContextForFiberId(delegate.SourceFiberId, regCtx, regIr) && regCtx && regIr) {
                        targetCtx = regCtx;
                        targetIr = regIr;
                    } else {
                        continue;
                    }
                }
            } else if (delegate.TargetEntity && delegate.TargetEntity != ctx.OwnerEntity) {
                ExecutionContext* regCtx = nullptr;
                const CompiledBlueprintIR* regIr = nullptr;
                if (GetContextForEntity(delegate.TargetEntity, regCtx, regIr) && regCtx && regIr) {
                    targetCtx = regCtx;
                    targetIr = regIr;
                } else {
                    continue;
                }
            }
            ExecuteEvent(*targetCtx, *targetIr, "customevent_" + delegate.EventName);
        }
    }

}
