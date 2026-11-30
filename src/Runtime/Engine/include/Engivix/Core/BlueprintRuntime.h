#pragma once
#include "Engivix/Core.h"
#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <functional>
#include <memory>

namespace Engivix {

    enum class ENodeType : uint32_t {
        Unknown = 0,
        PrintString, SetVar, SetLocalVar, Branch, ForLoop, WhileLoop,
        FunctionCall, FunctionReturn, ArrayAdd, ArrayRemove, ArraySet,
        ArrayClear, ArrayForEach, EntitySetLocation, EntitySetRotation,
        EntitySetScale, EntitySpawn, EntityDestroy, EntitySetComponent,
        EcsQuery, GasCommitAbility, GasApplyEffect, GasAddTag, GasRemoveTag,
        TimerDelay, TimerSet, TimerClear, CallCustomEvent, CustomEvent,
        FunctionEntry, BindEvent, UnbindEvent, CallEventDispatcher, Timeline,
        CharacterMove, CharacterJump, CharacterSprint, AddControllerYawInput, AddControllerPitchInput,
        AnimPlay, AnimCrossFade, AnimSetBlendSpace, AnimSetBlendSpace2D, AnimGetLocomotionState,
        MathAdd, MathSubtract, MathMultiply, MathDivide, GetVar, GetLocalVar,
        MathEqual, MathNotEqual, MathGreater, MathLess, MathGreaterEqual, MathLessEqual,
        LogicalAnd, LogicalOr, LogicalNot, MathSin, MathCos, MathAbs, MathClamp,
        MathLerp, MathMin, MathMax, MathPower, MathSqrt, MathRandom, MathNegate,
        MathModulo, StringAppend, StringLength, StringContains, StringToString,
        StringFormat, StringSubstring, ArrayGet, ArrayLength, ArrayContains,
        EntityGetLocation, EntityGetRotation, EntityGetComponent, InputKeyPressed,
        InputKeyJustPressed, InputMousePos, InputAxis, InputMouseDown, TimerDelta,
        CastToInt, CastToFloat, CastToString, CastToBool, Vector3ToVector2, Vector2ToVector3, GasHasTag, CharacterIsSupported,
        MakeVector, BreakVector,
        DoOnce, FlipFlop, Gate, DoN, RetriggerableDelay, IsValid,
        IsValidPure, Select,
        MakeGameplayTag, TagMatches, TagHasTag, TagHasAny, TagHasAll,
        Sequence, MultiGate,
        MathDotProduct, MathCrossProduct, VectorLength, VectorDistance, VectorNormalize,
        // UE5 Kismet Parity
        MathFInterpTo, MathFInterpConstantTo,
        MathVInterpTo, MathVInterpConstantTo,
        MathMapRangeClamped, MathMapRangeUnclamped,
        MathNormalizeAxis, MathClampAngle,
        MathGetForwardVector, MathGetRightVector, MathGetUpVector,
        MathRotateAngleAxis, MathVectorReflect, MathVectorProjectOnPlane,
        MathAtan2, MathTan, MathAsin, MathAcos, MathDegToRad, MathRadToDeg,
        MathRound, MathFloor, MathCeil, MathSign, MathHypot,
        StringSplit, StringReplace, StringTrim, StringToUpper, StringToLower,
        StringStartsWith, StringEndsWith,
        ArrayFind, ArrayReverse, ArrayShuffle,
        ForLoopWithBreak, WhileLoopWithBreak,
        CreateEvent,
        // GAS 2.0 Latent Ability Tasks & Cues
        GasWaitDelay, GasWaitInputRelease, GasWaitOverlap, GasPlayMontageAndWait, GasExecuteCue,
        // Audio & Mixer Buses
        AudioPlay2D, AudioPlayAt, AudioPlayMusic, AudioCrossfadeMusic, AudioStopMusic,
        AudioPause, AudioResume, AudioStop,
        AudioSetBusVolume, AudioGetBusVolume, AudioSetBusMuted, AudioIsBusMuted, AudioPauseBus, AudioResumeBus,
        // UI / IGUI & Focus Navigation
        UiSetVisible, UiIsVisible, UiSetText, UiSetValue, UiGetValue,
        UiSetFocus, UiNavigate, UiSubmit, UiGetFocused,
        // Materials & Timed Hit-Flash
        MaterialApply, MaterialSetColor, MaterialSetScalar, MaterialGetScalar,
        MaterialSetHitFlash, MaterialTriggerHitFlash,
        // VFX / Camera / Lights
        ParticleBurst, CameraGetMain, CameraSetFOV, CameraShake, CameraSetSpringArmAngles,
        LightSetColor, LightSetIntensity, LightSetRadius,
        // Physics Extended & Spatial Queries
        PhysicsAddForce, PhysicsAddTorque, PhysicsApplyImpulse,
        PhysicsSetLinearVelocity, PhysicsGetLinearVelocity, PhysicsTeleport, PhysicsIsGrounded,
        PhysicsRaycast, PhysicsOverlapSphere, PhysicsSetFriction, PhysicsSetRestitution,
        // Scene, Cursor & Gamepad Input
        SceneSetPaused, SceneIsPaused, SceneLoadLevel,
        InputGamepadButtonPressed, InputGamepadAxis, InputSetCursorLocked, InputIsCursorLocked
    };

    ENGIVIX_API ENodeType GetBlueprintNodeType(const std::string& type);
    ENGIVIX_API bool IsBlueprintPureNodeType(ENodeType type);

    namespace Pins {
        inline const std::string Exec = "Flow";
        inline const std::string Bool = "Bool";
        inline const std::string Int = "Int";
        inline const std::string Float = "Float";
        inline const std::string String = "String";
        inline const std::string Vector2 = "Vector2";
        inline const std::string Vector3 = "Vector3";
        inline const std::string Vector4 = "Vector4";
        inline const std::string Color = "Color";
        inline const std::string Object = "Object";
        inline const std::string Delegate = "Delegate";
        inline const std::string Array = "Array";
    }

    enum class RuntimePinDirection : uint8_t {
        Input = 0,
        Output
    };

    struct RuntimePin {
        std::string Id;
        std::string Name;
        std::string Type; // Added Pin Type
        std::string DefaultValue;
        RuntimePinDirection Direction = RuntimePinDirection::Input;
        bool IsSplit = false;
        bool IsSubPin = false;
        std::string ParentPinId;
        
        // Target Node ID -> Target Pin ID
        std::vector<std::pair<std::string, std::string>> Links;

        mutable std::shared_ptr<void> CachedDefaultVariant;
    };

    struct RuntimeNode {
        std::string Id;
        std::string NodeType; // e.g., "math_add", "print_string"
        std::string Title;
        std::string VariableId;
        bool IsPure = false;
        bool HasBreakpoint = false; // Even runtime might need this for debugging/pause

        std::vector<RuntimePin> InputPins;
        std::vector<RuntimePin> OutputPins;

        const RuntimePin* FindInputPin(const std::string& name) const {
            for (const auto& p : InputPins) {
                if (p.Name == name || p.Id == name) return &p;
            }
            return nullptr;
        }

        const RuntimePin* FindOutputPin(const std::string& name) const {
            for (const auto& p : OutputPins) {
                if (p.Name == name || p.Id == name) return &p;
            }
            return nullptr;
        }

        const RuntimePin* FindPinById(const std::string& pinId) const {
            for (const auto& p : InputPins) if (p.Id == pinId) return &p;
            for (const auto& p : OutputPins) if (p.Id == pinId) return &p;
            return nullptr;
        }
    };

    struct RuntimeGraph {
        std::unordered_map<std::string, RuntimeNode> Nodes;

        const RuntimeNode* GetNode(const std::string& id) const {
            auto it = Nodes.find(id);
            if (it != Nodes.end()) return &it->second;
            return nullptr;
        }

        // Follow an execution output pin to find the next linked node
        const RuntimeNode* FindNextExecNode(const RuntimeNode* from, const std::string& execPinName = Pins::Exec) const {
            if (!from) return nullptr;
            const auto* pin = from->FindOutputPin(execPinName);
            if (!pin || pin->Links.empty()) return nullptr;

            for (const auto& link : pin->Links) {
                const RuntimeNode* target = GetNode(link.first);
                if (target) return target;
            }
            return nullptr;
        }

        // Detect execution cycles starting from an entry node
        bool HasCycle(const RuntimeNode* entryNode) const {
            if (!entryNode) return false;
            enum State { White, Gray, Black };
            std::unordered_map<std::string, State> states;

            std::function<bool(const RuntimeNode*)> dfs = [&](const RuntimeNode* node) -> bool {
                if (!node) return false;
                auto& s = states[node->Id];
                if (s == Gray) return true;
                if (s == Black) return false;
                s = Gray;

                for (const auto& pin : node->OutputPins) {
                    if (pin.Type == Pins::Exec || pin.Name == Pins::Exec) {
                        for (const auto& link : pin.Links) {
                            const RuntimeNode* nextNode = GetNode(link.first);
                            if (nextNode && dfs(nextNode)) return true;
                        }
                    }
                }

                s = Black;
                return false;
            };

            return dfs(entryNode);
        }

        // Collect all reachable nodes from an entry node following execution flow
        std::vector<const RuntimeNode*> CollectReachableNodes(const RuntimeNode* entryNode) const {
            if (!entryNode) return {};
            std::vector<const RuntimeNode*> order;
            std::unordered_set<std::string> visited;

            std::function<void(const RuntimeNode*)> dfs = [&](const RuntimeNode* node) {
                if (!node) return;
                if (!visited.insert(node->Id).second) return;
                order.push_back(node);

                for (const auto& pin : node->OutputPins) {
                    if (pin.Type == Pins::Exec || pin.Name == Pins::Exec) {
                        for (const auto& link : pin.Links) {
                            const RuntimeNode* nextNode = GetNode(link.first);
                            if (nextNode) dfs(nextNode);
                        }
                    }
                }
            };

            dfs(entryNode);
            return order;
        }

        // Traverse execution flow calling visitor on each node
        void TraverseExecution(const RuntimeNode* root, std::function<bool(const RuntimeNode*)> visitor) const {
            auto nodes = CollectReachableNodes(root);
            for (const auto* n : nodes) {
                if (!visitor(n)) break;
            }
        }
    };

    class CompiledBlueprintIR;

    class ENGIVIX_API BlueprintGeneratedClass {
    public:
        std::shared_ptr<RuntimeGraph> MainGraph;
        std::shared_ptr<RuntimeGraph> ConstructionGraph;
        std::shared_ptr<CompiledBlueprintIR> CompiledIR;

        BlueprintGeneratedClass() {
            MainGraph = std::make_shared<RuntimeGraph>();
            ConstructionGraph = std::make_shared<RuntimeGraph>();
        }
    };

}
