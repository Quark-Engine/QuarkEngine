#ifndef __ENGINE_COMPONENT_STATE_H__
#define __ENGINE_COMPONENT_STATE_H__

#include "nlohmann/json.hpp"

class CEntity;

namespace quark::component_state
{
    void Save(const CEntity& entity, nlohmann::json& outState);
    void Load(CEntity& entity, const nlohmann::json& state);
    bool RestoreComponents(CEntity& entity, const nlohmann::json& components);
} // quark::component_state

#endif // __ENGINE_COMPONENT_STATE_H__
