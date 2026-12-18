#ifndef __PROJECT_LOADING_SCREEN_H__
#define __PROJECT_LOADING_SCREEN_H__

#include <filesystem>
#include <string>

class CProjectLoadingScreen
{
public:
    CProjectLoadingScreen() = default;
    ~CProjectLoadingScreen();

    CProjectLoadingScreen(const CProjectLoadingScreen&) = delete;
    CProjectLoadingScreen& operator=(const CProjectLoadingScreen&) = delete;

    void Begin(const std::string& projectRoot);
    void End();

private:
    static void DrawFrame(void* pUser);

    std::string FormatAsset(const std::string& asset) const;
    void Draw();

    std::filesystem::path m_ProjectRoot;
    double m_StartTime = 0.0;
    bool m_Active = false;
};

#endif // __PROJECT_LOADING_SCREEN_H__
