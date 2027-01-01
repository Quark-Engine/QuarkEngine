#ifndef __EDITOR_EDITOR_DESKTOP_H__
#define __EDITOR_EDITOR_DESKTOP_H__

#include <string>

enum class ECodeEditor
{
    AUTO,
    VISUAL_STUDIO_CODE,
    VISUAL_STUDIO,
    SYSTEM_DEFAULT
};

class CDesktopIntegration
{
public:
    static void OpenUrl(const char* pUrl);
    static void SetCodeEditor(ECodeEditor codeEditor);
    static ECodeEditor GetCodeEditor();
    static bool OpenFileInCodeEditor(const std::string& filePath, int line = 0);
    static std::string OpenFileDialog(const char* pFilterLabel, const char* pFilter);
    static std::string SelectFolderDialog(const char* pTitle);
    static std::string SaveFileDialog(const char* pFilterLabel, const char* pFilter, const char* pDefExt,
                                      const std::string& defaultName);

private:
    static ECodeEditor& CodeEditorSetting();
};

#endif // __EDITOR_EDITOR_DESKTOP_H__
