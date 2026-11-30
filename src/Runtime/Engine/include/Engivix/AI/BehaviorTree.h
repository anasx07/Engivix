#pragma once
#include "Engivix/Core.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/ComponentReflection.h"
#include "Engivix/Core/BlueprintCallStack.h" // for BPVariant
#include <string>
#include <vector>
#include <unordered_map>
#include <memory>
#include <algorithm>
#include <fstream>
#include <nlohmann/json.hpp>

namespace Engivix {

    // ────── 1. Blackboard System (AI Memory) ──────

    struct BlackboardComponent {
        std::unordered_map<std::string, BPVariant> Values;

        template<typename T>
        T Get(const std::string& key, const T& defaultValue = T()) const {
            auto it = Values.find(key);
            if (it != Values.end() && std::holds_alternative<T>(it->second)) {
                return std::get<T>(it->second);
            }
            return defaultValue;
        }

        template<typename T>
        void Set(const std::string& key, const T& value) {
            Values[key] = value;
        }

        bool Has(const std::string& key) const {
            return Values.find(key) != Values.end();
        }

        void Clear(const std::string& key) {
            Values.erase(key);
        }

        BlackboardComponent() = default;
        BlackboardComponent(const BlackboardComponent&) = default;
        
        static constexpr const char* GetTypeName() { return "BlackboardComponent"; }
        static constexpr uint32_t GetVersion() { return 1; }
        static constexpr auto GetFields() { return std::make_tuple(); }
    };

    // ────── 2. Behavior Tree Nodes ──────

    class BTNode;

    enum class EBTStatus : uint8_t {
        Success = 0,
        Failure,
        Running
    };

    struct BehaviorTreeComponent {
        std::shared_ptr<BTNode> Root;
        std::unordered_map<std::string, EBTStatus> ActiveNodesThisFrame;

        BehaviorTreeComponent() = default;
        BehaviorTreeComponent(const BehaviorTreeComponent&) = default;

        static constexpr const char* GetTypeName() { return "BehaviorTreeComponent"; }
        static constexpr uint32_t GetVersion() { return 1; }
        static constexpr auto GetFields() { return std::make_tuple(); }
    };

    class BTNode {
    public:
        virtual ~BTNode() = default;
        std::string Name;

        EBTStatus Tick(Entity entity, float deltaTime) {
            EBTStatus status = OnTick(entity, deltaTime);
            if (entity && entity.HasComponent<BehaviorTreeComponent>() && !Name.empty()) {
                entity.GetComponent<BehaviorTreeComponent>().ActiveNodesThisFrame[Name] = status;
            }
            return status;
        }

    protected:
        virtual EBTStatus OnTick(Entity entity, float deltaTime) = 0;
    };

    // --- Composites ---

    class BTSequence : public BTNode {
    public:
        std::vector<std::shared_ptr<BTNode>> Children;
        size_t CurrentChildIndex = 0;

    protected:
        virtual EBTStatus OnTick(Entity entity, float deltaTime) override {
            while (CurrentChildIndex < Children.size()) {
                EBTStatus status = Children[CurrentChildIndex]->Tick(entity, deltaTime);
                if (status == EBTStatus::Failure) {
                    CurrentChildIndex = 0;
                    return EBTStatus::Failure;
                } else if (status == EBTStatus::Running) {
                    return EBTStatus::Running;
                } else {
                    CurrentChildIndex++;
                }
            }
            CurrentChildIndex = 0;
            return EBTStatus::Success;
        }
    };

    class BTSelector : public BTNode {
    public:
        std::vector<std::shared_ptr<BTNode>> Children;
        size_t CurrentChildIndex = 0;

    protected:
        virtual EBTStatus OnTick(Entity entity, float deltaTime) override {
            while (CurrentChildIndex < Children.size()) {
                EBTStatus status = Children[CurrentChildIndex]->Tick(entity, deltaTime);
                if (status == EBTStatus::Success) {
                    CurrentChildIndex = 0;
                    return EBTStatus::Success;
                } else if (status == EBTStatus::Running) {
                    return EBTStatus::Running;
                } else {
                    CurrentChildIndex++;
                }
            }
            CurrentChildIndex = 0;
            return EBTStatus::Failure;
        }
    };

    // --- Decorators ---

    class BTForceSuccess : public BTNode {
    public:
        std::shared_ptr<BTNode> Child;

    protected:
        virtual EBTStatus OnTick(Entity entity, float deltaTime) override {
            if (!Child) return EBTStatus::Success;
            EBTStatus status = Child->Tick(entity, deltaTime);
            if (status == EBTStatus::Running) return EBTStatus::Running;
            return EBTStatus::Success;
        }
    };

    class BTCooldown : public BTNode {
    public:
        std::shared_ptr<BTNode> Child;
        float CooldownTime = 0.0f;
        float TimeRemaining = 0.0f;

        BTCooldown(float cooldown, std::shared_ptr<BTNode> child = nullptr) 
            : Child(child), CooldownTime(cooldown) {}

    protected:
        virtual EBTStatus OnTick(Entity entity, float deltaTime) override {
            if (TimeRemaining > 0.0f) {
                TimeRemaining -= deltaTime;
                return EBTStatus::Failure;
            }

            if (!Child) return EBTStatus::Failure;
            EBTStatus status = Child->Tick(entity, deltaTime);
            if (status != EBTStatus::Running) {
                TimeRemaining = CooldownTime;
            }
            return status;
        }
    };

    // --- Leaf Actions ---

    class BTWait : public BTNode {
    public:
        float WaitTime = 0.0f;
        float TimeRemaining = 0.0f;
        bool Started = false;

        BTWait(float time) : WaitTime(time) {}

    protected:
        virtual EBTStatus OnTick(Entity entity, float deltaTime) override {
            if (!Started) {
                TimeRemaining = WaitTime;
                Started = true;
            }

            TimeRemaining -= deltaTime;
            if (TimeRemaining <= 0.0f) {
                Started = false;
                return EBTStatus::Success;
            }
            return EBTStatus::Running;
        }
    };

    template<typename T>
    class BTSetBlackboard : public BTNode {
    public:
        std::string Key;
        T Value;

        BTSetBlackboard(const std::string& key, T value) : Key(key), Value(value) {}

    protected:
        virtual EBTStatus OnTick(Entity entity, float deltaTime) override {
            if (entity.HasComponent<BlackboardComponent>()) {
                entity.GetComponent<BlackboardComponent>().template Set<T>(Key, Value);
                return EBTStatus::Success;
            }
            return EBTStatus::Failure;
        }
    };

    // ────── 3. Behavior Tree Component ──────

    inline std::shared_ptr<BTNode> DeserializeBTNode(const nlohmann::json& j) {
        if (!j.contains("Type")) return nullptr;
        std::string type = j["Type"];
        std::shared_ptr<BTNode> node = nullptr;

        if (type == "Sequence") {
            auto seq = std::make_shared<BTSequence>();
            if (j.contains("Children")) {
                for (const auto& childJ : j["Children"]) {
                    if (auto child = DeserializeBTNode(childJ)) {
                        seq->Children.push_back(child);
                    }
                }
            }
            node = seq;
        } else if (type == "Selector") {
            auto sel = std::make_shared<BTSelector>();
            if (j.contains("Children")) {
                for (const auto& childJ : j["Children"]) {
                    if (auto child = DeserializeBTNode(childJ)) {
                        sel->Children.push_back(child);
                    }
                }
            }
            node = sel;
        } else if (type == "Cooldown") {
            float cooldown = j.value("CooldownTime", 0.0f);
            std::shared_ptr<BTNode> child = nullptr;
            if (j.contains("Child")) {
                child = DeserializeBTNode(j["Child"]);
            }
            node = std::make_shared<BTCooldown>(cooldown, child);
        } else if (type == "ForceSuccess") {
            auto force = std::make_shared<BTForceSuccess>();
            if (j.contains("Child")) {
                force->Child = DeserializeBTNode(j["Child"]);
            }
            node = force;
        } else if (type == "Wait") {
            float waitTime = j.value("WaitTime", 0.0f);
            node = std::make_shared<BTWait>(waitTime);
        } else if (type == "SetBlackboardInt" || type == "SetBlackboard") {
            std::string key = j.value("Key", "");
            int val = j.value("Value", 0);
            node = std::make_shared<BTSetBlackboard<int>>(key, val);
        } else if (type == "SetBlackboardFloat") {
            std::string key = j.value("Key", "");
            float val = j.value("Value", 0.0f);
            node = std::make_shared<BTSetBlackboard<float>>(key, val);
        } else if (type == "SetBlackboardBool") {
            std::string key = j.value("Key", "");
            bool val = j.value("Value", false);
            node = std::make_shared<BTSetBlackboard<bool>>(key, val);
        } else if (type == "SetBlackboardString") {
            std::string key = j.value("Key", "");
            std::string val = j.value("Value", "");
            node = std::make_shared<BTSetBlackboard<std::string>>(key, val);
        }

        if (node) {
            node->Name = j.value("Name", "");
        }
        return node;
    }

    inline std::shared_ptr<BTNode> LoadBehaviorTree(const std::string& filePath) {
        try {
            std::ifstream file(filePath);
            if (!file.is_open()) return nullptr;
            nlohmann::json j;
            file >> j;
            return DeserializeBTNode(j);
        } catch (...) {
            return nullptr;
        }
    }

}
