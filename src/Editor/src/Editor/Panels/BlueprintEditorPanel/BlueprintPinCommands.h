#pragma once

#include "Engivix/Core/CommandHistory.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphPin.h"
#include <functional>
#include <memory>
#include <string>

namespace Engivix {

class ChangePinDefaultValueCommand : public ICommand {
public:
    ChangePinDefaultValueCommand(
        std::shared_ptr<UI::GraphPin> pin,
        std::string oldValue,
        std::string newValue,
        std::function<void()> onChanged = {})
        : m_Pin(std::move(pin)),
          m_OldValue(std::move(oldValue)),
          m_NewValue(std::move(newValue)),
          m_OnChanged(std::move(onChanged)) {}

    void Execute() override { Apply(m_NewValue); }
    void Undo() override { Apply(m_OldValue); }
    std::string GetDescription() const override { return "Change Pin Value"; }

private:
    void Apply(const std::string& value) {
        if (!m_Pin) return;
        m_Pin->defaultValue = value;
        if (m_Pin->isSubPin && m_Pin->parentPin) m_Pin->parentPin->syncParentDefaultFromSubPins();
        if (m_OnChanged) m_OnChanged();
    }

    std::shared_ptr<UI::GraphPin> m_Pin;
    std::string m_OldValue;
    std::string m_NewValue;
    std::function<void()> m_OnChanged;
};

} // namespace Engivix
