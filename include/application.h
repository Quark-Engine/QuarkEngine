#ifndef __APPLICATION_H__
#define __APPLICATION_H__

#include "QuarkCore/QuarkCore.hpp"
#include "application_plugin_bridge.h"
#include "application_scene_renderer.h"
#include "camera.h"
#include "command_line.h"
#include "editor/editor.h"
#include "engine/pixel_perfect_renderer.h"
#include "engine/post_process_renderer.h"
#include "hub.h"
#include "plugins/plugin_manager.h"
#include "update_notice.h"

#include <string>

class CApplication
{
public:
    explicit CApplication(const SCommandLineOptions& options);
    ~CApplication();

    CApplication(const CApplication&) = delete;
    CApplication& operator=(const CApplication&) = delete;

    void Initialize();

    void Run();

    void Shutdown();

    void Unload();

    int GetExitCode() const
    {
        return m_ExitCode;
    }

private:
    void UpdateFrame();
    bool BuildGame();
    void RenderFrame();
    void RecordProfilerCounters();

    SCommandLineOptions m_Options;

    CEditor m_Editor;
    CFlyCamera m_Camera;
    CHubApp m_Hub;
    CUpdateNotice m_UpdateNotice;

    CPluginManager m_PluginManager;
    CPluginBridge m_PluginBridge;
    CSceneRenderer m_SceneRenderer;
    quark::CPixelPerfectRenderer m_GamePixelPerfect;
    quark::CPostProcessRenderer m_PostProcess;
    RenderTexture2D m_GameSceneTarget{};
    RenderTexture2D m_GamePostTarget{};
    RenderTexture2D m_PreviewPostTarget{};

    std::string m_ProjectPath;
    std::string m_ActiveFontLanguage;
    double m_LastAutosaveTime = 0.0;
    double m_LastTitleUpdateTime = -1.0;
    int m_LastTitleFps = -1;
    bool m_LastTitleDirty = false;
    int m_LastSelectedEntity = -1;

    bool m_Headless = false;
    int m_ExitCode = 0;
    bool m_ReadyToRun = false;
    bool m_WindowOpen = false;
    bool m_GameCursorCaptured = false;
    bool m_PreviousGameCursorChangeDisabled = false;
    SPluginFrameTimings m_FrameTimings{};
};

#endif // __APPLICATION_H__
