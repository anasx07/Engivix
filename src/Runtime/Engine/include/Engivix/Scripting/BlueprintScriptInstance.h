#pragma once
#include "Engivix/Scene/ScriptableEntity.h"
#include "Engivix/Core/BlueprintIR.h"
#include "Engivix/Core/BlueprintFiber.h"
#include <memory>

namespace Engivix {

    class ENGIVIX_API BlueprintScriptInstance : public ScriptableEntity {
    public:
        BlueprintScriptInstance(uint64_t assetHandle);
        virtual ~BlueprintScriptInstance();

        bool IsUsingFiberIR() const { return m_UseFiberIR; }
        const CompiledBlueprintIR* GetCompiledIR() const { return m_CompiledIR.get(); }
        const ExecutionContext& GetFiberContext() const { return m_FiberContext; }
        ExecutionContext& GetFiberContext() { return m_FiberContext; }

    protected:
        virtual void OnCreate() override;
        virtual void OnUpdate(float deltaTime) override;
        virtual void OnDestroy() override;
        virtual void OnCollisionBegin(Entity other) override;
        virtual void OnCollisionEnd(Entity other) override;
        virtual void OnTriggerEnter(Entity other) override;
        virtual void OnTriggerExit(Entity other) override;
        virtual void OnAnimNotify(const AnimNotifyEvent& notify) override;

        friend class Scene;
        friend class PhysicsWorld;

    private:
        uint64_t m_AssetHandle;
        std::shared_ptr<CompiledBlueprintIR> m_CompiledIR;
        ExecutionContext m_FiberContext;
        bool m_UseFiberIR = false;
    };

}
