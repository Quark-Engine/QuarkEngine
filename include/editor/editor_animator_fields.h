#ifndef __EDITOR_EDITOR_ANIMATOR_FIELDS_H__
#define __EDITOR_EDITOR_ANIMATOR_FIELDS_H__

#include "engine/animator.h"

#include <filesystem>
#include <string>
#include <vector>

class CEditor;

class CAnimatorFields
{
public:
    static bool BeginGrid(const char* pId);
    static void GridLabel(const char* pLabel);
    static bool InputString(const char* pId, std::string& value, const char* pHint = nullptr);
    static bool ParameterCombo(const char* pId, const quark::SAnimatorController& controller, std::string& name,
                               bool floatsOnly);
    static bool IsDraggedClip(const CEditor& editor, std::filesystem::path& outPath);

    bool DrawMotion(CEditor& editor, quark::SAnimatorController& controller, std::string& motion);

private:
    std::vector<std::string> m_vClipPaths;
};

#endif // __EDITOR_EDITOR_ANIMATOR_FIELDS_H__
