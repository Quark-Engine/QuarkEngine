#include "engine/localization.h"

#include "QuarkCore/QuarkCore.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>

#ifdef _WIN32
#include <windows.h>
#endif

namespace quark
{
    namespace
    {
        constexpr const char* TABLE_FILE = "localization.csv";
        constexpr const char* KEY_HEADER = "key";
        constexpr const char* UTF8_BOM = "\xEF\xBB\xBF";

        struct SLanguageName
        {
            const char* m_pCode;
            const char* m_pName;
        };

        constexpr std::array<SLanguageName, 36> A_LANGUAGE_NAMES = { {
            { "en", "English" },
            { "ru", "Русский" },
            { "uk", "Українська" },
            { "be", "Беларуская" },
            { "bg", "Български" },
            { "sr", "Српски" },
            { "kk", "Қазақша" },
            { "de", "Deutsch" },
            { "fr", "Français" },
            { "es", "Español" },
            { "it", "Italiano" },
            { "pt", "Português" },
            { "pt-br", "Português (Brasil)" },
            { "pl", "Polski" },
            { "cs", "Čeština" },
            { "sk", "Slovenčina" },
            { "ro", "Română" },
            { "hu", "Magyar" },
            { "hr", "Hrvatski" },
            { "sl", "Slovenščina" },
            { "lt", "Lietuvių" },
            { "lv", "Latviešu" },
            { "et", "Eesti" },
            { "nl", "Nederlands" },
            { "sv", "Svenska" },
            { "da", "Dansk" },
            { "nb", "Norsk" },
            { "fi", "Suomi" },
            { "tr", "Türkçe" },
            { "az", "Azərbaycan" },
            { "el", "Ελληνικά" },
            { "vi", "Tiếng Việt" },
            { "ja", "日本語" },
            { "ko", "한국어" },
            { "zh", "简体中文" },
            { "zh-tw", "繁體中文" },
        } };

        std::string NormalizeLanguage(const std::string& language)
        {
            std::string result;
            for (const char character : language)
            {
                if (character == '.' || character == '@')
                {
                    break;
                }
                if (!std::isspace(static_cast<unsigned char>(character)))
                {
                    result.push_back(character == '_'
                                         ? '-'
                                         : static_cast<char>(std::tolower(static_cast<unsigned char>(character))));
                }
            }
            return result;
        }

        std::string PrimaryLanguage(const std::string& language)
        {
            return language.substr(0, language.find('-'));
        }

        char DetectDelimiter(const std::string& csv)
        {
            const std::string header = csv.substr(0, csv.find('\n'));
            for (const char delimiter : { ',', ';', '\t' })
            {
                if (header.find(delimiter) != std::string::npos)
                {
                    return delimiter;
                }
            }
            return ',';
        }

        std::vector<std::vector<std::string>> ReadRows(const std::string& csv, char delimiter)
        {
            std::vector<std::vector<std::string>> vRows(1, std::vector<std::string>(1));
            bool quoted = false;
            for (size_t i = csv.starts_with(UTF8_BOM) ? 3 : 0; i < csv.size(); ++i)
            {
                const char character = csv[i];
                std::string& field = vRows.back().back();
                if (quoted)
                {
                    if (character != '"')
                    {
                        if (character != '\r')
                        {
                            field.push_back(character);
                        }
                    }
                    else if (i + 1 < csv.size() && csv[i + 1] == '"')
                    {
                        field.push_back('"');
                        ++i;
                    }
                    else
                    {
                        quoted = false;
                    }
                }
                else if (character == '"' && field.empty())
                {
                    quoted = true;
                }
                else if (character == delimiter)
                {
                    vRows.back().emplace_back();
                }
                else if (character == '\n')
                {
                    vRows.emplace_back(1);
                }
                else if (character != '\r')
                {
                    field.push_back(character);
                }
            }
            return vRows;
        }

        void AppendField(std::string& csv, const std::string& field, char delimiter)
        {
            const bool padded = !field.empty() && (field.front() == ' ' || field.back() == ' ');
            if (!padded && field.find_first_of("\"\r\n") == std::string::npos &&
                field.find(delimiter) == std::string::npos)
            {
                csv += field;
                return;
            }
            csv.push_back('"');
            for (const char character : field)
            {
                csv.append(character == '"' ? 2 : 1, character);
            }
            csv.push_back('"');
        }
    } // anonymous

    CLocalization& CLocalization::Get()
    {
        static CLocalization s_Instance;
        return s_Instance;
    }

    void CLocalization::Load(const std::string& projectRoot)
    {
        Unload();
        m_Path = std::filesystem::path(projectRoot) / "resources" / TABLE_FILE;
        ReloadIfChanged();
    }

    void CLocalization::Unload()
    {
        m_vLanguages.clear();
        m_vEntries.clear();
        m_KeyIndices.clear();
        m_Path.clear();
        m_WriteTime = {};
        m_Language = 0;
        m_Delimiter = ',';
    }

    bool CLocalization::ReloadIfChanged()
    {
        std::error_code error;
        if (m_Path.empty() || !std::filesystem::is_regular_file(m_Path, error))
        {
            return false;
        }
        const std::filesystem::file_time_type writeTime = std::filesystem::last_write_time(m_Path, error);
        if (error || writeTime == m_WriteTime)
        {
            return false;
        }
        std::ifstream file(m_Path, std::ios::binary);
        if (!file)
        {
            return false;
        }
        Parse({ std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() });
        m_WriteTime = writeTime;
        return true;
    }

    bool CLocalization::Save()
    {
        if (m_Path.empty())
        {
            return false;
        }
        std::error_code error;
        std::filesystem::create_directories(m_Path.parent_path(), error);
        std::filesystem::path temporaryPath = m_Path;
        temporaryPath += ".tmp";
        {
            std::ofstream file(temporaryPath, std::ios::binary | std::ios::trunc);
            file << UTF8_BOM << ToCsv();
            if (!file.flush())
            {
                file.close();
                std::filesystem::remove(temporaryPath, error);
                TraceLog(LogLevel::Error, "UI", "Failed to write the localization table");
                return false;
            }
        }
        std::filesystem::rename(temporaryPath, m_Path, error);
        if (error)
        {
            TraceLog(LogLevel::Error, "UI",
                     TextFormat("Failed to save the localization table: %s", error.message().c_str()));
            std::filesystem::remove(temporaryPath, error);
            return false;
        }
        RememberWriteTime();
        return true;
    }

    void CLocalization::Parse(const std::string& csv)
    {
        const std::string language = GetLanguage();
        m_vLanguages.clear();
        m_vEntries.clear();
        m_Delimiter = DetectDelimiter(csv);
        std::vector<std::vector<std::string>> vRows = ReadRows(csv, m_Delimiter);
        std::vector<size_t> vColumns;
        for (size_t column = 1; column < vRows.front().size(); ++column)
        {
            const std::string code = NormalizeLanguage(vRows.front()[column]);
            if (!code.empty() && FindLanguage(code) < 0)
            {
                m_vLanguages.push_back(code);
                vColumns.push_back(column);
            }
        }
        for (size_t row = 1; row < vRows.size(); ++row)
        {
            if (vRows[row].front().empty())
            {
                continue;
            }
            SLocalizationEntry entry;
            entry.m_Key = std::move(vRows[row].front());
            for (const size_t column : vColumns)
            {
                entry.m_vValues.push_back(column < vRows[row].size() ? std::move(vRows[row][column]) : std::string());
            }
            m_vEntries.push_back(std::move(entry));
        }
        RebuildIndices();
        m_Language = static_cast<size_t>(std::max(0, FindLanguage(language)));
        ++m_Revision;
    }

    std::string CLocalization::ToCsv() const
    {
        std::string csv = KEY_HEADER;
        for (const std::string& language : m_vLanguages)
        {
            csv.push_back(m_Delimiter);
            AppendField(csv, language, m_Delimiter);
        }
        csv.push_back('\n');
        for (const SLocalizationEntry& entry : m_vEntries)
        {
            AppendField(csv, entry.m_Key, m_Delimiter);
            for (const std::string& value : entry.m_vValues)
            {
                csv.push_back(m_Delimiter);
                AppendField(csv, value, m_Delimiter);
            }
            csv.push_back('\n');
        }
        return csv;
    }

    const std::string& CLocalization::GetLanguage() const
    {
        static const std::string s_Empty;
        return m_Language < m_vLanguages.size() ? m_vLanguages[m_Language] : s_Empty;
    }

    bool CLocalization::SetLanguage(const std::string& language)
    {
        const std::string code = NormalizeLanguage(language);
        int index = FindLanguage(code);
        if (index < 0)
        {
            index = FindLanguage(PrimaryLanguage(code));
        }
        for (size_t i = 0; index < 0 && i < m_vLanguages.size(); ++i)
        {
            if (PrimaryLanguage(m_vLanguages[i]) == PrimaryLanguage(code))
            {
                index = static_cast<int>(i);
            }
        }
        if (index < 0)
        {
            return false;
        }
        m_Language = static_cast<size_t>(index);
        ++m_Revision;
        return true;
    }

    void CLocalization::SelectSystemLanguage()
    {
        if (!SetLanguage(GetSystemLanguage()))
        {
            m_Language = 0;
            ++m_Revision;
        }
    }

    const std::string* CLocalization::Find(const std::string& key) const
    {
        const auto it = m_KeyIndices.find(key);
        if (it == m_KeyIndices.end())
        {
            return nullptr;
        }
        const std::vector<std::string>& vValues = m_vEntries[it->second].m_vValues;
        for (const size_t language : { m_Language, size_t{ 0 } })
        {
            if (language < vValues.size() && !vValues[language].empty())
            {
                return &vValues[language];
            }
        }
        return nullptr;
    }

    bool CLocalization::AddLanguage(const std::string& language)
    {
        const std::string code = NormalizeLanguage(language);
        if (code.empty() || FindLanguage(code) >= 0)
        {
            return false;
        }
        m_vLanguages.push_back(code);
        for (SLocalizationEntry& entry : m_vEntries)
        {
            entry.m_vValues.emplace_back();
        }
        return true;
    }

    void CLocalization::RemoveLanguage(size_t index)
    {
        if (index >= m_vLanguages.size())
        {
            return;
        }
        const std::string language = GetLanguage();
        m_vLanguages.erase(m_vLanguages.begin() + static_cast<std::ptrdiff_t>(index));
        for (SLocalizationEntry& entry : m_vEntries)
        {
            entry.m_vValues.erase(entry.m_vValues.begin() + static_cast<std::ptrdiff_t>(index));
        }
        m_Language = static_cast<size_t>(std::max(0, FindLanguage(language)));
    }

    bool CLocalization::AddKey(const std::string& key)
    {
        if (key.empty() || HasKey(key))
        {
            return false;
        }
        m_KeyIndices.emplace(key, m_vEntries.size());
        m_vEntries.push_back({ key, std::vector<std::string>(m_vLanguages.size()) });
        return true;
    }

    bool CLocalization::RenameKey(size_t index, const std::string& key)
    {
        if (index >= m_vEntries.size() || key.empty() || HasKey(key))
        {
            return false;
        }
        m_vEntries[index].m_Key = key;
        RebuildIndices();
        return true;
    }

    void CLocalization::RemoveKey(size_t index)
    {
        if (index < m_vEntries.size())
        {
            m_vEntries.erase(m_vEntries.begin() + static_cast<std::ptrdiff_t>(index));
            RebuildIndices();
        }
    }

    void CLocalization::SetValue(size_t index, size_t language, const std::string& value)
    {
        if (index < m_vEntries.size() && language < m_vEntries[index].m_vValues.size())
        {
            m_vEntries[index].m_vValues[language] = value;
        }
    }

    std::string CLocalization::Format(const std::string& text, const std::vector<std::string>& vArguments)
    {
        std::string result;
        for (size_t i = 0; i < text.size(); ++i)
        {
            size_t end = i + 1;
            size_t argument = 0;
            while (text[i] == '{' && end < text.size() && end - i <= 3 &&
                   std::isdigit(static_cast<unsigned char>(text[end])))
            {
                argument = argument * 10 + static_cast<size_t>(text[end] - '0');
                ++end;
            }
            if (end > i + 1 && end < text.size() && text[end] == '}' && argument < vArguments.size())
            {
                result += vArguments[argument];
                i = end;
            }
            else
            {
                result.push_back(text[i]);
            }
        }
        return result;
    }

    std::string CLocalization::GetSystemLanguage()
    {
        std::string locale;
#ifdef _WIN32
        wchar_t aLocaleName[LOCALE_NAME_MAX_LENGTH] = {};
        if (GetUserDefaultLocaleName(aLocaleName, LOCALE_NAME_MAX_LENGTH) > 0)
        {
            for (const wchar_t* pChar = aLocaleName; *pChar && *pChar < 128; ++pChar)
            {
                locale.push_back(static_cast<char>(*pChar));
            }
        }
#else
        if (const char* pLocale = std::getenv("LANG"))
        {
            locale = pLocale;
        }
#endif
        const std::string language = NormalizeLanguage(locale);
        return PrimaryLanguage(language).size() >= 2 ? language : std::string("en");
    }

    const char* CLocalization::GetLanguageName(const std::string& language)
    {
        const auto it = std::find_if(A_LANGUAGE_NAMES.begin(), A_LANGUAGE_NAMES.end(),
                                     [&language](const SLanguageName& name)
                                     {
                                         return language == name.m_pCode;
                                     });
        return it != A_LANGUAGE_NAMES.end() ? it->m_pName : "";
    }

    int CLocalization::FindLanguage(const std::string& language) const
    {
        const auto it = std::find(m_vLanguages.begin(), m_vLanguages.end(), language);
        return it != m_vLanguages.end() ? static_cast<int>(it - m_vLanguages.begin()) : -1;
    }

    void CLocalization::RebuildIndices()
    {
        m_KeyIndices.clear();
        for (size_t i = 0; i < m_vEntries.size(); ++i)
        {
            m_KeyIndices.emplace(m_vEntries[i].m_Key, i);
        }
    }

    void CLocalization::RememberWriteTime()
    {
        std::error_code error;
        m_WriteTime = std::filesystem::last_write_time(m_Path, error);
    }
} // quark
