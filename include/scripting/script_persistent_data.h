#ifndef __SCRIPTING_SCRIPT_PERSISTENT_DATA_H__
#define __SCRIPTING_SCRIPT_PERSISTENT_DATA_H__

#include "nlohmann/json.hpp"

#include <string>
#include <unordered_map>

namespace quark::script
{
    class CScriptPersistentData
    {
    public:
        void Clear();
        void SetString(const std::string& key, const std::string& value);
        bool GetString(const std::string& key, std::string& outValue) const;
        void SetInt(const std::string& key, int value);
        int GetInt(const std::string& key, int defaultValue) const;
        void SetFloat(const std::string& key, float value);
        float GetFloat(const std::string& key, float defaultValue) const;
        void SetBool(const std::string& key, bool value);
        bool GetBool(const std::string& key, bool defaultValue) const;
        bool HasKey(const std::string& key) const;
        void RemoveKey(const std::string& key);
        nlohmann::json ToJson() const;
        void FromJson(const nlohmann::json& json);

    private:
        std::unordered_map<std::string, std::string> m_Strings;
        std::unordered_map<std::string, int> m_Ints;
        std::unordered_map<std::string, float> m_Floats;
        std::unordered_map<std::string, bool> m_Bools;
    };
} // quark::script

#endif // __SCRIPTING_SCRIPT_PERSISTENT_DATA_H__
