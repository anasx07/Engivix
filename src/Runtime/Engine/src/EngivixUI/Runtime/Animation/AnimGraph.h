#pragma once
#include "Engivix/Core/Ref.h"
#include "Engivix/Core/RefCounted.h"

#include "EngivixUI/Editor/GraphNodes/Core/GraphNode.h"
#include "EngivixUI/Editor/GraphNodes/Core/Graph.h"
#include "Animation.h"
#include <string>
#include <vector>
#include <unordered_map>
#include <memory>
#include <glm/glm.hpp>
#include <nlohmann/json.hpp>

namespace Engivix::UI {

// ============================================================================
// 2D UI Animation Spring State Machine (Legacy)
// ============================================================================

/**
 * @brief AnimStateNode represents a discrete state in our visual AnimGraph state machine.
 * Stores target properties and spring-damper configurations.
 */
class AnimStateNode : public GraphNode {
public:
    AnimStateNode(const std::string& nodeId, const std::string& nodeTitle)
        : GraphNode(nodeId, nodeTitle) {
        nodeType = "AnimStateNode";
        color = {0.85f, 0.4f, 0.15f, 1.0f}; // Warm orange color for states
        
        // Add default input and output execution transition pins
        addInputPin("In", PinType::Execution);
        addOutputPin("Out", PinType::Execution);
    }

    // Physical Spring-Damper parameters
    float stiffness = 120.0f;
    float damping = 12.0f;
    
    // Target state properties
    float targetOpacity = 1.0f;
    glm::vec2 targetScale = {1.0f, 1.0f};
    glm::vec4 targetColor = {1.0f, 1.0f, 1.0f, 1.0f};
    glm::vec4 targetBorderColor = {0.0f, 0.0f, 0.0f, 0.0f};

    virtual nlohmann::json toJson() const override {
        nlohmann::json j = GraphNode::toJson();
        j["stiffness"] = stiffness;
        j["damping"] = damping;
        j["targetOpacity"] = targetOpacity;
        j["targetScale"] = {{"x", targetScale.x}, {"y", targetScale.y}};
        j["targetColor"] = {{"r", targetColor.r}, {"g", targetColor.g}, {"b", targetColor.b}, {"a", targetColor.a}};
        j["targetBorderColor"] = {{"r", targetBorderColor.r}, {"g", targetBorderColor.g}, {"b", targetBorderColor.b}, {"a", targetBorderColor.a}};
        return j;
    }

    virtual void fromJson(const nlohmann::json& j) override {
        GraphNode::fromJson(j);
        stiffness = j.value("stiffness", stiffness);
        damping = j.value("damping", damping);
        targetOpacity = j.value("targetOpacity", targetOpacity);
        if (j.contains("targetScale")) {
            targetScale.x = j["targetScale"].value("x", targetScale.x);
            targetScale.y = j["targetScale"].value("y", targetScale.y);
        }
        if (j.contains("targetColor")) {
            targetColor.r = j["targetColor"].value("r", targetColor.r);
            targetColor.g = j["targetColor"].value("g", targetColor.g);
            targetColor.b = j["targetColor"].value("b", targetColor.b);
            targetColor.a = j["targetColor"].value("a", targetColor.a);
        }
        if (j.contains("targetBorderColor")) {
            targetBorderColor.r = j["targetBorderColor"].value("r", targetBorderColor.r);
            targetBorderColor.g = j["targetBorderColor"].value("g", targetBorderColor.g);
            targetBorderColor.b = j["targetBorderColor"].value("b", targetBorderColor.b);
            targetBorderColor.a = j["targetBorderColor"].value("a", targetBorderColor.a);
        }
    }
};

/**
 * @brief Represents a transition connection between states in the runtime state machine
 */
struct AnimTransition {
    std::string sourceState;
    std::string targetState;
    std::string trigger; // Condition trigger name (e.g. "OnHoverEnter", "OnPress")
    float blendDuration = 0.25f; // Cross-fade duration in seconds
};

/**
 * @brief AnimStateMachine manages the active state evaluation and physical spring integration
 */
class AnimStateMachine {
public:
    AnimStateMachine() = default;
    ~AnimStateMachine() = default;

    // Load from an AnimGraph structure
    void LoadFromGraph(const Ref<Graph>& graph) {
        if (!graph) return;
        m_states.clear();
        m_transitions.clear();

        // 1. Process Nodes (States)
        for (const auto& node : graph->getNodes()) {
            if (auto stateNode = dynamic_pointer_cast<AnimStateNode>(node)) {
                m_states[stateNode->title] = stateNode;
                if (m_currentStateName.empty()) {
                    m_currentStateName = stateNode->title; // Set first state as default/initial state
                    SyncTargetsToState(stateNode);
                }
            }
        }

        // 2. Process Links (Transitions)
        for (const auto& link : graph->getLinks()) {
            if (link->startPin && link->endPin) {
                auto srcNode = link->startPin->node;
                auto destNode = link->endPin->node;
                if (srcNode && destNode) {
                    AnimTransition t;
                    t.sourceState = srcNode->title;
                    t.targetState = destNode->title;
                    t.trigger = link->id; 
                    m_transitions.push_back(t);
                }
            }
        }
    }

    // Set active state directly
    void SetState(const std::string& stateName) {
        auto it = m_states.find(stateName);
        if (it != m_states.end()) {
            m_currentStateName = stateName;
            SyncTargetsToState(it->second);
        }
    }

    // Fire a transition trigger
    void FireTrigger(const std::string& trigger) {
        for (const auto& transition : m_transitions) {
            if (transition.sourceState == m_currentStateName && transition.trigger == trigger) {
                SetState(transition.targetState);
                break;
            }
        }
    }

    // Physical spring update loop
    void Tick(float deltaTime) {
        auto it = m_states.find(m_currentStateName);
        if (it == m_states.end()) return;

        float stiffness = it->second->stiffness;
        float damping = it->second->damping;

        // Tick springs
        m_opacitySpring.springTick(stiffness, damping, deltaTime);
        m_scaleSpring.springTick(stiffness, damping, deltaTime);
        m_colorSpring.springTick(stiffness, damping, deltaTime);
        m_borderColorSpring.springTick(stiffness, damping, deltaTime);
    }

    // Accessors for smoothly animated state values
    float GetOpacity() const { return m_opacitySpring.current; }
    glm::vec2 GetScale() const { return m_scaleSpring.current(); }
    glm::vec4 GetColor() const { return m_colorSpring.current(); }
    glm::vec4 GetBorderColor() const { return m_borderColorSpring.current(); }

    const std::string& GetCurrentStateName() const { return m_currentStateName; }
    const std::unordered_map<std::string, Ref<AnimStateNode>>& GetStates() const { return m_states; }
    const std::vector<AnimTransition>& GetTransitions() const { return m_transitions; }

private:
    void SyncTargetsToState(const Ref<AnimStateNode>& state) {
        m_opacitySpring.setTarget(state->targetOpacity);
        m_scaleSpring.setTarget(state->targetScale);
        m_colorSpring.setTarget(state->targetColor);
        m_borderColorSpring.setTarget(state->targetBorderColor);
    }

    std::string m_currentStateName;
    std::unordered_map<std::string, Ref<AnimStateNode>> m_states;
    std::vector<AnimTransition> m_transitions;

    // Physical Animation Spring Solvers
    FAnimatedFloat m_opacitySpring{1.0f, 1.0f, 0.0f};
    FAnimatedVector2 m_scaleSpring{{1.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}};
    FAnimatedColor m_colorSpring;
    FAnimatedColor m_borderColorSpring;
};

// ============================================================================
// 3D Character Skeletal Animation Graph Nodes
// ============================================================================

/**
 * @brief Anim3DStateNode represents a discrete 3D animation clip state (e.g. Idle, Walk, Run, Jump, Aim)
 */
class Anim3DStateNode : public GraphNode {
public:
    Anim3DStateNode(const std::string& nodeId = "", const std::string& nodeTitle = "3D State")
        : GraphNode(nodeId, nodeTitle) {
        nodeType = "Anim3DStateNode";
        color = {0.18f, 0.52f, 0.92f, 1.0f}; // Vibrant Blue-cyan for 3D state nodes
        
        addInputPin("In Pose", PinType::Execution);
        addOutputPin("Out Pose", PinType::Execution);
    }

    std::string animationClipPath = "";
    bool isLooping = true;
    float playbackSpeed = 1.0f;

    virtual nlohmann::json toJson() const override {
        nlohmann::json j = GraphNode::toJson();
        j["animationClipPath"] = animationClipPath;
        j["isLooping"] = isLooping;
        j["playbackSpeed"] = playbackSpeed;
        return j;
    }

    virtual void fromJson(const nlohmann::json& j) override {
        GraphNode::fromJson(j);
        animationClipPath = j.value("animationClipPath", animationClipPath);
        isLooping = j.value("isLooping", isLooping);
        playbackSpeed = j.value("playbackSpeed", playbackSpeed);
    }
};

/**
 * @brief Anim3DBlendSpaceNode represents a 1D Locomotion BlendSpace (e.g., blending Walk to Run based on Speed)
 */
class Anim3DBlendSpaceNode : public GraphNode {
public:
    Anim3DBlendSpaceNode(const std::string& nodeId = "", const std::string& nodeTitle = "1D BlendSpace")
        : GraphNode(nodeId, nodeTitle) {
        nodeType = "Anim3DBlendSpaceNode";
        color = {0.20f, 0.75f, 0.45f, 1.0f}; // UE Emerald Green for BlendSpaces
        
        addInputPin("Param", PinType::Float);
        addOutputPin("Out Pose", PinType::Execution);
    }

    std::string parameterName = "Speed";
    float minValue = 0.0f;
    float maxValue = 500.0f;
    std::string clipAPath = ""; // e.g. Walk.fbx at minValue
    std::string clipBPath = ""; // e.g. Run.fbx at maxValue

    virtual nlohmann::json toJson() const override {
        nlohmann::json j = GraphNode::toJson();
        j["parameterName"] = parameterName;
        j["minValue"] = minValue;
        j["maxValue"] = maxValue;
        j["clipAPath"] = clipAPath;
        j["clipBPath"] = clipBPath;
        return j;
    }

    virtual void fromJson(const nlohmann::json& j) override {
        GraphNode::fromJson(j);
        parameterName = j.value("parameterName", parameterName);
        minValue = j.value("minValue", minValue);
        maxValue = j.value("maxValue", maxValue);
        clipAPath = j.value("clipAPath", clipAPath);
        clipBPath = j.value("clipBPath", clipBPath);
    }
};

/**
 * @brief Anim3DBlendSpace2DNode represents a 2D Locomotion BlendSpace (e.g., Directional Strafing & Speed)
 */
class Anim3DBlendSpace2DNode : public GraphNode {
public:
    Anim3DBlendSpace2DNode(const std::string& nodeId = "", const std::string& nodeTitle = "2D BlendSpace")
        : GraphNode(nodeId, nodeTitle) {
        nodeType = "Anim3DBlendSpace2DNode";
        color = {0.15f, 0.80f, 0.60f, 1.0f}; // Vibrant Teal for 2D BlendSpaces
        
        addInputPin("Direction", PinType::Float);
        addInputPin("Speed", PinType::Float);
        addOutputPin("Out Pose", PinType::Execution);
    }

    std::string xParamName = "Direction";
    float xMin = -180.0f;
    float xMax = 180.0f;
    std::string yParamName = "Speed";
    float yMin = 0.0f;
    float yMax = 10.0f;
    std::string blendSpacePath = "";

    virtual nlohmann::json toJson() const override {
        nlohmann::json j = GraphNode::toJson();
        j["xParamName"] = xParamName;
        j["xMin"] = xMin;
        j["xMax"] = xMax;
        j["yParamName"] = yParamName;
        j["yMin"] = yMin;
        j["yMax"] = yMax;
        j["blendSpacePath"] = blendSpacePath;
        return j;
    }

    virtual void fromJson(const nlohmann::json& j) override {
        GraphNode::fromJson(j);
        xParamName = j.value("xParamName", xParamName);
        xMin = j.value("xMin", xMin);
        xMax = j.value("xMax", xMax);
        yParamName = j.value("yParamName", yParamName);
        yMin = j.value("yMin", yMin);
        yMax = j.value("yMax", yMax);
        blendSpacePath = j.value("blendSpacePath", blendSpacePath);
    }
};

/**
 * @brief Anim3DAimOffsetNode adjusts upper body aiming (Spine bone pitch & yaw) for TPS games
 */
class Anim3DAimOffsetNode : public GraphNode {
public:
    Anim3DAimOffsetNode(const std::string& nodeId = "", const std::string& nodeTitle = "Aim Offset")
        : GraphNode(nodeId, nodeTitle) {
        nodeType = "Anim3DAimOffsetNode";
        color = {0.92f, 0.65f, 0.15f, 1.0f}; // Amber/Gold for Aim Offsets
        
        addInputPin("Base Pose", PinType::Execution);
        addInputPin("Pitch", PinType::Float);
        addInputPin("Yaw", PinType::Float);
        addOutputPin("Out Pose", PinType::Execution);
    }

    std::string pitchParam = "AimPitch";
    std::string yawParam = "AimYaw";
    std::string spineBoneName = "Spine";

    virtual nlohmann::json toJson() const override {
        nlohmann::json j = GraphNode::toJson();
        j["pitchParam"] = pitchParam;
        j["yawParam"] = yawParam;
        j["spineBoneName"] = spineBoneName;
        return j;
    }

    virtual void fromJson(const nlohmann::json& j) override {
        GraphNode::fromJson(j);
        pitchParam = j.value("pitchParam", pitchParam);
        yawParam = j.value("yawParam", yawParam);
        spineBoneName = j.value("spineBoneName", spineBoneName);
    }
};

/**
 * @brief Anim3DJumpStateMachineNode represents a complete Jump/Fall/Land lifecycle state machine.
 * Features:
 * - JumpStart: initial liftoff burst (plays once, transitions to InAir on apex or timer)
 * - InAir / Falling: falling loop animation (loops while airborne, blends with fall speed)
 * - LandRecovery: landing touchdown animation with impact absorption (plays on ground contact)
 * - Auto-blend back to Locomotion (Walk/Run/Idle) when recovery finishes or if moving fast.
 */
class Anim3DJumpStateMachineNode : public GraphNode {
public:
    Anim3DJumpStateMachineNode(const std::string& nodeId = "", const std::string& nodeTitle = "Jump State Machine")
        : GraphNode(nodeId, nodeTitle) {
        nodeType = "Anim3DJumpStateMachineNode";
        color = { 0.85f, 0.30f, 0.70f, 1.0f }; // Magenta / Violet for State Machines

        addInputPin("Locomotion Pose", PinType::Execution);
        addInputPin("IsGrounded", PinType::Boolean);
        addInputPin("VerticalVelocity", PinType::Float);
        addInputPin("HorizontalSpeed", PinType::Float);
        addOutputPin("Out Pose", PinType::Execution);
    }

    std::string jumpStartClipPath = "";
    std::string inAirClipPath = "";
    std::string landRecoveryClipPath = "";

    float jumpStartDuration = 0.25f;
    float landRecoveryDuration = 0.22f;
    float landCancelSpeedThreshold = 1.5f;
    float jumpVelocityThreshold = 0.5f;

    float jumpStartBlendTime = 0.08f;
    float inAirBlendTime = 0.15f;
    float landRecoveryBlendTime = 0.06f;
    float locomotionBlendTime = 0.18f;

    virtual nlohmann::json toJson() const override {
        nlohmann::json j = GraphNode::toJson();
        j["jumpStartClipPath"] = jumpStartClipPath;
        j["inAirClipPath"] = inAirClipPath;
        j["landRecoveryClipPath"] = landRecoveryClipPath;
        j["jumpStartDuration"] = jumpStartDuration;
        j["landRecoveryDuration"] = landRecoveryDuration;
        j["landCancelSpeedThreshold"] = landCancelSpeedThreshold;
        j["jumpVelocityThreshold"] = jumpVelocityThreshold;
        j["jumpStartBlendTime"] = jumpStartBlendTime;
        j["inAirBlendTime"] = inAirBlendTime;
        j["landRecoveryBlendTime"] = landRecoveryBlendTime;
        j["locomotionBlendTime"] = locomotionBlendTime;
        return j;
    }

    virtual void fromJson(const nlohmann::json& j) override {
        GraphNode::fromJson(j);
        jumpStartClipPath = j.value("jumpStartClipPath", jumpStartClipPath);
        inAirClipPath = j.value("inAirClipPath", inAirClipPath);
        landRecoveryClipPath = j.value("landRecoveryClipPath", landRecoveryClipPath);
        jumpStartDuration = j.value("jumpStartDuration", jumpStartDuration);
        landRecoveryDuration = j.value("landRecoveryDuration", landRecoveryDuration);
        landCancelSpeedThreshold = j.value("landCancelSpeedThreshold", landCancelSpeedThreshold);
        jumpVelocityThreshold = j.value("jumpVelocityThreshold", jumpVelocityThreshold);
        jumpStartBlendTime = j.value("jumpStartBlendTime", jumpStartBlendTime);
        inAirBlendTime = j.value("inAirBlendTime", inAirBlendTime);
        landRecoveryBlendTime = j.value("landRecoveryBlendTime", landRecoveryBlendTime);
        locomotionBlendTime = j.value("locomotionBlendTime", locomotionBlendTime);
    }
};

/**
 * @brief Anim3DOutputPoseNode represents the final root pose output of the AnimGraph
 */
class Anim3DOutputPoseNode : public GraphNode {
public:
    Anim3DOutputPoseNode(const std::string& nodeId = "", const std::string& nodeTitle = "Output Pose")
        : GraphNode(nodeId, nodeTitle) {
        nodeType = "Anim3DOutputPoseNode";
        color = {0.85f, 0.22f, 0.28f, 1.0f}; // Crimson for Output Pose Root
        
        addInputPin("Result Pose", PinType::Execution);
    }

    virtual nlohmann::json toJson() const override {
        return GraphNode::toJson();
    }

    virtual void fromJson(const nlohmann::json& j) override {
        GraphNode::fromJson(j);
    }
};

/**
 * @brief Result returned by Anim3DStateMachine::Evaluate for driving runtime skeletal animators
 */
struct Anim3DEvalResult {
    std::string StateName = "Idle";
    std::string ClipPath = "";
    bool IsLooping = true;
    float BlendDuration = 0.20f;
    bool StateChanged = false;
};

/**
 * @brief Anim3DStateMachine manages active 3D animation states, blendspaces, jump cycles, and aim offsets
 */
class Anim3DStateMachine {
public:
    Anim3DStateMachine() = default;
    ~Anim3DStateMachine() = default;

    void LoadFromGraph(const Ref<Graph>& graph) {
        if (!graph) return;
        m_states.clear();
        m_blendSpaces.clear();
        m_blendSpaces2D.clear();
        m_aimOffsets.clear();
        m_jumpStateMachines.clear();
        m_outputPose = nullptr;
        m_transitions.clear();
        m_jumpCycleTimer = 0.0f;
        m_landRecoveryTimer = 0.0f;
        m_wasGrounded = true;

        for (const auto& node : graph->getNodes()) {
            if (auto stateNode = dynamic_pointer_cast<Anim3DStateNode>(node)) {
                m_states[stateNode->title] = stateNode;
                if (m_currentStateName.empty()) {
                    m_currentStateName = stateNode->title;
                }
            } else if (auto bs2DNode = dynamic_pointer_cast<Anim3DBlendSpace2DNode>(node)) {
                m_blendSpaces2D[bs2DNode->title] = bs2DNode;
            } else if (auto bsNode = dynamic_pointer_cast<Anim3DBlendSpaceNode>(node)) {
                m_blendSpaces[bsNode->title] = bsNode;
            } else if (auto aoNode = dynamic_pointer_cast<Anim3DAimOffsetNode>(node)) {
                m_aimOffsets[aoNode->title] = aoNode;
            } else if (auto jsmNode = dynamic_pointer_cast<Anim3DJumpStateMachineNode>(node)) {
                m_jumpStateMachines[jsmNode->title] = jsmNode;
            } else if (auto outNode = dynamic_pointer_cast<Anim3DOutputPoseNode>(node)) {
                m_outputPose = outNode;
            }
        }

        for (const auto& link : graph->getLinks()) {
            if (link->startPin && link->endPin) {
                auto srcNode = link->startPin->node;
                auto destNode = link->endPin->node;
                if (srcNode && destNode) {
                    AnimTransition t;
                    t.sourceState = srcNode->title;
                    t.targetState = destNode->title;
                    t.trigger = link->id;
                    m_transitions.push_back(t);
                }
            }
        }
    }

    void SetState(const std::string& stateName) {
        m_currentStateName = stateName;
    }

    void SetParameter(const std::string& name, float value) {
        m_parameters[name] = value;
    }

    float GetParameter(const std::string& name, float defaultVal = 0.0f) const {
        auto it = m_parameters.find(name);
        return it != m_parameters.end() ? it->second : defaultVal;
    }

    const std::string& GetCurrentStateName() const { return m_currentStateName; }
    const std::unordered_map<std::string, Ref<Anim3DStateNode>>& GetStates() const { return m_states; }
    const std::unordered_map<std::string, Ref<Anim3DBlendSpaceNode>>& GetBlendSpaces() const { return m_blendSpaces; }
    const std::unordered_map<std::string, Ref<Anim3DBlendSpace2DNode>>& GetBlendSpaces2D() const { return m_blendSpaces2D; }
    const std::unordered_map<std::string, Ref<Anim3DAimOffsetNode>>& GetAimOffsets() const { return m_aimOffsets; }
    const std::unordered_map<std::string, Ref<Anim3DJumpStateMachineNode>>& GetJumpStateMachines() const { return m_jumpStateMachines; }
    Ref<Anim3DOutputPoseNode> GetOutputPoseNode() const { return m_outputPose; }

    Ref<Anim3DJumpStateMachineNode> GetPrimaryJumpStateMachine() const {
        if (m_jumpStateMachines.empty()) return nullptr;
        return m_jumpStateMachines.begin()->second;
    }

    std::string EvaluateJumpCycle(bool isGrounded, float verticalVelocity, float horizontalSpeed, float dt) {
        m_parameters["IsGrounded"] = isGrounded ? 1.0f : 0.0f;
        m_parameters["VerticalVelocity"] = verticalVelocity;
        m_parameters["Speed"] = horizontalSpeed;

        float jumpStartDur = 0.25f;
        float landRecoveryDur = 0.22f;
        float landCancelSpeed = 1.5f;
        float jumpVelThreshold = 0.5f;

        if (auto jsm = GetPrimaryJumpStateMachine()) {
            jumpStartDur = jsm->jumpStartDuration;
            landRecoveryDur = jsm->landRecoveryDuration;
            landCancelSpeed = jsm->landCancelSpeedThreshold;
            jumpVelThreshold = jsm->jumpVelocityThreshold;
        }

        if (!isGrounded) {
            if (m_wasGrounded) {
                m_wasGrounded = false;
                m_landRecoveryTimer = 0.0f;
                if (verticalVelocity > jumpVelThreshold) {
                    m_jumpCycleTimer = dt;
                    m_currentStateName = "JumpStart";
                    return m_currentStateName;
                } else {
                    m_jumpCycleTimer = jumpStartDur;
                    m_currentStateName = "InAir";
                    return m_currentStateName;
                }
            }

            if (m_currentStateName == "JumpStart") {
                m_jumpCycleTimer += dt;
                if (verticalVelocity <= 0.0f || m_jumpCycleTimer >= jumpStartDur) {
                    m_currentStateName = "InAir";
                    return m_currentStateName;
                }
                return "JumpStart";
            }

            m_currentStateName = "InAir";
            return m_currentStateName;
        } else {
            if (!m_wasGrounded) {
                m_wasGrounded = true;
                m_jumpCycleTimer = 0.0f;
                m_landRecoveryTimer = landRecoveryDur;
                m_currentStateName = "LandRecovery";
                return m_currentStateName;
            }

            if (m_landRecoveryTimer > 0.0f) {
                m_landRecoveryTimer -= dt;
                if (horizontalSpeed >= landCancelSpeed || m_landRecoveryTimer <= 0.0f) {
                    m_landRecoveryTimer = 0.0f;
                    m_currentStateName = (horizontalSpeed < 0.15f) ? "Idle" : (horizontalSpeed <= 5.5f ? "Walk" : "Run");
                    return m_currentStateName;
                }
                m_currentStateName = "LandRecovery";
                return m_currentStateName;
            }

            m_currentStateName = (horizontalSpeed < 0.15f) ? "Idle" : (horizontalSpeed <= 5.5f ? "Walk" : "Run");
            return m_currentStateName;
        }
    }

    Anim3DEvalResult Evaluate(bool isGrounded, float verticalVelocity, float horizontalSpeed, float dt) {
        std::string prevState = m_currentStateName;
        std::string newState = EvaluateJumpCycle(isGrounded, verticalVelocity, horizontalSpeed, dt);

        Anim3DEvalResult res;
        res.StateName = newState;
        res.StateChanged = (newState != prevState);
        res.IsLooping = (newState != "JumpStart" && newState != "LandRecovery");

        auto jsm = GetPrimaryJumpStateMachine();
        if (newState == "JumpStart") {
            res.ClipPath = jsm ? jsm->jumpStartClipPath : "";
            res.BlendDuration = jsm ? jsm->jumpStartBlendTime : 0.08f;
        } else if (newState == "InAir") {
            res.ClipPath = jsm ? jsm->inAirClipPath : "";
            res.BlendDuration = jsm ? jsm->inAirBlendTime : 0.15f;
        } else if (newState == "LandRecovery") {
            res.ClipPath = jsm ? jsm->landRecoveryClipPath : "";
            res.BlendDuration = jsm ? jsm->landRecoveryBlendTime : 0.06f;
        } else {
            res.BlendDuration = jsm ? jsm->locomotionBlendTime : 0.18f;
            auto itState = m_states.find(newState);
            if (itState != m_states.end() && itState->second) {
                res.ClipPath = itState->second->animationClipPath;
            } else if (!m_blendSpaces.empty()) {
                auto bs = m_blendSpaces.begin()->second;
                if (bs) {
                    res.ClipPath = (newState == "Run") ? bs->clipBPath : bs->clipAPath;
                }
            }
        }
        return res;
    }

private:
    std::string m_currentStateName;
    std::unordered_map<std::string, Ref<Anim3DStateNode>> m_states;
    std::unordered_map<std::string, Ref<Anim3DBlendSpaceNode>> m_blendSpaces;
    std::unordered_map<std::string, Ref<Anim3DBlendSpace2DNode>> m_blendSpaces2D;
    std::unordered_map<std::string, Ref<Anim3DAimOffsetNode>> m_aimOffsets;
    std::unordered_map<std::string, Ref<Anim3DJumpStateMachineNode>> m_jumpStateMachines;
    Ref<Anim3DOutputPoseNode> m_outputPose = nullptr;
    std::vector<AnimTransition> m_transitions;
    std::unordered_map<std::string, float> m_parameters;
    float m_jumpCycleTimer = 0.0f;
    float m_landRecoveryTimer = 0.0f;
    bool m_wasGrounded = true;
};

} // namespace Engivix::UI
