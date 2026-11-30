#pragma once
#include "Engivix/Core.h"
#include <memory>
#include <vector>
#include <string>
#include <functional>

namespace Engivix {

    class ICommand {
    public:
        virtual ~ICommand() = default;
        virtual void Execute() = 0;
        virtual void Undo() = 0;
        virtual std::string GetDescription() const { return ""; }

        /**
         * Checks if this command (the existing/older command in history) can merge with the other (newer) command.
         */
        virtual bool CanMergeWith(const ICommand& other) const { return false; }

        /**
         * Merges the other (newer) command into this command. This method should mutate this (older) command
         * to absorb the state of the other command, leaving the other command untouched.
         */
        virtual void MergeWith(const ICommand& other) {}
    };

    class LambdaCommand : public ICommand {
    public:
        LambdaCommand(std::function<void()> execute, std::function<void()> undo)
            : m_Execute(std::move(execute)), m_Undo(std::move(undo)) {}

        void Execute() override { if (m_Execute) m_Execute(); }
        void Undo() override { if (m_Undo) m_Undo(); }

    private:
        std::function<void()> m_Execute;
        std::function<void()> m_Undo;
    };

    class CompositeCommand : public ICommand {
    public:
        CompositeCommand(std::vector<std::shared_ptr<ICommand>> commands, const std::string& description = "")
            : m_Commands(std::move(commands)), m_Description(description) {}

        void Execute() override {
            for (auto& c : m_Commands) {
                if (c) c->Execute();
            }
        }

        void Undo() override {
            for (auto it = m_Commands.rbegin(); it != m_Commands.rend(); ++it) {
                if (*it) (*it)->Undo();
            }
        }

        std::string GetDescription() const override { return m_Description; }

    private:
        std::vector<std::shared_ptr<ICommand>> m_Commands;
        std::string m_Description;
    };

    class ENG_FOUNDATION_API Transaction : public ICommand {
    public:
        Transaction(const std::string& name = "") : m_Name(name) {}

        void Execute() override {
            for (auto& cmd : m_Commands) {
                if (cmd) cmd->Execute();
            }
        }

        void Undo() override {
            for (auto it = m_Commands.rbegin(); it != m_Commands.rend(); ++it) {
                if (*it) (*it)->Undo();
            }
        }

        std::string GetDescription() const override { return m_Name; }

        void AddCommand(std::shared_ptr<ICommand> command) {
            if (!command) return;

            // Attempt to merge with the last command to optimize slider drags
            if (!m_Commands.empty()) {
                auto& lastCmd = m_Commands.back();
                if (lastCmd->CanMergeWith(*command)) {
                    lastCmd->MergeWith(*command);
                    return;
                }
            }
            m_Commands.push_back(command);
        }

        const std::vector<std::shared_ptr<ICommand>>& GetCommands() const { return m_Commands; }
        size_t GetCommandCount() const { return m_Commands.size(); }

    private:
        std::string m_Name;
        std::vector<std::shared_ptr<ICommand>> m_Commands;
    };

    class ENG_FOUNDATION_API CommandHistory {
    public:
        CommandHistory() = default;
        ~CommandHistory() = default;

        // Instance methods
        void Execute(std::shared_ptr<ICommand> command);
        void UndoCommand();
        void RedoCommand();
        void ClearHistory();

        void Begin(const std::string& description = "");
        void End();
        bool IsActive() const;

        size_t UndoCount() const { return m_UndoStack.size(); }
        size_t RedoCount() const { return m_RedoStack.size(); }
        const std::vector<std::shared_ptr<ICommand>>& UndoStack() const { return m_UndoStack; }
        const std::vector<std::shared_ptr<ICommand>>& RedoStack() const { return m_RedoStack; }

        // --- Backward Compatibility Static Wrappers ---
        static void ExecuteCommand(std::shared_ptr<ICommand> command);
        static void Undo();
        static void Redo();
        static void Clear();

        static void BeginTransaction(const std::string& description = "");
        static void EndTransaction();
        static bool IsInTransaction();

        static size_t GetUndoCount();
        static size_t GetRedoCount();
        static const std::vector<std::shared_ptr<ICommand>>& GetUndoStack();
        static const std::vector<std::shared_ptr<ICommand>>& GetRedoStack();

        using HistoryChangedCallbackFn = std::function<void()>;
        void SetHistoryChangedCallback(HistoryChangedCallbackFn callback) { m_HistoryChangedCallback = std::move(callback); }
        void TriggerHistoryChanged() { if (m_HistoryChangedCallback) m_HistoryChangedCallback(); }

    private:
        std::vector<std::shared_ptr<ICommand>> m_UndoStack;
        std::vector<std::shared_ptr<ICommand>> m_RedoStack;
        bool m_InTransaction = false;
        uint32_t m_TransactionDepth = 0;
        std::shared_ptr<Transaction> m_ActiveTransaction = nullptr;
        HistoryChangedCallbackFn m_HistoryChangedCallback;
    };

}
