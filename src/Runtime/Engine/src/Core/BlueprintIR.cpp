#include "Engivix/Core/BlueprintIR.h"
#include "Engivix/Core/BlueprintAsset.h"
#include "Engivix/Scene/Components.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace Engivix {

    ENodeType GetBlueprintNodeType(const std::string& type) {
        static const std::unordered_map<std::string, ENodeType> s_TypeMap = {
            { "print_string", ENodeType::PrintString },
            { "set_var", ENodeType::SetVar },
            { "set_local_var", ENodeType::SetLocalVar },
            { "branch", ENodeType::Branch },
            { "for_loop", ENodeType::ForLoop },
            { "while_loop", ENodeType::WhileLoop },
            { "function_call", ENodeType::FunctionCall },
            { "function_return", ENodeType::FunctionReturn },
            { "array_add", ENodeType::ArrayAdd },
            { "array_remove", ENodeType::ArrayRemove },
            { "array_set", ENodeType::ArraySet },
            { "array_clear", ENodeType::ArrayClear },
            { "array_foreach", ENodeType::ArrayForEach },
            { "entity_set_location", ENodeType::EntitySetLocation },
            { "entity_set_rotation", ENodeType::EntitySetRotation },
            { "entity_set_scale", ENodeType::EntitySetScale },
            { "entity_spawn", ENodeType::EntitySpawn },
            { "entity_destroy", ENodeType::EntityDestroy },
            { "entity_set_component", ENodeType::EntitySetComponent },
            { "ecs_query", ENodeType::EcsQuery },
            { "gas_commit_ability", ENodeType::GasCommitAbility },
            { "gas_apply_effect", ENodeType::GasApplyEffect },
            { "gas_add_tag", ENodeType::GasAddTag },
            { "gas_remove_tag", ENodeType::GasRemoveTag },
            { "timer_delay", ENodeType::TimerDelay },
            { "timer_set", ENodeType::TimerSet },
            { "timer_clear", ENodeType::TimerClear },
            { "call_custom_event", ENodeType::CallCustomEvent },
            { "custom_event", ENodeType::CustomEvent },
            { "function_entry", ENodeType::FunctionEntry },
            { "bind_event", ENodeType::BindEvent },
            { "unbind_event", ENodeType::UnbindEvent },
            { "call_event_dispatcher", ENodeType::CallEventDispatcher },
            { "timeline", ENodeType::Timeline },
            { "character_move", ENodeType::CharacterMove },
            { "character_jump", ENodeType::CharacterJump },
            { "character_sprint", ENodeType::CharacterSprint },
            { "add_controller_yaw_input", ENodeType::AddControllerYawInput },
            { "add_controller_pitch_input", ENodeType::AddControllerPitchInput },
            { "anim_play", ENodeType::AnimPlay },
            { "anim_cross_fade", ENodeType::AnimCrossFade },
            { "anim_set_blend_space", ENodeType::AnimSetBlendSpace },
            { "anim_set_blend_space_2d", ENodeType::AnimSetBlendSpace2D },
            { "anim_get_locomotion_state", ENodeType::AnimGetLocomotionState },
            { "math_add", ENodeType::MathAdd },
            { "math_subtract", ENodeType::MathSubtract },
            { "math_multiply", ENodeType::MathMultiply },
            { "math_divide", ENodeType::MathDivide },
            { "get_var", ENodeType::GetVar },
            { "get_local_var", ENodeType::GetLocalVar },
            { "math_equal", ENodeType::MathEqual },
            { "math_not_equal", ENodeType::MathNotEqual },
            { "math_greater", ENodeType::MathGreater },
            { "math_less", ENodeType::MathLess },
            { "math_greater_equal", ENodeType::MathGreaterEqual },
            { "math_less_equal", ENodeType::MathLessEqual },
            { "logical_and", ENodeType::LogicalAnd },
            { "logical_or", ENodeType::LogicalOr },
            { "logical_not", ENodeType::LogicalNot },
            { "math_sin", ENodeType::MathSin },
            { "math_cos", ENodeType::MathCos },
            { "math_abs", ENodeType::MathAbs },
            { "math_clamp", ENodeType::MathClamp },
            { "math_lerp", ENodeType::MathLerp },
            { "math_min", ENodeType::MathMin },
            { "math_max", ENodeType::MathMax },
            { "math_power", ENodeType::MathPower },
            { "math_sqrt", ENodeType::MathSqrt },
            { "math_random", ENodeType::MathRandom },
            { "math_negate", ENodeType::MathNegate },
            { "math_modulo", ENodeType::MathModulo },
            { "string_append", ENodeType::StringAppend },
            { "string_length", ENodeType::StringLength },
            { "string_contains", ENodeType::StringContains },
            { "string_to_string", ENodeType::StringToString },
            { "string_format", ENodeType::StringFormat },
            { "string_substring", ENodeType::StringSubstring },
            { "array_get", ENodeType::ArrayGet },
            { "array_length", ENodeType::ArrayLength },
            { "array_contains", ENodeType::ArrayContains },
            { "entity_get_location", ENodeType::EntityGetLocation },
            { "entity_get_rotation", ENodeType::EntityGetRotation },
            { "entity_get_component", ENodeType::EntityGetComponent },
            { "input_key_pressed", ENodeType::InputKeyPressed },
            { "input_key_just_pressed", ENodeType::InputKeyJustPressed },
            { "input_mouse_pos", ENodeType::InputMousePos },
            { "input_axis", ENodeType::InputAxis },
            { "input_mouse_down", ENodeType::InputMouseDown },
            { "timer_delta", ENodeType::TimerDelta },
            { "cast_to_int", ENodeType::CastToInt },
            { "cast_to_float", ENodeType::CastToFloat },
            { "cast_to_string", ENodeType::CastToString },
            { "cast_to_bool", ENodeType::CastToBool },
            { "vector3_to_vector2", ENodeType::Vector3ToVector2 },
            { "vector2_to_vector3", ENodeType::Vector2ToVector3 },
            { "gas_has_tag", ENodeType::GasHasTag },
            { "character_is_supported", ENodeType::CharacterIsSupported },
            { "make_vector", ENodeType::MakeVector },
            { "break_vector", ENodeType::BreakVector },
            { "do_once", ENodeType::DoOnce },
            { "flip_flop", ENodeType::FlipFlop },
            { "gate", ENodeType::Gate },
            { "do_n", ENodeType::DoN },
            { "retriggerable_delay", ENodeType::RetriggerableDelay },
            { "is_valid", ENodeType::IsValid },
            { "is_valid_pure", ENodeType::IsValidPure },
            { "select", ENodeType::Select },
            { "make_gameplay_tag", ENodeType::MakeGameplayTag },
            { "tag_matches", ENodeType::TagMatches },
            { "tag_has_tag", ENodeType::TagHasTag },
            { "tag_has_any", ENodeType::TagHasAny },
            { "tag_has_all", ENodeType::TagHasAll },
            { "sequence", ENodeType::Sequence },
            { "multi_gate", ENodeType::MultiGate },
            { "math_dot_product", ENodeType::MathDotProduct },
            { "math_dot", ENodeType::MathDotProduct },
            { "math_cross_product", ENodeType::MathCrossProduct },
            { "math_cross", ENodeType::MathCrossProduct },
            { "vector_length", ENodeType::VectorLength },
            { "math_vector_length", ENodeType::VectorLength },
            { "vector_distance", ENodeType::VectorDistance },
            { "math_vector_distance", ENodeType::VectorDistance },
            { "vector_normalize", ENodeType::VectorNormalize },
            { "math_vector_normalize", ENodeType::VectorNormalize },
            { "math_finterp_to", ENodeType::MathFInterpTo },
            { "finterp_to", ENodeType::MathFInterpTo },
            { "math_finterp_constant_to", ENodeType::MathFInterpConstantTo },
            { "finterp_constant_to", ENodeType::MathFInterpConstantTo },
            { "math_vinterp_to", ENodeType::MathVInterpTo },
            { "vinterp_to", ENodeType::MathVInterpTo },
            { "math_vinterp_constant_to", ENodeType::MathVInterpConstantTo },
            { "vinterp_constant_to", ENodeType::MathVInterpConstantTo },
            { "math_map_range_clamped", ENodeType::MathMapRangeClamped },
            { "map_range_clamped", ENodeType::MathMapRangeClamped },
            { "math_map_range_unclamped", ENodeType::MathMapRangeUnclamped },
            { "map_range_unclamped", ENodeType::MathMapRangeUnclamped },
            { "math_normalize_axis", ENodeType::MathNormalizeAxis },
            { "normalize_axis", ENodeType::MathNormalizeAxis },
            { "math_clamp_angle", ENodeType::MathClampAngle },
            { "clamp_angle", ENodeType::MathClampAngle },
            { "math_get_forward_vector", ENodeType::MathGetForwardVector },
            { "get_forward_vector", ENodeType::MathGetForwardVector },
            { "math_get_right_vector", ENodeType::MathGetRightVector },
            { "get_right_vector", ENodeType::MathGetRightVector },
            { "math_get_up_vector", ENodeType::MathGetUpVector },
            { "get_up_vector", ENodeType::MathGetUpVector },
            { "math_rotate_angle_axis", ENodeType::MathRotateAngleAxis },
            { "rotate_angle_axis", ENodeType::MathRotateAngleAxis },
            { "math_vector_reflect", ENodeType::MathVectorReflect },
            { "vector_reflect", ENodeType::MathVectorReflect },
            { "math_vector_project_on_plane", ENodeType::MathVectorProjectOnPlane },
            { "vector_project_on_plane", ENodeType::MathVectorProjectOnPlane },
            { "math_atan2", ENodeType::MathAtan2 },
            { "atan2", ENodeType::MathAtan2 },
            { "math_tan", ENodeType::MathTan },
            { "tan", ENodeType::MathTan },
            { "math_asin", ENodeType::MathAsin },
            { "asin", ENodeType::MathAsin },
            { "math_acos", ENodeType::MathAcos },
            { "acos", ENodeType::MathAcos },
            { "math_deg_to_rad", ENodeType::MathDegToRad },
            { "deg_to_rad", ENodeType::MathDegToRad },
            { "math_rad_to_deg", ENodeType::MathRadToDeg },
            { "rad_to_deg", ENodeType::MathRadToDeg },
            { "math_round", ENodeType::MathRound },
            { "round", ENodeType::MathRound },
            { "math_floor", ENodeType::MathFloor },
            { "floor", ENodeType::MathFloor },
            { "math_ceil", ENodeType::MathCeil },
            { "ceil", ENodeType::MathCeil },
            { "math_sign", ENodeType::MathSign },
            { "sign", ENodeType::MathSign },
            { "math_hypot", ENodeType::MathHypot },
            { "hypot", ENodeType::MathHypot },
            { "string_split", ENodeType::StringSplit },
            { "string_replace", ENodeType::StringReplace },
            { "string_trim", ENodeType::StringTrim },
            { "string_to_upper", ENodeType::StringToUpper },
            { "string_to_lower", ENodeType::StringToLower },
            { "string_starts_with", ENodeType::StringStartsWith },
            { "string_ends_with", ENodeType::StringEndsWith },
            { "array_find", ENodeType::ArrayFind },
            { "array_reverse", ENodeType::ArrayReverse },
            { "array_shuffle", ENodeType::ArrayShuffle },
            { "for_loop_with_break", ENodeType::ForLoopWithBreak },
            { "while_loop_with_break", ENodeType::WhileLoopWithBreak },
            { "create_event", ENodeType::CreateEvent },
            { "create_delegate", ENodeType::CreateEvent },
            { "gas_wait_delay", ENodeType::GasWaitDelay },
            { "gas_wait_input_release", ENodeType::GasWaitInputRelease },
            { "gas_wait_overlap", ENodeType::GasWaitOverlap },
            { "gas_play_montage_and_wait", ENodeType::GasPlayMontageAndWait },
            { "gas_execute_cue", ENodeType::GasExecuteCue },
            // Audio & Mixer Buses
            { "audio_play_2d", ENodeType::AudioPlay2D },
            { "audio_play_at", ENodeType::AudioPlayAt },
            { "audio_play_music", ENodeType::AudioPlayMusic },
            { "audio_crossfade_music", ENodeType::AudioCrossfadeMusic },
            { "audio_stop_music", ENodeType::AudioStopMusic },
            { "audio_pause", ENodeType::AudioPause },
            { "audio_resume", ENodeType::AudioResume },
            { "audio_stop", ENodeType::AudioStop },
            { "audio_set_bus_volume", ENodeType::AudioSetBusVolume },
            { "audio_get_bus_volume", ENodeType::AudioGetBusVolume },
            { "audio_set_bus_muted", ENodeType::AudioSetBusMuted },
            { "audio_is_bus_muted", ENodeType::AudioIsBusMuted },
            { "audio_pause_bus", ENodeType::AudioPauseBus },
            { "audio_resume_bus", ENodeType::AudioResumeBus },
            // UI / IGUI & Focus Navigation
            { "ui_set_visible", ENodeType::UiSetVisible },
            { "ui_is_visible", ENodeType::UiIsVisible },
            { "ui_set_text", ENodeType::UiSetText },
            { "ui_set_value", ENodeType::UiSetValue },
            { "ui_get_value", ENodeType::UiGetValue },
            { "ui_set_focus", ENodeType::UiSetFocus },
            { "ui_navigate", ENodeType::UiNavigate },
            { "ui_submit", ENodeType::UiSubmit },
            { "ui_get_focused", ENodeType::UiGetFocused },
            // Materials & Timed Hit-Flash
            { "material_apply", ENodeType::MaterialApply },
            { "material_set_color", ENodeType::MaterialSetColor },
            { "material_set_scalar", ENodeType::MaterialSetScalar },
            { "material_get_scalar", ENodeType::MaterialGetScalar },
            { "material_set_hit_flash", ENodeType::MaterialSetHitFlash },
            { "material_trigger_hit_flash", ENodeType::MaterialTriggerHitFlash },
            // VFX / Camera / Lights
            { "particle_burst", ENodeType::ParticleBurst },
            { "camera_get_main", ENodeType::CameraGetMain },
            { "camera_set_fov", ENodeType::CameraSetFOV },
            { "camera_shake", ENodeType::CameraShake },
            { "camera_set_spring_arm_angles", ENodeType::CameraSetSpringArmAngles },
            { "light_set_color", ENodeType::LightSetColor },
            { "light_set_intensity", ENodeType::LightSetIntensity },
            { "light_set_radius", ENodeType::LightSetRadius },
            // Physics Extended & Spatial Queries
            { "physics_add_force", ENodeType::PhysicsAddForce },
            { "physics_add_torque", ENodeType::PhysicsAddTorque },
            { "physics_apply_impulse", ENodeType::PhysicsApplyImpulse },
            { "physics_set_linear_velocity", ENodeType::PhysicsSetLinearVelocity },
            { "physics_get_linear_velocity", ENodeType::PhysicsGetLinearVelocity },
            { "physics_teleport", ENodeType::PhysicsTeleport },
            { "physics_is_grounded", ENodeType::PhysicsIsGrounded },
            { "physics_raycast", ENodeType::PhysicsRaycast },
            { "physics_overlap_sphere", ENodeType::PhysicsOverlapSphere },
            { "physics_set_friction", ENodeType::PhysicsSetFriction },
            { "physics_set_restitution", ENodeType::PhysicsSetRestitution },
            // Scene, Cursor & Gamepad Input
            { "scene_set_paused", ENodeType::SceneSetPaused },
            { "scene_is_paused", ENodeType::SceneIsPaused },
            { "scene_load_level", ENodeType::SceneLoadLevel },
            { "input_gamepad_button_pressed", ENodeType::InputGamepadButtonPressed },
            { "input_gamepad_axis", ENodeType::InputGamepadAxis },
            { "input_set_cursor_locked", ENodeType::InputSetCursorLocked },
            { "input_is_cursor_locked", ENodeType::InputIsCursorLocked }
        };

        auto it = s_TypeMap.find(type);
        if (it != s_TypeMap.end()) return it->second;
        if (type.rfind("event_", 0) == 0) return ENodeType::CustomEvent;
        return ENodeType::Unknown;
    }

    bool IsBlueprintPureNodeType(ENodeType t) {
        switch (t) {
            case ENodeType::AnimGetLocomotionState:
            case ENodeType::MathAdd:
            case ENodeType::MathSubtract:
            case ENodeType::MathMultiply:
            case ENodeType::MathDivide:
            case ENodeType::GetVar:
            case ENodeType::GetLocalVar:
            case ENodeType::MathEqual:
            case ENodeType::MathNotEqual:
            case ENodeType::MathGreater:
            case ENodeType::MathLess:
            case ENodeType::MathGreaterEqual:
            case ENodeType::MathLessEqual:
            case ENodeType::LogicalAnd:
            case ENodeType::LogicalOr:
            case ENodeType::LogicalNot:
            case ENodeType::MathSin:
            case ENodeType::MathCos:
            case ENodeType::MathAbs:
            case ENodeType::MathClamp:
            case ENodeType::MathLerp:
            case ENodeType::MathMin:
            case ENodeType::MathMax:
            case ENodeType::MathPower:
            case ENodeType::MathSqrt:
            case ENodeType::MathRandom:
            case ENodeType::MathNegate:
            case ENodeType::MathModulo:
            case ENodeType::StringAppend:
            case ENodeType::StringLength:
            case ENodeType::StringContains:
            case ENodeType::StringToString:
            case ENodeType::StringFormat:
            case ENodeType::StringSubstring:
            case ENodeType::StringSplit:
            case ENodeType::StringReplace:
            case ENodeType::StringTrim:
            case ENodeType::StringToUpper:
            case ENodeType::StringToLower:
            case ENodeType::StringStartsWith:
            case ENodeType::StringEndsWith:
            case ENodeType::ArrayGet:
            case ENodeType::ArrayLength:
            case ENodeType::ArrayContains:
            case ENodeType::ArrayFind:
            case ENodeType::ArrayReverse:
            case ENodeType::ArrayShuffle:
            case ENodeType::EntityGetLocation:
            case ENodeType::EntityGetRotation:
            case ENodeType::EntityGetComponent:
            case ENodeType::InputKeyPressed:
            case ENodeType::InputKeyJustPressed:
            case ENodeType::InputMousePos:
            case ENodeType::InputAxis:
            case ENodeType::InputMouseDown:
            case ENodeType::TimerDelta:
            case ENodeType::CastToInt:
            case ENodeType::CastToFloat:
            case ENodeType::CastToString:
            case ENodeType::CastToBool:
            case ENodeType::Vector3ToVector2:
            case ENodeType::Vector2ToVector3:
            case ENodeType::GasHasTag:
            case ENodeType::CharacterIsSupported:
            case ENodeType::MakeVector:
            case ENodeType::BreakVector:
            case ENodeType::IsValidPure:
            case ENodeType::Select:
            case ENodeType::CreateEvent:
            case ENodeType::MakeGameplayTag:
            case ENodeType::TagMatches:
            case ENodeType::TagHasTag:
            case ENodeType::TagHasAny:
            case ENodeType::TagHasAll:
            case ENodeType::MathDotProduct:
            case ENodeType::MathCrossProduct:
            case ENodeType::VectorLength:
            case ENodeType::VectorDistance:
            case ENodeType::VectorNormalize:
            case ENodeType::MathFInterpTo:
            case ENodeType::MathFInterpConstantTo:
            case ENodeType::MathVInterpTo:
            case ENodeType::MathVInterpConstantTo:
            case ENodeType::MathMapRangeClamped:
            case ENodeType::MathMapRangeUnclamped:
            case ENodeType::MathNormalizeAxis:
            case ENodeType::MathClampAngle:
            case ENodeType::MathGetForwardVector:
            case ENodeType::MathGetRightVector:
            case ENodeType::MathGetUpVector:
            case ENodeType::MathRotateAngleAxis:
            case ENodeType::MathVectorReflect:
            case ENodeType::MathVectorProjectOnPlane:
            case ENodeType::MathAtan2:
            case ENodeType::MathTan:
            case ENodeType::MathAsin:
            case ENodeType::MathAcos:
            case ENodeType::MathDegToRad:
            case ENodeType::MathRadToDeg:
            case ENodeType::MathRound:
            case ENodeType::MathFloor:
            case ENodeType::MathCeil:
            case ENodeType::MathSign:
            case ENodeType::MathHypot:
            case ENodeType::AudioGetBusVolume:
            case ENodeType::AudioIsBusMuted:
            case ENodeType::UiIsVisible:
            case ENodeType::UiGetValue:
            case ENodeType::UiGetFocused:
            case ENodeType::MaterialGetScalar:
            case ENodeType::CameraGetMain:
            case ENodeType::PhysicsGetLinearVelocity:
            case ENodeType::PhysicsIsGrounded:
            case ENodeType::SceneIsPaused:
            case ENodeType::InputGamepadButtonPressed:
            case ENodeType::InputGamepadAxis:
            case ENodeType::InputIsCursorLocked:
                return true;
            default:
                return false;
        }
    }

    float BPVariantToFloat(const BPVariant& v) {
        if (auto* f = std::get_if<float>(&v)) return *f;
        if (auto* i = std::get_if<int>(&v)) return static_cast<float>(*i);
        if (auto* b = std::get_if<bool>(&v)) return *b ? 1.0f : 0.0f;
        if (auto* s = std::get_if<std::string>(&v)) {
            try { return s->empty() ? 0.0f : std::stof(*s); } catch (...) { return 0.0f; }
        }
        return 0.0f;
    }

    int BPVariantToInt(const BPVariant& v) {
        if (auto* i = std::get_if<int>(&v)) return *i;
        if (auto* f = std::get_if<float>(&v)) return static_cast<int>(*f);
        if (auto* b = std::get_if<bool>(&v)) return *b ? 1 : 0;
        if (auto* s = std::get_if<std::string>(&v)) {
            try { return s->empty() ? 0 : std::stoi(*s); } catch (...) { return 0; }
        }
        return 0;
    }

    bool BPVariantToBool(const BPVariant& v) {
        if (auto* b = std::get_if<bool>(&v)) return *b;
        if (auto* i = std::get_if<int>(&v)) return *i != 0;
        if (auto* f = std::get_if<float>(&v)) return *f != 0.0f;
        if (auto* s = std::get_if<std::string>(&v)) {
            return !s->empty() && *s != "false" && *s != "False" && *s != "0";
        }
        if (auto* e = std::get_if<Entity>(&v)) return e->IsValid();
        if (auto* arr = std::get_if<std::shared_ptr<BPArray>>(&v)) {
            return *arr && !(*arr)->elements.empty();
        }
        if (auto* ptr = std::get_if<std::shared_ptr<void>>(&v)) {
            return *ptr != nullptr;
        }
        if (auto* del = std::get_if<BPDelegate>(&v)) {
            return !del->EventName.empty();
        }
        return false;
    }

    std::string BPVariantToDisplayString(const BPVariant& v) {
        if (auto* f = std::get_if<float>(&v)) return std::to_string(*f);
        if (auto* i = std::get_if<int>(&v)) return std::to_string(*i);
        if (auto* b = std::get_if<bool>(&v)) return *b ? "true" : "false";
        if (auto* s = std::get_if<std::string>(&v)) return *s;
        if (auto* v2 = std::get_if<glm::vec2>(&v)) {
            return "(" + std::to_string(v2->x) + ", " + std::to_string(v2->y) + ")";
        }
        if (auto* v3 = std::get_if<glm::vec3>(&v)) {
            return "(" + std::to_string(v3->x) + ", " + std::to_string(v3->y) + ", " + std::to_string(v3->z) + ")";
        }
        if (auto* v4 = std::get_if<glm::vec4>(&v)) {
            return "(" + std::to_string(v4->x) + ", " + std::to_string(v4->y) + ", " + std::to_string(v4->z) + ", " + std::to_string(v4->w) + ")";
        }
        if (auto* ent = std::get_if<Entity>(&v)) {
            if (!ent->IsValid()) return "Entity (Invalid)";
            if (ent->HasComponent<TagComponent>()) {
                return "Entity (" + ent->GetComponent<TagComponent>().Tag + ")";
            }
            return "Entity (" + std::to_string(static_cast<uint32_t>(ent->GetHandle())) + ")";
        }
        if (auto* arrPtr = std::get_if<std::shared_ptr<BPArray>>(&v)) {
            const auto& arr = *arrPtr;
            if (!arr) return "[]";
            std::string res = "[";
            for (size_t idx = 0; idx < arr->elements.size(); ++idx) {
                res += BPVariantToDisplayString(arr->elements[idx]);
                if (idx + 1 < arr->elements.size()) res += ", ";
            }
            res += "]";
            return res;
        }
        if (auto* ptr = std::get_if<std::shared_ptr<void>>(&v)) {
            std::stringstream ss;
            ss << "Object (0x" << std::hex << ptr->get() << ")";
            return ss.str();
        }
        if (auto* d = std::get_if<BPDelegate>(&v)) {
            return "Delegate (Entity " + std::to_string(static_cast<uint32_t>(d->TargetEntity.GetHandle())) + ", Event: " + d->EventName + ")";
        }
        return "(unknown)";
    }

    glm::vec2 BPVariantToVec2(const BPVariant& v) {
        if (auto* v2 = std::get_if<glm::vec2>(&v)) return *v2;
        if (auto* v3 = std::get_if<glm::vec3>(&v)) return glm::vec2(v3->x, v3->y);
        if (auto* v4 = std::get_if<glm::vec4>(&v)) return glm::vec2(v4->x, v4->y);
        if (auto* f = std::get_if<float>(&v)) return glm::vec2(*f, *f);
        if (auto* i = std::get_if<int>(&v)) return glm::vec2(static_cast<float>(*i));
        if (auto* s = std::get_if<std::string>(&v)) {
            float x = 0.0f, y = 0.0f;
            if (sscanf(s->c_str(), "(%f,%f)", &x, &y) >= 1 ||
                sscanf(s->c_str(), "%f , %f", &x, &y) >= 1 ||
                sscanf(s->c_str(), "%f,%f", &x, &y) >= 1) {
                return glm::vec2(x, y);
            }
        }
        return glm::vec2(0.0f);
    }

    glm::vec3 BPVariantToVec3(const BPVariant& v) {
        if (auto* v3 = std::get_if<glm::vec3>(&v)) return *v3;
        if (auto* v2 = std::get_if<glm::vec2>(&v)) return glm::vec3(v2->x, v2->y, 0.0f);
        if (auto* v4 = std::get_if<glm::vec4>(&v)) return glm::vec3(v4->x, v4->y, v4->z);
        if (auto* f = std::get_if<float>(&v)) return glm::vec3(*f);
        if (auto* i = std::get_if<int>(&v)) return glm::vec3(static_cast<float>(*i));
        if (auto* s = std::get_if<std::string>(&v)) {
            float x = 0.0f, y = 0.0f, z = 0.0f;
            if (sscanf(s->c_str(), "(%f,%f,%f)", &x, &y, &z) >= 1 ||
                sscanf(s->c_str(), "%f , %f , %f", &x, &y, &z) >= 1 ||
                sscanf(s->c_str(), "%f,%f,%f", &x, &y, &z) >= 1 ||
                sscanf(s->c_str(), "%f %f %f", &x, &y, &z) >= 1) {
                return glm::vec3(x, y, z);
            }
        }
        return glm::vec3(0.0f);
    }

    bool BPVariantEquals(const BPVariant& a, const BPVariant& b) {
        if (a.index() != b.index()) {
            if ((std::holds_alternative<float>(a) || std::holds_alternative<int>(a) || std::holds_alternative<bool>(a)) &&
                (std::holds_alternative<float>(b) || std::holds_alternative<int>(b) || std::holds_alternative<bool>(b))) {
                return BPVariantToFloat(a) == BPVariantToFloat(b);
            }
            return false;
        }
        if (auto* fa = std::get_if<float>(&a)) return *fa == std::get<float>(b);
        if (auto* ia = std::get_if<int>(&a)) return *ia == std::get<int>(b);
        if (auto* ba = std::get_if<bool>(&a)) return *ba == std::get<bool>(b);
        if (auto* sa = std::get_if<std::string>(&a)) return *sa == std::get<std::string>(b);
        if (auto* v2a = std::get_if<glm::vec2>(&a)) return *v2a == std::get<glm::vec2>(b);
        if (auto* v3a = std::get_if<glm::vec3>(&a)) return *v3a == std::get<glm::vec3>(b);
        if (auto* v4a = std::get_if<glm::vec4>(&a)) return *v4a == std::get<glm::vec4>(b);
        if (auto* ea = std::get_if<Entity>(&a)) return *ea == std::get<Entity>(b);
        if (auto* aa = std::get_if<std::shared_ptr<BPArray>>(&a)) return *aa == std::get<std::shared_ptr<BPArray>>(b);
        if (auto* pa = std::get_if<std::shared_ptr<void>>(&a)) return *pa == std::get<std::shared_ptr<void>>(b);
        if (auto* da = std::get_if<BPDelegate>(&a)) return *da == std::get<BPDelegate>(b);
        return false;
    }

    KeyCode BPStringToKeyCode(const std::string& name) {
        if (name.length() == 1) {
            char c = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
            if (c >= 'A' && c <= 'Z') return static_cast<KeyCode>(c);
            if (c >= '0' && c <= '9') return static_cast<KeyCode>(c);
        }
        std::string upper = name;
        for (auto& c : upper) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        if (upper == "SPACE") return KeyCode::Space;
        if (upper == "UP") return KeyCode::Up;
        if (upper == "DOWN") return KeyCode::Down;
        if (upper == "LEFT") return KeyCode::Left;
        if (upper == "RIGHT") return KeyCode::Right;
        if (upper == "ESCAPE") return KeyCode::Escape;
        if (upper == "ENTER") return KeyCode::Enter;
        if (upper == "LEFTSHIFT" || upper == "SHIFT") return KeyCode::LeftShift;
        if (upper == "LEFTCONTROL" || upper == "CTRL") return KeyCode::LeftControl;
        try {
            return static_cast<KeyCode>(std::stoi(name));
        } catch (...) {}
        return KeyCode::Unknown;
    }

    namespace {
        BPVariant ParseIRLiteralVariant(const std::string& pinType, const std::string& rawVal) {
            std::string trimmed = rawVal;
            trimmed.erase(0, trimmed.find_first_not_of(" \t\r\n"));
            if (!trimmed.empty()) {
                trimmed.erase(trimmed.find_last_not_of(" \t\r\n") + 1);
            }

            if (pinType == Pins::Bool || pinType == "Boolean" || pinType == "2") {
                std::string lower = trimmed;
                std::transform(lower.begin(), lower.end(), lower.begin(),
                    [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                return (lower == "true" || lower == "1");
            }
            if (pinType == Pins::Int || pinType == "Integer" || pinType == "3") {
                try { return trimmed.empty() ? 0 : std::stoi(trimmed); } catch (...) { return 0; }
            }
            if (pinType == Pins::Float || pinType == "4") {
                try { return trimmed.empty() ? 0.0f : std::stof(trimmed); } catch (...) { return 0.0f; }
            }
            if (pinType == Pins::String || pinType == "5") {
                return rawVal;
            }
            if (pinType == Pins::Vector2 || pinType == "6") {
                float x = 0.0f, y = 0.0f;
                if (!trimmed.empty()) {
                    if (sscanf(trimmed.c_str(), "(%f,%f)", &x, &y) != 2) {
                        sscanf(trimmed.c_str(), "%f,%f", &x, &y);
                    }
                }
                return glm::vec2(x, y);
            }
            if (pinType == Pins::Vector3 || pinType == "7") {
                float x = 0.0f, y = 0.0f, z = 0.0f;
                if (!trimmed.empty()) {
                    if (sscanf(trimmed.c_str(), "(%f,%f,%f)", &x, &y, &z) != 3) {
                        sscanf(trimmed.c_str(), "%f,%f,%f", &x, &y, &z);
                    }
                }
                return glm::vec3(x, y, z);
            }
            if (pinType == Pins::Vector4 || pinType == Pins::Color || pinType == "8") {
                float x = 0.0f, y = 0.0f, z = 0.0f, w = 1.0f;
                if (!trimmed.empty()) {
                    if (sscanf(trimmed.c_str(), "(%f,%f,%f,%f)", &x, &y, &z, &w) != 4) {
                        sscanf(trimmed.c_str(), "%f,%f,%f,%f", &x, &y, &z, &w);
                    }
                }
                return glm::vec4(x, y, z, w);
            }
            return rawVal;
        }

        std::string VariableTypeToPinType(BlueprintVariableType type) {
            switch (type) {
                case BlueprintVariableType::Bool: return Pins::Bool;
                case BlueprintVariableType::Int: return Pins::Int;
                case BlueprintVariableType::Float: return Pins::Float;
                case BlueprintVariableType::String: return Pins::String;
                case BlueprintVariableType::Vector3: return Pins::Vector3;
                default: return Pins::Float;
            }
        }

        // Placeholder removed: shared IsBlueprintPureNodeType in BlueprintIR.cpp top section covers all pure nodes.
    }

    std::shared_ptr<CompiledBlueprintIR> BlueprintIRBuilder::BuildFromRuntimeGraph(
        const RuntimeGraph* runtimeGraph
    ) {
        static const std::vector<BlueprintVariable> kEmptyVars;
        static const std::vector<BlueprintFunction> kEmptyFuncs;
        return BuildFromRuntimeGraph(runtimeGraph, kEmptyVars, kEmptyFuncs);
    }

    std::shared_ptr<CompiledBlueprintIR> BlueprintIRBuilder::BuildFromRuntimeGraph(
        const RuntimeGraph* runtimeGraph,
        const std::vector<BlueprintVariable>& variables
    ) {
        static const std::vector<BlueprintFunction> kEmptyFuncs;
        return BuildFromRuntimeGraph(runtimeGraph, variables, kEmptyFuncs);
    }

    std::shared_ptr<CompiledBlueprintIR> BlueprintIRBuilder::BuildFromRuntimeGraph(
        const RuntimeGraph* runtimeGraph,
        const std::vector<BlueprintVariable>& variables,
        const std::vector<BlueprintFunction>& functions
    ) {
        if (!runtimeGraph) return nullptr;

        auto ir = std::make_shared<CompiledBlueprintIR>();

        // 1. Allocate dense instance variable slots
        for (const auto& var : variables) {
            uint16_t slotIdx = static_cast<uint16_t>(ir->VariableSlotNames.size());
            ir->VariableSlotNames.push_back(var.Name);
            ir->VariableSlots[var.Name] = slotIdx;
            ir->VariableSlots[std::to_string(static_cast<uint64_t>(var.Id))] = slotIdx;
            ir->DefaultVariableValues.push_back(
                ParseIRLiteralVariant(VariableTypeToPinType(var.Type), var.DefaultValue)
            );
        }

        // Helper that appends all nodes/pins from a RuntimeGraph into the unified flat IR
        auto appendGraph = [&](const RuntimeGraph* graph, CompiledBlueprintIR::FunctionMetadata* fnMeta) {
            if (!graph) return;

            std::vector<const RuntimeNode*> orderedNodes;
            orderedNodes.reserve(graph->Nodes.size());
            for (const auto& [id, node] : graph->Nodes) {
                orderedNodes.push_back(&node);
            }
            std::sort(orderedNodes.begin(), orderedNodes.end(),
                [](const RuntimeNode* a, const RuntimeNode* b) { return a->Id < b->Id; });

            std::unordered_map<std::string, uint32_t> nodeIdToIdx;
            std::unordered_map<std::string, std::pair<uint32_t, uint16_t>> pinIdToNodePin;

            for (const RuntimeNode* rNode : orderedNodes) {
                uint32_t idx = static_cast<uint32_t>(ir->Nodes.size());
                nodeIdToIdx[rNode->Id] = idx;

                IRNode node;
                node.NodeIdx = idx;
                node.OriginalNodeId = rNode->Id;
                node.OriginalNodeType = rNode->NodeType;
                node.Title = rNode->Title;
                node.NodeType = GetBlueprintNodeType(rNode->NodeType);
                node.IsPure = rNode->IsPure || IsBlueprintPureNodeType(node.NodeType);
                node.HasBreakpoint = rNode->HasBreakpoint;

                bool isLocalVarNode = (node.NodeType == ENodeType::SetLocalVar || node.NodeType == ENodeType::GetLocalVar);
                if (isLocalVarNode && fnMeta) {
                    auto resolveLocal = [&](const std::string& key) -> uint16_t {
                        if (key.empty()) return kInvalidIRVarSlot;
                        auto it = fnMeta->LocalVarSlots.find(key);
                        return it != fnMeta->LocalVarSlots.end() ? it->second : kInvalidIRVarSlot;
                    };
                    node.VarSlotIdx = resolveLocal(rNode->VariableId);
                    if (node.VarSlotIdx == kInvalidIRVarSlot) {
                        node.VarSlotIdx = resolveLocal(rNode->Title);
                    }
                    if (node.VarSlotIdx == kInvalidIRVarSlot) {
                        const std::string& sym = !rNode->VariableId.empty() ? rNode->VariableId : rNode->Title;
                        if (!sym.empty()) {
                            uint16_t slotIdx = static_cast<uint16_t>(fnMeta->LocalVarSlotNames.size());
                            fnMeta->LocalVarSlotNames.push_back(sym);
                            fnMeta->LocalVarSlots[sym] = slotIdx;
                            fnMeta->DefaultLocalValues.push_back(0.0f);
                            node.VarSlotIdx = slotIdx;
                        }
                    }
                } else {
                    if (!rNode->VariableId.empty()) {
                        auto it = ir->VariableSlots.find(rNode->VariableId);
                        if (it != ir->VariableSlots.end()) node.VarSlotIdx = it->second;
                    }
                    if (node.VarSlotIdx == kInvalidIRVarSlot) {
                        auto it = ir->VariableSlots.find(rNode->Title);
                        if (it != ir->VariableSlots.end()) node.VarSlotIdx = it->second;
                    }
                    if (node.VarSlotIdx == kInvalidIRVarSlot &&
                        (node.NodeType == ENodeType::SetVar || node.NodeType == ENodeType::GetVar || isLocalVarNode)) {
                        const std::string& sym = !rNode->VariableId.empty() ? rNode->VariableId : rNode->Title;
                        if (!sym.empty()) {
                            uint16_t slotIdx = static_cast<uint16_t>(ir->VariableSlotNames.size());
                            ir->VariableSlotNames.push_back(sym);
                            ir->VariableSlots[sym] = slotIdx;
                            ir->DefaultVariableValues.push_back(std::string(""));
                            node.VarSlotIdx = slotIdx;
                        }
                    }
                }

                if (node.NodeType == ENodeType::FunctionCall && rNode->Title.rfind("Call ", 0) == 0) {
                    node.CustomIdentifier = rNode->Title.substr(5);
                } else if (node.NodeType == ENodeType::FunctionEntry && fnMeta) {
                    node.CustomIdentifier = fnMeta->Name;
                } else if (node.NodeType == ENodeType::CustomEvent || node.NodeType == ENodeType::FunctionEntry ||
                           node.NodeType == ENodeType::CallCustomEvent || node.NodeType == ENodeType::FunctionCall ||
                           node.NodeType == ENodeType::BindEvent || node.NodeType == ENodeType::UnbindEvent ||
                           node.NodeType == ENodeType::CallEventDispatcher) {
                    node.CustomIdentifier = rNode->Title;
                }

                node.InputPinOffset = static_cast<uint32_t>(ir->InputPins.size());
                node.InputPinCount = static_cast<uint16_t>(rNode->InputPins.size());
                node.OutputPinOffset = static_cast<uint32_t>(ir->OutputPins.size());
                node.OutputPinCount = static_cast<uint16_t>(rNode->OutputPins.size());

                for (uint16_t pIdx = 0; pIdx < node.InputPinCount; ++pIdx) {
                    const RuntimePin& rPin = rNode->InputPins[pIdx];
                    IRPin pin;
                    pin.PinIdx = pIdx;
                    pin.Name = rPin.Name;
                    pin.Type = rPin.Type;
                    pin.Direction = RuntimePinDirection::Input;
                    pin.IsSplit = rPin.IsSplit;
                    pin.IsSubPin = rPin.IsSubPin;
                    if (!rPin.ParentPinId.empty()) {
                        for (uint16_t k = 0; k < node.InputPinCount; ++k) {
                            if (rNode->InputPins[k].Id == rPin.ParentPinId) {
                                pin.ParentPinIdx = k;
                                break;
                            }
                        }
                    }
                    if (!rPin.Id.empty()) {
                        pinIdToNodePin[rPin.Id] = { idx, pIdx };
                    }
                    if (!isLocalVarNode && node.NodeType == ENodeType::GetVar && node.VarSlotIdx != kInvalidIRVarSlot) {
                        pin.VarSlotIdx = node.VarSlotIdx;
                    }
                    if (rPin.Links.empty() && rPin.Type != Pins::Exec && rPin.Type != "Execution") {
                        ir->Literals.push_back(ParseIRLiteralVariant(rPin.Type, rPin.DefaultValue));
                        pin.LiteralIdx = static_cast<uint32_t>(ir->Literals.size() - 1);
                    }
                    ir->InputPins.push_back(std::move(pin));
                }

                for (uint16_t pIdx = 0; pIdx < node.OutputPinCount; ++pIdx) {
                    const RuntimePin& rPin = rNode->OutputPins[pIdx];
                    IRPin pin;
                    pin.PinIdx = pIdx;
                    pin.Name = rPin.Name;
                    pin.Type = rPin.Type;
                    pin.Direction = RuntimePinDirection::Output;
                    pin.IsSplit = rPin.IsSplit;
                    pin.IsSubPin = rPin.IsSubPin;
                    if (!rPin.ParentPinId.empty()) {
                        for (uint16_t k = 0; k < node.OutputPinCount; ++k) {
                            if (rNode->OutputPins[k].Id == rPin.ParentPinId) {
                                pin.ParentPinIdx = k;
                                break;
                            }
                        }
                    }
                    if (!rPin.Id.empty()) {
                        pinIdToNodePin[rPin.Id] = { idx, pIdx };
                    }
                    if (!isLocalVarNode && node.NodeType == ENodeType::GetVar && node.VarSlotIdx != kInvalidIRVarSlot) {
                        pin.VarSlotIdx = node.VarSlotIdx;
                    }
                    ir->OutputPins.push_back(std::move(pin));
                }

                ir->Nodes.push_back(std::move(node));
            }

            // Resolve links within this graph
            auto resolvePinTarget = [&](const std::string& targetNodeId, const std::string& targetPinId, bool expectOutput) -> IRLink {
                auto itPin = pinIdToNodePin.find(targetPinId);
                if (itPin != pinIdToNodePin.end()) {
                    return { itPin->second.first, itPin->second.second };
                }
                auto itNode = nodeIdToIdx.find(targetNodeId);
                if (itNode != nodeIdToIdx.end()) {
                    const IRNode& targetNode = ir->Nodes[itNode->second];
                    const auto& slice = expectOutput ? ir->OutputPins : ir->InputPins;
                    uint32_t offset = expectOutput ? targetNode.OutputPinOffset : targetNode.InputPinOffset;
                    uint16_t count = expectOutput ? targetNode.OutputPinCount : targetNode.InputPinCount;
                    for (uint16_t i = 0; i < count; ++i) {
                        if (slice[offset + i].Name == targetPinId) {
                            return { itNode->second, i };
                        }
                    }
                    if (count > 0) {
                        return { itNode->second, 0 };
                    }
                }
                return {};
            };

            for (const RuntimeNode* rNode : orderedNodes) {
                uint32_t idx = nodeIdToIdx[rNode->Id];
                const IRNode& irNode = ir->Nodes[idx];

                for (uint16_t pIdx = 0; pIdx < irNode.InputPinCount; ++pIdx) {
                    const RuntimePin& rPin = rNode->InputPins[pIdx];
                    IRPin& irPin = ir->InputPins[irNode.InputPinOffset + pIdx];
                    for (const auto& [tgtNodeId, tgtPinId] : rPin.Links) {
                        IRLink link = resolvePinTarget(tgtNodeId, tgtPinId, true);
                        if (link.IsValid()) {
                            if (!irPin.PrimaryLink.IsValid()) irPin.PrimaryLink = link;
                            else irPin.AdditionalLinks.push_back(link);
                        }
                    }
                }

                for (uint16_t pIdx = 0; pIdx < irNode.OutputPinCount; ++pIdx) {
                    const RuntimePin& rPin = rNode->OutputPins[pIdx];
                    IRPin& irPin = ir->OutputPins[irNode.OutputPinOffset + pIdx];
                    for (const auto& [tgtNodeId, tgtPinId] : rPin.Links) {
                        IRLink link = resolvePinTarget(tgtNodeId, tgtPinId, false);
                        if (link.IsValid()) {
                            if (!irPin.PrimaryLink.IsValid()) irPin.PrimaryLink = link;
                            else irPin.AdditionalLinks.push_back(link);
                        }
                    }
                }
            }
        };

        // 2. Append main graph
        appendGraph(runtimeGraph, nullptr);

        // 3. Append all BlueprintFunction graphs and local variables
        for (const auto& func : functions) {
            CompiledBlueprintIR::FunctionMetadata fnMeta;
            fnMeta.Name = func.Name;
            for (const auto& lv : func.LocalVariables) {
                uint16_t slotIdx = static_cast<uint16_t>(fnMeta.LocalVarSlotNames.size());
                fnMeta.LocalVarSlotNames.push_back(lv.Name);
                fnMeta.LocalVarSlots[lv.Name] = slotIdx;
                fnMeta.LocalVarSlots[std::to_string(static_cast<uint64_t>(lv.Id))] = slotIdx;
                fnMeta.DefaultLocalValues.push_back(
                    ParseIRLiteralVariant(VariableTypeToPinType(lv.Type), lv.DefaultValue)
                );
            }
            for (const auto& inP : func.Inputs) fnMeta.InputParamNames.push_back(inP.Name);
            for (const auto& outP : func.Outputs) fnMeta.OutputParamNames.push_back(outP.Name);

            ir->Functions[func.Name] = fnMeta;
            if (func.Graph) {
                appendGraph(func.Graph.get(), &ir->Functions[func.Name]);
            }
        }

        // 4. Populate O(1) Event & Function Entry Jump Table
        for (const auto& node : ir->Nodes) {
            if (node.NodeType == ENodeType::PrintString) continue;
            const std::string& nType = node.OriginalNodeType;
            const std::string& nTitle = node.Title;

            if (nType == "event_begin_play" || nTitle == "Begin Play") {
                ir->EventEntryTable["event_begin_play"] = node.NodeIdx;
            } else if (nType == "event_tick" || nTitle == "Tick") {
                ir->EventEntryTable["event_tick"] = node.NodeIdx;
            } else if (nType == "event_end_play" || nTitle == "End Play") {
                ir->EventEntryTable["event_end_play"] = node.NodeIdx;
            } else if (nType == "event_anim_notify" || nTitle == "AnimNotify") {
                ir->EventEntryTable["event_anim_notify"] = node.NodeIdx;
            } else if (nType.rfind("AnimNotify_", 0) == 0) {
                ir->EventEntryTable[nType] = node.NodeIdx;
            } else if (nType == "function_entry" || node.NodeType == ENodeType::FunctionEntry) {
                const std::string& fnKey = !node.CustomIdentifier.empty() ? node.CustomIdentifier : nTitle;
                ir->EventEntryTable["function_" + fnKey] = node.NodeIdx;
            } else if (!nType.empty() && nType.rfind("event_", 0) == 0) {
                ir->EventEntryTable[nType] = node.NodeIdx;
            } else if (nType == "custom_event" || node.NodeType == ENodeType::CustomEvent) {
                ir->EventEntryTable["customevent_" + nTitle] = node.NodeIdx;
            }
        }

        return ir;
    }

    std::shared_ptr<CompiledBlueprintIR> BlueprintIRBuilder::EnsureCompiledIR(
        const std::shared_ptr<BlueprintGeneratedClass>& genClass
    ) {
        static const std::vector<BlueprintVariable> kEmptyVars;
        static const std::vector<BlueprintFunction> kEmptyFuncs;
        return EnsureCompiledIR(genClass, kEmptyVars, kEmptyFuncs);
    }

    std::shared_ptr<CompiledBlueprintIR> BlueprintIRBuilder::EnsureCompiledIR(
        const std::shared_ptr<BlueprintGeneratedClass>& genClass,
        const std::vector<BlueprintVariable>& variables
    ) {
        static const std::vector<BlueprintFunction> kEmptyFuncs;
        return EnsureCompiledIR(genClass, variables, kEmptyFuncs);
    }

    std::shared_ptr<CompiledBlueprintIR> BlueprintIRBuilder::EnsureCompiledIR(
        const std::shared_ptr<BlueprintGeneratedClass>& genClass,
        const std::vector<BlueprintVariable>& variables,
        const std::vector<BlueprintFunction>& functions
    ) {
        if (!genClass) return nullptr;
        if (genClass->CompiledIR) return genClass->CompiledIR;
        if (!genClass->MainGraph) return nullptr;
        genClass->CompiledIR = BuildFromRuntimeGraph(genClass->MainGraph.get(), variables, functions);
        return genClass->CompiledIR;
    }

    // Can be used for debugging / logging compiled flat IR
    std::string DisassembleIR(const CompiledBlueprintIR& ir) {
        std::stringstream ss;
        ss << "=== CompiledBlueprintIR Disassembly ===\n";
        ss << "Nodes: " << ir.Nodes.size() << ", Literals: " << ir.Literals.size() 
           << ", Variables: " << ir.VariableSlotNames.size() << "\n";
        
        ss << "--- Event Entry Table ---\n";
        for (const auto& [event, nodeIdx] : ir.EventEntryTable) {
            ss << "  [" << event << "] -> Node #" << nodeIdx << "\n";
        }

        ss << "--- Nodes ---\n";
        for (const auto& node : ir.Nodes) {
            ss << "  Node #" << node.NodeIdx << " [" << node.Title << "] (Type=" 
               << static_cast<uint32_t>(node.NodeType) << (node.IsPure ? ", Pure" : "") << ")\n";
            for (uint16_t i = 0; i < node.InputPinCount; ++i) {
                const auto* pin = ir.GetInputPin(&node, i);
                if (pin) {
                    ss << "    IN  #" << i << " " << pin->Name << " (" << pin->Type << ")";
                    if (pin->HasLink()) {
                        ss << " -> Node #" << pin->PrimaryLink.TargetNodeIdx << " Pin #" << pin->PrimaryLink.TargetPinIdx;
                    } else if (pin->LiteralIdx != kInvalidIRIndex) {
                        ss << " [Literal #" << pin->LiteralIdx << "]";
                    }
                    ss << "\n";
                }
            }
            for (uint16_t i = 0; i < node.OutputPinCount; ++i) {
                const auto* pin = ir.GetOutputPin(&node, i);
                if (pin) {
                    ss << "    OUT #" << i << " " << pin->Name << " (" << pin->Type << ")";
                    if (pin->HasLink()) {
                        ss << " -> Node #" << pin->PrimaryLink.TargetNodeIdx << " Pin #" << pin->PrimaryLink.TargetPinIdx;
                    }
                    ss << "\n";
                }
            }
        }
        return ss.str();
    }

}
