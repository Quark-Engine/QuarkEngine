#include "editor/editor_console.h"

#include "editor.h"
#include "editor/editor_desktop.h"
#include "editor/editor_theme.h"
#include "language_manager.h"

#include "QuarkCore/QuarkCore.hpp"
#include "imgui.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <utility>

#define lang CLanguageManager::Get()

namespace
{
    constexpr size_t MAX_LOCATIONS = 32;
    constexpr size_t MAX_RESOLVED_FILES = 4096;
    constexpr int MIN_LOG_LINES = 100;
    constexpr int MAX_LOG_LINES = 100000;

    std::string ToLower(const std::string& text)
    {
        std::string lower = text;
        std::transform(lower.begin(), lower.end(), lower.begin(),
                       [](unsigned char c)
                       {
                           return static_cast<char>(std::tolower(c));
                       });
        return lower;
    }

    const char* LevelPrefix(quark::script::EScriptLogLevel level)
    {
        if (level == quark::script::EScriptLogLevel::WARNING)
        {
            return "[WARN]";
        }
        if (level == quark::script::EScriptLogLevel::ERR)
        {
            return "[ERROR]";
        }
        return "[INFO]";
    }

    ImU32 LevelColor(quark::script::EScriptLogLevel level)
    {
        const bool light = CThemeManager::IsLight();
        if (level == quark::script::EScriptLogLevel::WARNING)
        {
            return light ? IM_COL32(138, 90, 0, 255) : IM_COL32(250, 204, 71, 255);
        }
        if (level == quark::script::EScriptLogLevel::ERR)
        {
            return light ? IM_COL32(184, 32, 32, 255) : IM_COL32(250, 92, 92, 255);
        }
        return ImGui::GetColorU32(ImGuiCol_Text);
    }

    std::string FormatCall(const quark::script::SScriptLogEntry& log)
    {
        if (log.m_ScriptName.empty())
        {
            return log.m_Callback;
        }
        if (log.m_Callback.empty())
        {
            return log.m_ScriptName;
        }
        return log.m_Callback.find("::") == std::string::npos ? log.m_ScriptName + "." + log.m_Callback + "()"
                                                              : log.m_ScriptName + " (" + log.m_Callback + ")";
    }

    std::string FormatContext(const quark::script::SScriptLogEntry& log)
    {
        std::string context = FormatCall(log);
        if (!log.m_EntityName.empty())
        {
            context += context.empty() ? log.m_EntityName : " - " + log.m_EntityName;
        }
        return context;
    }

    std::string LocationLabel(const std::string& file, int line)
    {
        return std::filesystem::path(file).filename().string() + ":" + std::to_string(line);
    }

    bool IsPathDelimiter(char c)
    {
        return c == ' ' || c == '\t' || c == '"' || c == '\'' || c == '(' || c == '[' || c == '<' || c == '=';
    }
} // anonymous

void CEditorConsole::Update(CEditor& editor)
{
    const size_t limit =
        static_cast<size_t>(std::clamp(editor.m_Preferences.m_ConsoleMaxLines, MIN_LOG_LINES, MAX_LOG_LINES));
    if (limit != m_AppliedLimit)
    {
        quark::script::CScriptEngine::Get().GetLog().SetLimit(limit);
        m_AppliedLimit = limit;
        m_RowsDirty = true;
    }
    Sync(editor);
}

void CEditorConsole::Sync(CEditor& editor)
{
    std::vector<quark::script::SScriptLogEntry> vNew;
    const std::uint64_t epoch = quark::script::CScriptEngine::Get().GetLog().CopyAfter(m_LastId, vNew);
    if (epoch != m_Epoch)
    {
        m_Epoch = epoch;
        m_Entries.clear();
        m_SelectedIds.clear();
        m_AnchorId = 0;
        m_FocusId = 0;
        m_RowsDirty = true;
    }

    bool hasError = false;
    for (quark::script::SScriptLogEntry& log : vNew)
    {
        m_LastId = log.m_Id;
        hasError = hasError || log.m_Level == quark::script::EScriptLogLevel::ERR;
        SEntry entry;
        entry.m_Log = std::move(log);
        PrepareEntry(editor, entry);
        m_Entries.push_back(std::move(entry));
    }
    while (m_Entries.size() > m_AppliedLimit)
    {
        m_SelectedIds.erase(m_Entries.front().m_Log.m_Id);
        m_Entries.pop_front();
        m_RowsDirty = true;
    }
    if (!vNew.empty())
    {
        m_RowsDirty = true;
    }

    if (hasError && editor.m_Preferences.m_ConsoleErrorPause && editor.m_IsPlaying && !editor.m_IsPaused)
    {
        editor.m_IsPaused = true;
        quark::script::CScriptEngine::Get().SetCursorLocked(false);
    }
}

std::string CEditorConsole::ResolveSourceFile(const CEditor& editor, const std::string& rawPath)
{
    size_t first = 0;
    size_t last = rawPath.size();
    while (first < last &&
           (rawPath[first] == ' ' || rawPath[first] == '\t' || rawPath[first] == '"' || rawPath[first] == '\''))
    {
        ++first;
    }
    while (last > first &&
           (rawPath[last - 1] == ' ' || rawPath[last - 1] == '\t' || rawPath[last - 1] == '"' ||
            rawPath[last - 1] == '\''))
    {
        --last;
    }
    const std::string cleaned = rawPath.substr(first, last - first);
    if (cleaned.empty())
    {
        return {};
    }

    const auto it = m_ResolvedFiles.find(cleaned);
    if (it != m_ResolvedFiles.end())
    {
        return it->second;
    }

    std::string resolved;
    std::error_code ec;
    const std::filesystem::path candidate(cleaned);
    if (std::filesystem::is_regular_file(candidate, ec))
    {
        resolved = candidate.string();
    }
    else if (!editor.m_ProjectPath.empty() && candidate.is_relative())
    {
        const std::filesystem::path project(editor.m_ProjectPath);
        if (std::filesystem::is_regular_file(project / candidate, ec))
        {
            resolved = (project / candidate).string();
        }
        else if (std::filesystem::is_regular_file(project / "resources" / candidate, ec))
        {
            resolved = (project / "resources" / candidate).string();
        }
    }

    if (m_ResolvedFiles.size() >= MAX_RESOLVED_FILES)
    {
        m_ResolvedFiles.clear();
    }
    m_ResolvedFiles.emplace(cleaned, resolved);
    return resolved;
}

void CEditorConsole::PrepareEntry(const CEditor& editor, SEntry& entry)
{
    const std::string& message = entry.m_Log.m_Message;
    entry.m_Lower = ToLower(message);
    const size_t lineEnd = message.find_first_of("\r\n");
    entry.m_Summary = lineEnd == std::string::npos ? message : message.substr(0, lineEnd);

    auto addLocation = [&](const std::string& file, int line)
    {
        if (entry.m_vLocations.size() >= MAX_LOCATIONS)
        {
            return;
        }
        for (const SSourceLocation& location : entry.m_vLocations)
        {
            if (location.m_File == file && location.m_Line == line)
            {
                return;
            }
        }
        entry.m_vLocations.push_back({ file, line });
    };

    if (!entry.m_Log.m_SourceFile.empty() && entry.m_Log.m_SourceLine > 0)
    {
        const std::string resolved = ResolveSourceFile(editor, entry.m_Log.m_SourceFile);
        if (!resolved.empty())
        {
            addLocation(resolved, entry.m_Log.m_SourceLine);
        }
    }

    if (entry.m_Log.m_Level == quark::script::EScriptLogLevel::INFO)
    {
        return;
    }

    struct SMatch
    {
        size_t m_Position = 0;
        size_t m_PathEnd = 0;
        int m_Line = 0;
    };
    std::vector<SMatch> vMatches;
    static const char* const aExtensions[] = { ".cpp", ".hpp", ".cc", ".cxx", ".h", ".c" };
    for (const char* pExtension : aExtensions)
    {
        const size_t extensionLength = std::strlen(pExtension);
        size_t searchPos = 0;
        while ((searchPos = message.find(pExtension, searchPos)) != std::string::npos)
        {
            const size_t afterExtension = searchPos + extensionLength;
            searchPos = afterExtension;
            if (afterExtension >= message.size() || (message[afterExtension] != '(' && message[afterExtension] != ':'))
            {
                continue;
            }
            size_t numberEnd = afterExtension + 1;
            while (numberEnd < message.size() && std::isdigit(static_cast<unsigned char>(message[numberEnd])))
            {
                ++numberEnd;
            }
            if (numberEnd == afterExtension + 1)
            {
                continue;
            }
            const int line = std::atoi(message.substr(afterExtension + 1, numberEnd - afterExtension - 1).c_str());
            vMatches.push_back({ searchPos - extensionLength, afterExtension, line });
        }
    }
    std::sort(vMatches.begin(), vMatches.end(),
              [](const SMatch& a, const SMatch& b)
              {
                  return a.m_Position < b.m_Position;
              });

    for (const SMatch& match : vMatches)
    {
        size_t lineStart = match.m_Position;
        while (lineStart > 0 && message[lineStart - 1] != '\n' && message[lineStart - 1] != '\r')
        {
            --lineStart;
        }
        std::vector<size_t> vStarts = { lineStart };
        for (size_t i = lineStart; i < match.m_Position; ++i)
        {
            if (IsPathDelimiter(message[i]) || message[i] == ':')
            {
                vStarts.push_back(i + 1);
            }
            if (i + 2 < match.m_Position && std::isalpha(static_cast<unsigned char>(message[i])) &&
                message[i + 1] == ':' && (message[i + 2] == '/' || message[i + 2] == '\\'))
            {
                vStarts.push_back(i);
            }
        }
        std::sort(vStarts.begin(), vStarts.end());
        for (size_t start : vStarts)
        {
            const std::string resolved = ResolveSourceFile(editor, message.substr(start, match.m_PathEnd - start));
            if (!resolved.empty())
            {
                addLocation(resolved, match.m_Line);
                break;
            }
        }
    }
}

void CEditorConsole::RebuildRows(const CEditor& editor)
{
    const CPreferences& preferences = editor.m_Preferences;
    const size_t previousRows = m_vRows.size();
    m_vRows.clear();
    m_InfoCount = 0;
    m_WarningCount = 0;
    m_ErrorCount = 0;

    const std::string filter = ToLower(m_aSearch);
    std::unordered_map<std::string, size_t> collapsed;
    for (size_t i = 0; i < m_Entries.size(); ++i)
    {
        const SEntry& entry = m_Entries[i];
        const quark::script::EScriptLogLevel level = entry.m_Log.m_Level;
        bool visible = true;
        if (level == quark::script::EScriptLogLevel::WARNING)
        {
            ++m_WarningCount;
            visible = preferences.m_ConsoleShowWarnings;
        }
        else if (level == quark::script::EScriptLogLevel::ERR)
        {
            ++m_ErrorCount;
            visible = preferences.m_ConsoleShowErrors;
        }
        else
        {
            ++m_InfoCount;
            visible = preferences.m_ConsoleShowInfo;
        }
        if (!visible || (!filter.empty() && entry.m_Lower.find(filter) == std::string::npos))
        {
            continue;
        }

        if (preferences.m_ConsoleCollapse)
        {
            std::string key = std::to_string(static_cast<int>(level));
            key += '|';
            key += entry.m_Log.m_SourceFile;
            key += '|';
            key += std::to_string(entry.m_Log.m_SourceLine);
            key += '|';
            key += entry.m_Log.m_Message;
            const auto it = collapsed.find(key);
            if (it != collapsed.end())
            {
                ++m_vRows[it->second].m_Count;
                continue;
            }
            collapsed.emplace(std::move(key), m_vRows.size());
        }
        m_vRows.push_back({ i, 1 });
    }

    if (m_vRows.size() > previousRows)
    {
        m_ScrollToBottom = true;
    }
    m_RowsDirty = false;
}

const CEditorConsole::SEntry* CEditorConsole::FindEntry(std::uint64_t id) const
{
    if (id == 0 || m_Entries.empty() || id < m_Entries.front().m_Log.m_Id)
    {
        return nullptr;
    }
    const auto it = std::lower_bound(m_Entries.begin(), m_Entries.end(), id,
                                     [](const SEntry& entry, std::uint64_t value)
                                     {
                                         return entry.m_Log.m_Id < value;
                                     });
    return it != m_Entries.end() && it->m_Log.m_Id == id ? &*it : nullptr;
}

int CEditorConsole::FindRow(std::uint64_t id) const
{
    for (size_t i = 0; i < m_vRows.size(); ++i)
    {
        if (m_Entries[m_vRows[i].m_Index].m_Log.m_Id == id)
        {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void CEditorConsole::HandleRowClick(int rowIndex, bool additive, bool range)
{
    if (rowIndex < 0 || rowIndex >= static_cast<int>(m_vRows.size()))
    {
        return;
    }
    const std::uint64_t id = m_Entries[m_vRows[static_cast<size_t>(rowIndex)].m_Index].m_Log.m_Id;
    const int anchorRow = m_AnchorId != 0 ? FindRow(m_AnchorId) : -1;
    if (range && anchorRow >= 0)
    {
        if (!additive)
        {
            m_SelectedIds.clear();
        }
        const int first = std::min(anchorRow, rowIndex);
        const int last = std::max(anchorRow, rowIndex);
        for (int i = first; i <= last; ++i)
        {
            m_SelectedIds.insert(m_Entries[m_vRows[static_cast<size_t>(i)].m_Index].m_Log.m_Id);
        }
    }
    else if (additive)
    {
        if (!m_SelectedIds.erase(id))
        {
            m_SelectedIds.insert(id);
        }
        m_AnchorId = id;
    }
    else
    {
        m_SelectedIds.clear();
        m_SelectedIds.insert(id);
        m_AnchorId = id;
    }
    m_FocusId = id;
}

void CEditorConsole::SelectAll()
{
    m_SelectedIds.clear();
    for (const SRow& row : m_vRows)
    {
        m_SelectedIds.insert(m_Entries[row.m_Index].m_Log.m_Id);
    }
}

std::string CEditorConsole::FormatRow(const SRow& row, bool withContext) const
{
    const SEntry& entry = m_Entries[row.m_Index];
    std::string text = LevelPrefix(entry.m_Log.m_Level);
    if (row.m_Count > 1)
    {
        text += " [x" + std::to_string(row.m_Count) + "]";
    }
    text += ' ';
    text += entry.m_Log.m_Message;
    if (withContext)
    {
        const std::string context = FormatContext(entry.m_Log);
        if (!context.empty())
        {
            text += "\n    " + context;
        }
        for (const SSourceLocation& location : entry.m_vLocations)
        {
            text += "\n    " + location.m_File + ":" + std::to_string(location.m_Line);
        }
        if (entry.m_Log.m_pStackTrace)
        {
            const std::string stackText = entry.m_Log.m_pStackTrace->Format();
            text += stackText.empty() ? "" : "\n" + stackText;
        }
    }
    return text;
}

void CEditorConsole::CopySelection(CEditor& editor, bool everything)
{
    std::string text;
    for (const SRow& row : m_vRows)
    {
        if (!everything && m_SelectedIds.count(m_Entries[row.m_Index].m_Log.m_Id) == 0)
        {
            continue;
        }
        if (!text.empty())
        {
            text += '\n';
        }
        text += FormatRow(row, false);
    }
    if (text.empty())
    {
        return;
    }
    ImGui::SetClipboardText(text.c_str());
    editor.SetStatusMessage(lang.Word("copied_to_clipboard"));
}

void CEditorConsole::ExportLog(CEditor& editor)
{
    const std::string path = CDesktopIntegration::SaveFileDialog(
        "Text", "Text Files (*.txt)\0*.txt\0All Files (*.*)\0*.*\0", "txt", "console.txt");
    if (path.empty())
    {
        return;
    }
    std::ofstream file(std::filesystem::path(path), std::ios::out | std::ios::trunc | std::ios::binary);
    if (!file.is_open())
    {
        editor.SetStatusMessage(lang.Word("log_export_failed"));
        return;
    }
    for (const SRow& row : m_vRows)
    {
        file << FormatRow(row, true) << '\n';
    }
    editor.SetStatusMessage(file.good() ? lang.Word("log_exported") : lang.Word("log_export_failed"));
}

void CEditorConsole::DrawToolbar(CEditor& editor)
{
    CPreferences& preferences = editor.m_Preferences;
    bool changed = false;

    if (ImGui::SmallButton(lang.Word("clear")))
    {
        quark::script::CScriptEngine::Get().GetLog().Clear();
        Sync(editor);
    }
    ImGui::SameLine(0.0f, 12.0f);
    changed |= ImGui::Checkbox(lang.Word("collapse"), &preferences.m_ConsoleCollapse);
    ImGui::SameLine(0.0f, 12.0f);
    changed |= ImGui::Checkbox(lang.Word("clear_on_play"), &preferences.m_ConsoleClearOnPlay);
    ImGui::SameLine(0.0f, 12.0f);
    changed |= ImGui::Checkbox(lang.Word("error_pause"), &preferences.m_ConsoleErrorPause);
    ImGui::SameLine(0.0f, 12.0f);
    changed |= ImGui::Checkbox(lang.Word("auto_scroll"), &preferences.m_ConsoleAutoScroll);
    ImGui::SameLine(0.0f, 12.0f);
    ImGui::SetNextItemWidth(200.0f);
    ImGui::InputTextWithHint("##console_search", lang.Word("filter_logs"), m_aSearch, sizeof(m_aSearch));
    ImGui::SameLine(0.0f, 12.0f);
    ImGui::PushID("console_info");
    changed |= ImGui::Checkbox(TextFormat("%s (%d)", lang.Word("info"), m_InfoCount), &preferences.m_ConsoleShowInfo);
    ImGui::PopID();
    ImGui::SameLine(0.0f, 12.0f);
    ImGui::PushID("console_warn");
    changed |= ImGui::Checkbox(TextFormat("%s (%d)", lang.Word("warnings"), m_WarningCount),
                               &preferences.m_ConsoleShowWarnings);
    ImGui::PopID();
    ImGui::SameLine(0.0f, 12.0f);
    ImGui::PushID("console_err");
    changed |=
        ImGui::Checkbox(TextFormat("%s (%d)", lang.Word("errors"), m_ErrorCount), &preferences.m_ConsoleShowErrors);
    ImGui::PopID();
    ImGui::SameLine(0.0f, 12.0f);
    if (ImGui::SmallButton("...##console_options"))
    {
        ImGui::OpenPopup("##console_options_popup");
    }
    if (ImGui::BeginPopup("##console_options_popup"))
    {
        ImGui::SetNextItemWidth(120.0f);
        int maxLines = preferences.m_ConsoleMaxLines;
        if (ImGui::InputInt(lang.Word("max_log_lines"), &maxLines, 500, 5000))
        {
            preferences.m_ConsoleMaxLines = std::clamp(maxLines, MIN_LOG_LINES, MAX_LOG_LINES);
            changed = true;
        }
        ImGui::Separator();
        if (ImGui::MenuItem(lang.Word("copy_all"), nullptr, false, !m_vRows.empty()))
        {
            CopySelection(editor, true);
        }
        if (ImGui::MenuItem(lang.Word("export_log"), nullptr, false, !m_vRows.empty()))
        {
            ExportLog(editor);
        }
        ImGui::EndPopup();
    }

    if (changed)
    {
        preferences.Save();
        m_RowsDirty = true;
    }
}

void CEditorConsole::DrawContextMenu(CEditor& editor)
{
    if (!ImGui::BeginPopupContextWindow("##console_context"))
    {
        return;
    }
    if (ImGui::MenuItem(lang.Word("copy"), "Ctrl+C", false, !m_SelectedIds.empty()))
    {
        CopySelection(editor, false);
    }
    if (ImGui::MenuItem(lang.Word("copy_all"), nullptr, false, !m_vRows.empty()))
    {
        CopySelection(editor, true);
    }
    if (ImGui::MenuItem(lang.Word("select_all"), "Ctrl+A", false, !m_vRows.empty()))
    {
        SelectAll();
    }
    const SEntry* pFocus = FindEntry(m_FocusId);
    ImGui::Separator();
    if (ImGui::MenuItem(lang.Word("open_in_editor"), nullptr, false, pFocus && !pFocus->m_vLocations.empty()))
    {
        CDesktopIntegration::OpenFileInCodeEditor(pFocus->m_vLocations.front().m_File,
                                                  pFocus->m_vLocations.front().m_Line);
    }
    ImGui::Separator();
    if (ImGui::MenuItem(lang.Word("export_log"), nullptr, false, !m_vRows.empty()))
    {
        ExportLog(editor);
    }
    if (ImGui::MenuItem(lang.Word("clear")))
    {
        quark::script::CScriptEngine::Get().GetLog().Clear();
    }
    ImGui::EndPopup();
}

void CEditorConsole::DrawRows(CEditor& editor)
{
    const bool wasAtBottom = ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 1.0f;
    const ImGuiIO& io = ImGui::GetIO();
    const float rowHeight = ImGui::GetTextLineHeightWithSpacing();
    ImDrawList* pDraw = ImGui::GetWindowDrawList();
    const ImU32 dimColor = ImGui::GetColorU32(ImGuiCol_TextDisabled);
    ImVec4 selectionColor = ImGui::GetStyleColorVec4(ImGuiCol_HeaderActive);
    selectionColor.w = 0.45f;

    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(m_vRows.size()), rowHeight);
    while (clipper.Step())
    {
        for (int rowIndex = clipper.DisplayStart; rowIndex < clipper.DisplayEnd; ++rowIndex)
        {
            const SRow& row = m_vRows[static_cast<size_t>(rowIndex)];
            const SEntry& entry = m_Entries[row.m_Index];
            const std::uint64_t id = entry.m_Log.m_Id;

            ImGui::PushID(static_cast<int>(id));
            const ImVec2 textPos = ImGui::GetCursorScreenPos();
            const bool selected = m_SelectedIds.count(id) > 0;
            ImGui::PushStyleColor(ImGuiCol_Header, selectionColor);
            const bool clicked = ImGui::Selectable("##row", selected, ImGuiSelectableFlags_AllowDoubleClick,
                                                   ImVec2(0.0f, ImGui::GetTextLineHeight()));
            ImGui::PopStyleColor();
            if (clicked)
            {
                if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && !entry.m_vLocations.empty())
                {
                    CDesktopIntegration::OpenFileInCodeEditor(entry.m_vLocations.front().m_File,
                                                              entry.m_vLocations.front().m_Line);
                }
                else
                {
                    HandleRowClick(rowIndex, io.KeyCtrl, io.KeyShift);
                }
            }
            if (ImGui::IsItemClicked(ImGuiMouseButton_Right) && !selected)
            {
                HandleRowClick(rowIndex, false, false);
            }
            if (ImGui::IsItemHovered() && !entry.m_vLocations.empty())
            {
                ImGui::SetTooltip("%s (%s:%d)", lang.Word("open_in_editor"), entry.m_vLocations.front().m_File.c_str(),
                                  entry.m_vLocations.front().m_Line);
            }

            const ImVec2 minRect = ImGui::GetItemRectMin();
            const ImVec2 maxRect = ImGui::GetItemRectMax();
            float right = maxRect.x - 4.0f;
            if (row.m_Count > 1)
            {
                const std::string count = std::to_string(row.m_Count);
                const ImVec2 size = ImGui::CalcTextSize(count.c_str());
                const ImVec2 badgeMin(right - size.x - 10.0f, minRect.y);
                pDraw->AddRectFilled(badgeMin, ImVec2(right, maxRect.y), ImGui::GetColorU32(ImGuiCol_FrameBgActive),
                                     (maxRect.y - minRect.y) * 0.5f);
                pDraw->AddText(ImVec2(badgeMin.x + 5.0f, minRect.y), ImGui::GetColorU32(ImGuiCol_Text), count.c_str());
                right = badgeMin.x - 6.0f;
            }
            if (!entry.m_vLocations.empty())
            {
                const std::string label =
                    LocationLabel(entry.m_vLocations.front().m_File, entry.m_vLocations.front().m_Line);
                const ImVec2 size = ImGui::CalcTextSize(label.c_str());
                if (right - size.x > minRect.x + 160.0f)
                {
                    pDraw->AddText(ImVec2(right - size.x, minRect.y), dimColor, label.c_str());
                    right -= size.x + 12.0f;
                }
            }

            const char* pPrefix = LevelPrefix(entry.m_Log.m_Level);
            const ImU32 color = LevelColor(entry.m_Log.m_Level);
            pDraw->PushClipRect(minRect, ImVec2(std::max(right, minRect.x), maxRect.y), true);
            const float prefixWidth = ImGui::CalcTextSize(pPrefix).x;
            pDraw->AddText(textPos, color, pPrefix);
            pDraw->AddText(ImVec2(textPos.x + prefixWidth + ImGui::GetStyle().ItemInnerSpacing.x, textPos.y), color,
                           entry.m_Summary.c_str(), entry.m_Summary.c_str() + entry.m_Summary.size());
            pDraw->PopClipRect();
            ImGui::PopID();
        }
    }

    if (m_ScrollToFocus)
    {
        const int focusRow = FindRow(m_FocusId);
        if (focusRow >= 0)
        {
            const float top = static_cast<float>(focusRow) * rowHeight;
            const float viewHeight = ImGui::GetWindowHeight();
            if (top < ImGui::GetScrollY())
            {
                ImGui::SetScrollY(top);
            }
            else if (top + rowHeight > ImGui::GetScrollY() + viewHeight)
            {
                ImGui::SetScrollY(top + rowHeight - viewHeight);
            }
        }
        m_ScrollToFocus = false;
        m_ScrollToBottom = false;
    }
    else if (m_ScrollToBottom)
    {
        if (editor.m_Preferences.m_ConsoleAutoScroll && wasAtBottom)
        {
            ImGui::SetScrollHereY(1.0f);
        }
        m_ScrollToBottom = false;
    }

    DrawContextMenu(editor);
}

void CEditorConsole::DrawDetails(CEditor& editor, float height)
{
    ImGui::BeginChild("##console_details", ImVec2(0.0f, height), true);
    const SEntry* pEntry = FindEntry(m_FocusId);
    if (!pEntry)
    {
        ImGui::EndChild();
        return;
    }

    const quark::script::SScriptLogEntry& log = pEntry->m_Log;
    bool hasHeader = false;
    if (!log.m_ScriptName.empty() || !log.m_Callback.empty())
    {
        ImGui::TextDisabled("%s", FormatCall(log).c_str());
        hasHeader = true;
    }
    if (!log.m_EntityName.empty())
    {
        if (hasHeader)
        {
            ImGui::SameLine();
        }
        if (ImGui::SmallButton(TextFormat("%s##console_entity", log.m_EntityName.c_str())))
        {
            const int entityIndex = editor.m_Scene.FindEntityIndexById(log.m_EntityId);
            if (entityIndex >= 0)
            {
                editor.m_Scene.SelectEntity(entityIndex, false);
                editor.m_Ui.m_Hierarchy.m_SelectionAnchorIndex = entityIndex;
            }
        }
        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip("%s", lang.Word("select_in_hierarchy"));
        }
        hasHeader = true;
    }
    for (size_t i = 0; i < pEntry->m_vLocations.size(); ++i)
    {
        const SSourceLocation& location = pEntry->m_vLocations[i];
        if (hasHeader)
        {
            ImGui::SameLine();
        }
        ImGui::PushID(static_cast<int>(i));
        if (ImGui::SmallButton(LocationLabel(location.m_File, location.m_Line).c_str()))
        {
            CDesktopIntegration::OpenFileInCodeEditor(location.m_File, location.m_Line);
        }
        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip("%s (%s:%d)", lang.Word("open_in_editor"), location.m_File.c_str(), location.m_Line);
        }
        ImGui::PopID();
        hasHeader = true;
    }

    ImGui::BeginChild("##console_message", ImVec2(0.0f, 0.0f), false);
    ImGui::PushStyleColor(ImGuiCol_Text, LevelColor(log.m_Level));
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(log.m_Message.c_str(), log.m_Message.c_str() + log.m_Message.size());
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    if (log.m_pStackTrace)
    {
        DrawStackTrace(*log.m_pStackTrace);
    }
    ImGui::EndChild();
    ImGui::EndChild();
}

void CEditorConsole::DrawStackTrace(quark::script::CScriptStackTrace& trace)
{
    const std::vector<quark::script::SScriptStackFrame>& vFrames = trace.GetFrames();
    for (size_t i = 0; i < vFrames.size(); ++i)
    {
        const quark::script::SScriptStackFrame& frame = vFrames[i];
        const std::string text = "at " + frame.m_Function +
            (frame.m_Line > 0 ? " (" + LocationLabel(frame.m_File, frame.m_Line) + ")" : std::string());
        ImGui::PushID(static_cast<int>(i));
        if (ImGui::Selectable(text.c_str()) && frame.m_Line > 0)
        {
            CDesktopIntegration::OpenFileInCodeEditor(frame.m_File, frame.m_Line);
        }
        if (frame.m_Line > 0 && ImGui::IsItemHovered())
        {
            ImGui::SetTooltip("%s (%s:%d)", lang.Word("open_in_editor"), frame.m_File.c_str(), frame.m_Line);
        }
        ImGui::PopID();
    }
}

void CEditorConsole::Draw(CEditor& editor, bool& visible)
{
    m_Focused = false;
    if (!ImGui::Begin(lang.Word("console"), &visible))
    {
        ImGui::End();
        return;
    }
    m_Focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);

    DrawToolbar(editor);
    const std::string filterKey = std::string(m_aSearch) + (editor.m_Preferences.m_ConsoleShowInfo ? "1" : "0") +
        (editor.m_Preferences.m_ConsoleShowWarnings ? "1" : "0") +
        (editor.m_Preferences.m_ConsoleShowErrors ? "1" : "0") + (editor.m_Preferences.m_ConsoleCollapse ? "1" : "0");
    if (filterKey != m_RowsFilter)
    {
        m_RowsFilter = filterKey;
        m_RowsDirty = true;
    }
    if (m_RowsDirty)
    {
        RebuildRows(editor);
    }

    const ImGuiIO& io = ImGui::GetIO();
    if (m_Focused && !io.WantTextInput && io.KeyCtrl)
    {
        if (ImGui::IsKeyPressed(ImGuiKey_C, false))
        {
            CopySelection(editor, false);
        }
        if (ImGui::IsKeyPressed(ImGuiKey_A, false))
        {
            SelectAll();
        }
    }
    if (m_Focused && !io.WantTextInput && !m_vRows.empty() &&
        (ImGui::IsKeyPressed(ImGuiKey_UpArrow) || ImGui::IsKeyPressed(ImGuiKey_DownArrow)))
    {
        const int focusRow = FindRow(m_FocusId);
        const int step = ImGui::IsKeyPressed(ImGuiKey_UpArrow) ? -1 : 1;
        const int target = focusRow < 0 ? (step > 0 ? 0 : static_cast<int>(m_vRows.size()) - 1)
                                        : std::clamp(focusRow + step, 0, static_cast<int>(m_vRows.size()) - 1);
        HandleRowClick(target, false, io.KeyShift);
        m_ScrollToFocus = true;
    }

    ImGui::Separator();
    const float splitterHeight = 6.0f;
    const float available = ImGui::GetContentRegionAvail().y;
    const float detailsHeight = std::clamp(m_DetailsHeight, 40.0f, std::max(40.0f, available - 60.0f));
    const float listHeight = std::max(20.0f, available - detailsHeight - splitterHeight);

    ImGui::BeginChild("##console_rows", ImVec2(0.0f, listHeight), false);
    DrawRows(editor);
    ImGui::EndChild();

    ImGui::InvisibleButton("##console_splitter", ImVec2(-1.0f, splitterHeight));
    if (ImGui::IsItemHovered() || ImGui::IsItemActive())
    {
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
    }
    if (ImGui::IsItemActive())
    {
        m_DetailsHeight = std::clamp(detailsHeight - io.MouseDelta.y, 40.0f, std::max(40.0f, available - 60.0f));
    }

    DrawDetails(editor, std::max(0.0f, ImGui::GetContentRegionAvail().y));
    ImGui::End();
}
