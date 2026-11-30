#pragma once
#include <memory>
#include <vector>
#include <string>

#include "Engivix/Core/BlueprintRuntime.h"
#include "Engivix/Core/BlueprintCallStack.h"

namespace Engivix {

    enum class LatentActionStatus {
        Running,
        Completed
    };

    class BlueprintLatentAction {
    public:
        virtual ~BlueprintLatentAction() = default;
        virtual LatentActionStatus Update(float dt) = 0;
        virtual const Engivix::RuntimeNode* GetNode() const = 0;
        virtual std::shared_ptr<Engivix::RuntimeGraph> GetGraph() const = 0;

        std::vector<LoopFrame> LoopStack;
        std::vector<CallFrame> CallStack;
        std::vector<SequenceBranch> SequenceStack;
        std::string ResumePinName = "Completed";
    };

    class DelayAction : public BlueprintLatentAction {
    public:
        DelayAction(float duration, const Engivix::RuntimeNode* node, std::shared_ptr<Engivix::RuntimeGraph> graph)
            : m_Duration(duration), m_Elapsed(0.0f), m_Node(node), m_Graph(graph) {}

        LatentActionStatus Update(float dt) override {
            m_Elapsed += dt;
            return (m_Elapsed >= m_Duration) ? LatentActionStatus::Completed : LatentActionStatus::Running;
        }

        const Engivix::RuntimeNode* GetNode() const override { return m_Node; }
        std::shared_ptr<Engivix::RuntimeGraph> GetGraph() const override { return m_Graph; }

    private:
        float m_Duration;
        float m_Elapsed;
        const Engivix::RuntimeNode* m_Node;
        std::shared_ptr<Engivix::RuntimeGraph> m_Graph;
    };

    class RetriggerableDelayAction : public BlueprintLatentAction {
    public:
        RetriggerableDelayAction(float duration, const Engivix::RuntimeNode* node, std::shared_ptr<Engivix::RuntimeGraph> graph)
            : m_Duration(duration), m_Elapsed(0.0f), m_Node(node), m_Graph(graph) {}

        LatentActionStatus Update(float dt) override {
            m_Elapsed += dt;
            return (m_Elapsed >= m_Duration) ? LatentActionStatus::Completed : LatentActionStatus::Running;
        }

        void Retrigger(float newDuration) {
            m_Duration = newDuration;
            m_Elapsed = 0.0f;
        }

        float GetRemainingTime() const { return (m_Duration > m_Elapsed) ? (m_Duration - m_Elapsed) : 0.0f; }

        const Engivix::RuntimeNode* GetNode() const override { return m_Node; }
        std::shared_ptr<Engivix::RuntimeGraph> GetGraph() const override { return m_Graph; }

    private:
        float m_Duration;
        float m_Elapsed;
        const Engivix::RuntimeNode* m_Node;
        std::shared_ptr<Engivix::RuntimeGraph> m_Graph;
    };

}
