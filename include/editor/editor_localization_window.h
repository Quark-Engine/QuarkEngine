#ifndef __EDITOR_EDITOR_LOCALIZATION_WINDOW_H__
#define __EDITOR_EDITOR_LOCALIZATION_WINDOW_H__

#include <cstddef>
#include <string>
#include <vector>

class CLocalizationWindow
{
public:
    void Draw();
    void ShowKey(const std::string& key);

    bool m_Visible = false;

private:
    enum class ERemoval
    {
        NONE,
        KEY,
        LANGUAGE
    };

    void DrawToolbar();
    void DrawAddLanguage();
    void DrawTable();
    void DrawHeader();
    void DrawKeyCell(size_t entryIndex);
    void DrawValueCell(size_t entryIndex, size_t languageIndex);
    void DrawRemovalPopup();
    std::vector<size_t> FilterEntries() const;
    static float GetCellHeight(const std::string& text);

    char m_aSearch[128] = {};
    char m_aNewKey[256] = {};
    char m_aNewLanguage[32] = {};
    ERemoval m_Removal = ERemoval::NONE;
    size_t m_RemovalIndex = 0;
    std::string m_ScrollKey;
    bool m_FocusRequested = false;
    double m_NextReloadCheck = 0.0;
};

#endif // __EDITOR_EDITOR_LOCALIZATION_WINDOW_H__
