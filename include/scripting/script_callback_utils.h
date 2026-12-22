#ifndef __SCRIPTING_SCRIPT_CALLBACK_UTILS_H__
#define __SCRIPTING_SCRIPT_CALLBACK_UTILS_H__

#include "QuarkEngine/SDK.h"
#include "entity.h"
#include "scripting/script_engine.h"

#include <cstddef>
#include <cstdio>
#include <string>
#include <vector>

namespace quark::script
{
    template <typename TComponent> TComponent* FindOptionalComponent(CScriptEntity* pEntity)
    {
        CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
        return pRaw ? pRaw->Get<TComponent>() : nullptr;
    }

    template <typename TComponent> TComponent* FindScriptComponent(CScriptEntity* pEntity)
    {
        CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
        if (!pRaw)
        {
            return nullptr;
        }
        TComponent* pComponent = pRaw->Get<TComponent>();
        if (!pComponent)
        {
            static const std::string s_TypeName = TComponent().GetTypeName();
            CScriptEngine::Get().WarnOnce("'" + pRaw->m_Name + "' has no " + s_TypeName +
                                          " component; the call was ignored");
        }
        return pComponent;
    }

    inline CScriptEntity* AcquireScriptEntity(CEntity& entity)
    {
        return CScriptEngine::Get().GetEntityWrappers().Acquire(entity);
    }

    inline int CopyToBuffer(const std::string& text, char* pOutBuffer, int bufferSize)
    {
        if (pOutBuffer && bufferSize > 0)
        {
            std::snprintf(pOutBuffer, static_cast<size_t>(bufferSize), "%s", text.c_str());
        }
        return static_cast<int>(text.size());
    }

    inline std::vector<std::string> ReadArguments(const char* const* apArguments, int argumentCount)
    {
        std::vector<std::string> vArguments;
        for (int i = 0; apArguments && i < argumentCount; ++i)
        {
            vArguments.emplace_back(apArguments[i] ? apArguments[i] : "");
        }
        return vArguments;
    }
} // quark::script

#endif // __SCRIPTING_SCRIPT_CALLBACK_UTILS_H__
