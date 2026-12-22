#ifndef __EDITOR_EDITOR_CONSOLE_H__
#define __EDITOR_EDITOR_CONSOLE_H__

#include "scripting/script_engine.h"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class CEditor;

class CEditorConsole
{
public:
    void Update(CEditor& editor);
    void Draw(CEditor& editor, bool& visible);
    bool IsFocused() const
    {
        return m_Focused;
    }

private:
    struct SSourceLocation
    {
        std::string m_File;
        int m_Line = 0;
    };

    struct SEntry
    {
        quark::script::SScriptLogEntry m_Log;
        std::string m_Lower;
        std::string m_Summary;
        std::vector<SSourceLocation> m_vLocations;
    };

    struct SRow
    {
        size_t m_Index = 0;
        int m_Count = 1;
    };

    void Sync(CEditor& editor);
    void RebuildRows(const CEditor& editor);
    void PrepareEntry(const CEditor& editor, SEntry& entry);
    std::string ResolveSourceFile(const CEditor& editor, const std::string& rawPath);
    void DrawToolbar(CEditor& editor);
    void DrawRows(CEditor& editor);
    void DrawDetails(CEditor& editor, float height);
    void DrawStackTrace(quark::script::CScriptStackTrace& trace);
    void DrawContextMenu(CEditor& editor);
    void HandleRowClick(int rowIndex, bool additive, bool range);
    void SelectAll();
    void CopySelection(CEditor& editor, bool everything);
    void ExportLog(CEditor& editor);
    std::string FormatRow(const SRow& row, bool withContext) const;
    const SEntry* FindEntry(std::uint64_t id) const;
    int FindRow(std::uint64_t id) const;

    std::deque<SEntry> m_Entries;
    std::vector<SRow> m_vRows;
    std::unordered_set<std::uint64_t> m_SelectedIds;
    std::unordered_map<std::string, std::string> m_ResolvedFiles;
    std::uint64_t m_LastId = 0;
    std::uint64_t m_Epoch = 0;
    std::uint64_t m_AnchorId = 0;
    std::uint64_t m_FocusId = 0;
    size_t m_AppliedLimit = 0;
    int m_InfoCount = 0;
    int m_WarningCount = 0;
    int m_ErrorCount = 0;
    float m_DetailsHeight = 120.0f;
    bool m_RowsDirty = true;
    bool m_ScrollToBottom = false;
    bool m_ScrollToFocus = false;
    bool m_Focused = false;
    std::string m_RowsFilter;
    char m_aSearch[128] = {};
};

#endif // __EDITOR_EDITOR_CONSOLE_H__
