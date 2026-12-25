#include "engine/runtime_console.h"

#include "QuarkEngine/SDK.h"
#include "engine/console_commands.h"
#include "scripting/script_engine.h"

#include <SDL3/SDL_keyboard.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace
{
    std::string NormalizeUtf8(const std::string& text)
    {
        std::string normalized;
        normalized.reserve(text.size());
        for (size_t index = 0; index < text.size();)
        {
            const unsigned char first = static_cast<unsigned char>(text[index]);
            if (first < 0x80)
            {
                normalized.push_back(static_cast<char>(first));
                ++index;
                continue;
            }

            size_t sequenceLength = 0;
            if (first >= 0xC2 && first <= 0xDF)
            {
                sequenceLength = 2;
            }
            else if (first >= 0xE0 && first <= 0xEF)
            {
                sequenceLength = 3;
            }
            else if (first >= 0xF0 && first <= 0xF4)
            {
                sequenceLength = 4;
            }

            bool validSequence = sequenceLength != 0 && index + sequenceLength <= text.size();
            for (size_t offset = 1; validSequence && offset < sequenceLength; ++offset)
            {
                const unsigned char continuation = static_cast<unsigned char>(text[index + offset]);
                validSequence = (continuation & 0xC0) == 0x80;
            }
            if (validSequence && sequenceLength == 3)
            {
                const unsigned char second = static_cast<unsigned char>(text[index + 1]);
                validSequence = !((first == 0xE0 && second < 0xA0) || (first == 0xED && second >= 0xA0));
            }
            if (validSequence && sequenceLength == 4)
            {
                const unsigned char second = static_cast<unsigned char>(text[index + 1]);
                validSequence = !((first == 0xF0 && second < 0x90) || (first == 0xF4 && second >= 0x90));
            }

            if (validSequence)
            {
                normalized.append(text, index, sequenceLength);
                index += sequenceLength;
            }
            else
            {
                normalized.push_back('?');
                ++index;
            }
        }
        return normalized;
    }

    void AppendUtf8(std::string& text, int codepoint)
    {
        if (codepoint < 0x80)
        {
            text.push_back(static_cast<char>(codepoint));
        }
        else if (codepoint < 0x800)
        {
            text.push_back(static_cast<char>(0xC0 | (codepoint >> 6)));
            text.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
        }
        else if (codepoint < 0x10000)
        {
            text.push_back(static_cast<char>(0xE0 | (codepoint >> 12)));
            text.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F)));
            text.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
        }
        else
        {
            text.push_back(static_cast<char>(0xF0 | (codepoint >> 18)));
            text.push_back(static_cast<char>(0x80 | ((codepoint >> 12) & 0x3F)));
            text.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F)));
            text.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
        }
    }

    constexpr size_t MAX_HISTORY = 100;

    std::string FormatNumber(const char* pFormat, double value)
    {
        char aBuffer[64] = {};
        std::snprintf(aBuffer, sizeof(aBuffer), pFormat, value);
        return aBuffer;
    }

    bool ParseSwitch(const std::string& text, bool& value)
    {
        const std::string lower = quark::CConsoleCommands::NormalizeName(text);
        if (lower == "1" || lower == "on" || lower == "true" || lower == "yes")
        {
            value = true;
            return true;
        }
        if (lower == "0" || lower == "off" || lower == "false" || lower == "no")
        {
            value = false;
            return true;
        }
        return false;
    }
} // anonymous

CRuntimeConsole* CRuntimeConsole::ms_pInstance = nullptr;

void CRuntimeConsole::Initialize(bool builtinCommandsEnabled)
{
    m_Width = std::min(560, GetScreenWidth());
    m_Height = std::min(300, GetScreenHeight());
    m_X = std::max(0, (GetScreenWidth() - m_Width) / 2);
    m_Y = std::max(0, (GetScreenHeight() - m_Height) / 2);
    ms_pInstance = this;
    SetTraceLogCallback(&CRuntimeConsole::TraceLogCallback);
    quark::CConsoleCommands::Get().SetOutput(
        [this](const std::string& text)
        {
            AddLine(text);
        });
    RegisterClearCommand();
    if (builtinCommandsEnabled)
    {
        RegisterBuiltinCommands();
    }
}

void CRuntimeConsole::Unload()
{
    quark::CConsoleCommands& commands = quark::CConsoleCommands::Get();
    commands.RemoveOwner(this);
    commands.SetOutput(nullptr);
    commands.SetOpen(false);
    SetTraceLogCallback(nullptr);
    ms_pInstance = nullptr;
    SDL_StopTextInput(GetNativeWindow());
    m_Open = false;
}

void CRuntimeConsole::SetStatsSource(FRuntimeConsoleStatsSource source)
{
    m_StatsSource = std::move(source);
}

void CRuntimeConsole::RegisterClearCommand()
{
    quark::CConsoleCommands::Get().RegisterCommand(
        "clear", "Clears the console",
        [this](const quark::TConsoleArgs&)
        {
            std::lock_guard<std::mutex> lock(m_Mutex);
            m_Lines.clear();
            m_ScrollLines = 0;
        },
        this);
}

void CRuntimeConsole::RegisterBuiltinCommands()
{
    quark::CConsoleCommands& commands = quark::CConsoleCommands::Get();
    commands.RegisterCommand(
        "fps", "Shows the frame rate and frame time",
        [](const quark::TConsoleArgs&)
        {
            quark::CConsoleCommands::Get().Print("FPS: " + std::to_string(GetFPS()) + " (" +
                                                 FormatNumber("%.2f", GetFrameTime() * 1000.0) + " ms)");
        },
        this);
    commands.RegisterCommand(
        "scene", "Shows the active scene, or loads one: scene <name or path>",
        [](const quark::TConsoleArgs& vArgs)
        {
            quark::script::CScriptEngine& engine = quark::script::CScriptEngine::Get();
            quark::CConsoleCommands& console = quark::CConsoleCommands::Get();
            if (vArgs.empty())
            {
                console.Print("Scene: " + engine.GetActiveSceneName() + " (" + engine.GetActiveScenePath() + ")");
                return;
            }
            if (engine.RequestLoadScene(vArgs[0]))
            {
                console.Print("Loading " + vArgs[0]);
            }
            else
            {
                console.Print("Scene not found: " + vArgs[0]);
            }
        },
        this);
    commands.RegisterCommand(
        "save", "Saves the game: save <slot>",
        [](const quark::TConsoleArgs& vArgs)
        {
            const bool isAccepted = !vArgs.empty() &&
                quark::script::CScriptEngine::Get().RequestSaveGame(vArgs[0], "Saved from the console");
            quark::CConsoleCommands::Get().Print(isAccepted ? "Saving " + vArgs[0] : "Usage: save <slot>");
        },
        this);
    commands.RegisterCommand(
        "load", "Loads a save, or lists the saves: load [slot]",
        [](const quark::TConsoleArgs& vArgs)
        {
            quark::script::CScriptEngine& engine = quark::script::CScriptEngine::Get();
            quark::CConsoleCommands& console = quark::CConsoleCommands::Get();
            if (!vArgs.empty())
            {
                console.Print((engine.RequestLoadGame(vArgs[0]) ? "Loading " : "Cannot load ") + vArgs[0]);
                return;
            }
            const std::vector<SSaveSlot> vSlots = engine.GetSaveStore().GetSlots();
            for (const SSaveSlot& slot : vSlots)
            {
                console.Print(slot.m_Name + "  " + slot.m_SceneName + "  " + slot.m_Description);
            }
            if (vSlots.empty())
            {
                console.Print("There are no saves");
            }
        },
        this);
    commands.RegisterCommand(
        "timescale", "Shows or sets the time scale: timescale [value]",
        [](const quark::TConsoleArgs& vArgs)
        {
            using quark::script::g_TimeCallbacks;
            quark::CConsoleCommands& console = quark::CConsoleCommands::Get();
            if (!vArgs.empty())
            {
                char* pEnd = nullptr;
                const float scale = std::strtof(vArgs[0].c_str(), &pEnd);
                if (!pEnd || *pEnd != '\0' || scale < 0.0f)
                {
                    console.Print("Expected a number of 0 or more, got '" + vArgs[0] + "'");
                    return;
                }
                if (g_TimeCallbacks.pfnSetTimeScale)
                {
                    g_TimeCallbacks.pfnSetTimeScale(scale);
                }
            }
            const float current = g_TimeCallbacks.pfnGetTimeScale ? g_TimeCallbacks.pfnGetTimeScale() : 1.0f;
            console.Print("Time scale: " + FormatNumber("%.3g", current));
        },
        this);
    commands.RegisterCommand(
        "quit", "Closes the game",
        [](const quark::TConsoleArgs&)
        {
            quark::script::CScriptEngine::Get().RequestApplicationQuit();
        },
        this);
    commands.RegisterCommand(
        "vsync", "Shows or switches vertical sync: vsync [on|off]",
        [](const quark::TConsoleArgs& vArgs)
        {
            quark::script::CScriptEngine& engine = quark::script::CScriptEngine::Get();
            quark::CConsoleCommands& console = quark::CConsoleCommands::Get();
            if (!vArgs.empty())
            {
                bool enabled = false;
                if (!ParseSwitch(vArgs[0], enabled))
                {
                    console.Print("Expected on or off, got '" + vArgs[0] + "'");
                    return;
                }
                engine.SetVSyncEnabled(enabled);
            }
            console.Print(std::string("VSync: ") + (engine.IsVSyncEnabled() ? "on" : "off"));
        },
        this);
    commands.RegisterCommand(
        "stats", "Shows draw calls, triangles, entities and memory",
        [this](const quark::TConsoleArgs&)
        {
            quark::CConsoleCommands& console = quark::CConsoleCommands::Get();
            const SRuntimeConsoleStats stats = m_StatsSource ? m_StatsSource() : SRuntimeConsoleStats{};
            console.Print("FPS: " + std::to_string(GetFPS()) + "  Draw calls: " + std::to_string(stats.m_DrawCalls) +
                          "  Triangles: " + std::to_string(stats.m_Triangles));
            console.Print("Entities: " + std::to_string(stats.m_Entities) +
                          "  Memory: " + FormatNumber("%.1f", stats.m_MemoryMb) + " MB");
        },
        this);
}

void CRuntimeConsole::TraceLogCallback(LogLevel logLevel, const char* pMessage)
{
    if (logLevel == LogLevel::Trace)
    {
        return;
    }
    if (ms_pInstance && pMessage)
    {
        ms_pInstance->AddLine(pMessage);
    }
}

bool CRuntimeConsole::IsOpen() const
{
    return m_Open;
}

void CRuntimeConsole::AddLine(const std::string& line)
{
    std::lock_guard<std::mutex> lock(m_Mutex);
    size_t lineStart = 0;
    while (lineStart <= line.size())
    {
        size_t lineEnd = line.find_first_of("\r\n", lineStart);
        if (lineEnd == std::string::npos)
        {
            lineEnd = line.size();
        }

        std::string displayLine = NormalizeUtf8(line.substr(lineStart, lineEnd - lineStart));
        if (displayLine.size() > 512)
        {
            size_t truncateAt = 512;
            while (truncateAt > 0 && truncateAt < displayLine.size() &&
                   (static_cast<unsigned char>(displayLine[truncateAt]) & 0xC0) == 0x80)
            {
                --truncateAt;
            }
            displayLine.resize(truncateAt);
            displayLine += "...";
        }
        m_Lines.push_back(std::move(displayLine));

        if (lineEnd == line.size())
        {
            break;
        }
        lineStart = lineEnd + 1;
        if (line[lineEnd] == '\r' && lineStart < line.size() && line[lineStart] == '\n')
        {
            ++lineStart;
        }
    }
    while (m_Lines.size() > 2000)
    {
        m_Lines.pop_front();
    }
}

void CRuntimeConsole::Toggle()
{
    m_Open = !m_Open;
    quark::CConsoleCommands::Get().SetOpen(m_Open);
    if (m_Open)
    {
        m_DiscardTypedText = true;
        SDL_StartTextInput(GetNativeWindow());
    }
    else
    {
        SDL_StopTextInput(GetNativeWindow());
    }
}

void CRuntimeConsole::ExecuteInput()
{
    if (m_Input.empty())
    {
        return;
    }

    if (m_vHistory.empty() || m_vHistory.back() != m_Input)
    {
        m_vHistory.push_back(m_Input);
        if (m_vHistory.size() > MAX_HISTORY)
        {
            m_vHistory.erase(m_vHistory.begin());
        }
    }
    m_HistoryIndex = -1;
    m_HistoryDraft.clear();

    const std::string commandLine = m_Input;
    m_Input.clear();
    m_ScrollLines = 0;
    AddLine(std::string("> ") + commandLine);
    quark::CConsoleCommands::Get().Execute(commandLine);
}

void CRuntimeConsole::RecallHistory(int direction)
{
    if (m_vHistory.empty())
    {
        return;
    }
    if (m_HistoryIndex < 0)
    {
        if (direction > 0)
        {
            return;
        }
        m_HistoryDraft = m_Input;
        m_HistoryIndex = static_cast<int>(m_vHistory.size()) - 1;
    }
    else
    {
        m_HistoryIndex += direction;
    }
    if (m_HistoryIndex >= static_cast<int>(m_vHistory.size()))
    {
        m_HistoryIndex = -1;
        m_Input = m_HistoryDraft;
        return;
    }
    m_HistoryIndex = std::max(0, m_HistoryIndex);
    m_Input = m_vHistory[static_cast<size_t>(m_HistoryIndex)];
}

void CRuntimeConsole::CompleteInput()
{
    if (m_Input.find(' ') != std::string::npos)
    {
        return;
    }
    const std::vector<std::string> vMatches = quark::CConsoleCommands::Get().Complete(m_Input);
    if (vMatches.empty())
    {
        return;
    }
    if (vMatches.size() == 1)
    {
        m_Input = vMatches.front() + " ";
        return;
    }

    std::string common = vMatches.front();
    for (const std::string& match : vMatches)
    {
        size_t length = 0;
        while (length < common.size() && length < match.size() && common[length] == match[length])
        {
            ++length;
        }
        common.resize(length);
    }
    if (common.size() > m_Input.size())
    {
        m_Input = common;
        return;
    }
    std::string list;
    for (const std::string& match : vMatches)
    {
        list += (list.empty() ? "" : "  ") + match;
    }
    AddLine(list);
    m_ScrollLines = 0;
}

void CRuntimeConsole::Update()
{
    if (!m_Open)
    {
        return;
    }

    const Vec2 mouse = GetMousePosition();
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
    {
        if (mouse.x >= m_X + m_Width - 18 && mouse.x <= m_X + m_Width && mouse.y >= m_Y && mouse.y <= m_Y + 21)
        {
            Toggle();
            return;
        }
        if (mouse.y >= m_Y + m_Height - 18 && mouse.y <= m_Y + m_Height + 2 && mouse.x >= m_X + m_Width - 24)
        {
            m_Resizing = true;
        }
        else if (mouse.x >= m_X + m_Width - 14 && mouse.x <= m_X + m_Width && mouse.y >= m_Y + 21 &&
                 mouse.y <= m_Y + m_Height - 32)
        {
            m_Scrolling = true;
        }
        else if (mouse.y >= m_Y && mouse.y <= m_Y + 21)
        {
            m_Dragging = true;
            m_DragOffset = { mouse.x - m_X, mouse.y - m_Y };
        }
    }

    if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT))
    {
        m_Dragging = false;
        m_Resizing = false;
        m_Scrolling = false;
    }
    if (m_Dragging)
    {
        m_X = std::clamp(static_cast<int>(mouse.x - m_DragOffset.x), -m_Width + 80, GetScreenWidth() - 80);
        m_Y = std::clamp(static_cast<int>(mouse.y - m_DragOffset.y), -m_Height + 26, GetScreenHeight() - 26);
    }
    if (m_Resizing)
    {
        m_Width = std::clamp(static_cast<int>(mouse.x) - m_X, 320, std::max(320, GetScreenWidth() - m_X));
        m_Height = std::clamp(static_cast<int>(mouse.y) - m_Y, 160, std::max(160, GetScreenHeight() - m_Y));
    }

    const int visibleLines = std::max(0, (m_Height - 58) / 16);
    int maximumScroll = 0;
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        maximumScroll = std::max(0, static_cast<int>(m_Lines.size()) - visibleLines);
    }
    m_ScrollLines = std::clamp(m_ScrollLines, 0, maximumScroll);

    m_WheelRemainder += GetMouseWheelMoveV().y * 3.0f;
    const int wheelSteps = static_cast<int>(m_WheelRemainder);
    if (wheelSteps != 0)
    {
        m_ScrollLines = std::clamp(m_ScrollLines + wheelSteps, 0, maximumScroll);
        m_WheelRemainder -= static_cast<float>(wheelSteps);
    }
    if (IsKeyPressed(KEY_PAGE_UP))
    {
        m_ScrollLines = std::min(maximumScroll, m_ScrollLines + std::max(1, visibleLines - 1));
    }
    if (IsKeyPressed(KEY_PAGE_DOWN))
    {
        m_ScrollLines = std::max(0, m_ScrollLines - std::max(1, visibleLines - 1));
    }
    if (IsKeyPressed(KEY_HOME))
    {
        m_ScrollLines = maximumScroll;
    }
    if (IsKeyPressed(KEY_END))
    {
        m_ScrollLines = 0;
    }
    if (m_Scrolling && maximumScroll > 0)
    {
        const float trackTop = static_cast<float>(m_Y + 21);
        const float trackHeight = static_cast<float>(std::max(1, m_Height - 53));
        const float thumbHeight = std::clamp(trackHeight * static_cast<float>(visibleLines) /
                                                 static_cast<float>(visibleLines + maximumScroll),
                                             std::min(28.0f, trackHeight), trackHeight);
        const float travel = std::max(1.0f, trackHeight - thumbHeight);
        const float ratio = std::clamp((mouse.y - trackTop - thumbHeight * 0.5f) / travel, 0.0f, 1.0f);
        m_ScrollLines = static_cast<int>((1.0f - ratio) * maximumScroll);
    }
    if (IsKeyPressed(KEY_ESCAPE))
    {
        Toggle();
        return;
    }
    if (IsKeyPressed(KEY_UP))
    {
        RecallHistory(-1);
    }
    if (IsKeyPressed(KEY_DOWN))
    {
        RecallHistory(1);
    }
    if (IsKeyPressed(KEY_TAB))
    {
        CompleteInput();
    }
    if (IsKeyPressed(KEY_BACKSPACE) && !m_Input.empty())
    {
        size_t lastCharacter = m_Input.size() - 1;
        while (lastCharacter > 0 && (static_cast<unsigned char>(m_Input[lastCharacter]) & 0xC0) == 0x80)
        {
            --lastCharacter;
        }
        m_Input.erase(lastCharacter);
    }

    int codepoint = GetCharPressed();
    while (codepoint > 0)
    {
        if (!m_DiscardTypedText && codepoint >= 32 && m_Input.size() < 512)
        {
            AppendUtf8(m_Input, codepoint);
        }
        codepoint = GetCharPressed();
    }
    m_DiscardTypedText = false;
    if (IsKeyPressed(KEY_ENTER))
    {
        ExecuteInput();
    }
}

void CRuntimeConsole::DrawConsoleText(const std::string& text, float x, float y, float size, Color color,
                                      float maxWidth) const
{
    std::string cleanedText;
    cleanedText.reserve(text.size());
    bool ansiSequence = false;
    for (unsigned char character : text)
    {
        if (character == 0x1b)
        {
            ansiSequence = true;
            continue;
        }
        if (ansiSequence)
        {
            if ((character >= 'A' && character <= 'Z') || (character >= 'a' && character <= 'z'))
            {
                ansiSequence = false;
            }
            continue;
        }
        if (character >= 32 || character == '\t')
        {
            cleanedText.push_back(static_cast<char>(character));
        }
    }

    if (maxWidth > 0.0f && MeasureText(cleanedText.c_str(), static_cast<int>(size)) > maxWidth)
    {
        constexpr char ellipsis[] = "...";
        while (!cleanedText.empty() && MeasureText((cleanedText + ellipsis).c_str(), static_cast<int>(size)) > maxWidth)
        {
            size_t lastCharacter = cleanedText.size() - 1;
            while (lastCharacter > 0 && (static_cast<unsigned char>(cleanedText[lastCharacter]) & 0xC0) == 0x80)
            {
                --lastCharacter;
            }
            cleanedText.resize(lastCharacter);
        }
        if (MeasureText(ellipsis, static_cast<int>(size)) <= maxWidth)
        {
            cleanedText += ellipsis;
        }
    }

    ::DrawText(cleanedText.c_str(), static_cast<int>(x), static_cast<int>(y), static_cast<int>(size), color);
}

void CRuntimeConsole::Draw() const
{
    if (!m_Open)
    {
        return;
    }

    DrawRectangle(m_X, m_Y, m_Width, m_Height, Color{ 30, 30, 30, 250 });
    DrawRectangle(m_X, m_Y, m_Width, 21, Color{ 54, 54, 54, 255 });
    DrawConsoleText("CONSOLE", static_cast<float>(m_X + 8), static_cast<float>(m_Y + 3), 14.0f,
                    Color{ 245, 245, 245, 255 }, static_cast<float>(m_Width - 32));
    DrawConsoleText("X", static_cast<float>(m_X + m_Width - 17), static_cast<float>(m_Y + 3), 14.0f,
                    Color{ 200, 200, 200, 255 }, 10.0f);
    DrawRectangle(m_X, m_Y + m_Height - 31, m_Width, 1, Color{ 100, 100, 100, 255 });
    DrawRectangle(m_X + 4, m_Y + m_Height - 27, m_Width - 8, 22, Color{ 15, 15, 15, 255 });
    DrawConsoleText(std::string("> ") + m_Input + "_", static_cast<float>(m_X + 8),
                    static_cast<float>(m_Y + m_Height - 25), 15.0f, Color{ 220, 220, 220, 255 },
                    static_cast<float>(m_Width - 24));

    std::lock_guard<std::mutex> lock(m_Mutex);
    constexpr int lineHeight = 16;
    const int visibleLines = std::max(0, (m_Height - 58) / lineHeight);
    const int end = std::max(0, static_cast<int>(m_Lines.size()) - m_ScrollLines);
    const int begin = std::max(0, end - visibleLines);
    int lineY = m_Y + 25;
    BeginScissorMode(m_X + 1, m_Y + 22, std::max(1, m_Width - 12), std::max(1, m_Height - 55));
    for (int lineIndex = begin; lineIndex < end; ++lineIndex, lineY += lineHeight)
    {
        const std::string& line = m_Lines[static_cast<size_t>(lineIndex)];
        Color color{ 220, 220, 220, 255 };
        if (line.rfind("> ", 0) == 0)
        {
            color = Color{ 140, 190, 255, 255 };
        }
        else if (line.find("ERROR") != std::string::npos || line.find("failed") != std::string::npos)
        {
            color = Color{ 255, 45, 45, 255 };
        }
        else if (line.find("[Server]") != std::string::npos)
        {
            color = Color{ 100, 170, 255, 255 };
        }
        else if (line.find("[Client]") != std::string::npos)
        {
            color = Color{ 120, 220, 80, 255 };
        }
        else if (line.find("[Networking]") != std::string::npos)
        {
            color = Color{ 45, 220, 240, 255 };
        }
        DrawConsoleText(line, static_cast<float>(m_X + 8), static_cast<float>(lineY), 14.0f, color,
                        static_cast<float>(m_Width - 24));
    }
    EndScissorMode();

    const float trackTop = static_cast<float>(m_Y + 21);
    const float trackHeight = static_cast<float>(std::max(1, m_Height - 53));
    const int lineCount = static_cast<int>(m_Lines.size());
    const int maximumScroll = std::max(0, lineCount - visibleLines);
    const float thumbHeight = std::clamp(lineCount > 0 && visibleLines < lineCount ? trackHeight *
                                                 static_cast<float>(visibleLines) / static_cast<float>(lineCount)
                                                                                   : trackHeight,
                                         std::min(28.0f, trackHeight), trackHeight);
    const float scrollRatio = maximumScroll > 0
        ? static_cast<float>(std::clamp(m_ScrollLines, 0, maximumScroll)) / static_cast<float>(maximumScroll)
        : 0.0f;
    const float thumbY = trackTop + (trackHeight - thumbHeight) * (1.0f - scrollRatio);

    DrawRectangle(m_X + m_Width - 9, m_Y + 21, 5, m_Height - 53, Color{ 65, 65, 65, 255 });
    DrawRectangle(m_X + m_Width - 10, static_cast<int>(thumbY), 7, static_cast<int>(thumbHeight),
                  Color{ 115, 130, 130, 255 });
    DrawTriangle(Vec2{ static_cast<float>(m_X + m_Width - 3), static_cast<float>(m_Y + m_Height - 15) },
                 Vec2{ static_cast<float>(m_X + m_Width - 15), static_cast<float>(m_Y + m_Height - 3) },
                 Vec2{ static_cast<float>(m_X + m_Width - 3), static_cast<float>(m_Y + m_Height - 3) },
                 Color{ 180, 180, 180, 255 });
}
