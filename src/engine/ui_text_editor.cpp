#include "engine/ui_text_editor.h"

#include "QuarkCore/QuarkCore.hpp"
#include "engine/ui_text.h"

#include <algorithm>
#include <string_view>

namespace quark::ui
{
    namespace
    {
        constexpr int FIRST_PRINTABLE = 32;
        constexpr int DELETE_CHARACTER = 127;

        int DecodeAt(const std::string& text, int position)
        {
            int byteCount = 1;
            return position < static_cast<int>(text.size()) ? GetCodepointNext(text.c_str() + position, &byteCount) : 0;
        }

        bool IsDigit(int codepoint)
        {
            return codepoint >= '0' && codepoint <= '9';
        }

        bool IsLatinLetter(int codepoint)
        {
            return (codepoint >= 'a' && codepoint <= 'z') || (codepoint >= 'A' && codepoint <= 'Z');
        }

        bool IsSpace(int codepoint)
        {
            return codepoint == ' ' || codepoint == '\n' || codepoint == '\t' || codepoint == 0x3000;
        }

        int ToUpper(int codepoint)
        {
            if ((codepoint >= 'a' && codepoint <= 'z') || (codepoint >= 0x00E0 && codepoint <= 0x00FE) ||
                (codepoint >= 0x0430 && codepoint <= 0x044F))
            {
                return codepoint - 0x20;
            }
            return codepoint >= 0x0450 && codepoint <= 0x045F ? codepoint - 0x50 : codepoint;
        }

        int ToLower(int codepoint)
        {
            if ((codepoint >= 'A' && codepoint <= 'Z') || (codepoint >= 0x00C0 && codepoint <= 0x00DE) ||
                (codepoint >= 0x0410 && codepoint <= 0x042F))
            {
                return codepoint + 0x20;
            }
            return codepoint >= 0x0400 && codepoint <= 0x040F ? codepoint + 0x50 : codepoint;
        }

        std::string Encode(int codepoint)
        {
            int byteCount = 0;
            const char* pBytes = CodepointToUTF8(codepoint, &byteCount);
            return pBytes ? std::string(pBytes, static_cast<size_t>(byteCount)) : std::string();
        }
    } // anonymous

    std::string CUiTextEditor::GetDisplayText(const CInputFieldComponent& field)
    {
        return field.IsMasked() ? std::string(static_cast<size_t>(CountCharacters(field.m_Text)), '*') : field.m_Text;
    }

    int CUiTextEditor::ToDisplayPosition(const CInputFieldComponent& field, int position)
    {
        const int clamped = std::clamp(position, 0, static_cast<int>(field.m_Text.size()));
        return field.IsMasked() ? CountCharacters(field.m_Text.substr(0, static_cast<size_t>(clamped))) : clamped;
    }

    int CUiTextEditor::FromDisplayPosition(const CInputFieldComponent& field, int displayPosition)
    {
        if (!field.IsMasked())
        {
            return std::clamp(displayPosition, 0, static_cast<int>(field.m_Text.size()));
        }
        int position = 0;
        for (int i = 0; i < displayPosition; ++i)
        {
            position = NextCharacter(field.m_Text, position);
        }
        return position;
    }

    CUiTextEditor::CUiTextEditor(CInputFieldComponent& field) : m_Field(field)
    {
        const int size = static_cast<int>(field.m_Text.size());
        field.m_CaretPosition = std::clamp(field.m_CaretPosition, 0, size);
        field.m_SelectionAnchor = std::clamp(field.m_SelectionAnchor, 0, size);
    }

    bool CUiTextEditor::HasSelection() const
    {
        return m_Field.m_CaretPosition != m_Field.m_SelectionAnchor;
    }

    int CUiTextEditor::GetSelectionStart() const
    {
        return std::min(m_Field.m_CaretPosition, m_Field.m_SelectionAnchor);
    }

    int CUiTextEditor::GetSelectionEnd() const
    {
        return std::max(m_Field.m_CaretPosition, m_Field.m_SelectionAnchor);
    }

    std::string CUiTextEditor::GetSelectedText() const
    {
        const int start = GetSelectionStart();
        return m_Field.m_Text.substr(static_cast<size_t>(start), static_cast<size_t>(GetSelectionEnd() - start));
    }

    int CUiTextEditor::Validate(int codepoint) const
    {
        const std::string& text = m_Field.m_Text;
        const int position = m_Field.m_CaretPosition;
        const int previous = position > 0 ? DecodeAt(text, PreviousCharacter(text, position)) : 0;
        const int next = DecodeAt(text, position);
        switch (m_Field.m_ContentType)
        {
            case EUiInputContentType::STANDARD:
            case EUiInputContentType::PASSWORD:
                return codepoint;
            case EUiInputContentType::INTEGER_NUMBER:
            case EUiInputContentType::DECIMAL_NUMBER:
            case EUiInputContentType::PIN:
            {
                const bool beforeMinus = position == 0 && next == '-';
                const bool minus =
                    codepoint == '-' && position == 0 && m_Field.m_ContentType != EUiInputContentType::PIN;
                const bool point = codepoint == '.' && m_Field.m_ContentType == EUiInputContentType::DECIMAL_NUMBER &&
                    text.find('.') == std::string::npos;
                return !beforeMinus && (IsDigit(codepoint) || minus || point) ? codepoint : 0;
            }
            case EUiInputContentType::ALPHANUMERIC:
                return IsDigit(codepoint) || IsLatinLetter(codepoint) ? codepoint : 0;
            case EUiInputContentType::NAME:
            {
                const bool wordStart = previous == 0 || previous == ' ' || previous == '-';
                if (ToUpper(codepoint) != ToLower(codepoint))
                {
                    return wordStart ? ToUpper(codepoint) : (previous == '\'' ? codepoint : ToLower(codepoint));
                }
                const bool separator = codepoint == ' ' || codepoint == '\'' || codepoint == '-';
                const bool allowed = !separator || (!wordStart && previous != '\'' && next != ' ' && next != '\'');
                return allowed && !IsDigit(codepoint) ? codepoint : 0;
            }
            case EUiInputContentType::EMAIL_ADDRESS:
            {
                constexpr std::string_view EMAIL_SYMBOLS = "!#$%&'*+-/=?^_`{|}~";
                const bool symbol = codepoint < DELETE_CHARACTER &&
                    EMAIL_SYMBOLS.find(static_cast<char>(codepoint)) != std::string::npos;
                const bool at = codepoint == '@' && text.find('@') == std::string::npos;
                const bool dot = codepoint == '.' && previous != '.' && next != '.';
                return IsDigit(codepoint) || IsLatinLetter(codepoint) || symbol || at || dot ? codepoint : 0;
            }
        }
        return codepoint;
    }

    bool CUiTextEditor::Insert(const std::string& text)
    {
        const std::string before = m_Field.m_Text;
        EraseSelection();
        for (int position = 0; position < static_cast<int>(text.size()); position = NextCharacter(text, position))
        {
            int codepoint = DecodeAt(text, position);
            const bool newline = codepoint == '\n' && m_Field.IsMultiLine();
            if (!newline && (codepoint < FIRST_PRINTABLE || codepoint == DELETE_CHARACTER))
            {
                continue;
            }
            codepoint = newline ? codepoint : Validate(codepoint);
            if (codepoint == 0)
            {
                continue;
            }
            if (m_Field.m_CharacterLimit > 0 && CountCharacters(m_Field.m_Text) >= m_Field.m_CharacterLimit)
            {
                break;
            }
            const std::string encoded = Encode(codepoint);
            m_Field.m_Text.insert(static_cast<size_t>(m_Field.m_CaretPosition), encoded);
            SetCaret(m_Field.m_CaretPosition + static_cast<int>(encoded.size()), false);
        }
        return m_Field.m_Text != before;
    }

    bool CUiTextEditor::EraseSelection()
    {
        if (!HasSelection())
        {
            return false;
        }
        const int start = GetSelectionStart();
        m_Field.m_Text.erase(static_cast<size_t>(start), static_cast<size_t>(GetSelectionEnd() - start));
        SetCaret(start, false);
        return true;
    }

    bool CUiTextEditor::Erase(int direction, bool word)
    {
        if (!HasSelection())
        {
            Move(direction, word, true);
        }
        return EraseSelection();
    }

    int CUiTextEditor::FindWordBoundary(int position, int direction) const
    {
        const std::string& text = m_Field.m_Text;
        const int size = static_cast<int>(text.size());
        if (direction > 0)
        {
            while (position < size && !IsSpace(DecodeAt(text, position)))
            {
                position = NextCharacter(text, position);
            }
            while (position < size && IsSpace(DecodeAt(text, position)))
            {
                position = NextCharacter(text, position);
            }
            return position;
        }
        while (position > 0 && IsSpace(DecodeAt(text, PreviousCharacter(text, position))))
        {
            position = PreviousCharacter(text, position);
        }
        while (position > 0 && !IsSpace(DecodeAt(text, PreviousCharacter(text, position))))
        {
            position = PreviousCharacter(text, position);
        }
        return position;
    }

    void CUiTextEditor::Move(int direction, bool word, bool extend)
    {
        if (HasSelection() && !extend)
        {
            SetCaret(direction > 0 ? GetSelectionEnd() : GetSelectionStart(), false);
            return;
        }
        const int position = m_Field.m_CaretPosition;
        if (word)
        {
            SetCaret(FindWordBoundary(position, direction), extend);
            return;
        }
        SetCaret(direction > 0 ? NextCharacter(m_Field.m_Text, position) : PreviousCharacter(m_Field.m_Text, position),
                 extend);
    }

    void CUiTextEditor::SetCaret(int position, bool extend)
    {
        m_Field.m_CaretPosition = std::clamp(position, 0, static_cast<int>(m_Field.m_Text.size()));
        if (!extend)
        {
            m_Field.m_SelectionAnchor = m_Field.m_CaretPosition;
        }
    }

    void CUiTextEditor::SelectAll()
    {
        m_Field.m_SelectionAnchor = 0;
        m_Field.m_CaretPosition = static_cast<int>(m_Field.m_Text.size());
    }

    void CUiTextEditor::SelectWord(int position)
    {
        const std::string& text = m_Field.m_Text;
        const int size = static_cast<int>(text.size());
        int start = std::clamp(position, 0, size);
        int end = start;
        while (start > 0 && !IsSpace(DecodeAt(text, PreviousCharacter(text, start))))
        {
            start = PreviousCharacter(text, start);
        }
        while (end < size && !IsSpace(DecodeAt(text, end)))
        {
            end = NextCharacter(text, end);
        }
        m_Field.m_SelectionAnchor = start;
        m_Field.m_CaretPosition = end;
    }
} // quark::ui
