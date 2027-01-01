#include "Engivix/Core/CommandHistory.h"
#include "Engivix/Core/Service.h"

namespace Engivix {

    static constexpr size_t MAX_UNDO_ENTRIES = 500;

    static void TriggerHistoryChanged() {
        if (Service<CommandHistory>::IsRegistered()) {
            Service<CommandHistory>::Get().TriggerHistoryChanged();
        }
    }

    static void TrimStack(std::vector<std::shared_ptr<ICommand>>& stack) {
        if (stack.size() > MAX_UNDO_ENTRIES) {
            const auto excess = static_cast<std::ptrdiff_t>(stack.size() - MAX_UNDO_ENTRIES);
            stack.erase(stack.begin(), stack.begin() + excess);
        }
    }

    void CommandHistory::Begin(const std::string& description) {
        if (m_TransactionDepth == 0) {
            m_InTransaction = true;
            m_ActiveTransaction = std::make_shared<Transaction>(description);
        }
        m_TransactionDepth++;
    }

    void CommandHistory::End() {
        if (m_TransactionDepth == 0) return;
        m_TransactionDepth--;
        if (m_TransactionDepth == 0) {
            m_InTransaction = false;
            if (m_ActiveTransaction) {
                if (m_ActiveTransaction->GetCommandCount() > 0) {
                    m_UndoStack.push_back(m_ActiveTransaction);
                    TrimStack(m_UndoStack);
                    TriggerHistoryChanged();
                }
                m_ActiveTransaction = nullptr;
            }
        }
    }

    bool CommandHistory::IsActive() const {
        return m_InTransaction;
    }

    void CommandHistory::Execute(std::shared_ptr<ICommand> command)
    {
        if (!command) return;
        command->Execute();

        if (m_InTransaction) {
            if (m_ActiveTransaction) {
                m_ActiveTransaction->AddCommand(command);
            }
        } else {
            m_UndoStack.push_back(command);
            TrimStack(m_UndoStack);
            TriggerHistoryChanged();
        }

        m_RedoStack.clear();
    }

    void CommandHistory::UndoCommand()
    {
        if (m_UndoStack.empty()) {
            ENG_CORE_INFO("Nothing to undo.");
            return;
        }

        auto command = m_UndoStack.back();
        m_UndoStack.pop_back();
        if (command) {
            command->Undo();
            m_RedoStack.push_back(std::move(command));
            TrimStack(m_RedoStack);
        }
        ENG_CORE_INFO("Undo executed.");
        TriggerHistoryChanged();
    }

    void CommandHistory::RedoCommand()
    {
        if (m_RedoStack.empty()) {
            ENG_CORE_INFO("Nothing to redo.");
            return;
        }

        auto command = m_RedoStack.back();
        m_RedoStack.pop_back();
        if (command) {
            command->Execute();
            m_UndoStack.push_back(std::move(command));
            TrimStack(m_UndoStack);
        }
        ENG_CORE_INFO("Redo executed.");
        TriggerHistoryChanged();
    }

    void CommandHistory::ClearHistory()
    {
        m_UndoStack.clear();
        m_RedoStack.clear();
        m_ActiveTransaction = nullptr;
        m_InTransaction = false;
        m_TransactionDepth = 0;
        ENG_CORE_INFO("Command history cleared.");
        TriggerHistoryChanged();
    }

    // --- Backward Compatibility Static Wrappers ---
    void CommandHistory::ExecuteCommand(std::shared_ptr<ICommand> command) {
        if (Service<CommandHistory>::IsRegistered()) {
            Service<CommandHistory>::Get().Execute(std::move(command));
        } else if (command) {
            command->Execute();
        }
    }

    void CommandHistory::Undo() {
        if (Service<CommandHistory>::IsRegistered()) {
            Service<CommandHistory>::Get().UndoCommand();
        }
    }

    void CommandHistory::Redo() {
        if (Service<CommandHistory>::IsRegistered()) {
            Service<CommandHistory>::Get().RedoCommand();
        }
    }

    void CommandHistory::Clear() {
        if (Service<CommandHistory>::IsRegistered()) {
            Service<CommandHistory>::Get().ClearHistory();
        }
    }

    void CommandHistory::BeginTransaction(const std::string& description) {
        if (Service<CommandHistory>::IsRegistered()) {
            Service<CommandHistory>::Get().Begin(description);
        }
    }

    void CommandHistory::EndTransaction() {
        if (Service<CommandHistory>::IsRegistered()) {
            Service<CommandHistory>::Get().End();
        }
    }

    bool CommandHistory::IsInTransaction() {
        if (Service<CommandHistory>::IsRegistered()) {
            return Service<CommandHistory>::Get().IsActive();
        }
        return false;
    }

    size_t CommandHistory::GetUndoCount() {
        if (Service<CommandHistory>::IsRegistered()) {
            return Service<CommandHistory>::Get().UndoCount();
        }
        return 0;
    }

    size_t CommandHistory::GetRedoCount() {
        if (Service<CommandHistory>::IsRegistered()) {
            return Service<CommandHistory>::Get().RedoCount();
        }
        return 0;
    }

    const std::vector<std::shared_ptr<ICommand>>& CommandHistory::GetUndoStack() {
        static const std::vector<std::shared_ptr<ICommand>> empty;
        if (Service<CommandHistory>::IsRegistered()) {
            return Service<CommandHistory>::Get().UndoStack();
        }
        return empty;
    }

    const std::vector<std::shared_ptr<ICommand>>& CommandHistory::GetRedoStack() {
        static const std::vector<std::shared_ptr<ICommand>> empty;
        if (Service<CommandHistory>::IsRegistered()) {
            return Service<CommandHistory>::Get().RedoStack();
        }
        return empty;
    }

}
