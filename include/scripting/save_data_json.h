#ifndef __SCRIPTING_SAVE_DATA_JSON_H__
#define __SCRIPTING_SAVE_DATA_JSON_H__

#include "QuarkEngine/SDK.h"
#include "nlohmann/json.hpp"

namespace quark::script::save_data
{
    nlohmann::json ToJson(const CSaveData& data);
    CSaveData FromJson(const nlohmann::json& json);
} // quark::script::save_data

#endif // __SCRIPTING_SAVE_DATA_JSON_H__
