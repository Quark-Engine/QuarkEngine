#ifndef __ENGINE_RUNTIME_CONSOLE_H__
#define __ENGINE_RUNTIME_CONSOLE_H__

#include "QuarkCore/QuarkCore.hpp"

#include <deque>
#include <mutex>
#include <string>

class CRuntimeConsole
{
public:
    void Initialize();
    void Unload();
    void Toggle();
    void Update();
    void Draw() const;
    bool IsOpen() const;

private:
    static CRuntimeConsole* ms_pInstance;
    static void TraceLogCallback(LogLevel logLevel, const char* pMessage);
    void AddLine(const std::string& line);
    void ExecuteInput();
    void DrawConsoleText(const std::string& text, float x, float y, float size, Color color,
                         float maxWidth = -1.0f) const;

    std::deque<std::string> m_Lines;
    mutable std::mutex m_Mutex;
    std::string m_Input;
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
    Vec2 m_DragOffset{};
};

#endif // __ENGINE_RUNTIME_CONSOLE_H__
