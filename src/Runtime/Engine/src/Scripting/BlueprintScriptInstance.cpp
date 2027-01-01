#include "Engivix/Scripting/BlueprintScriptInstance.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/BlueprintAsset.h"
#include "Engivix/Animation/SkeletalAnimation.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Scene/Scene.h"
#include "EngivixUI/Runtime/Core/Utilities/UILogger.h"

namespace Engivix {

    BlueprintScriptInstance::BlueprintScriptInstance(uint64_t assetHandle)
        : m_AssetHandle(assetHandle)
    {
    }

    BlueprintScriptInstance::~BlueprintScriptInstance()
    {
        BlueprintFiberVM::UnregisterContext(GetEntity());
        m_FiberContext.OnPrintLog = nullptr;
        m_FiberContext.OnDetailedPrintLog = nullptr;
        m_CompiledIR.reset();
        m_UseFiberIR = false;

        if (GetEntity().IsValid() && HasComponent<BlueprintComponent>()) {
            auto& bc = GetComponent<BlueprintComponent>();
            if (bc.RuntimeInstance == &m_FiberContext || bc.RuntimeInstance == this) {
                bc.RuntimeInstance = nullptr;
            }
        }
    }

    void BlueprintScriptInstance::OnCreate()
    {
        auto bpAsset = AssetManager::GetBlueprint(m_AssetHandle);
        if (!bpAsset || !bpAsset->GeneratedClass || !bpAsset->GeneratedClass->MainGraph) {
            return;
        }

        m_CompiledIR = BlueprintIRBuilder::EnsureCompiledIR(
            bpAsset->GeneratedClass,
            bpAsset->Variables,
            bpAsset->Functions
        );
        if (!m_CompiledIR || !BlueprintFiberVM::SupportsGraph(*m_CompiledIR)) {
            ENG_CORE_ERROR("BlueprintScriptInstance: Failed to build or validate CompiledBlueprintIR for asset {}", m_AssetHandle);
            return;
        }

        m_UseFiberIR = true;
        m_FiberContext = BlueprintFiberVM::CreateContext(*m_CompiledIR, GetEntity(), GetScene());

        if (HasComponent<BlueprintComponent>()) {
            auto& bc = GetComponent<BlueprintComponent>();
            for (const auto& [varName, varVal] : bc.PropertyOverrides) {
                uint16_t slotIdx = m_CompiledIR->FindVariableSlot(varName);
                if (slotIdx != kInvalidIRVarSlot && slotIdx < m_FiberContext.InstanceVarSlots.size()) {
                    m_FiberContext.InstanceVarSlots[slotIdx] = varVal;
                }
            }
            bc.RuntimeInstance = &m_FiberContext;
        }

        m_FiberContext.OnPrintLog = [](const std::string& msg) {
            ENG_CORE_INFO("[BlueprintIR] {}", msg);
            Engivix::UI::UILogger::info("[BlueprintIR] {}", msg);
        };
        m_FiberContext.OnDetailedPrintLog = [this](const std::string& msg, bool printToScreen, bool /*printToLog*/, glm::vec4 color, float duration, const std::string& key) {
            if (printToScreen && GetScene()) {
                GetScene()->AddScreenMessage(key, duration, color, msg);
            }
        };

        BlueprintFiberVM::RegisterContext(GetEntity(), &m_FiberContext, m_CompiledIR.get());
        BlueprintFiberVM::ExecuteEvent(m_FiberContext, *m_CompiledIR, "event_begin_play");
    }

    void BlueprintScriptInstance::OnUpdate(float deltaTime)
    {
        if (m_UseFiberIR && m_CompiledIR) {
            BlueprintFiberVM::StepFiber(m_FiberContext, *m_CompiledIR, deltaTime);
            if (m_CompiledIR->FindEventEntry("event_tick") != kInvalidIRIndex) {
                BlueprintFiberVM::ExecuteEvent(m_FiberContext, *m_CompiledIR, "event_tick", { deltaTime });
            }
        }
    }

    void BlueprintScriptInstance::OnDestroy()
    {
        if (m_UseFiberIR && m_CompiledIR) {
            if (m_CompiledIR->FindEventEntry("event_end_play") != kInvalidIRIndex) {
                BlueprintFiberVM::ExecuteEvent(m_FiberContext, *m_CompiledIR, "event_end_play");
            }
        }
        BlueprintFiberVM::UnregisterContext(GetEntity());
        m_FiberContext.OnPrintLog = nullptr;
        m_FiberContext.OnDetailedPrintLog = nullptr;
        m_CompiledIR.reset();
        m_UseFiberIR = false;

        if (GetEntity().IsValid() && HasComponent<BlueprintComponent>()) {
            auto& bc = GetComponent<BlueprintComponent>();
            if (bc.RuntimeInstance == &m_FiberContext || bc.RuntimeInstance == this) {
                bc.RuntimeInstance = nullptr;
            }
        }
    }

    void BlueprintScriptInstance::OnCollisionBegin(Entity other)
    {
        if (m_UseFiberIR && m_CompiledIR && m_CompiledIR->FindEventEntry("event_collision_begin") != kInvalidIRIndex) {
            BlueprintFiberVM::ExecuteEvent(m_FiberContext, *m_CompiledIR, "event_collision_begin",
                std::vector<BPVariant>{ BPVariant(other) });
        }
    }

    void BlueprintScriptInstance::OnCollisionEnd(Entity other)
    {
        if (m_UseFiberIR && m_CompiledIR && m_CompiledIR->FindEventEntry("event_collision_end") != kInvalidIRIndex) {
            BlueprintFiberVM::ExecuteEvent(m_FiberContext, *m_CompiledIR, "event_collision_end",
                std::vector<BPVariant>{ BPVariant(other) });
        }
    }

    void BlueprintScriptInstance::OnTriggerEnter(Entity other)
    {
        if (m_UseFiberIR && m_CompiledIR && m_CompiledIR->FindEventEntry("event_trigger_enter") != kInvalidIRIndex) {
            BlueprintFiberVM::ExecuteEvent(m_FiberContext, *m_CompiledIR, "event_trigger_enter",
                std::vector<BPVariant>{ BPVariant(other) });
        }
    }

    void BlueprintScriptInstance::OnTriggerExit(Entity other)
    {
        if (m_UseFiberIR && m_CompiledIR && m_CompiledIR->FindEventEntry("event_trigger_exit") != kInvalidIRIndex) {
            BlueprintFiberVM::ExecuteEvent(m_FiberContext, *m_CompiledIR, "event_trigger_exit",
                std::vector<BPVariant>{ BPVariant(other) });
        }
    }

    void BlueprintScriptInstance::OnAnimNotify(const AnimNotifyEvent& notify)
    {
        if (m_UseFiberIR && m_CompiledIR) {
            if (m_CompiledIR->FindEventEntry("event_anim_notify") != kInvalidIRIndex) {
                BlueprintFiberVM::ExecuteEvent(m_FiberContext, *m_CompiledIR, "event_anim_notify",
                    std::vector<BPVariant>{ BPVariant(notify.Name), BPVariant(notify.Payload) });
            }
            if (!notify.Name.empty()) {
                std::string specific = "AnimNotify_" + notify.Name;
                if (m_CompiledIR->FindEventEntry(specific) != kInvalidIRIndex) {
                    BlueprintFiberVM::ExecuteEvent(m_FiberContext, *m_CompiledIR, specific,
                        std::vector<BPVariant>{ BPVariant(notify.Payload) });
                }
            }
        }
    }

}
