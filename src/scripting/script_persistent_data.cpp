#include "scripting/script_persistent_data.h"

#include "engine/json_fields.h"
#include "nlohmann/json.hpp"

#include <string>

namespace quark::script
{
    void CScriptPersistentData::Clear()
    {
        m_Strings.clear();
        m_Ints.clear();
        m_Floats.clear();
        m_Bools.clear();
    }

    void CScriptPersistentData::SetString(const std::string& key, const std::string& value)
    {
        m_Strings[key] = value;
    }

    bool CScriptPersistentData::GetString(const std::string& key, std::string& outValue) const
    {
        auto it = m_Strings.find(key);
        if (it == m_Strings.end())
        {
            return false;
        }
        outValue = it->second;
        return true;
    }

    void CScriptPersistentData::SetInt(const std::string& key, int value)
    {
        m_Ints[key] = value;
    }

    int CScriptPersistentData::GetInt(const std::string& key, int defaultValue) const
    {
        auto it = m_Ints.find(key);
        return it != m_Ints.end() ? it->second : defaultValue;
    }

    void CScriptPersistentData::SetFloat(const std::string& key, float value)
    {
        m_Floats[key] = value;
    }

    float CScriptPersistentData::GetFloat(const std::string& key, float defaultValue) const
    {
        auto it = m_Floats.find(key);
        return it != m_Floats.end() ? it->second : defaultValue;
    }

    void CScriptPersistentData::SetBool(const std::string& key, bool value)
    {
        m_Bools[key] = value;
    }

    bool CScriptPersistentData::GetBool(const std::string& key, bool defaultValue) const
    {
        auto it = m_Bools.find(key);
        return it != m_Bools.end() ? it->second : defaultValue;
    }

    bool CScriptPersistentData::HasKey(const std::string& key) const
    {
        return m_Strings.count(key) > 0 || m_Ints.count(key) > 0 || m_Floats.count(key) > 0 || m_Bools.count(key) > 0;
    }

    void CScriptPersistentData::RemoveKey(const std::string& key)
    {
        m_Strings.erase(key);
        m_Ints.erase(key);
        m_Floats.erase(key);
        m_Bools.erase(key);
    }

    nlohmann::json CScriptPersistentData::ToJson() const
    {
        return { { "strings", m_Strings }, { "ints", m_Ints }, { "floats", m_Floats }, { "bools", m_Bools } };
    }

    void CScriptPersistentData::FromJson(const nlohmann::json& json)
    {
        Clear();
        const auto fnReadGroup = [&json](const char* pGroup, auto& outValues)
        {
            const auto group = json.find(pGroup);
            if (group == json.end() || !group->is_object())
            {
                return;
            }
            for (const auto& [key, value] : group->items())
            {
                quark::json_fields::Read(*group, key.c_str(), outValues[key]);
            }
        };
        fnReadGroup("strings", m_Strings);
        fnReadGroup("ints", m_Ints);
        fnReadGroup("floats", m_Floats);
        fnReadGroup("bools", m_Bools);
    }
} // quark::script
