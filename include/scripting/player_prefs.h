#ifndef __SCRIPTING_PLAYER_PREFS_H__
#define __SCRIPTING_PLAYER_PREFS_H__

#include <string>
#include <unordered_map>

namespace quark::script
{
    enum class EPlayerPrefType
    {
        INT,
        FLOAT,
        STRING
    };

    struct SPlayerPrefValue
    {
        EPlayerPrefType m_Type = EPlayerPrefType::INT;
        int m_Int = 0;
        float m_Float = 0.0f;
        std::string m_String;
    };

    class CPlayerPrefs
    {
    public:
        void Open(const std::string& filePath);
        const std::string& GetFilePath() const
        {
            return m_FilePath;
        }
        bool IsOpen() const
        {
            return !m_FilePath.empty();
        }

        void SetInt(const std::string& key, int value);
        void SetFloat(const std::string& key, float value);
        void SetString(const std::string& key, const std::string& value);
        int GetInt(const std::string& key, int defaultValue) const;
        float GetFloat(const std::string& key, float defaultValue) const;
        std::string GetString(const std::string& key, const std::string& defaultValue) const;
        bool HasKey(const std::string& key) const;
        void DeleteKey(const std::string& key);
        void DeleteAll();

        bool Save();
        bool IsDirty() const
        {
            return m_Dirty;
        }
        size_t GetCount() const
        {
            return m_Values.size();
        }

    private:
        void Load();
        void Set(const std::string& key, const SPlayerPrefValue& value);
        const SPlayerPrefValue* Find(const std::string& key, EPlayerPrefType type) const;

        std::string m_FilePath;
        std::unordered_map<std::string, SPlayerPrefValue> m_Values;
        bool m_Dirty = false;
    };
} // quark::script

#endif // __SCRIPTING_PLAYER_PREFS_H__
