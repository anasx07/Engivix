#pragma once

#include "Engivix/Core.h"
#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Editor/Widgets/Property/SPropertyGrid.h"
#include "EngivixUI/Runtime/Core/Interfaces/IPropertyObject.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Data/Binding.h"

namespace Engivix::UI {

    class ENG_UI_EDITOR_API SInspectorPanel : public SCompoundWidget, public IPropertyVisitor {
    public:
        void construct();
        
        // Inspect an object (rebuilds UI)
        void inspect(IPropertyObject* obj);
        
        // Refresh values without rebuilding
        void refresh();

        // Set filter text to search properties
        void setFilter(const std::string& text);

        // Callback when any property is changed via UI
        std::function<void()> onPropertyChanged;
        
        // Shared Grid State for alignment
        std::shared_ptr<PropertyGridState> getGridState() const { return m_gridState; }

        // --- IPropertyVisitor Implementation (Legacy) ---
        void category(const std::string& name) override;
        void text(const std::string& name, std::string& value) override;
        void text(const std::string& name, std::function<std::string()> get, std::function<void(std::string)> set) override;
        void vector3(const std::string& name, glm::vec3& value) override;
        void vector3(const std::string& name, std::function<glm::vec3()> get, std::function<void(glm::vec3)> set) override;
        void floating(const std::string& name, float& value) override;
        void floating(const std::string& name, std::function<float()> get, std::function<void(float)> set) override;
        
        // --- IPropertyVisitor Implementation (Reactive) ---
        void property(const std::string& name, TBindableProperty<float>& prop) override;
        void property(const std::string& name, TBindableProperty<std::string>& prop) override;
        void property(const std::string& name, TBindableProperty<glm::vec3>& prop) override;
        void property(const std::string& name, TBindableProperty<glm::vec2>& prop) override;
        void property(const std::string& name, TBindableProperty<int>& prop) override;
        void property(const std::string& name, TBindableProperty<bool>& prop) override;

    private:
        struct PropertyEntry {
            std::string name;
            Ref<SWidget> widget;
            FPropertyHandle bindingHandle; // RAII handle for reactive bindings
        };

        Ref<SVerticalBox> m_contentBox;
        Ref<SPropertySection> m_activeSection; 
        IPropertyObject* m_currentObject = nullptr;
        
        std::vector<PropertyEntry> m_properties;
        size_t m_currentPropertyIndex = 0;
        bool m_isRefreshing = false;
        std::string m_searchFilter;
        std::string m_pendingCategoryName;
        
        // Binding context holds all reactive bindings for this panel
        FBindingContext m_bindingContext;

        // Helper to add a row
        void addRow(const std::string& label, Ref<SWidget> widget);
        
        std::shared_ptr<PropertyGridState> m_gridState;
        int m_globalRowIndex = 0;
    };

}





