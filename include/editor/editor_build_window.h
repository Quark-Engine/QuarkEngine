#ifndef __EDITOR_EDITOR_BUILD_WINDOW_H__
#define __EDITOR_EDITOR_BUILD_WINDOW_H__

#include "project.h"

#include <string>
#include <vector>

class CEditorAndroidSettings;

enum class EBuildWindowAction
{
    NONE,
    SAVE,
    CANCEL,
    BUILD,
    BUILD_AND_RUN,
    PLAYER_SETTINGS
};

class CEditorBuildWindow
{
public:
    void Open(const SProjectBuildSettings& settings);
    EBuildWindowAction Draw(SProjectBuildSettings& settings, const std::vector<std::string>& vSceneFiles,
                            const std::string& projectPath, CEditorAndroidSettings& androidSettings,
                            const std::string& errorMessage, bool buildInProgress);

private:
    bool DrawPlatformCard(EBuildPlatform platform, const SProjectBuildSettings& settings);
    void DrawPlatformList(const SProjectBuildSettings& settings, float height);
    void DrawDetails(SProjectBuildSettings& settings, const std::vector<std::string>& vSceneFiles,
                     const std::string& projectPath, CEditorAndroidSettings& androidSettings, float height);
    EBuildWindowAction DrawFooter(SProjectBuildSettings& settings, const std::string& projectPath,
                                  CEditorAndroidSettings& androidSettings, bool buildInProgress);

    EBuildPlatform m_SelectedPlatform = EBuildPlatform::PLATFORM_DESKTOP;
};

#endif // __EDITOR_EDITOR_BUILD_WINDOW_H__
