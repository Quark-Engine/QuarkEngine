#ifndef __ENGINE_UI_TEXT_EDITOR_H__
#define __ENGINE_UI_TEXT_EDITOR_H__

#include "component.h"

#include <string>

namespace quark::ui
{
    class CUiTextEditor
    {
    public:
        static std::string GetDisplayText(const CInputFieldComponent& field);
        static int ToDisplayPosition(const CInputFieldComponent& field, int position);
        static int FromDisplayPosition(const CInputFieldComponent& field, int displayPosition);

        explicit CUiTextEditor(CInputFieldComponent& field);

        bool HasSelection() const;
        int GetSelectionStart() const;
        int GetSelectionEnd() const;
        std::string GetSelectedText() const;

        bool Insert(const std::string& text);
        bool Erase(int direction, bool word);
        bool EraseSelection();
        void Move(int direction, bool word, bool extend);
        void SetCaret(int position, bool extend);
        void SelectAll();
        void SelectWord(int position);

    private:
        int FindWordBoundary(int position, int direction) const;
        int Validate(int codepoint) const;

        CInputFieldComponent& m_Field;
    };
} // quark::ui

#endif // __ENGINE_UI_TEXT_EDITOR_H__
