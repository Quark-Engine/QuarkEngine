#ifndef __SCRIPTING_SCRIPT_ENTITY_WRAPPERS_H__
#define __SCRIPTING_SCRIPT_ENTITY_WRAPPERS_H__

#include "QuarkEngine/SDK.h"
#include "scene.h"

#include <memory>
#include <unordered_map>
#include <vector>

namespace quark::script
{
    class CScriptEntityWrappers
    {
    public:
        CScriptEntityWrappers() = default;

        CScriptEntityWrappers(const CScriptEntityWrappers&) = delete;
        CScriptEntityWrappers& operator=(const CScriptEntityWrappers&) = delete;

        CScriptEntity* Acquire(CEntity& entity);
        void Retire(std::unique_ptr<CScriptEntity>& pWrapper);
        void Reset();
        void Remap(const std::unordered_map<int, int>& oldIdToNewId);
        void Refresh(CScene& scene);

    private:
        static void Bind(CScriptEntity& wrapper, CEntity& entity);

        std::unordered_map<int, std::unique_ptr<CScriptEntity>> m_Wrappers;
        std::vector<std::unique_ptr<CScriptEntity>> m_vRetired;
    };
} // quark::script

#endif // __SCRIPTING_SCRIPT_ENTITY_WRAPPERS_H__
