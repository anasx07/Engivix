#pragma once

#include "Engivix/Core.h"

#include "Engivix/Core/Ref.h"
#include "Engivix/Core/RefCounted.h"
#include "SDockTab.h"
#include "SDockNode.h"
#include "SDockSpace.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSplitter.h"
#include <string>
#include <vector>
#include <memory>
#include <functional>
#include <unordered_map>
#include <nlohmann/json.hpp>

namespace Engivix::UI {

    struct FSpawnTabArgs {
        std::string TabId;
        nlohmann::json Payload;
    };

    using FOnSpawnTab = std::function<Ref<SDockTab>(const FSpawnTabArgs&)>;

    struct FTabSpawnerEntry {
        std::string TabId;
        std::string DisplayName;
        std::string IconName;
        FOnSpawnTab Spawner;
        bool CanClose = true;
    };

    enum class ELayoutNodeType {
        Area,
        Splitter,
        Stack
    };

    enum class ETabState {
        OpenedTab,
        ClosedTab
    };

    class FLayoutNode {
    public:
        virtual ~FLayoutNode() = default;
        ELayoutNodeType GetType() const { return m_Type; }
        float GetSizeCoefficient() const { return m_SizeCoefficient; }
        void SetSizeCoefficient(float Coeff) { m_SizeCoefficient = Coeff; }
    protected:
        explicit FLayoutNode(ELayoutNodeType Type) : m_Type(Type) {}
        ELayoutNodeType m_Type;
        float m_SizeCoefficient = 1.0f;
    };

    class FStack : public FLayoutNode, public std::enable_shared_from_this<FStack> {
    public:
        FStack() : FLayoutNode(ELayoutNodeType::Stack) {}

        static std::shared_ptr<FStack> Create() {
            return std::make_shared<FStack>();
        }

        struct FTabSpec {
            std::string TabId;
            ETabState State = ETabState::OpenedTab;
        };

        std::shared_ptr<FStack> AddTab(const std::string& TabId, ETabState State = ETabState::OpenedTab) {
            m_Tabs.push_back({TabId, State});
            if (m_ForegroundTab.empty() && State == ETabState::OpenedTab) {
                m_ForegroundTab = TabId;
            }
            return shared_from_this();
        }

        std::shared_ptr<FStack> SetForegroundTab(const std::string& TabId) {
            m_ForegroundTab = TabId;
            return shared_from_this();
        }

        std::shared_ptr<FStack> SetSizeCoefficient(float Coeff) {
            m_SizeCoefficient = Coeff;
            return shared_from_this();
        }

        const std::vector<FTabSpec>& GetTabs() const { return m_Tabs; }
        const std::string& GetForegroundTab() const { return m_ForegroundTab; }

    private:
        std::vector<FTabSpec> m_Tabs;
        std::string m_ForegroundTab;
    };

    class FSplitter : public FLayoutNode, public std::enable_shared_from_this<FSplitter> {
    public:
        FSplitter() : FLayoutNode(ELayoutNodeType::Splitter) {}
        explicit FSplitter(ELayoutNodeType Type) : FLayoutNode(Type) {}

        static std::shared_ptr<FSplitter> Create(ESplitDirection Orientation = ESplitDirection::Horizontal, float Coeff = 1.0f) {
            auto s = std::make_shared<FSplitter>();
            s->SetOrientation(Orientation);
            s->SetSizeCoefficient(Coeff);
            return s;
        }

        std::shared_ptr<FSplitter> SetOrientation(ESplitDirection Orientation) {
            m_Orientation = Orientation;
            return shared_from_this();
        }

        std::shared_ptr<FSplitter> SetSizeCoefficient(float Coeff) {
            m_SizeCoefficient = Coeff;
            return shared_from_this();
        }

        std::shared_ptr<FSplitter> Split(std::shared_ptr<FLayoutNode> Child) {
            if (Child) m_Children.push_back(Child);
            return shared_from_this();
        }

        ESplitDirection GetOrientation() const { return m_Orientation; }
        const std::vector<std::shared_ptr<FLayoutNode>>& GetChildren() const { return m_Children; }

    protected:
        ESplitDirection m_Orientation = ESplitDirection::Horizontal;
        std::vector<std::shared_ptr<FLayoutNode>> m_Children;
    };

    class FArea : public FSplitter {
    public:
        FArea() : FSplitter(ELayoutNodeType::Area) {}
        FArea(float Width, float Height) : FSplitter(ELayoutNodeType::Area), m_Size(Width, Height) {}

        glm::vec2 GetSize() const { return m_Size; }
        void SetSize(const glm::vec2& Size) { m_Size = Size; }

    private:
        glm::vec2 m_Size = {1280.0f, 720.0f};
    };

    class FLayout : public std::enable_shared_from_this<FLayout> {
    public:
        explicit FLayout(const std::string& Name) : m_Name(Name) {}

        static std::shared_ptr<FLayout> NewLayout(const std::string& Name) {
            return std::make_shared<FLayout>(Name);
        }

        static std::shared_ptr<FArea> NewPrimaryArea() {
            return std::make_shared<FArea>();
        }

        static std::shared_ptr<FArea> NewArea(float Width, float Height) {
            return std::make_shared<FArea>(Width, Height);
        }

        static std::shared_ptr<FSplitter> NewSplitter() {
            return std::make_shared<FSplitter>();
        }

        static std::shared_ptr<FStack> NewStack() {
            return std::make_shared<FStack>();
        }

        std::shared_ptr<FLayout> AddArea(std::shared_ptr<FSplitter> Area) {
            if (Area) {
                m_Areas.push_back(Area);
                if (!m_PrimaryArea) m_PrimaryArea = Area;
            }
            return shared_from_this();
        }

        const std::string& GetLayoutName() const { return m_Name; }
        std::shared_ptr<FSplitter> GetPrimaryArea() const { return m_PrimaryArea; }
        const std::vector<std::shared_ptr<FSplitter>>& GetAreas() const { return m_Areas; }

    private:
        std::string m_Name;
        std::shared_ptr<FSplitter> m_PrimaryArea;
        std::vector<std::shared_ptr<FSplitter>> m_Areas;
    };

    /**
     * @brief Unreal Engine 5 Slate FTabManager equivalent.
     * Manages tab registration, persistent layouts, spawning tabs on demand,
     * activating/focusing live tabs, and restoring layouts.
     */
    class ENG_UI_EDITOR_API FTabManager : public RefCounted {
    public:
        static Ref<FTabManager> Get();

        void RegisterTabSpawner(
            const std::string& TabId, 
            FOnSpawnTab Spawner, 
            const std::string& DisplayName = "", 
            const std::string& IconName = "",
            bool CanClose = true
        );
        void UnregisterTabSpawner(const std::string& TabId);
        bool HasTabSpawner(const std::string& TabId) const;
        const FTabSpawnerEntry* FindTabSpawner(const std::string& TabId) const;

        Ref<SDockTab> SpawnTab(const std::string& TabId, const nlohmann::json& payload = {});
        Ref<SDockTab> TryInvokeTab(const std::string& TabId);
        Ref<SDockTab> FindExistingLiveTab(const std::string& TabId) const;
        bool CloseTab(const std::string& TabId);

        void SetMainDockSpace(Ref<SDockSpace> DockSpace);
        Ref<SDockSpace> GetMainDockSpace() const;

        void RestoreLayout(std::shared_ptr<FLayout> Layout, Ref<SDockSpace> TargetDockSpace = nullptr);

        std::vector<FTabSpawnerEntry> GetAllRegisteredSpawners() const;

        Ref<SDockNode> FindNodeContainingTab(const std::string& TabId) const;
        Ref<SDockNode> GetPrimaryDockNode() const;

    private:
        Ref<SDockNode> BuildNodeFromLayout(std::shared_ptr<FLayoutNode> LayoutNode);
        Ref<SDockNode> FindNodeContainingTabRecursive(Ref<SDockNode> Node, const std::string& TabId) const;
        Ref<SDockNode> GetPrimaryLeafNodeRecursive(Ref<SDockNode> Node) const;

        std::unordered_map<std::string, FTabSpawnerEntry> m_Spawners;
        WeakRef<SDockSpace> m_MainDockSpace;
    };

} // namespace Engivix::UI
