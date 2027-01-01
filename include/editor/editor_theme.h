#ifndef __EDITOR_EDITOR_THEME_H__
#define __EDITOR_EDITOR_THEME_H__

#include <string>
#include <vector>

struct SEditorTheme
{
    std::string m_Id;
    std::string m_Name;
};

struct ImFont;
struct SThemeRuntimeState;

class CThemeManager
{
public:
    static void Apply(bool lightTheme);
    static bool Apply(const std::string& themeId);
    static bool ReloadFonts(const std::string& themeId);
    static bool PushVariant(const std::string& component, const std::string& variant, bool disabled = false);
    static void PushAccentButton();
    static void PopVariant();
    static void PushSelectionColors(bool selected);
    static void PopSelectionColors();
    static float GetAppliedFontScale();
    static bool IsLight();
    static void ProcessPendingFonts();
    static std::vector<SEditorTheme> GetAvailableThemes();
    static ImFont* GetBrandIconFont();

private:
    static SThemeRuntimeState& GetRuntimeState();
};

#endif // __EDITOR_EDITOR_THEME_H__
