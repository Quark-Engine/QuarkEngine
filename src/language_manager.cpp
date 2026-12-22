#include "language_manager.h"

#include "engine/json_fields.h"

#include <filesystem>
#include <fstream>

using Json = nlohmann::json;

namespace
{
    constexpr const char* CONFIG_FILE = "config.json";
    constexpr const char* DEFAULT_LANGUAGE = "english";

    std::string NormalizeLanguageCode(const std::string& code)
    {
        if (code == "ru_ru")
        {
            return "russian";
        }
        return code;
    }

    std::string ResolveFontPath(const std::string& fontValue)
    {
        if (fontValue.empty())
        {
            return "assets/font/Rubik-Regular.ttf";
        }
        if (fontValue.find('/') != std::string::npos || fontValue.find('\\') != std::string::npos)
        {
            return fontValue;
        }
        return "assets/font/" + fontValue;
    }

    const Json* FindNode(const Json& root, const std::string& key)
    {
        const Json* pNode = &root;
        size_t start = 0;
        while (true)
        {
            const size_t dot = key.find('.', start);
            const auto it = pNode->find(key.substr(start, dot == std::string::npos ? dot : dot - start));
            if (it == pNode->end())
            {
                return nullptr;
            }
            pNode = &*it;
            if (dot == std::string::npos)
            {
                return pNode;
            }
            start = dot + 1;
        }
    }

    Json ReadConfig()
    {
        std::ifstream file(CONFIG_FILE);
        Json config = file.is_open() ? Json::parse(file, nullptr, false) : Json::object();
        return config.is_object() ? config : Json::object();
    }

    void WriteConfig(const Json& config)
    {
        std::ofstream file(CONFIG_FILE);
        file << config.dump(4);
    }
} // anonymous

bool CLanguageManager::Load(const std::string& path)
{
    std::ifstream file(path);
    if (!file.is_open())
    {
        return false;
    }
    m_Cache.clear();
    m_Data = Json::parse(file, nullptr, false);

    std::ifstream fallbackFile("assets/lang/english.json");
    m_FallbackData = fallbackFile.is_open() ? Json::parse(fallbackFile, nullptr, false) : Json::object();
    return !m_Data.is_discarded();
}

void CLanguageManager::SetLang(const std::string& code)
{
    m_Current = NormalizeLanguageCode(code);
    Load("assets/lang/" + m_Current + ".json");

    Json config = ReadConfig();
    config["language"] = m_Current;
    WriteConfig(config);
}

const char* CLanguageManager::Word(const std::string& key) const
{
    const auto it = m_Cache.find(key);
    if (it != m_Cache.end())
    {
        return it->second.c_str();
    }
    const Json* pWord = FindNode(m_Data, key);
    if (!pWord)
    {
        pWord = FindNode(m_FallbackData, key);
    }
    std::string& word = m_Cache[key];
    word = pWord && pWord->is_string() ? pWord->get<std::string>() : key;
    return word.c_str();
}

std::string CLanguageManager::ReadMeta(const char* pKey) const
{
    std::string value;
    if (const Json* pMeta = FindNode(m_Data, "_meta"))
    {
        quark::json_fields::Read(*pMeta, pKey, value);
    }
    return value;
}

std::string CLanguageManager::EditorFontPath() const
{
    return ResolveFontPath(ReadMeta("editor_font"));
}

std::string CLanguageManager::EditorFontMergePath() const
{
    const std::string font = ReadMeta("editor_font_merge");
    return font.empty() ? "" : ResolveFontPath(font);
}

std::string LoadOrCreateConfig()
{
    if (!std::filesystem::exists(CONFIG_FILE))
    {
        WriteConfig({ { "language", DEFAULT_LANGUAGE }, { "projects", Json::array() } });
        return DEFAULT_LANGUAGE;
    }

    std::string language = DEFAULT_LANGUAGE;
    quark::json_fields::Read(ReadConfig(), "language", language);
    return NormalizeLanguageCode(language);
}
