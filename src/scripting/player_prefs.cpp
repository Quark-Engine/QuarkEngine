#include "scripting/player_prefs.h"
#include "nlohmann/json.hpp"

#include <filesystem>
#include <fstream>
#include <system_error>

namespace fs = std::filesystem;

namespace quark::script
{
    namespace
    {
        constexpr int PLAYER_PREFS_VERSION = 1;

        const char* TypeName(EPlayerPrefType type)
        {
            switch (type)
            {
                case EPlayerPrefType::INT:
                    return "int";
                case EPlayerPrefType::FLOAT:
                    return "float";
                case EPlayerPrefType::STRING:
                    return "string";
            }
            return "int";
        }

        bool ParseValue(const nlohmann::json& entry, SPlayerPrefValue& outValue)
        {
            if (!entry.is_object() || !entry.contains("type") || !entry["type"].is_string() || !entry.contains("value"))
            {
                return false;
            }
            const std::string type = entry["type"].get<std::string>();
            const nlohmann::json& value = entry["value"];
            if (type == "int" && value.is_number_integer())
            {
                outValue.m_Type = EPlayerPrefType::INT;
                outValue.m_Int = value.get<int>();
                return true;
            }
            if (type == "float" && value.is_number())
            {
                outValue.m_Type = EPlayerPrefType::FLOAT;
                outValue.m_Float = value.get<float>();
                return true;
            }
            if (type == "string" && value.is_string())
            {
                outValue.m_Type = EPlayerPrefType::STRING;
                outValue.m_String = value.get<std::string>();
                return true;
            }
            return false;
        }
    } // anonymous

    void CPlayerPrefs::Open(const std::string& filePath)
    {
        if (filePath == m_FilePath)
        {
            return;
        }
        Save();
        m_FilePath = filePath;
        Load();
    }

    void CPlayerPrefs::SetInt(const std::string& key, int value)
    {
        SPlayerPrefValue entry;
        entry.m_Type = EPlayerPrefType::INT;
        entry.m_Int = value;
        Set(key, entry);
    }

    void CPlayerPrefs::SetFloat(const std::string& key, float value)
    {
        SPlayerPrefValue entry;
        entry.m_Type = EPlayerPrefType::FLOAT;
        entry.m_Float = value;
        Set(key, entry);
    }

    void CPlayerPrefs::SetString(const std::string& key, const std::string& value)
    {
        SPlayerPrefValue entry;
        entry.m_Type = EPlayerPrefType::STRING;
        entry.m_String = value;
        Set(key, entry);
    }

    int CPlayerPrefs::GetInt(const std::string& key, int defaultValue) const
    {
        const SPlayerPrefValue* pValue = Find(key, EPlayerPrefType::INT);
        return pValue ? pValue->m_Int : defaultValue;
    }

    float CPlayerPrefs::GetFloat(const std::string& key, float defaultValue) const
    {
        const SPlayerPrefValue* pValue = Find(key, EPlayerPrefType::FLOAT);
        return pValue ? pValue->m_Float : defaultValue;
    }

    std::string CPlayerPrefs::GetString(const std::string& key, const std::string& defaultValue) const
    {
        const SPlayerPrefValue* pValue = Find(key, EPlayerPrefType::STRING);
        return pValue ? pValue->m_String : defaultValue;
    }

    bool CPlayerPrefs::HasKey(const std::string& key) const
    {
        return m_Values.find(key) != m_Values.end();
    }

    void CPlayerPrefs::DeleteKey(const std::string& key)
    {
        if (m_Values.erase(key) > 0)
        {
            m_Dirty = true;
        }
    }

    void CPlayerPrefs::DeleteAll()
    {
        if (!m_Values.empty())
        {
            m_Values.clear();
            m_Dirty = true;
        }
    }

    bool CPlayerPrefs::Save()
    {
        if (!m_Dirty)
        {
            return true;
        }
        if (m_FilePath.empty())
        {
            return false;
        }

        nlohmann::json prefs = nlohmann::json::object();
        for (const auto& [key, value] : m_Values)
        {
            nlohmann::json entry = { { "type", TypeName(value.m_Type) } };
            switch (value.m_Type)
            {
                case EPlayerPrefType::INT:
                    entry["value"] = value.m_Int;
                    break;
                case EPlayerPrefType::FLOAT:
                    entry["value"] = value.m_Float;
                    break;
                case EPlayerPrefType::STRING:
                    entry["value"] = value.m_String;
                    break;
            }
            prefs[key] = std::move(entry);
        }
        const nlohmann::json document = { { "version", PLAYER_PREFS_VERSION }, { "prefs", std::move(prefs) } };

        std::error_code error;
        const fs::path filePath(m_FilePath);
        if (filePath.has_parent_path())
        {
            fs::create_directories(filePath.parent_path(), error);
        }
        fs::path tempPath = filePath;
        tempPath += ".tmp";
        {
            std::ofstream file(tempPath, std::ios::binary | std::ios::trunc);
            if (!file)
            {
                return false;
            }
            file << document.dump(4);
            if (!file)
            {
                return false;
            }
        }
        fs::rename(tempPath, filePath, error);
        if (error)
        {
            fs::remove(tempPath, error);
            return false;
        }
        m_Dirty = false;
        return true;
    }

    void CPlayerPrefs::Load()
    {
        m_Values.clear();
        m_Dirty = false;
        std::ifstream file(fs::path(m_FilePath), std::ios::binary);
        if (!file)
        {
            return;
        }
        const nlohmann::json document = nlohmann::json::parse(file, nullptr, false);
        if (!document.is_object() || !document.contains("prefs") || !document["prefs"].is_object())
        {
            return;
        }
        for (const auto& [key, entry] : document["prefs"].items())
        {
            SPlayerPrefValue value;
            if (ParseValue(entry, value))
            {
                m_Values[key] = std::move(value);
            }
        }
    }

    void CPlayerPrefs::Set(const std::string& key, const SPlayerPrefValue& value)
    {
        m_Values[key] = value;
        m_Dirty = true;
    }

    const SPlayerPrefValue* CPlayerPrefs::Find(const std::string& key, EPlayerPrefType type) const
    {
        const auto it = m_Values.find(key);
        return it != m_Values.end() && it->second.m_Type == type ? &it->second : nullptr;
    }
} // quark::script
