#ifndef __EDITOR_EDITOR_MULTI_EDIT_H__
#define __EDITOR_EDITOR_MULTI_EDIT_H__
#include "component.h"

#include <string>
#include <vector>

class CEditor;

struct SMultiEditSnapshot
{
    int m_PrimaryIndex = -1;
    std::vector<std::string> m_vTypeNames;
    std::vector<nlohmann::json> m_vComponents;
};

class CMultiEdit
{
public:
    static bool IsActive(const CEditor& editor);
    static SMultiEditSnapshot Capture(const CEditor& editor);
    static void Propagate(CEditor& editor, const SMultiEditSnapshot& before, Shader shader);
};

#endif // __EDITOR_EDITOR_MULTI_EDIT_H__
