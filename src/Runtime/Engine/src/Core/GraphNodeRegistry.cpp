#include "Engivix/Core/GraphNodeRegistry.h"
#include "Engivix/Core/UUID.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphNode.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphPin.h"
#include <cstdlib>

namespace Engivix {

using PT = Engivix::UI::PinType;
using PD = GraphNodeDefinition::PinDef;

template<typename Domain>
static NodeFactory MakeFactory(GraphNodeDefinition def) {
    return [def = std::move(def)]() -> Ref<Engivix::UI::GraphNode> {
        auto node = CreateRef<Engivix::UI::GraphNode>(
            std::string(NodeDomainTraits<Domain>::NodeIdPrefix) + def.TypeName + "_" + std::to_string((uint64_t)UUID()), def.DisplayName);
        node->color = def.HeaderColor;
        node->nodeType = def.TypeName;
        node->isPure = def.IsPure;
        if (!def.Icon.empty()) node->icon = def.Icon;
        for (auto& pin : def.Pins) {
            if (pin.IsInput) {
                auto* p = node->addInputPin(pin.Name, pin.Type);
                if (!pin.DefaultValue.empty()) p->defaultValue = pin.DefaultValue;
            } else {
                node->addOutputPin(pin.Name, pin.Type);
            }
        }
        if (def.TypeName == "NormalMapSample") {
            node->properties["IsNormalMap"] = "true";
            node->properties["SamplerType"] = "Normal";
        }
        return node;
    };
}

// --- Blueprint nodes ---

NodeRegistry<BlueprintDomain>::NodeRegistry() {
    auto kEvent = glm::vec4{0.6f, 0.1f, 0.1f, 1.0f};
    auto kFunc  = glm::vec4{0.2f, 0.4f, 0.8f, 1.0f};
    auto kMath  = glm::vec4{0.3f, 0.7f, 0.3f, 1.0f};
    auto kVar   = glm::vec4{0.7f, 0.5f, 0.1f, 1.0f};
    auto kFlow  = glm::vec4{0.5f, 0.3f, 0.7f, 1.0f};

    auto reg = [this](GraphNodeDefinition def) {
        Register(def, MakeFactory<BlueprintDomain>(def));
    };

    // --- Events & Execution ---
    reg({"event_begin_play", "Event BeginPlay", "Events", kEvent, "bolt", false,
        {{"Exec", PT::Execution, false}}});

    reg({"event_tick", "Event Tick", "Events", kEvent, "clock", false,
        {{"Exec", PT::Execution, false}, {"Delta Seconds", PT::Float, false}}});

    reg({"custom_event", "Custom Event", "Events", kEvent, "bolt", false,
        {{"Exec", PT::Execution, false}, {"Delegate", PT::Delegate, false}}});

    reg({"create_event", "Create Event", "Events", kEvent, "link", true,
        {{"Target", PT::Object, true}, {"EventName", PT::String, true},
         {"Event", PT::Delegate, false}}});

    reg({"call_custom_event", "Call Custom Event", "Events", kEvent, "phone", false,
        {{"Exec", PT::Execution, true}, {"EventName", PT::String, true}, {"Exec", PT::Execution, false}}});

    reg({"bind_event", "Bind Event", "Events", kEvent, "link", false,
        {{"Exec", PT::Execution, true}, {"Target", PT::Object, true}, {"EventName", PT::String, true}, {"Event", PT::Delegate, true},
         {"Exec", PT::Execution, false}}});

    reg({"unbind_event", "Unbind Event", "Events", kEvent, "unlink", false,
        {{"Exec", PT::Execution, true}, {"Target", PT::Object, true}, {"EventName", PT::String, true}, {"Event", PT::Delegate, true},
         {"Exec", PT::Execution, false}}});

    reg({"call_event_dispatcher", "Call Event Dispatcher", "Events", kEvent, "radio", false,
        {{"Exec", PT::Execution, true}, {"Target", PT::Object, true}, {"EventName", PT::String, true}, {"Exec", PT::Execution, false}}});


    // --- Utilities & Functions ---
    reg({"print_string", "Print String", "Utilities", kFunc, "monitor", false,
        {{"Exec", PT::Execution, true}, 
         {"In String", PT::String, true, "Hello"}, 
         {"Print to Screen", PT::Boolean, true, "true"}, 
         {"Print to Log", PT::Boolean, true, "true"}, 
         {"Text Color", PT::Color, true, "0.0, 0.6, 1.0, 1.0"}, 
         {"Duration", PT::Float, true, "2.0"}, 
         {"Key", PT::String, true, "None"}, 
         {"Exec", PT::Execution, false}}});

    reg({"is_valid", "Is Valid", "Utilities", kFunc, "check-circle", false,
        {{"Exec", PT::Execution, true}, {"Input", PT::Object, true},
         {"IsValid", PT::Execution, false}, {"IsNotValid", PT::Execution, false}}});

    reg({"is_valid_pure", "Is Valid (Pure)", "Utilities", kFunc, "check", true,
        {{"Input", PT::Object, true}, {"Return", PT::Boolean, false}}});

    reg({"select", "Select", "Utilities", kFunc, "git-branch", true,
        {{"Index", PT::Boolean, true, "false"}, {"A", PT::Wildcard, true}, {"B", PT::Wildcard, true},
         {"Return", PT::Wildcard, false}}});

    reg({"function_entry", "Function Entry", "Functions", kFunc, "arrow-right", false,
        {{"Exec", PT::Execution, false}}});

    reg({"function_return", "Return Node", "Functions", kFunc, "arrow-left", false,
        {{"Exec", PT::Execution, true}}});

    reg({"function_call", "Call Function", "Functions", kFunc, "arrow-right-circle", false,
        {{"Exec", PT::Execution, true}, {"Exec", PT::Execution, false}}});

    reg({"set_var", "Set Variable", "Variables", kVar, "pencil", false,
        {{"Exec", PT::Execution, true}, {"Value", PT::Wildcard, true}, {"Exec", PT::Execution, false}}});

    reg({"get_var", "Get Variable", "Variables", kVar, "book", true,
        {{"Value", PT::Wildcard, false}}});

    reg({"set_local_var", "Set Local Variable", "Variables", kVar, "pencil", false,
        {{"Exec", PT::Execution, true}, {"Value", PT::Wildcard, true}, {"Exec", PT::Execution, false}}});

    reg({"get_local_var", "Get Local Variable", "Variables", kVar, "book", true,
        {{"Value", PT::Wildcard, false}}});

    // --- Flow Control ---
    reg({"branch", "Branch", "Flow Control", kFlow, "fork", false,
        {{"Exec", PT::Execution, true}, {"Condition", PT::Boolean, true},
         {"True", PT::Execution, false}, {"False", PT::Execution, false}}});

    reg({"do_once", "Do Once", "Flow Control", kFlow, "rotate-cw", false,
        {{"Exec", PT::Execution, true}, {"Reset", PT::Execution, true}, {"StartClosed", PT::Boolean, true, "false"},
         {"Completed", PT::Execution, false}}});

    reg({"flip_flop", "Flip Flop", "Flow Control", kFlow, "shuffle", false,
        {{"Exec", PT::Execution, true},
         {"A", PT::Execution, false}, {"B", PT::Execution, false}, {"IsA", PT::Boolean, false}}});

    reg({"gate", "Gate", "Flow Control", kFlow, "door-closed", false,
        {{"Enter", PT::Execution, true}, {"Open", PT::Execution, true}, {"Close", PT::Execution, true}, {"Toggle", PT::Execution, true}, {"StartClosed", PT::Boolean, true, "false"},
         {"Exit", PT::Execution, false}}});

    reg({"do_n", "Do N", "Flow Control", kFlow, "repeat", false,
        {{"Enter", PT::Execution, true}, {"N", PT::Integer, true, "1"}, {"Reset", PT::Execution, true},
         {"Exit", PT::Execution, false}, {"Counter", PT::Integer, false}}});

    reg({"retriggerable_delay", "Retriggerable Delay", "Flow Control", kFlow, "clock", false,
        {{"Exec", PT::Execution, true}, {"Duration", PT::Float, true, "0.2"},
         {"Completed", PT::Execution, false}}});

    reg({"for_loop", "For Loop", "Flow Control", kFlow, "rotate-cw", false,
        {{"Exec", PT::Execution, true}, {"FirstIndex", PT::Integer, true, "0"},
         {"LastIndex", PT::Integer, true, "10"},
         {"LoopBody", PT::Execution, false}, {"Index", PT::Integer, false},
         {"Completed", PT::Execution, false}}});

    reg({"while_loop", "While Loop", "Flow Control", kFlow, "rotate-cw", false,
        {{"Exec", PT::Execution, true}, {"Condition", PT::Boolean, true},
         {"LoopBody", PT::Execution, false}, {"Completed", PT::Execution, false}}});

    reg({"sequence", "Sequence", "Flow Control", kFlow, "list", false,
        {{"Exec", PT::Execution, true},
         {"Then 0", PT::Execution, false}, {"Then 1", PT::Execution, false}}});

    reg({"multi_gate", "MultiGate", "Flow Control", kFlow, "git-merge", false,
        {{"Exec", PT::Execution, true}, {"Reset", PT::Execution, true},
         {"IsRandom", PT::Boolean, true, "false"}, {"Loop", PT::Boolean, true, "false"},
         {"StartIndex", PT::Integer, true, "0"},
         {"Out 0", PT::Execution, false}, {"Out 1", PT::Execution, false},
         {"Index", PT::Integer, false}}});

    // --- Comparison (Math|Comparison) ---
    reg({"math_equal", "Equal", "Math|Comparison", kMath, "equal", true,
        {{"A", PT::Wildcard, true}, {"B", PT::Wildcard, true}, {"Return", PT::Boolean, false}}});

    reg({"math_not_equal", "Not Equal", "Math|Comparison", kMath, "not-equal", true,
        {{"A", PT::Wildcard, true}, {"B", PT::Wildcard, true}, {"Return", PT::Boolean, false}}});

    reg({"math_greater", "Greater", "Math|Comparison", kMath, "chevron-right", true,
        {{"A", PT::Float, true, "0.0"}, {"B", PT::Float, true, "0.0"}, {"Return", PT::Boolean, false}}});

    reg({"math_less", "Less", "Math|Comparison", kMath, "chevron-left", true,
        {{"A", PT::Float, true, "0.0"}, {"B", PT::Float, true, "0.0"}, {"Return", PT::Boolean, false}}});

    reg({"math_greater_equal", "Greater or Equal", "Math|Comparison", kMath, "chevron-right-equal", true,
        {{"A", PT::Float, true, "0.0"}, {"B", PT::Float, true, "0.0"}, {"Return", PT::Boolean, false}}});

    reg({"math_less_equal", "Less or Equal", "Math|Comparison", kMath, "chevron-left-equal", true,
        {{"A", PT::Float, true, "0.0"}, {"B", PT::Float, true, "0.0"}, {"Return", PT::Boolean, false}}});

    reg({"logical_and", "AND", "Math|Boolean", kMath, "and", true,
        {{"A", PT::Boolean, true, "false"}, {"B", PT::Boolean, true, "false"}, {"Return", PT::Boolean, false}}});

    reg({"logical_or", "OR", "Math|Boolean", kMath, "or", true,
        {{"A", PT::Boolean, true, "false"}, {"B", PT::Boolean, true, "false"}, {"Return", PT::Boolean, false}}});

    reg({"logical_not", "NOT", "Math|Boolean", kMath, "not", true,
        {{"A", PT::Boolean, true, "false"}, {"Return", PT::Boolean, false}}});

    // --- Math Basic (Float) ---
    reg({"math_expression", "Math Expression", "Math", kMath, "sliders", true,
        {{"Return", PT::Float, false}}});

    reg({"math_add", "Add (Float)", "Math", kMath, "plus", true,
        {{"A", PT::Float, true, "0.0"}, {"B", PT::Float, true, "0.0"}, {"Return", PT::Float, false}}});

    reg({"math_subtract", "Subtract (Float)", "Math", kMath, "minus", true,
        {{"A", PT::Float, true, "0.0"}, {"B", PT::Float, true, "0.0"}, {"Return", PT::Float, false}}});

    reg({"math_multiply", "Multiply (Float)", "Math", kMath, "x", true,
        {{"A", PT::Float, true, "0.0"}, {"B", PT::Float, true, "0.0"}, {"Return", PT::Float, false}}});

    reg({"math_divide", "Divide (Float)", "Math", kMath, "divide", true,
        {{"A", PT::Float, true, "0.0"}, {"B", PT::Float, true, "1.0"}, {"Return", PT::Float, false}}});

    // --- Math Extended ---
    reg({"math_sin", "Sin", "Math|Trig", kMath, "wave", true,
        {{"Value", PT::Float, true, "0.0"}, {"Return", PT::Float, false}}});

    reg({"math_cos", "Cos", "Math|Trig", kMath, "wave", true,
        {{"Value", PT::Float, true, "0.0"}, {"Return", PT::Float, false}}});

    reg({"math_abs", "Abs", "Math", kMath, "absolute", true,
        {{"Value", PT::Float, true, "0.0"}, {"Return", PT::Float, false}}});

    reg({"math_clamp", "Clamp", "Math", kMath, "clamp", true,
        {{"Value", PT::Float, true, "0.0"}, {"Min", PT::Float, true, "0.0"}, {"Max", PT::Float, true, "1.0"}, {"Return", PT::Float, false}}});

    reg({"math_lerp", "Lerp", "Math", kMath, "lerp", true,
        {{"A", PT::Float, true, "0.0"}, {"B", PT::Float, true, "1.0"}, {"Alpha", PT::Float, true, "0.0"}, {"Return", PT::Float, false}}});

    reg({"math_min", "Min", "Math", kMath, "min", true,
        {{"A", PT::Float, true, "0.0"}, {"B", PT::Float, true, "0.0"}, {"Return", PT::Float, false}}});

    reg({"math_max", "Max", "Math", kMath, "max", true,
        {{"A", PT::Float, true, "0.0"}, {"B", PT::Float, true, "0.0"}, {"Return", PT::Float, false}}});

    reg({"math_power", "Power", "Math", kMath, "power", true,
        {{"Base", PT::Float, true, "1.0"}, {"Exp", PT::Float, true, "1.0"}, {"Return", PT::Float, false}}});

    reg({"math_sqrt", "Sqrt", "Math", kMath, "sqrt", true,
        {{"Value", PT::Float, true, "0.0"}, {"Return", PT::Float, false}}});

    reg({"math_random", "Random Float", "Math", kMath, "dice", true,
        {{"Min", PT::Float, true, "0.0"}, {"Max", PT::Float, true, "1.0"}, {"Return", PT::Float, false}}});

    reg({"math_negate", "Negate", "Math", kMath, "negate", true,
        {{"Value", PT::Float, true, "0.0"}, {"Return", PT::Float, false}}});

    reg({"math_modulo", "Modulo", "Math", kMath, "percent", true,
        {{"A", PT::Integer, true, "0"}, {"B", PT::Integer, true, "1"}, {"Return", PT::Integer, false}}});

    // --- String ---
    reg({"string_append", "Append String", "String", kFunc, "plus-circle", true,
        {{"A", PT::String, true}, {"B", PT::String, true}, {"Return", PT::String, false}}});

    reg({"string_length", "String Length", "String", kFunc, "length", true,
        {{"String", PT::String, true}, {"Return", PT::Integer, false}}});

    reg({"string_contains", "String Contains", "String", kFunc, "search", true,
        {{"SearchIn", PT::String, true}, {"Substring", PT::String, true}, {"Return", PT::Boolean, false}}});

    reg({"string_to_string", "To String", "String", kFunc, "convert", true,
        {{"Value", PT::Wildcard, true}, {"Return", PT::String, false}}});

    reg({"string_format", "Format String", "String", kFunc, "format", true,
        {{"Format", PT::String, true}, {"Arg0", PT::String, true}, {"Arg1", PT::String, true}, {"Return", PT::String, false}}});

    reg({"string_substring", "Substring", "String", kFunc, "scissors", true,
        {{"String", PT::String, true}, {"Start", PT::Integer, true, "0"}, {"Length", PT::Integer, true, "-1"}, {"Return", PT::String, false}}});

    // --- Array ---
    reg({"array_add", "Add Array Item", "Utilities|Array", kFunc, "plus", false,
        {{"Exec", PT::Execution, true}, {"Array", PT::Wildcard, true}, {"Item", PT::Wildcard, true},
         {"Exec", PT::Execution, false}, {"Index", PT::Integer, false}}});

    reg({"array_remove", "Remove Array Item", "Utilities|Array", kFunc, "trash", false,
        {{"Exec", PT::Execution, true}, {"Array", PT::Wildcard, true}, {"Index", PT::Integer, true, "0"},
         {"Exec", PT::Execution, false}, {"Success", PT::Boolean, false}}});

    reg({"array_get", "Get Array Item", "Utilities|Array", kFunc, "eye", true,
        {{"Array", PT::Wildcard, true}, {"Index", PT::Integer, true, "0"}, {"Item", PT::Wildcard, false}}});

    reg({"array_set", "Set Array Item", "Utilities|Array", kFunc, "save", false,
        {{"Exec", PT::Execution, true}, {"Array", PT::Wildcard, true}, {"Index", PT::Integer, true, "0"}, {"Item", PT::Wildcard, true},
         {"Exec", PT::Execution, false}}});

    reg({"array_length", "Array Length", "Utilities|Array", kFunc, "ruler", true,
        {{"Array", PT::Wildcard, true}, {"Length", PT::Integer, false}}});

    reg({"array_contains", "Array Contains", "Utilities|Array", kFunc, "question", true,
        {{"Array", PT::Wildcard, true}, {"Item", PT::Wildcard, true}, {"Result", PT::Boolean, false}}});

    reg({"array_clear", "Clear Array", "Utilities|Array", kFunc, "refresh", false,
        {{"Exec", PT::Execution, true}, {"Array", PT::Wildcard, true}, {"Exec", PT::Execution, false}}});

    reg({"array_foreach", "ForEach Loop", "Flow Control", kFlow, "rotate-cw", false,
        {{"Exec", PT::Execution, true}, {"Array", PT::Wildcard, true},
         {"LoopBody", PT::Execution, false}, {"Item", PT::Wildcard, false}, {"Index", PT::Integer, false},
         {"Completed", PT::Execution, false}}});

    // --- Entity ---
    reg({"entity_get_location", "Get Actor Location", "Entity", kFunc, "map-pin", true,
        {{"Target", PT::Object, true}, {"Location", PT::Vector3, false}}});

    reg({"entity_set_location", "Set Actor Location", "Entity", kFunc, "move", false,
        {{"Exec", PT::Execution, true}, {"Target", PT::Object, true}, {"Location", PT::Vector3, true},
         {"Exec", PT::Execution, false}}});

    reg({"entity_get_rotation", "Get Actor Rotation", "Entity", kFunc, "rotate-3d", true,
        {{"Target", PT::Object, true}, {"Rotation", PT::Vector3, false}}});

    reg({"entity_set_rotation", "Set Actor Rotation", "Entity", kFunc, "rotate-3d", false,
        {{"Exec", PT::Execution, true}, {"Target", PT::Object, true}, {"Rotation", PT::Vector3, true},
         {"Exec", PT::Execution, false}}});

    reg({"make_vector", "Make Vector", "Math|Vector", kMath, "plus", true,
        {{"X", PT::Float, true, "0.0"}, {"Y", PT::Float, true, "0.0"}, {"Z", PT::Float, true, "0.0"},
         {"Result", PT::Vector3, false}}});

    reg({"break_vector", "Break Vector", "Math|Vector", kMath, "scissors", true,
        {{"Vector", PT::Vector3, true, "0,0,0"},
         {"X", PT::Float, false}, {"Y", PT::Float, false}, {"Z", PT::Float, false}}});

    reg({"math_dot_product", "Dot Product", "Math|Vector", kMath, "circle-dot", true,
        {{"A", PT::Vector3, true, "0, 0, 0"}, {"B", PT::Vector3, true, "0, 0, 0"}, {"Return", PT::Float, false}}});

    reg({"math_cross_product", "Cross Product", "Math|Vector", kMath, "x", true,
        {{"A", PT::Vector3, true, "0, 0, 0"}, {"B", PT::Vector3, true, "0, 0, 0"}, {"Return", PT::Vector3, false}}});

    reg({"vector_length", "Vector Length", "Math|Vector", kMath, "ruler", true,
        {{"V", PT::Vector3, true, "0, 0, 0"}, {"Return", PT::Float, false}}});

    reg({"vector_distance", "Distance", "Math|Vector", kMath, "navigation", true,
        {{"A", PT::Vector3, true, "0, 0, 0"}, {"B", PT::Vector3, true, "0, 0, 0"}, {"Return", PT::Float, false}}});

    reg({"vector_normalize", "Normalize", "Math|Vector", kMath, "compass", true,
        {{"V", PT::Vector3, true, "0, 0, 0"}, {"Return", PT::Vector3, false}}});

    // --- UE5 Kismet Parity: Math & Interpolation ---
    reg({"math_finterp_to", "FInterp To", "Math|Interpolation", kMath, "sliders", true,
        {{"Current", PT::Float, true, "0.0"}, {"Target", PT::Float, true, "0.0"}, {"DeltaTime", PT::Float, true, "0.016"}, {"InterpSpeed", PT::Float, true, "5.0"}, {"Return", PT::Float, false}}});

    reg({"math_finterp_constant_to", "FInterp To Constant", "Math|Interpolation", kMath, "sliders", true,
        {{"Current", PT::Float, true, "0.0"}, {"Target", PT::Float, true, "0.0"}, {"DeltaTime", PT::Float, true, "0.016"}, {"InterpSpeed", PT::Float, true, "5.0"}, {"Return", PT::Float, false}}});

    reg({"math_vinterp_to", "VInterp To", "Math|Interpolation", kMath, "sliders", true,
        {{"Current", PT::Vector3, true, "0,0,0"}, {"Target", PT::Vector3, true, "0,0,0"}, {"DeltaTime", PT::Float, true, "0.016"}, {"InterpSpeed", PT::Float, true, "5.0"}, {"Return", PT::Vector3, false}}});

    reg({"math_vinterp_constant_to", "VInterp To Constant", "Math|Interpolation", kMath, "sliders", true,
        {{"Current", PT::Vector3, true, "0,0,0"}, {"Target", PT::Vector3, true, "0,0,0"}, {"DeltaTime", PT::Float, true, "0.016"}, {"InterpSpeed", PT::Float, true, "5.0"}, {"Return", PT::Vector3, false}}});

    reg({"math_map_range_clamped", "Map Range Clamped", "Math|Float", kMath, "sliders", true,
        {{"Value", PT::Float, true, "0.0"}, {"InRangeA", PT::Float, true, "0.0"}, {"InRangeB", PT::Float, true, "1.0"}, {"OutRangeA", PT::Float, true, "0.0"}, {"OutRangeB", PT::Float, true, "100.0"}, {"Return", PT::Float, false}}});

    reg({"math_map_range_unclamped", "Map Range Unclamped", "Math|Float", kMath, "sliders", true,
        {{"Value", PT::Float, true, "0.0"}, {"InRangeA", PT::Float, true, "0.0"}, {"InRangeB", PT::Float, true, "1.0"}, {"OutRangeA", PT::Float, true, "0.0"}, {"OutRangeB", PT::Float, true, "100.0"}, {"Return", PT::Float, false}}});

    reg({"math_normalize_axis", "Normalize Axis", "Math|Angle", kMath, "compass", true,
        {{"Angle", PT::Float, true, "0.0"}, {"Return", PT::Float, false}}});

    reg({"math_clamp_angle", "Clamp Angle", "Math|Angle", kMath, "compass", true,
        {{"Angle", PT::Float, true, "0.0"}, {"MinAngle", PT::Float, true, "-180.0"}, {"MaxAngle", PT::Float, true, "180.0"}, {"Return", PT::Float, false}}});

    reg({"math_get_forward_vector", "Get Forward Vector", "Math|Rotator", kMath, "arrow-up", true,
        {{"Rotation", PT::Vector3, true, "0,0,0"}, {"Return", PT::Vector3, false}}});

    reg({"math_get_right_vector", "Get Right Vector", "Math|Rotator", kMath, "arrow-right", true,
        {{"Rotation", PT::Vector3, true, "0,0,0"}, {"Return", PT::Vector3, false}}});

    reg({"math_get_up_vector", "Get Up Vector", "Math|Rotator", kMath, "arrow-up-circle", true,
        {{"Rotation", PT::Vector3, true, "0,0,0"}, {"Return", PT::Vector3, false}}});

    reg({"math_rotate_angle_axis", "Rotate Angle Axis", "Math|Vector", kMath, "rotate-cw", true,
        {{"InVect", PT::Vector3, true, "1,0,0"}, {"AngleDeg", PT::Float, true, "90.0"}, {"Axis", PT::Vector3, true, "0,1,0"}, {"Return", PT::Vector3, false}}});

    reg({"math_vector_reflect", "Vector Reflect", "Math|Vector", kMath, "corner-up-right", true,
        {{"InVect", PT::Vector3, true, "0,-1,0"}, {"Normal", PT::Vector3, true, "0,1,0"}, {"Return", PT::Vector3, false}}});

    reg({"math_vector_project_on_plane", "Project Vector On Plane", "Math|Vector", kMath, "minimize", true,
        {{"V", PT::Vector3, true, "1,1,0"}, {"PlaneNormal", PT::Vector3, true, "0,1,0"}, {"Return", PT::Vector3, false}}});

    reg({"math_atan2", "Atan2 (Degrees)", "Math|Trig", kMath, "wave", true,
        {{"Y", PT::Float, true, "0.0"}, {"X", PT::Float, true, "1.0"}, {"Return", PT::Float, false}}});

    reg({"math_tan", "Tan", "Math|Trig", kMath, "wave", true,
        {{"Value", PT::Float, true, "0.0"}, {"Return", PT::Float, false}}});

    reg({"math_asin", "Asin", "Math|Trig", kMath, "wave", true,
        {{"Value", PT::Float, true, "0.0"}, {"Return", PT::Float, false}}});

    reg({"math_acos", "Acos", "Math|Trig", kMath, "wave", true,
        {{"Value", PT::Float, true, "1.0"}, {"Return", PT::Float, false}}});

    reg({"math_deg_to_rad", "Degrees to Radians", "Math|Angle", kMath, "convert", true,
        {{"Degrees", PT::Float, true, "0.0"}, {"Return", PT::Float, false}}});

    reg({"math_rad_to_deg", "Radians to Degrees", "Math|Angle", kMath, "convert", true,
        {{"Radians", PT::Float, true, "0.0"}, {"Return", PT::Float, false}}});

    reg({"math_round", "Round", "Math|Float", kMath, "sliders", true,
        {{"A", PT::Float, true, "0.0"}, {"Return", PT::Float, false}}});

    reg({"math_floor", "Floor", "Math|Float", kMath, "sliders", true,
        {{"A", PT::Float, true, "0.0"}, {"Return", PT::Float, false}}});

    reg({"math_ceil", "Ceil", "Math|Float", kMath, "sliders", true,
        {{"A", PT::Float, true, "0.0"}, {"Return", PT::Float, false}}});

    reg({"math_sign", "Sign", "Math|Float", kMath, "sliders", true,
        {{"A", PT::Float, true, "0.0"}, {"Return", PT::Float, false}}});

    reg({"math_hypot", "Hypotenuse", "Math|Float", kMath, "triangle", true,
        {{"X", PT::Float, true, "3.0"}, {"Y", PT::Float, true, "4.0"}, {"Return", PT::Float, false}}});

    // --- UE5 Kismet Parity: Strings ---
    reg({"string_split", "Split String", "String", kFunc, "scissors", true,
        {{"SourceString", PT::String, true}, {"Delimiter", PT::String, true, ","},
         {"LeftS", PT::String, false}, {"RightS", PT::String, false}, {"Result", PT::Boolean, false}}});

    reg({"string_replace", "Replace String", "String", kFunc, "edit-3", true,
        {{"SourceString", PT::String, true}, {"From", PT::String, true}, {"To", PT::String, true}, {"Return", PT::String, false}}});

    reg({"string_trim", "Trim String", "String", kFunc, "scissors", true,
        {{"SourceString", PT::String, true}, {"Return", PT::String, false}}});

    reg({"string_to_upper", "To Upper", "String", kFunc, "type", true,
        {{"SourceString", PT::String, true}, {"Return", PT::String, false}}});

    reg({"string_to_lower", "To Lower", "String", kFunc, "type", true,
        {{"SourceString", PT::String, true}, {"Return", PT::String, false}}});

    reg({"string_starts_with", "Starts With", "String", kFunc, "search", true,
        {{"SourceString", PT::String, true}, {"Prefix", PT::String, true}, {"Return", PT::Boolean, false}}});

    reg({"string_ends_with", "Ends With", "String", kFunc, "search", true,
        {{"SourceString", PT::String, true}, {"Suffix", PT::String, true}, {"Return", PT::Boolean, false}}});

    // --- UE5 Kismet Parity: Arrays & Flow ---
    reg({"array_find", "Find Item in Array", "Utilities|Array", kFunc, "search", true,
        {{"Array", PT::Wildcard, true}, {"Item", PT::Wildcard, true}, {"Index", PT::Integer, false}}});

    reg({"array_reverse", "Reverse Array", "Utilities|Array", kFunc, "rotate-cw", true,
        {{"Array", PT::Wildcard, true}, {"Return", PT::Wildcard, false}}});

    reg({"array_shuffle", "Shuffle Array", "Utilities|Array", kFunc, "dice", true,
        {{"Array", PT::Wildcard, true}, {"Return", PT::Wildcard, false}}});

    reg({"for_loop_with_break", "ForLoop With Break", "Flow Control", kFlow, "rotate-cw", false,
        {{"Exec", PT::Execution, true}, {"Break", PT::Execution, true},
         {"FirstIndex", PT::Integer, true, "0"}, {"LastIndex", PT::Integer, true, "5"},
         {"LoopBody", PT::Execution, false}, {"Index", PT::Integer, false},
         {"Completed", PT::Execution, false}}});

    reg({"while_loop_with_break", "WhileLoop With Break", "Flow Control", kFlow, "rotate-cw", false,
        {{"Exec", PT::Execution, true}, {"Break", PT::Execution, true},
         {"Condition", PT::Boolean, true, "false"},
         {"LoopBody", PT::Execution, false},
         {"Completed", PT::Execution, false}}});

    reg({"entity_spawn", "Spawn Actor", "Entity", kFunc, "plus-square", false,
        {{"Exec", PT::Execution, true}, {"BlueprintName", PT::String, true}, {"Location", PT::Vector3, true},
         {"Exec", PT::Execution, false}, {"SpawnedEntity", PT::Object, false}}});

    reg({"entity_destroy", "Destroy Actor", "Entity", kFunc, "x-octagon", false,
        {{"Exec", PT::Execution, true}, {"Target", PT::Object, true}, {"Exec", PT::Execution, false}}});

    reg({"entity_get_component", "Get Component", "Entity", kFunc, "cpu", true,
        {{"Target", PT::Object, true}, {"CompName", PT::String, true}, {"Component", PT::Object, false}}});

    reg({"entity_set_component", "Set Component", "Entity", kFunc, "cpu", false,
        {{"Exec", PT::Execution, true}, {"Target", PT::Object, true}, {"CompName", PT::String, true}, {"Properties", PT::String, true},
         {"Exec", PT::Execution, false}}});

    reg({"ecs_query", "ECS Query", "Entity", kFunc, "search", false,
        {{"Exec", PT::Execution, true},
         {"Includes", PT::String, true, "TransformComponent"},
         {"Excludes", PT::String, true, ""},
         {"Ors", PT::String, true, ""},
         {"Exec", PT::Execution, false},
         {"Entities", PT::Array, false}}});

    // --- Gameplay Ability System (GAS) ---
    reg({"event_activate_ability", "Event OnActivateAbility", "GAS", kEvent, "zap", false,
        {{"Exec", PT::Execution, false}}});

    reg({"event_cancel_ability", "Event OnCancelAbility", "GAS", kEvent, "zap-off", false,
        {{"Exec", PT::Execution, false}}});

    reg({"gas_commit_ability", "Commit Ability", "GAS", kFunc, "check-circle", false,
        {{"Exec", PT::Execution, true},
         {"CostAttribute", PT::String, true, "Mana"},
         {"CostValue", PT::Float, true, "20.0"},
         {"CooldownTag", PT::String, true, "Cooldown.Ability"},
         {"CooldownDuration", PT::Float, true, "1.0"},
         {"Exec", PT::Execution, false},
         {"Success", PT::Boolean, false}}});

    reg({"gas_apply_effect", "Apply Gameplay Effect", "GAS", kFunc, "heart", false,
        {{"Exec", PT::Execution, true},
         {"Target", PT::Object, true},
         {"Attribute", PT::String, true, "Health"},
         {"Value", PT::Float, true, "-10.0"},
         {"Duration", PT::Float, true, "-1.0"},
         {"GrantedTag", PT::String, true, ""},
         {"Exec", PT::Execution, false}}});

    reg({"gas_has_tag", "Has Gameplay Tag", "GAS", kFunc, "tag", true,
        {{"Target", PT::Object, true},
         {"Tag", PT::String, true},
         {"HasTag", PT::Boolean, false}}});

    reg({"gas_add_tag", "Add Gameplay Tag", "GAS", kFunc, "tag-add", false,
        {{"Exec", PT::Execution, true},
         {"Target", PT::Object, true},
         {"Tag", PT::String, true},
         {"Exec", PT::Execution, false}}});

    reg({"gas_remove_tag", "Remove Gameplay Tag", "GAS", kFunc, "tag-remove", false,
        {{"Exec", PT::Execution, true},
         {"Target", PT::Object, true},
         {"Tag", PT::String, true},
         {"Exec", PT::Execution, false}}});

    // --- Gameplay Tags ---
    reg({"make_gameplay_tag", "Make Literal GameplayTag", "Gameplay Tags", kFunc, "tag", true,
        {{"TagName", PT::String, true, "None"}, {"Tag", PT::String, false}}});

    reg({"tag_matches", "Matches Tag", "Gameplay Tags", kFunc, "check-square", true,
        {{"Tag", PT::String, true}, {"Other", PT::String, true}, {"Exact", PT::Boolean, true, "false"},
         {"Return", PT::Boolean, false}}});

    reg({"tag_has_tag", "Actor Has Tag", "Gameplay Tags", kFunc, "tag", true,
        {{"Target", PT::Object, true}, {"Tag", PT::String, true}, {"Exact", PT::Boolean, true, "false"},
         {"Return", PT::Boolean, false}}});

    reg({"tag_has_any", "Actor Has Any Tags", "Gameplay Tags", kFunc, "tags", true,
        {{"Target", PT::Object, true}, {"Tags", PT::String, true},
         {"Return", PT::Boolean, false}}});

    reg({"tag_has_all", "Actor Has All Tags", "Gameplay Tags", kFunc, "check-circle-2", true,
        {{"Target", PT::Object, true}, {"Tags", PT::String, true},
         {"Return", PT::Boolean, false}}});

    // --- Input ---
    reg({"input_key_pressed", "Is Key Pressed", "Input", kFunc, "keyboard", true,
        {{"Key", PT::String, true}, {"Return", PT::Boolean, false}}});

    reg({"input_key_just_pressed", "Is Key Just Pressed", "Input", kFunc, "keyboard", true,
        {{"Key", PT::String, true}, {"Return", PT::Boolean, false}}});

    reg({"input_mouse_pos", "Get Mouse Position", "Input", kFunc, "mouse", true,
        {{"Position", PT::Vector2, false}}});

    reg({"input_axis", "Get Axis Value", "Input", kFunc, "sliders", true,
        {{"AxisName", PT::String, true}, {"Return", PT::Float, false}}});

    reg({"input_mouse_down", "Is Mouse Button Down", "Input", kFunc, "mouse", true,
        {{"Button", PT::Integer, true, "0"}, {"Return", PT::Boolean, false}}});

    reg({"add_controller_yaw_input", "Add Controller Yaw Input", "Input", kFunc, "rotate-3d", false,
        {{"Exec", PT::Execution, true}, {"Val", PT::Float, true, "0.0"}, {"Exec", PT::Execution, false}}});

    reg({"add_controller_pitch_input", "Add Controller Pitch Input", "Input", kFunc, "rotate-3d", false,
        {{"Exec", PT::Execution, true}, {"Val", PT::Float, true, "0.0"}, {"Exec", PT::Execution, false}}});

    // --- Timing ---
    reg({"timer_delay", "Delay", "Utilities", kFunc, "clock", false,
        {{"Exec", PT::Execution, true}, {"Duration", PT::Float, true, "1.0"}, {"Completed", PT::Execution, false}}});

    reg({"timer_set", "Set Timer by Event", "Utilities", kFunc, "clock", false,
        {{"Exec", PT::Execution, true}, {"Event", PT::Delegate, true}, {"Time", PT::Float, true, "1.0"}, {"Looping", PT::Boolean, true, "false"},
         {"Exec", PT::Execution, false}, {"Handle", PT::Integer, false}}});

    reg({"timer_clear", "Clear Timer by Handle", "Utilities", kFunc, "clock", false,
        {{"Exec", PT::Execution, true}, {"Handle", PT::Integer, true, "0"}, {"Exec", PT::Execution, false}}});

    reg({"timer_delta", "Get World Delta Seconds", "Utilities", kFunc, "clock", true,
        {{"Return", PT::Float, false}}});

    reg({"timeline", "Timeline", "Utilities", kFunc, "clock", false,
        {{"Play", PT::Execution, true}, {"PlayFromStart", PT::Execution, true}, {"Stop", PT::Execution, true},
         {"Reverse", PT::Execution, true}, {"ReverseFromStart", PT::Execution, true}, {"SetNewTime", PT::Execution, true},
         {"NewTime", PT::Float, true, "0.0"}, {"Length", PT::Float, true, "5.0"}, {"Loop", PT::Boolean, true, "false"},
         {"Update", PT::Execution, false}, {"Finished", PT::Execution, false},
         {"Value", PT::Float, false}, {"SequenceTime", PT::Float, false}, {"Direction", PT::String, false}}});


    // --- Physics / Character ---
    reg({"character_move", "Move Character Virtual", "Physics", kFunc, "running", false,
        {{"Exec", PT::Execution, true}, {"Target", PT::Object, true}, {"Velocity", PT::Vector3, true, "0,0,0"}, {"Speed", PT::Float, true, "0.0"}, {"DeltaTime", PT::Float, true, "0.0"},
         {"Exec", PT::Execution, false}}});

    reg({"character_jump", "Jump Character Virtual", "Physics", kFunc, "running", false,
        {{"Exec", PT::Execution, true}, {"Target", PT::Object, true}, {"JumpSpeed", PT::Float, true, "5.0"},
         {"Exec", PT::Execution, false}}});

    reg({"character_sprint", "Update Sprint & Stamina", "Physics", kFunc, "running", false,
        {{"Exec", PT::Execution, true}, {"Target", PT::Object, true}, {"WantsSprint", PT::Boolean, true, "false"}, {"IsMoving", PT::Boolean, true, "true"},
         {"WalkSpeed", PT::Float, true, "5.5"}, {"SprintSpeed", PT::Float, true, "9.5"}, {"DrainRate", PT::Float, true, "25.0"}, {"RegenRate", PT::Float, true, "20.0"}, {"DeltaTime", PT::Float, true, "0.0"},
         {"Exec", PT::Execution, false}, {"CurrentSpeed", PT::Float, false}, {"IsSprinting", PT::Boolean, false}, {"Stamina", PT::Float, false}, {"StaminaRatio", PT::Float, false}}});

    reg({"character_is_supported", "Is Character Grounded", "Physics", kFunc, "running", true,
        {{"Target", PT::Object, true}, {"Return", PT::Boolean, false}}});

    // --- Animation & Skeletal Mesh ---
    auto kAnim = glm::vec4{0.2f, 0.75f, 0.45f, 1.0f};

    reg({"anim_play", "Play Animation", "Animation", kAnim, "play", false,
        {{"Exec", PT::Execution, true}, {"Target", PT::Object, true}, {"AnimationPath", PT::String, true, ""}, {"Loop", PT::Boolean, true, "true"}, {"PlaybackSpeed", PT::Float, true, "1.0"},
         {"Exec", PT::Execution, false}}});

    reg({"anim_cross_fade", "Cross Fade Animation", "Animation", kAnim, "blend", false,
        {{"Exec", PT::Execution, true}, {"Target", PT::Object, true}, {"TargetAnimationPath", PT::String, true, ""}, {"BlendDuration", PT::Float, true, "0.25"}, {"Loop", PT::Boolean, true, "true"},
         {"Exec", PT::Execution, false}}});

    reg({"anim_set_blend_space", "Set BlendSpace Factor", "Animation", kAnim, "blend", false,
        {{"Exec", PT::Execution, true}, {"Target", PT::Object, true}, {"Factor", PT::Float, true, "0.0"},
         {"Exec", PT::Execution, false}}});

    reg({"anim_set_blend_space_2d", "Set 2D BlendSpace (Direction & Speed)", "Animation", kAnim, "blend", false,
        {{"Exec", PT::Execution, true}, {"Target", PT::Object, true}, {"Direction", PT::Float, true, "0.0"}, {"Speed", PT::Float, true, "0.0"},
         {"Exec", PT::Execution, false}}});

    reg({"anim_get_locomotion_state", "Get Locomotion State", "Animation", kAnim, "running", true,
        {{"Target", PT::Object, true}, {"StateName", PT::String, false}, {"Speed", PT::Float, false}, {"IsGrounded", PT::Boolean, false}, {"BlendFactor", PT::Float, false}}});


    // --- Casting & Conversions ---
    reg({"cast_to_int", "Cast to Integer", "Utilities|Casting", kFunc, "convert", true,
        {{"Value", PT::Wildcard, true}, {"Return", PT::Integer, false}}});

    reg({"cast_to_float", "Cast to Float", "Utilities|Casting", kFunc, "convert", true,
        {{"Value", PT::Wildcard, true}, {"Return", PT::Float, false}}});

    reg({"cast_to_string", "Cast to String", "Utilities|Casting", kFunc, "convert", true,
        {{"Value", PT::Wildcard, true}, {"Return", PT::String, false}}});

    reg({"cast_to_bool", "Cast to Boolean", "Utilities|Casting", kFunc, "convert", true,
        {{"Value", PT::Wildcard, true}, {"Return", PT::Boolean, false}}});

    reg({"vector3_to_vector2", "Vector3 to Vector2", "Math|Vector", kMath, "scissors", true,
        {{"Vector", PT::Vector3, true, "0,0,0"}, {"Result", PT::Vector2, false}}});

    reg({"vector2_to_vector3", "Vector2 to Vector3", "Math|Vector", kMath, "plus", true,
        {{"Vector", PT::Vector2, true, "0,0"}, {"Z", PT::Float, true, "0.0"}, {"Result", PT::Vector3, false}}});

    // --- Physics / Collision & Trigger Events ---
    reg({"event_collision_begin", "Event Collision Begin", "Events|Physics", kEvent, "zap", false,
        {{"Exec", PT::Execution, false}, {"OtherEntity", PT::Object, false}}});

    reg({"event_collision_end", "Event Collision End", "Events|Physics", kEvent, "zap", false,
        {{"Exec", PT::Execution, false}, {"OtherEntity", PT::Object, false}}});

    reg({"event_trigger_enter", "Event Trigger Enter", "Events|Physics", kEvent, "radio", false,
        {{"Exec", PT::Execution, false}, {"OtherEntity", PT::Object, false}}});

    reg({"event_trigger_exit", "Event Trigger Exit", "Events|Physics", kEvent, "radio", false,
        {{"Exec", PT::Execution, false}, {"OtherEntity", PT::Object, false}}});

    // --- Audio & Mixer Buses ---
    auto kAudio = glm::vec4{0.18f, 0.58f, 0.78f, 1.0f};
    reg({"audio_play_2d", "Play Sound 2D", "Audio", kAudio, "volume-2", false,
        {{"Exec", PT::Execution, true}, {"SoundPath", PT::String, true, ""}, {"Volume", PT::Float, true, "1.0"}, {"Loop", PT::Boolean, true, "false"}, {"Bus", PT::String, true, "SFX"},
         {"Exec", PT::Execution, false}, {"AudioEntity", PT::Object, false}}});

    reg({"audio_play_at", "Play Sound at Location", "Audio", kAudio, "volume-2", false,
        {{"Exec", PT::Execution, true}, {"SoundPath", PT::String, true, ""}, {"Location", PT::Vector3, true, "0,0,0"}, {"Volume", PT::Float, true, "1.0"}, {"MinDistance", PT::Float, true, "1.0"}, {"MaxDistance", PT::Float, true, "30.0"}, {"Bus", PT::String, true, "SFX"},
         {"Exec", PT::Execution, false}, {"AudioEntity", PT::Object, false}}});

    reg({"audio_play_music", "Play Music", "Audio", kAudio, "music", false,
        {{"Exec", PT::Execution, true}, {"SoundPath", PT::String, true, ""}, {"Volume", PT::Float, true, "0.7"}, {"Loop", PT::Boolean, true, "true"}, {"FadeIn", PT::Float, true, "0.0"}, {"Crossfade", PT::Boolean, true, "false"},
         {"Exec", PT::Execution, false}, {"AudioEntity", PT::Object, false}}});

    reg({"audio_crossfade_music", "Crossfade Music", "Audio", kAudio, "music", false,
        {{"Exec", PT::Execution, true}, {"SoundPath", PT::String, true, ""}, {"FadeDuration", PT::Float, true, "1.0"}, {"Volume", PT::Float, true, "0.7"}, {"Loop", PT::Boolean, true, "true"},
         {"Exec", PT::Execution, false}, {"AudioEntity", PT::Object, false}}});

    reg({"audio_stop_music", "Stop Music", "Audio", kAudio, "square", false,
        {{"Exec", PT::Execution, true}, {"FadeOut", PT::Float, true, "0.0"},
         {"Exec", PT::Execution, false}}});

    reg({"audio_pause", "Pause Sound", "Audio", kAudio, "pause", false,
        {{"Exec", PT::Execution, true}, {"Target", PT::Object, true},
         {"Exec", PT::Execution, false}}});

    reg({"audio_resume", "Resume Sound", "Audio", kAudio, "play", false,
        {{"Exec", PT::Execution, true}, {"Target", PT::Object, true},
         {"Exec", PT::Execution, false}}});

    reg({"audio_stop", "Stop Sound", "Audio", kAudio, "square", false,
        {{"Exec", PT::Execution, true}, {"Target", PT::Object, true}, {"FadeOut", PT::Float, true, "0.0"},
         {"Exec", PT::Execution, false}}});

    reg({"audio_set_bus_volume", "Set Audio Bus Volume", "Audio|Mixer", kAudio, "sliders", false,
        {{"Exec", PT::Execution, true}, {"Bus", PT::String, true, "SFX"}, {"Volume", PT::Float, true, "1.0"},
         {"Exec", PT::Execution, false}}});

    reg({"audio_get_bus_volume", "Get Audio Bus Volume", "Audio|Mixer", kAudio, "sliders", true,
        {{"Bus", PT::String, true, "SFX"}, {"Volume", PT::Float, false}}});

    reg({"audio_set_bus_muted", "Set Audio Bus Muted", "Audio|Mixer", kAudio, "volume-x", false,
        {{"Exec", PT::Execution, true}, {"Bus", PT::String, true, "SFX"}, {"Muted", PT::Boolean, true, "false"},
         {"Exec", PT::Execution, false}}});

    reg({"audio_is_bus_muted", "Is Audio Bus Muted", "Audio|Mixer", kAudio, "volume-x", true,
        {{"Bus", PT::String, true, "SFX"}, {"Muted", PT::Boolean, false}}});

    reg({"audio_pause_bus", "Pause Audio Bus", "Audio|Mixer", kAudio, "pause", false,
        {{"Exec", PT::Execution, true}, {"Bus", PT::String, true, "SFX"},
         {"Exec", PT::Execution, false}}});

    reg({"audio_resume_bus", "Resume Audio Bus", "Audio|Mixer", kAudio, "play", false,
        {{"Exec", PT::Execution, true}, {"Bus", PT::String, true, "SFX"},
         {"Exec", PT::Execution, false}}});

    // --- UI / IGUI & Focus Navigation ---
    auto kUI = glm::vec4{0.25f, 0.55f, 0.9f, 1.0f};
    reg({"ui_set_visible", "Set UI Widget Visible", "UI", kUI, "eye", false,
        {{"Exec", PT::Execution, true}, {"Target", PT::Object, true}, {"WidgetName", PT::String, true, ""}, {"Visible", PT::Boolean, true, "true"},
         {"Exec", PT::Execution, false}}});

    reg({"ui_is_visible", "Is UI Widget Visible", "UI", kUI, "eye", true,
        {{"Target", PT::Object, true}, {"WidgetName", PT::String, true, ""}, {"Visible", PT::Boolean, false}}});

    reg({"ui_set_text", "Set UI Text", "UI", kUI, "type", false,
        {{"Exec", PT::Execution, true}, {"Target", PT::Object, true}, {"WidgetName", PT::String, true, ""}, {"Text", PT::String, true, ""},
         {"Exec", PT::Execution, false}}});

    reg({"ui_set_value", "Set UI Value", "UI", kUI, "sliders", false,
        {{"Exec", PT::Execution, true}, {"Target", PT::Object, true}, {"WidgetName", PT::String, true, ""}, {"Value", PT::Float, true, "0.0"},
         {"Exec", PT::Execution, false}}});

    reg({"ui_get_value", "Get UI Value", "UI", kUI, "sliders", true,
        {{"Target", PT::Object, true}, {"WidgetName", PT::String, true, ""}, {"Value", PT::Float, false}}});

    reg({"ui_set_focus", "Set UI Focus", "UI|Navigation", kUI, "crosshair", false,
        {{"Exec", PT::Execution, true}, {"WidgetName", PT::String, true, ""},
         {"Exec", PT::Execution, false}, {"Success", PT::Boolean, false}}});

    reg({"ui_navigate", "Navigate UI Focus", "UI|Navigation", kUI, "compass", false,
        {{"Exec", PT::Execution, true}, {"Direction", PT::String, true, "Down"},
         {"Exec", PT::Execution, false}, {"Success", PT::Boolean, false}}});

    reg({"ui_submit", "Submit Focused UI", "UI|Navigation", kUI, "check", false,
        {{"Exec", PT::Execution, true},
         {"Exec", PT::Execution, false}, {"Handled", PT::Boolean, false}}});

    reg({"ui_get_focused", "Get Focused UI Widget", "UI|Navigation", kUI, "crosshair", true,
        {{"WidgetName", PT::String, false}}});

    // --- Materials & Timed Hit-Flash ---
    auto kVFX = glm::vec4{0.82f, 0.35f, 0.55f, 1.0f};
    reg({"material_apply", "Apply Material", "Rendering|Material", kVFX, "layers", false,
        {{"Exec", PT::Execution, true}, {"Target", PT::Object, true}, {"MaterialPath", PT::String, true, ""},
         {"Exec", PT::Execution, false}, {"Success", PT::Boolean, false}}});

    reg({"material_set_color", "Set Material Color", "Rendering|Material", kVFX, "palette", false,
        {{"Exec", PT::Execution, true}, {"Target", PT::Object, true}, {"ParamName", PT::String, true, "AlbedoColor"}, {"Color", PT::Color, true, "1,1,1,1"},
         {"Exec", PT::Execution, false}}});

    reg({"material_set_scalar", "Set Material Scalar", "Rendering|Material", kVFX, "sliders", false,
        {{"Exec", PT::Execution, true}, {"Target", PT::Object, true}, {"ParamName", PT::String, true, ""}, {"Value", PT::Float, true, "0.0"},
         {"Exec", PT::Execution, false}}});

    reg({"material_get_scalar", "Get Material Scalar", "Rendering|Material", kVFX, "sliders", true,
        {{"Target", PT::Object, true}, {"ParamName", PT::String, true, ""}, {"Default", PT::Float, true, "0.0"}, {"Value", PT::Float, false}}});

    reg({"material_set_hit_flash", "Set Material Hit Flash", "Rendering|Material", kVFX, "zap", false,
        {{"Exec", PT::Execution, true}, {"Target", PT::Object, true}, {"Amount", PT::Float, true, "1.0"}, {"Color", PT::Color, true, "1,1,1,1"},
         {"Exec", PT::Execution, false}}});

    reg({"material_trigger_hit_flash", "Trigger Material Hit Flash", "Rendering|Material", kVFX, "zap", false,
        {{"Exec", PT::Execution, true}, {"Target", PT::Object, true}, {"Duration", PT::Float, true, "0.25"}, {"Intensity", PT::Float, true, "2.0"}, {"Color", PT::Color, true, "1,1,1,1"},
         {"Exec", PT::Execution, false}}});

    // --- VFX, Camera & Lights ---
    reg({"particle_burst", "Spawn Particle Burst", "Rendering|VFX", kVFX, "sparkles", false,
        {{"Exec", PT::Execution, true}, {"Preset", PT::String, true, "Sparks"}, {"Location", PT::Vector3, true, "0,0,0"}, {"Color", PT::Color, true, "1,1,1,1"}, {"Count", PT::Integer, true, "120"}, {"Duration", PT::Float, true, "0.65"},
         {"Exec", PT::Execution, false}, {"EmitterEntity", PT::Object, false}}});

    reg({"camera_get_main", "Get Main Camera", "Camera", kFunc, "camera", true,
        {{"Camera", PT::Object, false}}});

    reg({"camera_set_fov", "Set Camera FOV", "Camera", kFunc, "camera", false,
        {{"Exec", PT::Execution, true}, {"Target", PT::Object, true}, {"FOV", PT::Float, true, "60.0"},
         {"Exec", PT::Execution, false}}});

    reg({"camera_shake", "Trigger Camera Shake", "Camera", kFunc, "activity", false,
        {{"Exec", PT::Execution, true}, {"Intensity", PT::Float, true, "0.25"}, {"Duration", PT::Float, true, "0.28"},
         {"Exec", PT::Execution, false}}});

    reg({"camera_set_spring_arm_angles", "Set Spring Arm Angles", "Camera", kFunc, "camera", false,
        {{"Exec", PT::Execution, true}, {"Target", PT::Object, true}, {"Yaw", PT::Float, true, "0.0"}, {"Pitch", PT::Float, true, "0.0"},
         {"Exec", PT::Execution, false}}});

    reg({"light_set_color", "Set Light Color", "Rendering|Lights", kVFX, "sun", false,
        {{"Exec", PT::Execution, true}, {"Target", PT::Object, true}, {"Color", PT::Color, true, "1,1,1,1"},
         {"Exec", PT::Execution, false}}});

    reg({"light_set_intensity", "Set Light Intensity", "Rendering|Lights", kVFX, "sun", false,
        {{"Exec", PT::Execution, true}, {"Target", PT::Object, true}, {"Intensity", PT::Float, true, "1.0"},
         {"Exec", PT::Execution, false}}});

    reg({"light_set_radius", "Set Light Radius", "Rendering|Lights", kVFX, "sun", false,
        {{"Exec", PT::Execution, true}, {"Target", PT::Object, true}, {"Radius", PT::Float, true, "5.0"},
         {"Exec", PT::Execution, false}}});

    // --- Extended Physics & Queries ---
    reg({"physics_add_force", "Add Force", "Physics", kFunc, "wind", false,
        {{"Exec", PT::Execution, true}, {"Target", PT::Object, true}, {"Force", PT::Vector3, true, "0,0,0"},
         {"Exec", PT::Execution, false}}});

    reg({"physics_add_torque", "Add Torque", "Physics", kFunc, "rotate-cw", false,
        {{"Exec", PT::Execution, true}, {"Target", PT::Object, true}, {"Torque", PT::Vector3, true, "0,0,0"},
         {"Exec", PT::Execution, false}}});

    reg({"physics_apply_impulse", "Apply Linear Impulse", "Physics", kFunc, "zap", false,
        {{"Exec", PT::Execution, true}, {"Target", PT::Object, true}, {"Impulse", PT::Vector3, true, "0,0,0"},
         {"Exec", PT::Execution, false}}});

    reg({"physics_set_linear_velocity", "Set Linear Velocity", "Physics", kFunc, "move", false,
        {{"Exec", PT::Execution, true}, {"Target", PT::Object, true}, {"Velocity", PT::Vector3, true, "0,0,0"},
         {"Exec", PT::Execution, false}}});

    reg({"physics_get_linear_velocity", "Get Linear Velocity", "Physics", kFunc, "move", true,
        {{"Target", PT::Object, true}, {"Velocity", PT::Vector3, false}}});

    reg({"physics_teleport", "Teleport Physics Body", "Physics", kFunc, "navigation", false,
        {{"Exec", PT::Execution, true}, {"Target", PT::Object, true}, {"Location", PT::Vector3, true, "0,0,0"}, {"ResetVelocity", PT::Boolean, true, "false"},
         {"Exec", PT::Execution, false}}});

    reg({"physics_is_grounded", "Is Physics Entity Grounded", "Physics", kFunc, "arrow-down", true,
        {{"Target", PT::Object, true}, {"Grounded", PT::Boolean, false}}});

    reg({"physics_raycast", "Physics Raycast", "Physics|Queries", kFunc, "crosshair", false,
        {{"Exec", PT::Execution, true}, {"Origin", PT::Vector3, true, "0,0,0"}, {"Direction", PT::Vector3, true, "0,-1,0"}, {"Distance", PT::Float, true, "100.0"}, {"IgnoreTarget", PT::Object, true},
         {"Exec", PT::Execution, false}, {"Hit", PT::Boolean, false}, {"HitEntity", PT::Object, false}, {"HitLocation", PT::Vector3, false}, {"HitNormal", PT::Vector3, false}, {"HitDistance", PT::Float, false}}});

    reg({"physics_overlap_sphere", "Physics Overlap Sphere", "Physics|Queries", kFunc, "circle", false,
        {{"Exec", PT::Execution, true}, {"Center", PT::Vector3, true, "0,0,0"}, {"Radius", PT::Float, true, "5.0"},
         {"Exec", PT::Execution, false}, {"HitEntities", PT::Array, false}, {"FirstHit", PT::Object, false}, {"Count", PT::Integer, false}}});

    reg({"physics_set_friction", "Set Physics Friction", "Physics", kFunc, "sliders", false,
        {{"Exec", PT::Execution, true}, {"Target", PT::Object, true}, {"Friction", PT::Float, true, "0.5"},
         {"Exec", PT::Execution, false}}});

    reg({"physics_set_restitution", "Set Physics Restitution", "Physics", kFunc, "sliders", false,
        {{"Exec", PT::Execution, true}, {"Target", PT::Object, true}, {"Restitution", PT::Float, true, "0.0"},
         {"Exec", PT::Execution, false}}});

    // --- Scene, Cursor & Gamepad Input ---
    reg({"scene_set_paused", "Set Scene Paused", "Scene", kFunc, "pause", false,
        {{"Exec", PT::Execution, true}, {"Paused", PT::Boolean, true, "true"},
         {"Exec", PT::Execution, false}}});

    reg({"scene_is_paused", "Is Scene Paused", "Scene", kFunc, "pause", true,
        {{"Paused", PT::Boolean, false}}});

    reg({"scene_load_level", "Load Level", "Scene", kFunc, "folder-open", false,
        {{"Exec", PT::Execution, true}, {"LevelPath", PT::String, true, ""},
         {"Exec", PT::Execution, false}, {"Success", PT::Boolean, false}}});

    reg({"input_gamepad_button_pressed", "Is Gamepad Button Pressed", "Input|Gamepad", kFunc, "gamepad-2", true,
        {{"GamepadId", PT::Integer, true, "0"}, {"Button", PT::Integer, true, "0"}, {"Pressed", PT::Boolean, false}}});

    reg({"input_gamepad_axis", "Get Gamepad Axis", "Input|Gamepad", kFunc, "gamepad-2", true,
        {{"GamepadId", PT::Integer, true, "0"}, {"Axis", PT::Integer, true, "0"}, {"Value", PT::Float, false}}});

    reg({"input_set_cursor_locked", "Set Cursor Locked", "Input|Mouse", kFunc, "mouse-pointer", false,
        {{"Exec", PT::Execution, true}, {"Locked", PT::Boolean, true, "true"},
         {"Exec", PT::Execution, false}}});

    reg({"input_is_cursor_locked", "Is Cursor Locked", "Input|Mouse", kFunc, "mouse-pointer", true,
        {{"Locked", PT::Boolean, false}}});
}

// --- Material nodes ---

NodeRegistry<MaterialDomain>::NodeRegistry() {
    auto kMath    = glm::vec4{0.78f,0.15f,0.15f,1.0f};
    auto kConst   = glm::vec4{0.15f,0.58f,0.15f,1.0f};
    auto kTex     = glm::vec4{0.15f,0.15f,0.78f,1.0f};
    auto kMFunc   = glm::vec4{0.78f,0.15f,0.58f,1.0f};
    auto kVec     = glm::vec4{0.78f,0.78f,0.15f,1.0f};
    auto kParam   = glm::vec4{0.78f,0.45f,0.15f,1.0f};

    Register({"ConstantFloat",    "Constant",         "Constants",  kConst, "", false, {{"Value", PT::Float, false}}},
        MakeFactory<MaterialDomain>({"ConstantFloat",    "Constant",         "Constants",  kConst, "", false, {{"Value", PT::Float, false}}}));
    Register({"Constant2Vector",  "Constant2Vector",  "Constants",  kConst, "", false, {{"Value", PT::Vector2, false}}},
        MakeFactory<MaterialDomain>({"Constant2Vector",  "Constant2Vector",  "Constants",  kConst, "", false, {{"Value", PT::Vector2, false}}}));
    Register({"Constant3Vector",  "Constant3Vector",  "Constants",  kConst, "", false, {{"Value", PT::Vector3, false}}},
        MakeFactory<MaterialDomain>({"Constant3Vector",  "Constant3Vector",  "Constants",  kConst, "", false, {{"Value", PT::Vector3, false}}}));
    Register({"Constant4Vector",  "Constant4Vector",  "Constants",  kConst, "", false, {{"Value", PT::Vector4, false}}},
        MakeFactory<MaterialDomain>({"Constant4Vector",  "Constant4Vector",  "Constants",  kConst, "", false, {{"Value", PT::Vector4, false}}}));

    // UE5-style green header for Material Output node
    auto kOutput  = glm::vec4{0.15f,0.45f,0.15f,1.0f};

    Register({"MaterialOutput",   "Material Output",  "Material",  kOutput, "", false, {
        {"BaseColor", PT::Vector3, true}, {"Metallic", PT::Float, true, "0.0"},
        {"Specular", PT::Float, true, "0.5"},
        {"Roughness", PT::Float, true, "0.5"}, {"Normal", PT::Vector3, true},
        {"Emissive Color", PT::Vector3, true},
        {"Subsurface Color", PT::Vector3, true},
        {"ClearCoat", PT::Float, true, "0.0"},
        {"ClearCoatRoughness", PT::Float, true, "0.0"},
        {"AmbientOcclusion", PT::Float, true, "1.0"},
        {"Refraction", PT::Float, true, "1.0"},
        {"World Position Offset", PT::Vector3, true},
        {"Pixel Depth Offset", PT::Float, true, "0.0"},
        {"Opacity", PT::Float, true, "1.0"}, {"OpacityMask", PT::Float, true, "1.0"}
    }},
        MakeFactory<MaterialDomain>({"MaterialOutput",   "Material Output",  "Material",  kOutput, "", false, {
        {"BaseColor", PT::Vector3, true}, {"Metallic", PT::Float, true, "0.0"},
        {"Specular", PT::Float, true, "0.5"},
        {"Roughness", PT::Float, true, "0.5"}, {"Normal", PT::Vector3, true},
        {"Emissive Color", PT::Vector3, true},
        {"Subsurface Color", PT::Vector3, true},
        {"ClearCoat", PT::Float, true, "0.0"},
        {"ClearCoatRoughness", PT::Float, true, "0.0"},
        {"AmbientOcclusion", PT::Float, true, "1.0"},
        {"Refraction", PT::Float, true, "1.0"},
        {"World Position Offset", PT::Vector3, true},
        {"Pixel Depth Offset", PT::Float, true, "0.0"},
        {"Opacity", PT::Float, true, "1.0"}, {"OpacityMask", PT::Float, true, "1.0"}
    }}));

    Register({"Add",        "Add",        "Math", kMath, "", true, {{"A", PT::Float, true, "0.0"},{"B", PT::Float, true, "0.0"},{"Result", PT::Float, false}}},
        MakeFactory<MaterialDomain>({"Add",        "Add",        "Math", kMath, "", true, {{"A", PT::Float, true, "0.0"},{"B", PT::Float, true, "0.0"},{"Result", PT::Float, false}}}));
    Register({"Subtract",   "Subtract",   "Math", kMath, "", true, {{"A", PT::Float, true, "0.0"},{"B", PT::Float, true, "0.0"},{"Result", PT::Float, false}}},
        MakeFactory<MaterialDomain>({"Subtract",   "Subtract",   "Math", kMath, "", true, {{"A", PT::Float, true, "0.0"},{"B", PT::Float, true, "0.0"},{"Result", PT::Float, false}}}));
    Register({"Multiply",   "Multiply",   "Math", kMath, "", true, {{"A", PT::Float, true, "0.0"},{"B", PT::Float, true, "0.0"},{"Result", PT::Float, false}}},
        MakeFactory<MaterialDomain>({"Multiply",   "Multiply",   "Math", kMath, "", true, {{"A", PT::Float, true, "0.0"},{"B", PT::Float, true, "0.0"},{"Result", PT::Float, false}}}));
    Register({"Divide",     "Divide",     "Math", kMath, "", true, {{"A", PT::Float, true, "0.0"},{"B", PT::Float, true, "1.0"},{"Result", PT::Float, false}}},
        MakeFactory<MaterialDomain>({"Divide",     "Divide",     "Math", kMath, "", true, {{"A", PT::Float, true, "0.0"},{"B", PT::Float, true, "1.0"},{"Result", PT::Float, false}}}));
    Register({"Power",      "Power",      "Math", kMath, "", true, {{"Base", PT::Float, true, "1.0"},{"Exp", PT::Float, true, "2.0"},{"Result", PT::Float, false}}},
        MakeFactory<MaterialDomain>({"Power",      "Power",      "Math", kMath, "", true, {{"Base", PT::Float, true, "1.0"},{"Exp", PT::Float, true, "2.0"},{"Result", PT::Float, false}}}));
    Register({"Saturate",   "Saturate",   "Math", kMath, "", true, {{"Value", PT::Float, true, "0.0"},{"Result", PT::Float, false}}},
        MakeFactory<MaterialDomain>({"Saturate",   "Saturate",   "Math", kMath, "", true, {{"Value", PT::Float, true, "0.0"},{"Result", PT::Float, false}}}));
    Register({"Clamp",      "Clamp",      "Math", kMath, "", true, {{"Value", PT::Float, true, "0.0"},{"Min", PT::Float, true, "0.0"},{"Max", PT::Float, true, "1.0"},{"Result", PT::Float, false}}},
        MakeFactory<MaterialDomain>({"Clamp",      "Clamp",      "Math", kMath, "", true, {{"Value", PT::Float, true, "0.0"},{"Min", PT::Float, true, "0.0"},{"Max", PT::Float, true, "1.0"},{"Result", PT::Float, false}}}));
    Register({"Abs",        "Abs",        "Math", kMath, "", true, {{"Value", PT::Float, true, "0.0"},{"Result", PT::Float, false}}},
        MakeFactory<MaterialDomain>({"Abs",        "Abs",        "Math", kMath, "", true, {{"Value", PT::Float, true, "0.0"},{"Result", PT::Float, false}}}));
    Register({"Lerp",       "Lerp",       "Math", kMath, "", true, {{"A", PT::Float, true, "0.0"},{"B", PT::Float, true, "1.0"},{"Alpha", PT::Float, true, "0.5"},{"Result", PT::Float, false}}},
        MakeFactory<MaterialDomain>({"Lerp",       "Lerp",       "Math", kMath, "", true, {{"A", PT::Float, true, "0.0"},{"B", PT::Float, true, "1.0"},{"Alpha", PT::Float, true, "0.5"},{"Result", PT::Float, false}}}));
    Register({"OneMinus",   "OneMinus",   "Math", kMath, "", true, {{"Value", PT::Float, true, "0.0"},{"Result", PT::Float, false}}},
        MakeFactory<MaterialDomain>({"OneMinus",   "OneMinus",   "Math", kMath, "", true, {{"Value", PT::Float, true, "0.0"},{"Result", PT::Float, false}}}));

    Register({"Dot",           "Dot Product",    "Vector Ops", kVec, "", true, {{"A", PT::Vector3, true, "0,0,0"},{"B", PT::Vector3, true, "0,0,0"},{"Result", PT::Float, false}}},
        MakeFactory<MaterialDomain>({"Dot",           "Dot Product",    "Vector Ops", kVec, "", true, {{"A", PT::Vector3, true, "0,0,0"},{"B", PT::Vector3, true, "0,0,0"},{"Result", PT::Float, false}}}));
    Register({"Normalize",     "Normalize",      "Vector Ops", kVec, "", true, {{"Vector", PT::Vector3, true, "0,0,1"},{"Result", PT::Vector3, false}}},
        MakeFactory<MaterialDomain>({"Normalize",     "Normalize",      "Vector Ops", kVec, "", true, {{"Vector", PT::Vector3, true, "0,0,1"},{"Result", PT::Vector3, false}}}));
    Register({"Cross",         "Cross Product",  "Vector Ops", kVec, "", true, {{"A", PT::Vector3, true, "0,0,0"},{"B", PT::Vector3, true, "0,0,0"},{"Result", PT::Vector3, false}}},
        MakeFactory<MaterialDomain>({"Cross",         "Cross Product",  "Vector Ops", kVec, "", true, {{"A", PT::Vector3, true, "0,0,0"},{"B", PT::Vector3, true, "0,0,0"},{"Result", PT::Vector3, false}}}));
    Register({"ComponentMask", "Component Mask", "Vector Ops", kVec, "", true, {{"Input", PT::Vector4, true, "0,0,0,1"},{"R", PT::Boolean, true, "1"},{"G", PT::Boolean, true, "1"},{"B", PT::Boolean, true, "0"},{"A", PT::Boolean, true, "0"},{"Result", PT::Vector4, false}}},
        MakeFactory<MaterialDomain>({"ComponentMask", "Component Mask", "Vector Ops", kVec, "", true, {{"Input", PT::Vector4, true, "0,0,0,1"},{"R", PT::Boolean, true, "1"},{"G", PT::Boolean, true, "1"},{"B", PT::Boolean, true, "0"},{"A", PT::Boolean, true, "0"},{"Result", PT::Vector4, false}}}));
    Register({"AppendVector",  "Append",         "Vector Ops", kVec, "", true, {{"A", PT::Float, true, "0.0"},{"B", PT::Float, true, "0.0"},{"Result", PT::Vector4, false}}},
        MakeFactory<MaterialDomain>({"AppendVector",  "Append",         "Vector Ops", kVec, "", true, {{"A", PT::Float, true, "0.0"},{"B", PT::Float, true, "0.0"},{"Result", PT::Vector4, false}}}));

    Register({"TextureSample", "Texture Sample", "Textures", kTex, "", false, {{"UVs", PT::Vector2, true, "0,0"},{"Texture", PT::Object, true},{"RGBA", PT::Vector4, false},{"RGB", PT::Vector3, false},{"R", PT::Float, false},{"G", PT::Float, false},{"B", PT::Float, false},{"A", PT::Float, false}}},
        MakeFactory<MaterialDomain>({"TextureSample", "Texture Sample", "Textures", kTex, "", false, {{"UVs", PT::Vector2, true, "0,0"},{"Texture", PT::Object, true},{"RGBA", PT::Vector4, false},{"RGB", PT::Vector3, false},{"R", PT::Float, false},{"G", PT::Float, false},{"B", PT::Float, false},{"A", PT::Float, false}}}));
    Register({"NormalMapSample", "Normal Map Sample", "Textures", kTex, "", false, {{"UVs", PT::Vector2, true, "0,0"},{"Texture", PT::Object, true},{"RGBA", PT::Vector4, false},{"RGB", PT::Vector3, false},{"Normal", PT::Vector3, false},{"R", PT::Float, false},{"G", PT::Float, false},{"B", PT::Float, false},{"A", PT::Float, false}}},
        MakeFactory<MaterialDomain>({"NormalMapSample", "Normal Map Sample", "Textures", kTex, "", false, {{"UVs", PT::Vector2, true, "0,0"},{"Texture", PT::Object, true},{"RGBA", PT::Vector4, false},{"RGB", PT::Vector3, false},{"Normal", PT::Vector3, false},{"R", PT::Float, false},{"G", PT::Float, false},{"B", PT::Float, false},{"A", PT::Float, false}}}));

    Register({"TextureObject", "Texture Object", "Textures", kTex, "", false, {{"Default", PT::Object, true, ""},{"Texture", PT::Object, false}}},
        MakeFactory<MaterialDomain>({"TextureObject", "Texture Object", "Textures", kTex, "", false, {{"Default", PT::Object, true, ""},{"Texture", PT::Object, false}}}));

    Register({"Fresnel",       "Fresnel",      "Material", kMFunc, "", true, {{"Normal", PT::Vector3, true, "0,0,1"},{"Power", PT::Float, true, "5.0"},{"Result", PT::Float, false}}},
        MakeFactory<MaterialDomain>({"Fresnel",       "Fresnel",      "Material", kMFunc, "", true, {{"Normal", PT::Vector3, true, "0,0,1"},{"Power", PT::Float, true, "5.0"},{"Result", PT::Float, false}}}));
    Register({"Desaturation",  "Desaturation", "Material", kMFunc, "", true, {{"Color", PT::Vector3, true, "0,0,0"},{"Fraction", PT::Float, true, "1.0"},{"Result", PT::Vector3, false}}},
        MakeFactory<MaterialDomain>({"Desaturation",  "Desaturation", "Material", kMFunc, "", true, {{"Color", PT::Vector3, true, "0,0,0"},{"Fraction", PT::Float, true, "1.0"},{"Result", PT::Vector3, false}}}));
    Register({"Time",          "Time",         "Material", kMFunc, "", true, {{"Time", PT::Float, false}}},
        MakeFactory<MaterialDomain>({"Time",          "Time",         "Material", kMFunc, "", true, {{"Time", PT::Float, false}}}));

    Register({"WorldPosition",     "World Position",       "Material", kMFunc, "", true, {{"Position", PT::Vector3, false}}},
        MakeFactory<MaterialDomain>({"WorldPosition",     "World Position",       "Material", kMFunc, "", true, {{"Position", PT::Vector3, false}}}));
    Register({"VertexNormalWS",    "VertexNormalWS",       "Material", kMFunc, "", true, {{"Normal", PT::Vector3, false}}},
        MakeFactory<MaterialDomain>({"VertexNormalWS",    "VertexNormalWS",       "Material", kMFunc, "", true, {{"Normal", PT::Vector3, false}}}));
    Register({"CameraPositionWS",  "CameraPositionWS",     "Material", kMFunc, "", true, {{"Position", PT::Vector3, false}}},
        MakeFactory<MaterialDomain>({"CameraPositionWS",  "CameraPositionWS",     "Material", kMFunc, "", true, {{"Position", PT::Vector3, false}}}));
    Register({"CameraVectorWS",    "CameraVectorWS",       "Material", kMFunc, "", true, {{"Vector", PT::Vector3, false}}},
        MakeFactory<MaterialDomain>({"CameraVectorWS",    "CameraVectorWS",       "Material", kMFunc, "", true, {{"Vector", PT::Vector3, false}}}));

    Register({"ScalarParameter", "Scalar Parameter", "Parameters", kParam, "", false, {{"Value", PT::Float, false},{"Default", PT::Float, true, "0.0"}}},
        MakeFactory<MaterialDomain>({"ScalarParameter", "Scalar Parameter", "Parameters", kParam, "", false, {{"Value", PT::Float, false},{"Default", PT::Float, true, "0.0"}}}));
    Register({"VectorParameter", "Vector Parameter", "Parameters", kParam, "", false, {{"Value", PT::Vector3, false},{"Default", PT::Vector3, true, "0,0,0"}}},
        MakeFactory<MaterialDomain>({"VectorParameter", "Vector Parameter", "Parameters", kParam, "", false, {{"Value", PT::Vector3, false},{"Default", PT::Vector3, true, "0,0,0"}}}));

    Register({"Texture2DParameter", "Texture2D Parameter", "Parameters", kParam, "", false, {{"Default", PT::Object, true, ""},{"Texture", PT::Object, false}}},
        MakeFactory<MaterialDomain>({"Texture2DParameter", "Texture2D Parameter", "Parameters", kParam, "", false, {{"Default", PT::Object, true, ""},{"Texture", PT::Object, false}}}));

    // Additional Math nodes (UE5 parity)
    Register({"Sine",       "Sine",       "Math", kMath, "", true, {{"Value", PT::Float, true, "0.0"},{"Result", PT::Float, false}}},
        MakeFactory<MaterialDomain>({"Sine",       "Sine",       "Math", kMath, "", true, {{"Value", PT::Float, true, "0.0"},{"Result", PT::Float, false}}}));
    Register({"Cosine",     "Cosine",     "Math", kMath, "", true, {{"Value", PT::Float, true, "0.0"},{"Result", PT::Float, false}}},
        MakeFactory<MaterialDomain>({"Cosine",     "Cosine",     "Math", kMath, "", true, {{"Value", PT::Float, true, "0.0"},{"Result", PT::Float, false}}}));
    Register({"Floor",      "Floor",      "Math", kMath, "", true, {{"Value", PT::Float, true, "0.0"},{"Result", PT::Float, false}}},
        MakeFactory<MaterialDomain>({"Floor",      "Floor",      "Math", kMath, "", true, {{"Value", PT::Float, true, "0.0"},{"Result", PT::Float, false}}}));
    Register({"Ceil",       "Ceil",       "Math", kMath, "", true, {{"Value", PT::Float, true, "0.0"},{"Result", PT::Float, false}}},
        MakeFactory<MaterialDomain>({"Ceil",       "Ceil",       "Math", kMath, "", true, {{"Value", PT::Float, true, "0.0"},{"Result", PT::Float, false}}}));
    Register({"Frac",       "Frac",       "Math", kMath, "", true, {{"Value", PT::Float, true, "0.0"},{"Result", PT::Float, false}}},
        MakeFactory<MaterialDomain>({"Frac",       "Frac",       "Math", kMath, "", true, {{"Value", PT::Float, true, "0.0"},{"Result", PT::Float, false}}}));
    Register({"SmoothStep", "SmoothStep", "Math", kMath, "", true, {{"Min", PT::Float, true, "0.0"},{"Max", PT::Float, true, "1.0"},{"Value", PT::Float, true, "0.5"},{"Result", PT::Float, false}}},
        MakeFactory<MaterialDomain>({"SmoothStep", "SmoothStep", "Math", kMath, "", true, {{"Min", PT::Float, true, "0.0"},{"Max", PT::Float, true, "1.0"},{"Value", PT::Float, true, "0.5"},{"Result", PT::Float, false}}}));
    Register({"Min",        "Min",        "Math", kMath, "", true, {{"A", PT::Float, true, "0.0"},{"B", PT::Float, true, "1.0"},{"Result", PT::Float, false}}},
        MakeFactory<MaterialDomain>({"Min",        "Min",        "Math", kMath, "", true, {{"A", PT::Float, true, "0.0"},{"B", PT::Float, true, "1.0"},{"Result", PT::Float, false}}}));
    Register({"Max",        "Max",        "Math", kMath, "", true, {{"A", PT::Float, true, "0.0"},{"B", PT::Float, true, "1.0"},{"Result", PT::Float, false}}},
        MakeFactory<MaterialDomain>({"Max",        "Max",        "Math", kMath, "", true, {{"A", PT::Float, true, "0.0"},{"B", PT::Float, true, "1.0"},{"Result", PT::Float, false}}}));

    // Texture/UV nodes
    Register({"TextureCoordinate", "Texture Coordinate", "Textures", kTex, "", true, {{"UV", PT::Vector2, false}}},
        MakeFactory<MaterialDomain>({"TextureCoordinate", "Texture Coordinate", "Textures", kTex, "", true, {{"UV", PT::Vector2, false}}}));
    Register({"Panner",     "Panner",     "Textures", kTex, "", true, {{"Coordinate", PT::Vector2, true, "0,0"},{"Time", PT::Float, true, "0.0"},{"Speed X", PT::Float, true, "0.0"},{"Speed Y", PT::Float, true, "0.0"},{"Result", PT::Vector2, false}}},
        MakeFactory<MaterialDomain>({"Panner",     "Panner",     "Textures", kTex, "", true, {{"Coordinate", PT::Vector2, true, "0,0"},{"Time", PT::Float, true, "0.0"},{"Speed X", PT::Float, true, "0.0"},{"Speed Y", PT::Float, true, "0.0"},{"Result", PT::Vector2, false}}}));

    // Utility
    Register({"MakeFloat3",  "Make Float3",  "Utility", kVec, "", true, {{"R", PT::Float, true, "0.0"},{"G", PT::Float, true, "0.0"},{"B", PT::Float, true, "0.0"},{"Result", PT::Vector3, false}}},
        MakeFactory<MaterialDomain>({"MakeFloat3",  "Make Float3",  "Utility", kVec, "", true, {{"R", PT::Float, true, "0.0"},{"G", PT::Float, true, "0.0"},{"B", PT::Float, true, "0.0"},{"Result", PT::Vector3, false}}}));
    Register({"MakeFloat4",  "Make Float4",  "Utility", kVec, "", true, {{"R", PT::Float, true, "0.0"},{"G", PT::Float, true, "0.0"},{"B", PT::Float, true, "0.0"},{"A", PT::Float, true, "1.0"},{"Result", PT::Vector4, false}}},
        MakeFactory<MaterialDomain>({"MakeFloat4",  "Make Float4",  "Utility", kVec, "", true, {{"R", PT::Float, true, "0.0"},{"G", PT::Float, true, "0.0"},{"B", PT::Float, true, "0.0"},{"A", PT::Float, true, "1.0"},{"Result", PT::Vector4, false}}}));

    // UE5 Feature Parity Nodes
    Register({"StaticSwitchParameter", "Static Switch Parameter", "Parameters", kParam, "", false, {{"True", PT::Float, true, "1.0"},{"False", PT::Float, true, "0.0"},{"Default", PT::Boolean, true, "false"},{"Result", PT::Float, false},{"Value", PT::Boolean, false}}},
        MakeFactory<MaterialDomain>({"StaticSwitchParameter", "Static Switch Parameter", "Parameters", kParam, "", false, {{"True", PT::Float, true, "1.0"},{"False", PT::Float, true, "0.0"},{"Default", PT::Boolean, true, "false"},{"Result", PT::Float, false},{"Value", PT::Boolean, false}}}));
    Register({"StaticSwitch", "Static Switch", "Utility", kVec, "", true, {{"True", PT::Float, true, "1.0"},{"False", PT::Float, true, "0.0"},{"Value", PT::Boolean, true, "false"},{"Result", PT::Float, false}}},
        MakeFactory<MaterialDomain>({"StaticSwitch", "Static Switch", "Utility", kVec, "", true, {{"True", PT::Float, true, "1.0"},{"False", PT::Float, true, "0.0"},{"Value", PT::Boolean, true, "false"},{"Result", PT::Float, false}}}));
    Register({"If", "If", "Math", kMath, "", true, {{"A", PT::Float, true, "0.0"},{"B", PT::Float, true, "0.0"},{"A >= B", PT::Float, true, "1.0"},{"A == B", PT::Float, true, "0.0"},{"A < B", PT::Float, true, "0.0"},{"Result", PT::Float, false}}},
        MakeFactory<MaterialDomain>({"If", "If", "Math", kMath, "", true, {{"A", PT::Float, true, "0.0"},{"B", PT::Float, true, "0.0"},{"A >= B", PT::Float, true, "1.0"},{"A == B", PT::Float, true, "0.0"},{"A < B", PT::Float, true, "0.0"},{"Result", PT::Float, false}}}));
    Register({"Rotator", "Rotator", "Textures", kTex, "", true, {{"Coordinate", PT::Vector2, true, "0,0"},{"Time", PT::Float, true, "0.0"},{"Speed", PT::Float, true, "1.0"},{"Center", PT::Vector2, true, "0.5,0.5"},{"Result", PT::Vector2, false}}},
        MakeFactory<MaterialDomain>({"Rotator", "Rotator", "Textures", kTex, "", true, {{"Coordinate", PT::Vector2, true, "0,0"},{"Time", PT::Float, true, "0.0"},{"Speed", PT::Float, true, "1.0"},{"Center", PT::Vector2, true, "0.5,0.5"},{"Result", PT::Vector2, false}}}));
    Register({"Step", "Step", "Math", kMath, "", true, {{"Edge", PT::Float, true, "0.0"},{"Value", PT::Float, true, "0.0"},{"Result", PT::Float, false}}},
        MakeFactory<MaterialDomain>({"Step", "Step", "Math", kMath, "", true, {{"Edge", PT::Float, true, "0.0"},{"Value", PT::Float, true, "0.0"},{"Result", PT::Float, false}}}));
    Register({"Distance", "Distance", "Vector Ops", kVec, "", true, {{"A", PT::Vector3, true, "0,0,0"},{"B", PT::Vector3, true, "0,0,0"},{"Result", PT::Float, false}}},
        MakeFactory<MaterialDomain>({"Distance", "Distance", "Vector Ops", kVec, "", true, {{"A", PT::Vector3, true, "0,0,0"},{"B", PT::Vector3, true, "0,0,0"},{"Result", PT::Float, false}}}));
    Register({"Length", "Length", "Vector Ops", kVec, "", true, {{"Vector", PT::Vector3, true, "0,0,0"},{"Result", PT::Float, false}}},
        MakeFactory<MaterialDomain>({"Length", "Length", "Vector Ops", kVec, "", true, {{"Vector", PT::Vector3, true, "0,0,0"},{"Result", PT::Float, false}}}));
    Register({"VertexColor", "Vertex Color", "Material", kMFunc, "", true, {{"RGBA", PT::Vector4, false},{"R", PT::Float, false},{"G", PT::Float, false},{"B", PT::Float, false},{"A", PT::Float, false}}},
        MakeFactory<MaterialDomain>({"VertexColor", "Vertex Color", "Material", kMFunc, "", true, {{"RGBA", PT::Vector4, false},{"R", PT::Float, false},{"G", PT::Float, false},{"B", PT::Float, false},{"A", PT::Float, false}}}));

    Register({"LinearInterpolate", "LinearInterpolate", "Math", kMath, "", true, {{"A", PT::Float, true, "0.0"},{"B", PT::Float, true, "1.0"},{"Alpha", PT::Float, true, "0.5"},{"Result", PT::Float, false}}},
        MakeFactory<MaterialDomain>({"LinearInterpolate", "LinearInterpolate", "Math", kMath, "", true, {{"A", PT::Float, true, "0.0"},{"B", PT::Float, true, "1.0"},{"Alpha", PT::Float, true, "0.5"},{"Result", PT::Float, false}}}));
    Register({"MultiplyAdd", "MultiplyAdd", "Math", kMath, "", true, {{"A", PT::Float, true, "1.0"},{"B", PT::Float, true, "1.0"},{"C", PT::Float, true, "0.0"},{"Result", PT::Float, false}}},
        MakeFactory<MaterialDomain>({"MultiplyAdd", "MultiplyAdd", "Math", kMath, "", true, {{"A", PT::Float, true, "1.0"},{"B", PT::Float, true, "1.0"},{"C", PT::Float, true, "0.0"},{"Result", PT::Float, false}}}));
    Register({"DotProduct", "Dot Product", "Vector Ops", kVec, "", true, {{"A", PT::Vector3, true, "0,0,0"},{"B", PT::Vector3, true, "0,0,0"},{"Result", PT::Float, false}}},
        MakeFactory<MaterialDomain>({"DotProduct", "Dot Product", "Vector Ops", kVec, "", true, {{"A", PT::Vector3, true, "0,0,0"},{"B", PT::Vector3, true, "0,0,0"},{"Result", PT::Float, false}}}));
    Register({"CrossProduct", "Cross Product", "Vector Ops", kVec, "", true, {{"A", PT::Vector3, true, "0,0,0"},{"B", PT::Vector3, true, "0,0,0"},{"Result", PT::Float, false}}},
        MakeFactory<MaterialDomain>({"CrossProduct", "Cross Product", "Vector Ops", kVec, "", true, {{"A", PT::Vector3, true, "0,0,0"},{"B", PT::Vector3, true, "0,0,0"},{"Result", PT::Float, false}}}));
    Register({"PixelDepth", "Pixel Depth", "Material", kMFunc, "", true, {{"Result", PT::Float, false}}},
        MakeFactory<MaterialDomain>({"PixelDepth", "Pixel Depth", "Material", kMFunc, "", true, {{"Result", PT::Float, false}}}));
    Register({"DepthFade", "Depth Fade", "Material", kMFunc, "", true, {{"In", PT::Float, true, "1.0"},{"FadeDistance", PT::Float, true, "100.0"},{"Result", PT::Float, false}}},
        MakeFactory<MaterialDomain>({"DepthFade", "Depth Fade", "Material", kMFunc, "", true, {{"In", PT::Float, true, "1.0"},{"FadeDistance", PT::Float, true, "100.0"},{"Result", PT::Float, false}}}));
    Register({"BlackBody", "Black Body", "Utility", kVec, "", true, {{"Temp", PT::Float, true, "6500.0"},{"Result", PT::Vector3, false}}},
        MakeFactory<MaterialDomain>({"BlackBody", "Black Body", "Utility", kVec, "", true, {{"Temp", PT::Float, true, "6500.0"},{"Result", PT::Vector3, false}}}));
    Register({"CustomRotator", "Custom Rotator", "Textures", kTex, "", true, {{"UVs", PT::Vector2, true, "0,0"},{"RotationCenter", PT::Vector2, true, "0.5,0.5"},{"RotationAngle", PT::Float, true, "0.0"},{"Result", PT::Vector2, false}}},
        MakeFactory<MaterialDomain>({"CustomRotator", "Custom Rotator", "Textures", kTex, "", true, {{"UVs", PT::Vector2, true, "0,0"},{"RotationCenter", PT::Vector2, true, "0.5,0.5"},{"RotationAngle", PT::Float, true, "0.0"},{"Result", PT::Vector2, false}}}));

    // UE5 Parity: Material Expressions
    Register({"BlendAngleCorrectedNormals", "BlendAngleCorrectedNormals", "Vector Ops", kVec, "", true, {{"BaseNormal", PT::Vector3, true, "0,0,1"},{"DetailNormal", PT::Vector3, true, "0,0,1"},{"Result", PT::Vector3, false}}},
        MakeFactory<MaterialDomain>({"BlendAngleCorrectedNormals", "BlendAngleCorrectedNormals", "Vector Ops", kVec, "", true, {{"BaseNormal", PT::Vector3, true, "0,0,1"},{"DetailNormal", PT::Vector3, true, "0,0,1"},{"Result", PT::Vector3, false}}}));

    Register({"BumpOffset", "BumpOffset", "Textures", kTex, "", true, {{"Coordinate", PT::Vector2, true, "0,0"},{"Height", PT::Float, true, "0.0"},{"HeightRatio", PT::Float, true, "0.05"},{"ReferencePlane", PT::Float, true, "0.0"},{"Result", PT::Vector2, false}}},
        MakeFactory<MaterialDomain>({"BumpOffset", "BumpOffset", "Textures", kTex, "", true, {{"Coordinate", PT::Vector2, true, "0,0"},{"Height", PT::Float, true, "0.0"},{"HeightRatio", PT::Float, true, "0.05"},{"ReferencePlane", PT::Float, true, "0.0"},{"Result", PT::Vector2, false}}}));

    Register({"Noise", "Noise", "Textures", kTex, "", true, {{"Coordinate", PT::Vector2, true, "0,0"},{"Scale", PT::Float, true, "1.0"},{"Result", PT::Float, false}}},
        MakeFactory<MaterialDomain>({"Noise", "Noise", "Textures", kTex, "", true, {{"Coordinate", PT::Vector2, true, "0,0"},{"Scale", PT::Float, true, "1.0"},{"Result", PT::Float, false}}}));

    Register({"TransformVector", "Transform Vector", "Vector Ops", kVec, "", true, {{"Vector", PT::Vector3, true, "0,0,1"},{"TangentToWorld", PT::Boolean, true, "true"},{"Result", PT::Vector3, false}}},
        MakeFactory<MaterialDomain>({"TransformVector", "Transform Vector", "Vector Ops", kVec, "", true, {{"Vector", PT::Vector3, true, "0,0,1"},{"TangentToWorld", PT::Boolean, true, "true"},{"Result", PT::Vector3, false}}}));

    Register({"MapRange", "MapRange", "Math", kMath, "", true, {{"Value", PT::Float, true, "0.0"},{"InRangeMin", PT::Float, true, "0.0"},{"InRangeMax", PT::Float, true, "1.0"},{"OutRangeMin", PT::Float, true, "0.0"},{"OutRangeMax", PT::Float, true, "1.0"},{"Result", PT::Float, false}}},
        MakeFactory<MaterialDomain>({"MapRange", "MapRange", "Math", kMath, "", true, {{"Value", PT::Float, true, "0.0"},{"InRangeMin", PT::Float, true, "0.0"},{"InRangeMax", PT::Float, true, "1.0"},{"OutRangeMin", PT::Float, true, "0.0"},{"OutRangeMax", PT::Float, true, "1.0"},{"Result", PT::Float, false}}}));

    // Custom GLSL Expression Node (Allows inline or multi-line user GLSL logic in MaterialGraph)
    auto kCustomCode = glm::vec4{0.78f, 0.22f, 0.22f, 1.0f};
    Register({"Custom", "Custom GLSL", "Custom", kCustomCode, "", false, {{"A", PT::Vector3, true, "1.0, 1.0, 1.0"},{"B", PT::Float, true, "1.0"},{"Code", PT::String, true, "return A * B;"},{"Result", PT::Vector3, false}}},
        MakeFactory<MaterialDomain>({"Custom", "Custom GLSL", "Custom", kCustomCode, "", false, {{"A", PT::Vector3, true, "1.0, 1.0, 1.0"},{"B", PT::Float, true, "1.0"},{"Code", PT::String, true, "return A * B;"},{"Result", PT::Vector3, false}}}));
    Register({"CustomGLSL", "Custom GLSL", "Custom", kCustomCode, "", false, {{"A", PT::Vector3, true, "1.0, 1.0, 1.0"},{"B", PT::Float, true, "1.0"},{"Code", PT::String, true, "return A * B;"},{"Result", PT::Vector3, false}}},
        MakeFactory<MaterialDomain>({"CustomGLSL", "Custom GLSL", "Custom", kCustomCode, "", false, {{"A", PT::Vector3, true, "1.0, 1.0, 1.0"},{"B", PT::Float, true, "1.0"},{"Code", PT::String, true, "return A * B;"},{"Result", PT::Vector3, false}}}));
}

template<typename Domain>
NodeRegistry<Domain>& NodeRegistry<Domain>::Get() {
    static NodeRegistry instance;
    return instance;
}

template class ENGIVIX_API NodeRegistry<BlueprintDomain>;
template class ENGIVIX_API NodeRegistry<MaterialDomain>;

}
