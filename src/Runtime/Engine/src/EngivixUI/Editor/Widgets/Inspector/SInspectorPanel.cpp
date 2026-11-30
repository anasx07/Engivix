#include "SInspectorPanel.h"
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "EngivixUI/Runtime/Widgets/Input/SEditableText.h"
#include "EngivixUI/Runtime/Widgets/Input/SVectorInput.h"
#include "EngivixUI/Runtime/Widgets/Input/SCheckbox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include "EngivixUI/Runtime/Core/Styles/AllStyles.h"
#include "../Property/SPropertyGrid.h" // Import Standard Property Row
#include "EngivixUI/Runtime/Core/Utilities/UILogger.h"

namespace Engivix::UI {

    void SInspectorPanel::construct() {
        m_contentBox = VStack();
        m_contentBox->p(0, 6); // Use modern padding/margin shorthands
        
        // Wrap in ScrollBox to handle overflow gracefully
        setContent(
            SNew(SScrollBox)
            .orientation(SScrollBox::EOrientation::Vertical)
            [ m_contentBox ]
        );
        
        m_gridState = std::make_shared<PropertyGridState>();
        // Default width
        m_gridState->LabelColumnWidth = 120.0f;
    }

    void SInspectorPanel::inspect(IPropertyObject* obj) {
        if (!obj) return;
        m_currentObject = obj;
        m_properties.clear();
        m_contentBox->clearSlots();
        m_bindingContext.Clear(); // Clear all reactive bindings
        m_isRefreshing = false;
        m_activeSection = nullptr; // Reset active section
        m_activeSection = nullptr; // Reset active section
        m_globalRowIndex = 0;
        m_pendingCategoryName.clear();
        
        Engivix::UI::UILogger::info("SInspectorPanel: Starting inspection of object");
        m_currentObject->inspect(*this);
        Engivix::UI::UILogger::info("SInspectorPanel: Inspection FINISHED");
    }

    void SInspectorPanel::refresh() {
        if (!m_currentObject) return;
        
        m_isRefreshing = true;
        m_currentPropertyIndex = 0;
        Engivix::UI::UILogger::info("SInspectorPanel: Starting refresh cycle");
        m_currentObject->inspect(*this); // Re-inspect to get current values
        m_isRefreshing = false;
        Engivix::UI::UILogger::info("SInspectorPanel: Refresh cycle FINISHED");
    }

    void SInspectorPanel::setFilter(const std::string& text) {
        m_searchFilter = text;
        std::transform(m_searchFilter.begin(), m_searchFilter.end(), m_searchFilter.begin(), ::tolower);
        
        // Rebuild layout to apply filter
        if (m_currentObject) {
            inspect(m_currentObject);
            // After inspecting, we might need to restore expanded states if we had them?
            // For now, inspect() resets sections.
        }
    }

    void SInspectorPanel::addRow(const std::string& label, Ref<SWidget> widget) {
        // 1. Filter Logic
        if (!m_searchFilter.empty()) {
            std::string labelLower = label;
            std::transform(labelLower.begin(), labelLower.end(), labelLower.begin(), ::tolower);
            if (labelLower.find(m_searchFilter) == std::string::npos) {
                return; // Filter out
            }
        }

        // 2. Lazy Section Creation
        // If we have a pending category and we are about to add a visible row, create the section now.
        if (!m_pendingCategoryName.empty()) {
            m_activeSection = SNew(SPropertySection);
            m_activeSection->construct(m_pendingCategoryName, m_gridState);
            m_contentBox->addSlot().autoHeight().p(0, 2)[m_activeSection];
            m_pendingCategoryName.clear();
        }

        auto row = SNew(SPropertyRow);
        row->construct(label, widget, m_gridState, m_globalRowIndex++);
        
        if (m_activeSection) {
            m_activeSection->addSectionSlot(row);
        } else {
            m_contentBox->addSlot().autoHeight().p(0, 4)[row];
        }
    }

    void SInspectorPanel::category(const std::string& name) {
        if (m_isRefreshing) return;
        
        // Lazy creation: don't create section widget yet.
        // It will be created when the first row is added.
        m_pendingCategoryName = name;
        m_activeSection = nullptr;
    }

    // ============================================================================
    // Legacy Binding Methods (manual getter/setter)
    // ============================================================================

    void SInspectorPanel::text(const std::string& name, std::string& value) {
        // Direct reference binding - capture pointer by value to avoid dangling reference to local parameter
        text(name, [ptr = &value](){ return *ptr; }, [ptr = &value](std::string v){ *ptr = v; });
    }

    void SInspectorPanel::text(const std::string& name, std::function<std::string()> get, std::function<void(std::string)> set) {
        if (m_isRefreshing) {
            if (m_currentPropertyIndex < m_properties.size()) {
                auto& entry = m_properties[m_currentPropertyIndex++];
                if (entry.name == name) {
                    auto input = dynamic_pointer_cast<SEditableText>(entry.widget);
                    if (input && !input->isFocused()) {
                        input->text(get());
                    }
                }
            }
            return;
        }

        auto input = CreateRef<SEditableText>();
        input->text(get());
        input->onTextChanged([this, set](std::string v) {
                set(v);
                if (onPropertyChanged) onPropertyChanged();
        });
            
        addRow(name, input);
        m_properties.push_back({name, input});
    }

    void SInspectorPanel::vector3(const std::string& name, glm::vec3& value) {
        // Capture pointer by value to avoid dangling reference
        vector3(name, [ptr = &value](){ return *ptr; }, [ptr = &value](glm::vec3 v){ *ptr = v; });
    }

    void SInspectorPanel::vector3(const std::string& name, std::function<glm::vec3()> get, std::function<void(glm::vec3)> set) {
        if (m_isRefreshing) {
            if (m_currentPropertyIndex < m_properties.size()) {
                auto& entry = m_properties[m_currentPropertyIndex++];
                if (entry.name == name) {
                    auto input = dynamic_pointer_cast<SVectorInput>(entry.widget);
                    if (input) {
                        glm::vec3 val = get();
                        input->value({val.x, val.y, val.z});
                    }
                }
            }
            return;
        }

        glm::vec3 val = get();
        auto input = CreateRef<SVectorInput>();
        input->components(SVectorInput::EComponents::XYZ);
        input->value({val.x, val.y, val.z});
        input->onValueChanged([this, set](std::vector<float> v) {
                if(v.size() >= 3) set({v[0], v[1], v[2]});
                if (onPropertyChanged) onPropertyChanged();
        });
            
        addRow(name, input);
        m_properties.push_back({name, input});
    }

    void SInspectorPanel::floating(const std::string& name, float& value) {
        // Capture pointer by value to avoid dangling reference
        floating(name, [ptr = &value](){ return *ptr; }, [ptr = &value](float v){ *ptr = v; });
    }

    void SInspectorPanel::floating(const std::string& name, std::function<float()> get, std::function<void(float)> set) {
        if (m_isRefreshing) {
            if (m_currentPropertyIndex < m_properties.size()) {
                auto& entry = m_properties[m_currentPropertyIndex++];
                if (entry.name == name) {
                    auto input = dynamic_pointer_cast<SNumberField>(entry.widget);
                    if (input && !input->isFocused()) {
                        input->value(get());
                    }
                }
            }
            return;
        }

        auto input = CreateRef<SNumberField>();
        input->type(SNumberField::EType::Float);
        input->value(get());
        input->onValueChanged([this, set](float v) {
            set(v);
            if (onPropertyChanged) onPropertyChanged();
        });
            
        addRow(name, input);
        m_properties.push_back({name, input});
    }

    // ============================================================================
    // Reactive Property Binding Methods (automatic UI sync)
    // ============================================================================

    void SInspectorPanel::property(const std::string& name, TBindableProperty<float>& prop) {
        if (m_isRefreshing) {
            // Find existing widget and update from property
            if (m_currentPropertyIndex < m_properties.size()) {
                auto& entry = m_properties[m_currentPropertyIndex++];
                if (entry.name == name) {
                    auto input = dynamic_pointer_cast<SNumberField>(entry.widget);
                    if (input && !input->isFocused()) {
                        input->value(prop.Get());
                    }
                }
            }
            return;
        }

        auto input = CreateRef<SNumberField>();
        input->type(SNumberField::EType::Float);
        input->value(prop.Get());
        
        // Two-way binding: Widget -> Property
        input->onValueChanged([this, &prop](float v) {
            prop.Set(v);
            if (onPropertyChanged) onPropertyChanged();
        });
        
        // Property -> Widget: Subscribe to property changes
        auto handle = prop.Subscribe([input](float v) {
            if (input && !input->isFocused()) {
                input->value(v);
            }
        });
        
        addRow(name, input);
        m_properties.push_back({name, input, std::move(handle)});
    }

    void SInspectorPanel::property(const std::string& name, TBindableProperty<std::string>& prop) {
        if (m_isRefreshing) {
            if (m_currentPropertyIndex < m_properties.size()) {
                auto& entry = m_properties[m_currentPropertyIndex++];
                if (entry.name == name) {
                    auto input = dynamic_pointer_cast<SEditableText>(entry.widget);
                    if (input && !input->isFocused()) {
                        input->text(prop.Get());
                    }
                }
            }
            return;
        }

        auto input = CreateRef<SEditableText>();
        input->text(prop.Get());
        
        // Two-way binding
        input->onTextChanged([this, &prop](std::string v) {
            prop.Set(v);
            if (onPropertyChanged) onPropertyChanged();
        });
        
        // Property -> Widget
        auto handle = prop.Subscribe([input](const std::string& v) {
            if (input && !input->isFocused()) {
                input->text(v);
            }
        });
        
        addRow(name, input);
        m_properties.push_back({name, input, std::move(handle)});
    }

    void SInspectorPanel::property(const std::string& name, TBindableProperty<glm::vec3>& prop) {
        if (m_isRefreshing) {
            if (m_currentPropertyIndex < m_properties.size()) {
                auto& entry = m_properties[m_currentPropertyIndex++];
                if (entry.name == name) {
                    auto input = dynamic_pointer_cast<SVectorInput>(entry.widget);
                    if (input) {
                        glm::vec3 val = prop.Get();
                        input->value({val.x, val.y, val.z});
                    }
                }
            }
            return;
        }

        glm::vec3 val = prop.Get();
        auto input = CreateRef<SVectorInput>();
        input->components(SVectorInput::EComponents::XYZ);
        input->value({val.x, val.y, val.z});
        
        // Two-way binding
        input->onValueChanged([this, &prop](std::vector<float> v) {
            if (v.size() >= 3) {
                prop.Set({v[0], v[1], v[2]});
                if (onPropertyChanged) onPropertyChanged();
            }
        });
        
        // Property -> Widget
        auto handle = prop.Subscribe([input](const glm::vec3& v) {
            if (input) {
                input->value({v.x, v.y, v.z});
            }
        });
        
        addRow(name, input);
        m_properties.push_back({name, input, std::move(handle)});
    }

    void SInspectorPanel::property(const std::string& name, TBindableProperty<glm::vec2>& prop) {
        if (m_isRefreshing) {
            if (m_currentPropertyIndex < m_properties.size()) {
                auto& entry = m_properties[m_currentPropertyIndex++];
                if (entry.name == name) {
                    auto input = dynamic_pointer_cast<SVectorInput>(entry.widget);
                    if (input) {
                        glm::vec2 val = prop.Get();
                        input->value({val.x, val.y});
                    }
                }
            }
            return;
        }

        glm::vec2 val = prop.Get();
        auto input = CreateRef<SVectorInput>();
        input->components(SVectorInput::EComponents::XY);
        input->value({val.x, val.y});
        
        // Two-way binding
        input->onValueChanged([this, &prop](std::vector<float> v) {
            if (v.size() >= 2) {
                prop.Set({v[0], v[1]});
                if (onPropertyChanged) onPropertyChanged();
            }
        });
        
        // Property -> Widget
        auto handle = prop.Subscribe([input](const glm::vec2& v) {
            if (input) {
                input->value({v.x, v.y});
            }
        });
        
        addRow(name, input);
        m_properties.push_back({name, input, std::move(handle)});
    }

    void SInspectorPanel::property(const std::string& name, TBindableProperty<int>& prop) {
        if (m_isRefreshing) {
            if (m_currentPropertyIndex < m_properties.size()) {
                auto& entry = m_properties[m_currentPropertyIndex++];
                if (entry.name == name) {
                    auto input = dynamic_pointer_cast<SNumberField>(entry.widget);
                    if (input && !input->isFocused()) {
                        input->value(static_cast<float>(prop.Get()));
                    }
                }
            }
            return;
        }

        auto input = CreateRef<SNumberField>();
        input->type(SNumberField::EType::Integer);
        input->value(static_cast<float>(prop.Get()));
        
        // Two-way binding
        input->onValueChanged([this, &prop](float v) {
            prop.Set(static_cast<int>(v));
            if (onPropertyChanged) onPropertyChanged();
        });
        
        // Property -> Widget
        auto handle = prop.Subscribe([input](int v) {
            if (input && !input->isFocused()) {
                input->value(static_cast<float>(v));
            }
        });
        
        addRow(name, input);
        m_properties.push_back({name, input, std::move(handle)});
    }

    void SInspectorPanel::property(const std::string& name, TBindableProperty<bool>& prop) {
        if (m_isRefreshing) {
            if (m_currentPropertyIndex < m_properties.size()) {
                auto& entry = m_properties[m_currentPropertyIndex++];
                if (entry.name == name) {
                    // SCheckbox updates automatically via internal bindChecked subscription
                }
            }
            return;
        }

        auto checkbox = CreateRef<SCheckbox>();
        checkbox->bindChecked(prop);
        checkbox->onChanged([this](bool) {
            if (onPropertyChanged) onPropertyChanged();
        });

        addRow(name, checkbox);
        m_properties.push_back({name, checkbox});
    }

}



