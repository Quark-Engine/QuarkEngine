#ifndef __ENGINE_RUNTIME_CONSOLE_H__
#define __ENGINE_RUNTIME_CONSOLE_H__

#include "QuarkCore/QuarkCore.hpp"

#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

struct SRuntimeConsoleStats
{
    int m_DrawCalls = 0;
    int m_Triangles = 0;
    int m_Entities = 0;
    float m_MemoryMb = 0.0f;
};

using FRuntimeConsoleStatsSource = std::function<SRuntimeConsoleStats()>;

class CRuntimeConsole
{
public:
    void Initialize(bool builtinCommandsEnabled);
    void Unload();
    void Toggle();
    void Update();
    void Draw() const;
    bool IsOpen() const;
    void SetStatsSource(FRuntimeConsoleStatsSource source);

private:
    static CRuntimeConsole* ms_pInstance;
    static void TraceLogCallback(LogLevel logLevel, const char* pMessage);
    void AddLine(const std::string& line);
    void ExecuteInput();
    void RegisterClearCommand();
    void RegisterBuiltinCommands();
    void CompleteInput();
    void RecallHistory(int direction);
    void DrawConsoleText(const std::string& text, float x, float y, float size, Color color,
                         float maxWidth = -1.0f) const;

    std::deque<std::string> m_Lines;
    mutable std::mutex m_Mutex;
    std::string m_Input;
    std::vector<std::string> m_vHistory;
    std::string m_HistoryDraft;
    FRuntimeConsoleStatsSource m_StatsSource;
    int m_HistoryIndex = -1;
    int m_X = 0;
    int m_Y = 0;
    int m_Width = 560;
    int m_Height = 300;
    int m_ScrollLines = 0;
    float m_WheelRemainder = 0.0f;
    bool m_Open = false;
    bool m_Dragging = false;
    bool m_Resizing = false;
    bool m_Scrolling = false;
    bool m_DiscardTypedText = false;
    Vec2 m_DragOffset{};
};

#endif // __ENGINE_RUNTIME_CONSOLE_H__
