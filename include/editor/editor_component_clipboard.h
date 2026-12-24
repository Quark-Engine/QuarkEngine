#ifndef __EDITOR_EDITOR_COMPONENT_CLIPBOARD_H__
#define __EDITOR_EDITOR_COMPONENT_CLIPBOARD_H__

#include "component.h"
#include "nlohmann/json.hpp"
#include "scene.h"

#include <string>
#include <vector>

class CComponentClipboard
{
public:
    bool IsEmpty() const;
    const std::string& GetTypeName() const;
    const std::string& GetScriptName() const;
    void Copy(const IComponent& component, const CScene& scene);
    bool CanApplyTo(const IComponent& target) const;
    bool ApplyTo(IComponent& target, const CScene& scene) const;

private:
    struct SReference
    {
        int m_EntityIndex = -1;
        std::string m_EntityName;
    };

    static int ResolveReference(const SReference& reference, const CScene& scene);

    std::string m_TypeName;
    std::string m_ScriptName;
    bool m_Enabled = true;
    nlohmann::json m_Data;
    std::vector<SReference> m_vReferences;
};

#endif // __EDITOR_EDITOR_COMPONENT_CLIPBOARD_H__
