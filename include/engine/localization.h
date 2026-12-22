#ifndef __ENGINE_LOCALIZATION_H__
#define __ENGINE_LOCALIZATION_H__

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

namespace quark
{
    struct SLocalizationEntry
    {
        std::string m_Key;
        std::vector<std::string> m_vValues;
    };

    class CLocalization
    {
    public:
        static CLocalization& Get();

        void Load(const std::string& projectRoot);
        void Unload();
        bool ReloadIfChanged();
        bool Save();

        void Parse(const std::string& csv);
        std::string ToCsv() const;

        const std::vector<std::string>& GetLanguages() const
        {
            return m_vLanguages;
        }
        const std::vector<SLocalizationEntry>& GetEntries() const
        {
            return m_vEntries;
        }
        std::uint64_t GetRevision() const
        {
            return m_Revision;
        }
        const std::string& GetLanguage() const;
        bool SetLanguage(const std::string& language);
        void SelectSystemLanguage();

        const std::string* Find(const std::string& key) const;
        bool HasKey(const std::string& key) const
        {
            return m_KeyIndices.contains(key);
        }

        bool AddLanguage(const std::string& language);
        void RemoveLanguage(size_t index);
        bool AddKey(const std::string& key);
        bool RenameKey(size_t index, const std::string& key);
        void RemoveKey(size_t index);
        void SetValue(size_t index, size_t language, const std::string& value);

        static std::string Format(const std::string& text, const std::vector<std::string>& vArguments);
        static std::string GetSystemLanguage();
        static const char* GetLanguageName(const std::string& language);

    private:
        int FindLanguage(const std::string& language) const;
        void RebuildIndices();
        void RememberWriteTime();

        std::vector<std::string> m_vLanguages;
        std::vector<SLocalizationEntry> m_vEntries;
        std::unordered_map<std::string, size_t> m_KeyIndices;
        std::filesystem::path m_Path;
        std::filesystem::file_time_type m_WriteTime = {};
        std::uint64_t m_Revision = 1;
        size_t m_Language = 0;
        char m_Delimiter = ',';
    };
} // quark

#endif // __ENGINE_LOCALIZATION_H__
