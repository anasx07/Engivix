#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SLeafWidget.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include "Core/Interfaces/IFontRenderer.h"
#include "Engivix/Core/KeyCodes.h"
#include <string>
#include <vector>
#include <functional>
#include <sstream>
#include <set>
#include "Engivix/Core/CommandHistory.h"

namespace Engivix::UI {

// Forward declare for undo snapshot
class SCodeEditor;

// ============================================================================
// FCodeEditorSnapshotCommand - Stores full editor state for undo/redo
// ============================================================================
class ENG_UI_CORE_API FCodeEditorSnapshotCommand : public Engivix::ICommand {
public:
    FCodeEditorSnapshotCommand(SCodeEditor* editor, 
                                std::vector<std::string> oldLines, int oldLine, int oldCol,
                                std::vector<std::string> newLines, int newLine, int newCol,
                                const std::string& desc = "Edit")
        : m_editor(editor)
        , m_oldLines(std::move(oldLines)), m_oldLine(oldLine), m_oldCol(oldCol)
        , m_newLines(std::move(newLines)), m_newLine(newLine), m_newCol(newCol)
        , m_description(desc) {}
    
    void Execute() override;
    void Undo() override;
    std::string GetDescription() const override { return m_description; }
    
private:
    SCodeEditor* m_editor;
    std::vector<std::string> m_oldLines;
    int m_oldLine, m_oldCol;
    std::vector<std::string> m_newLines;
    int m_newLine, m_newCol;
    std::string m_description;
};

// ============================================================================
// FSyntaxTheme - Colors for code highlighting
// ============================================================================
struct FSyntaxTheme {
    glm::vec4 Background = {0.12f, 0.12f, 0.14f, 1.0f};
    glm::vec4 Foreground = {0.85f, 0.85f, 0.85f, 1.0f};
    glm::vec4 Selection = {0.2f, 0.3f, 0.5f, 0.5f};
    glm::vec4 LineNumberBg = {0.18f, 0.18f, 0.2f, 1.0f};
    glm::vec4 LineNumberFg = {0.5f, 0.5f, 0.5f, 1.0f};
    glm::vec4 Cursor = {0.7f, 0.7f, 0.7f, 1.0f};
    glm::vec4 CurrentLine = {0.16f, 0.16f, 0.18f, 1.0f};
    
    // Syntax colors
    glm::vec4 Keyword = {0.35f, 0.6f, 0.85f, 1.0f};
    glm::vec4 String = {0.8f, 0.55f, 0.4f, 1.0f};
    glm::vec4 Number = {0.6f, 0.8f, 0.6f, 1.0f};
    glm::vec4 Comment = {0.4f, 0.55f, 0.4f, 1.0f};
    glm::vec4 Type = {0.3f, 0.75f, 0.7f, 1.0f};
    glm::vec4 Preprocessor = {0.8f, 0.4f, 0.8f, 1.0f};
};

enum class ECodeLanguage {
    CPlusPlus,
    Lua,
    GLSL
};

// ============================================================================
// SCodeEditor - Source code editor with syntax highlighting
// ============================================================================
class ENG_UI_CORE_API SCodeEditor : public SLeafWidget {
    friend class FCodeEditorSnapshotCommand; // Allow snapshot command to modify internal state
public:
    SCodeEditor() {
        setFocusable(true); // Use base flag instead of override
        setLanguage(ECodeLanguage::CPlusPlus);
    }

    SCodeEditor& setLanguage(ECodeLanguage lang) {
        m_language = lang;
        m_keywords.clear();
        m_types.clear();
        
        std::vector<std::string> kw;
        std::vector<std::string> tp;

        if (lang == ECodeLanguage::CPlusPlus) {
            kw = {
                "public", "private", "protected", "virtual", "override", "if", "else",
                "for", "while", "do", "switch", "case", "break", "continue", "return",
                "const", "static", "namespace", "include", "using", "true", "false",
                "nullptr", "this", "new", "delete", "auto", "template", "typename", "struct", "class"
            };
            tp = { "int", "float", "bool", "void", "char", "double", "uint32_t", "size_t", "int32_t", "std" };
        } else if (lang == ECodeLanguage::Lua) {
            kw = {
                "local", "function", "end", "if", "then", "else", "elseif", "repeat",
                "until", "while", "do", "for", "in", "return", "break", "nil", "true",
                "false", "and", "or", "not", "require"
            };
            tp = { "math", "string", "table", "pairs", "ipairs", "print", "type", "tostring", "tonumber" };
        } else if (lang == ECodeLanguage::GLSL) {
            kw = {
                "attribute", "const", "uniform", "varying", "in", "out", "inout",
                "layout", "location", "binding", "set", "push_constant", "discard",
                "return", "struct", "if", "else", "for", "while", "do", "break", "continue"
            };
            tp = {
                "float", "int", "uint", "bool", "vec2", "vec3", "vec4", "mat2", "mat3", "mat4",
                "ivec2", "ivec3", "ivec4", "uvec2", "uvec3", "uvec4", "sampler2D", "sampler3D", "samplerCube"
            };
        }

        for (const auto& w : kw) m_keywords.insert(w);
        for (const auto& t : tp) m_types.insert(t);

        updateTokens();
        return *this;
    }

    SCodeEditor& language(ECodeLanguage lang) { return setLanguage(lang); }
    
    // Set code text
    SCodeEditor& text(const std::string& t) {
        m_lines.clear();
        std::istringstream stream(t);
        std::string line;
        while (std::getline(stream, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            m_lines.push_back(line);
        }
        if (m_lines.empty()) m_lines.push_back("");
        updateTokens();
        return *this;
    }
    
    // Get text (returns by value - constructs string from multi-line storage)
    std::string getText() const {
        std::string result;
        for (size_t i = 0; i < m_lines.size(); ++i) {
            result += m_lines[i];
            if (i < m_lines.size() - 1) result += "\n";
        }
        return result;
    }
    
    // Appearance
    SCodeEditor& fontSize(float size) { m_fontSize = size; return *this; }
    SCodeEditor& showLineNumbers(bool show) { m_showLineNumbers = show; return *this; }
    SCodeEditor& readOnly(bool ro) { m_readOnly = ro; return *this; }
    SCodeEditor& theme(const FSyntaxTheme& t) { m_theme = t; updateTokens(); return *this; }
    SCodeEditor& addKeyword(const std::string& k) { m_keywords.insert(k); updateTokens(); return *this; }
    SCodeEditor& lineHeight(float mult) { m_lineHeightMult = mult; return *this; }

    // Font
    SCodeEditor& font(std::shared_ptr<IFontRenderer> f) {
        m_fontRenderer = std::move(f);
        return *this;
    }

    // --- Layout ---
    virtual glm::vec2 computeContentSize() const override { return {400, 300}; }
    
    // --- Input Handling ---
    virtual void onFocusGained() override { setFocused(true); m_blinkTime = 0.0f; }
    virtual void onFocusLost(Ref<SWidget> newFocus = nullptr) override { setFocused(false); }
    virtual bool isTextInputWidget() const override { return true; }

    //=========================================================================
    // Custom Animation Needs - Cursor blinking animation
    //=========================================================================
    // This widget needs tick when focused for cursor blink animation.
    //=========================================================================
    virtual bool needsTick() const override { return isFocused(); }

    virtual void onTick(float deltaTime) override { m_blinkTime += deltaTime; }
    virtual void onMouseEnter(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    virtual void onMouseLeave(const FMouseEvent& mouseEvent) override;
    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    virtual FReply onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    virtual void onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    virtual FReply onKeyDown(const Geometry& myGeometry, const FKeyEvent& keyEvent) override;
    virtual FReply onCharInput(const Geometry& myGeometry, const FCharEvent& charEvent) override;
    virtual FReply onMouseScroll(const Geometry& myGeometry, const FScrollEvent& scrollEvent) override;
    
    // --- Painting ---
    virtual void onPaint(const PaintContext& context) const override;

private:
    struct CursorPos {
        int line = 0;
        int col = 0;
        bool operator==(const CursorPos& o) const { return line == o.line && col == o.col; }
        bool operator<(const CursorPos& o) const { return line < o.line || (line == o.line && col < o.col); }
    };
    
    struct Token {
        std::string text;
        glm::vec4 color;
    };
    
    // Editing operations
    void scrollToCursor();
    void moveCursor(int dx, int dy, bool select);
    void insertText(const std::string& str);
    void insertNewLine();
    void backspace();
    void deleteSelection();
    
    // Tokenization
    void updateTokens();
    void tokenizeLine(const std::string& line, std::vector<Token>& outTokens);
    void flushToken(std::string& text, std::vector<Token>& outTokens);
    
    // Auto-completion
    void updateAutoComplete();
    void acceptAutoComplete();
    void drawAutoCompletePopup(const PaintContext& context, float cursorX, float cursorY, float lineHeight) const;
    
    // Helper methods
    void drawSimpleText(const PaintContext& context, const std::string& text, float x, float y, const glm::vec4& color) const;
    float getTokenWidth(const std::string& text) const;
    float getLineHeight() const;
    float getColumnX(int line, int col) const;
    void screenToCursor(const glm::vec2& pos);
    
    // Data
    std::vector<std::string> m_lines{" "};
    std::vector<std::vector<Token>> m_tokens;
    ECodeLanguage m_language = ECodeLanguage::CPlusPlus;
    std::set<std::string> m_keywords;
    std::set<std::string> m_types;
    
    // Auto-completion state
    bool m_showAutoComplete = false;
    std::vector<std::string> m_autoCompleteCandidates;
    int m_autoCompleteIndex = 0;
    std::string m_currentPrefix;
    
    CursorPos m_cursor;
    CursorPos m_selectionStart;
    bool m_hasSelection = false;
    bool m_isSelecting = false;
    
    glm::vec2 m_scrollOffset = {0,0};
    
    float m_fontSize = 14.0f;
    float m_lineHeightMult = 1.4f;
    bool m_showLineNumbers = true;
    bool m_readOnly = false;
    
    // State
    // m_isFocused removed (use base isFocused())
    mutable float m_blinkTime = 0.0f;
    mutable glm::vec2 m_lastMousePos{0, 0};
    
    FSyntaxTheme m_theme;
    std::shared_ptr<IFontRenderer> m_fontRenderer = nullptr;
    
    // Undo/Redo
    std::vector<std::string> m_undoSnapshot; // Saved before edit
    int m_undoSnapshotLine = 0, m_undoSnapshotCol = 0;
    void saveUndoSnapshot();
    void pushUndoCommand(const std::string& desc);
};

} // namespace Engivix::UI




