#pragma once

#include <memory>
#include <vector>
#include <string>
#include <functional>
#include "Engivix/Core/CommandHistory.h"

namespace Engivix::UI {

// ============================================================================
// FTextInsertCommand - Insert text at position
// ============================================================================
class FTextInsertCommand : public Engivix::ICommand {
public:
    FTextInsertCommand(std::string* target, int position, const std::string& text,
                       std::function<void(int)> setCursor = nullptr)
        : m_target(target), m_position(position), m_text(text), m_setCursor(setCursor) {}
    
    void Execute() override {
        m_target->insert(m_position, m_text);
        if (m_setCursor) m_setCursor(m_position + static_cast<int>(m_text.length()));
    }
    
    void Undo() override {
        m_target->erase(m_position, m_text.length());
        if (m_setCursor) m_setCursor(m_position);
    }
    
    std::string GetDescription() const override {
        return "Insert \"" + (m_text.length() > 20 ? m_text.substr(0, 20) + "..." : m_text) + "\"";
    }
    
    bool CanMergeWith(const Engivix::ICommand& other) const override {
        auto* insertCmd = dynamic_cast<const FTextInsertCommand*>(&other);
        if (!insertCmd) return false;
        // Merge if the newer insert starts exactly where this older insert ends
        return insertCmd->m_target == m_target &&
               m_position + static_cast<int>(m_text.length()) == insertCmd->m_position &&
               insertCmd->m_text.length() == 1 && m_text.length() < 50;
    }
    
    void MergeWith(const Engivix::ICommand& other) override {
        auto* insertCmd = dynamic_cast<const FTextInsertCommand*>(&other);
        if (insertCmd) {
            // Absorb the newer command's text into this older command
            m_text += insertCmd->m_text;
        }
    }

private:
    std::string* m_target;
    int m_position;
    std::string m_text;
    std::function<void(int)> m_setCursor;
};

// ============================================================================
// FTextDeleteCommand - Delete text range
// ============================================================================
class FTextDeleteCommand : public Engivix::ICommand {
public:
    FTextDeleteCommand(std::string* target, int position, int count,
                       std::function<void(int)> setCursor = nullptr)
        : m_target(target), m_position(position), m_count(count), m_setCursor(setCursor) {
        // Capture deleted text for undo
        m_deletedText = m_target->substr(position, count);
    }
    
    void Execute() override {
        m_target->erase(m_position, m_count);
        if (m_setCursor) m_setCursor(m_position);
    }
    
    void Undo() override {
        m_target->insert(m_position, m_deletedText);
        if (m_setCursor) m_setCursor(m_position + static_cast<int>(m_deletedText.length()));
    }
    
    std::string GetDescription() const override {
        return "Delete \"" + (m_deletedText.length() > 20 ? m_deletedText.substr(0, 20) + "..." : m_deletedText) + "\"";
    }

private:
    std::string* m_target;
    int m_position;
    int m_count;
    std::string m_deletedText;
    std::function<void(int)> m_setCursor;
};

// ============================================================================
// FTextReplaceCommand - Replace text range
// ============================================================================
class FTextReplaceCommand : public Engivix::ICommand {
public:
    FTextReplaceCommand(std::string* target, int position, int count,
                        const std::string& newText, std::function<void(int)> setCursor = nullptr)
        : m_target(target), m_position(position), m_count(count), 
          m_newText(newText), m_setCursor(setCursor) {
        m_oldText = m_target->substr(position, count);
    }
    
    void Execute() override {
        m_target->erase(m_position, m_count);
        m_target->insert(m_position, m_newText);
        if (m_setCursor) m_setCursor(m_position + static_cast<int>(m_newText.length()));
    }
    
    void Undo() override {
        m_target->erase(m_position, m_newText.length());
        m_target->insert(m_position, m_oldText);
        if (m_setCursor) m_setCursor(m_position + static_cast<int>(m_oldText.length()));
    }
    
    std::string GetDescription() const override {
        return "Replace text";
    }

private:
    std::string* m_target;
    int m_position;
    int m_count;
    std::string m_oldText;
    std::string m_newText;
    std::function<void(int)> m_setCursor;
};

} // namespace Engivix::UI
