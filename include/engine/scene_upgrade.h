#ifndef __ENGINE_SCENE_UPGRADE_H__
#define __ENGINE_SCENE_UPGRADE_H__

#include "nlohmann/json.hpp"

namespace quark
{
    class CSceneUpgrade
    {
    public:
        static void ConvertLightTargets(nlohmann::json& entities);
    };
} // quark

#endif // __ENGINE_SCENE_UPGRADE_H__
