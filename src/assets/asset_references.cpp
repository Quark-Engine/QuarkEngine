#include "assets/asset_references.h"

#include "nlohmann/json.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <exception>
#include <fstream>
#include <functional>
#include <iterator>
#include <string_view>
#include <system_error>

namespace fs = std::filesystem;

namespace
{
    using FReferenceUpdate = std::function<bool(const std::string& key, std::string& value)>;

    std::string GetExtension(const fs::path& path)
    {
        std::string extension = path.extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(),
                       [](unsigned char character)
                       {
                           return static_cast<char>(std::tolower(character));
                       });
        return extension;
    }

    template <size_t COUNT> bool Contains(const std::array<std::string_view, COUNT>& aValues, std::string_view value)
    {
        return std::find(aValues.begin(), aValues.end(), value) != aValues.end();
    }

    bool IsJsonFile(const std::string& extension)
    {
        constexpr std::array<std::string_view, 6> A_EXTENSIONS = { ".json",       ".prefab",    ".anim",
                                                                   ".controller", ".quarkproj", ".gltf" };
        return Contains(A_EXTENSIONS, extension);
    }

    bool IsModelTextFile(const std::string& extension)
    {
        return extension == ".mtl" || extension == ".obj";
    }

    bool IsScriptFile(const std::string& extension)
    {
        constexpr std::array<std::string_view, 5> A_EXTENSIONS = { ".cpp", ".cc", ".h", ".hpp", ".inl" };
        return Contains(A_EXTENSIONS, extension);
    }

    bool IsIgnoredDirectory(const fs::path& path, const fs::path& projectRoot)
    {
        constexpr std::array<std::string_view, 5> A_NAMES = { "Build", "build", "Debug", "Release", "toolchain" };
        const std::string name = path.filename().string();
        return name.starts_with('.') ||
            (path.parent_path() == projectRoot && (Contains(A_NAMES, name) || name.starts_with("cmake-build")));
    }

    bool IsRegularFile(const fs::path& path)
    {
        std::error_code error;
        return fs::is_regular_file(path, error);
    }

    bool ReadText(const fs::path& path, std::string& outText)
    {
        std::ifstream file(path, std::ios::binary);
        if (!file.is_open())
        {
            return false;
        }
        outText.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
        return !file.bad();
    }

    bool WriteText(const fs::path& path, const std::string& text)
    {
        fs::path temporaryPath = path;
        temporaryPath += ".tmp";
        std::ofstream file(temporaryPath, std::ios::binary | std::ios::trunc);
        file.write(text.data(), static_cast<std::streamsize>(text.size()));
        file.close();
        std::error_code error;
        if (file.fail())
        {
            fs::remove(temporaryPath, error);
            return false;
        }
        fs::rename(temporaryPath, path, error);
        if (error)
        {
            std::error_code removeError;
            fs::remove(temporaryPath, removeError);
            return false;
        }
        return true;
    }

    size_t FindStringEnd(const std::string& text, size_t begin)
    {
        size_t position = begin;
        while (position < text.size() && text[position] != '"')
        {
            position += text[position] == '\\' ? 2 : 1;
        }
        return std::min(position, text.size());
    }

    std::string DecodeJsonString(const std::string& token)
    {
        if (token.find('\\') == std::string::npos)
        {
            return token;
        }
        const nlohmann::json json = nlohmann::json::parse('"' + token + '"', nullptr, false);
        return json.is_string() ? json.get<std::string>() : std::string();
    }

    std::string EncodeJsonString(const std::string& value)
    {
        return nlohmann::json(value).dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    }

    bool UpdateJsonStrings(std::string& text, const FReferenceUpdate& fnUpdate)
    {
        bool updated = false;
        std::string result;
        std::string key;
        size_t copied = 0;
        size_t position = 0;
        while ((position = text.find('"', position)) != std::string::npos)
        {
            const size_t begin = position + 1;
            const size_t end = FindStringEnd(text, begin);
            if (end >= text.size())
            {
                break;
            }
            position = end + 1;
            const size_t next = text.find_first_not_of(" \t\r\n", position);
            const bool isKey = next != std::string::npos && text[next] == ':';
            std::string value = DecodeJsonString(text.substr(begin, end - begin));
            if (isKey)
            {
                key = value;
                continue;
            }
            const std::string previous = value;
            if (key == "name" || !fnUpdate(key, value))
            {
                continue;
            }
            updated = true;
            if (value != previous)
            {
                result.append(text, copied, begin - 1 - copied);
                result += EncodeJsonString(value);
                copied = position;
            }
        }
        if (copied > 0)
        {
            result.append(text, copied, std::string::npos);
            text = std::move(result);
        }
        return updated;
    }

    std::string DecodeUri(const std::string& uri)
    {
        std::string result;
        for (size_t i = 0; i < uri.size(); ++i)
        {
            if (uri[i] == '%' && i + 2 < uri.size() && std::isxdigit(static_cast<unsigned char>(uri[i + 1])) &&
                std::isxdigit(static_cast<unsigned char>(uri[i + 2])))
            {
                result += static_cast<char>(std::stoi(uri.substr(i + 1, 2), nullptr, 16));
                i += 2;
            }
            else
            {
                result += uri[i];
            }
        }
        return result;
    }

    std::string EncodeUri(const std::string& path)
    {
        constexpr std::string_view DIGITS = "0123456789ABCDEF";
        constexpr std::string_view RESERVED = " \"#%<>?[\\]^`{|}";
        std::string result;
        for (const char character : path)
        {
            const unsigned char value = static_cast<unsigned char>(character);
            if (value < 32 || RESERVED.find(character) != std::string_view::npos)
            {
                result += '%';
                result += DIGITS[value >> 4];
                result += DIGITS[value & 15];
            }
            else
            {
                result += character;
            }
        }
        return result;
    }
} // anonymous

CAssetReferences::CAssetReferences(const fs::path& projectRoot, const fs::path& from, const fs::path& to)
{
    m_ProjectRoot = fs::absolute(projectRoot).lexically_normal();
    if (!m_ProjectRoot.has_filename())
    {
        m_ProjectRoot = m_ProjectRoot.parent_path();
    }
    m_ResourceRoot = m_ProjectRoot / "resources";
    m_From = fs::absolute(from).lexically_normal();
    m_To = fs::absolute(to).lexically_normal();
    m_FromKey = m_From.generic_string();
    m_ToKey = m_To.generic_string();
    m_FromName = m_From.filename().string();
}

bool CAssetReferences::UpdatePath(fs::path& path) const
{
    if (path.empty())
    {
        return false;
    }
    const std::string key = fs::absolute(path).lexically_normal().generic_string();
    if (key != m_FromKey && !key.starts_with(m_FromKey + '/'))
    {
        return false;
    }
    path = fs::path(m_ToKey + key.substr(m_FromKey.size())).make_preferred();
    return true;
}

bool CAssetReferences::UpdateReference(std::string& reference) const
{
    if (reference.find(m_FromName) == std::string::npos || reference.find('\n') != std::string::npos)
    {
        return false;
    }
    try
    {
        const fs::path path(reference);
        std::string updated;
        if (path.is_absolute())
        {
            const std::optional<std::string> mapped = MapPath(path);
            if (!mapped)
            {
                return false;
            }
            updated = *mapped;
        }
        else
        {
            const std::optional<std::string> fromProject = MapPath(m_ProjectRoot / path);
            const std::optional<std::string> mapped = fromProject ? fromProject : MapPath(m_ResourceRoot / path);
            if (!mapped)
            {
                return false;
            }
            const fs::path base = fromProject ? m_ProjectRoot : m_ResourceRoot;
            updated = fs::path(*mapped).lexically_relative(base).generic_string();
            if (updated.starts_with(".."))
            {
                updated = fs::path(*mapped).lexically_relative(m_ProjectRoot).generic_string();
            }
        }
        if (m_FromKey == m_ToKey)
        {
            return true;
        }
        if (reference.find('\\') != std::string::npos && reference.find('/') == std::string::npos)
        {
            std::replace(updated.begin(), updated.end(), '/', '\\');
        }
        reference = updated;
        return true;
    }
    catch (const std::exception&)
    {
        return false;
    }
}

bool CAssetReferences::UpdateDocument(std::string& document) const
{
    return UpdateJsonStrings(document,
                             [this](const std::string&, std::string& value)
                             {
                                 return UpdateReference(value);
                             });
}

SAssetReferenceUpdate CAssetReferences::UpdateProject() const
{
    SAssetReferenceUpdate result;
    for (const fs::path& file : CollectFiles())
    {
        std::string text;
        if (!ReadText(file, text))
        {
            result.m_vFailedFiles.push_back(file);
            continue;
        }
        const std::string previous = text;
        UpdateFileText(text, file);
        if (text != previous)
        {
            (WriteText(file, text) ? result.m_vUpdatedFiles : result.m_vFailedFiles).push_back(file);
        }
        if (IsScriptFile(GetExtension(file)))
        {
            FindScriptMentions(text, file, result.m_vScriptMentions);
        }
    }
    return result;
}

std::vector<fs::path> CAssetReferences::FindUsages(const fs::path& projectRoot, const fs::path& asset)
{
    const CAssetReferences references(projectRoot, asset, asset);
    std::vector<fs::path> vUsages;
    for (const fs::path& file : references.CollectFiles())
    {
        std::string text;
        if (file == references.m_From || !ReadText(file, text))
        {
            continue;
        }
        std::vector<SAssetMention> vMentions;
        if (IsScriptFile(GetExtension(file)))
        {
            references.FindScriptMentions(text, file, vMentions);
        }
        if (references.UpdateFileText(text, file) || !vMentions.empty())
        {
            vUsages.push_back(file);
        }
    }
    return vUsages;
}

std::vector<fs::path> CAssetReferences::CollectFiles() const
{
    std::vector<fs::path> vFiles;
    std::error_code error;
    fs::recursive_directory_iterator iterator(m_ProjectRoot, fs::directory_options::skip_permission_denied, error);
    const fs::recursive_directory_iterator end;
    while (!error && iterator != end)
    {
        const fs::path& path = iterator->path();
        std::error_code typeError;
        if (iterator->is_directory(typeError))
        {
            if (IsIgnoredDirectory(path, m_ProjectRoot))
            {
                iterator.disable_recursion_pending();
            }
        }
        else if (iterator->is_regular_file(typeError))
        {
            const std::string extension = GetExtension(path);
            if (IsJsonFile(extension) || IsModelTextFile(extension) || IsScriptFile(extension))
            {
                vFiles.push_back(path);
            }
        }
        iterator.increment(error);
    }
    std::sort(vFiles.begin(), vFiles.end());
    return vFiles;
}

std::optional<std::string> CAssetReferences::MapPath(const fs::path& path) const
{
    const std::string key = path.lexically_normal().generic_string();
    if (key != m_FromKey && !key.starts_with(m_FromKey + '/'))
    {
        return std::nullopt;
    }
    const std::string mapped = m_ToKey + key.substr(m_FromKey.size());
    return IsRegularFile(fs::path(mapped)) ? std::optional<std::string>(mapped) : std::nullopt;
}

fs::path CAssetReferences::GetPreviousPath(const fs::path& path) const
{
    const std::string key = path.lexically_normal().generic_string();
    return key == m_ToKey || key.starts_with(m_ToKey + '/') ? fs::path(m_FromKey + key.substr(m_ToKey.size())) : path;
}

bool CAssetReferences::UpdateRelativeReference(std::string& reference, const fs::path& file) const
{
    try
    {
        const fs::path path(reference);
        if (reference.empty() || path.is_absolute())
        {
            return !reference.empty() && UpdateReference(reference);
        }
        const fs::path previousFile = GetPreviousPath(file);
        const fs::path previousTarget = (previousFile.parent_path() / path).lexically_normal();
        const std::optional<std::string> mapped = MapPath(previousTarget);
        const fs::path target = mapped ? fs::path(*mapped) : previousTarget;
        if (!mapped && (previousFile == file || !IsRegularFile(target)))
        {
            return false;
        }
        const fs::path updated = target.lexically_relative(file.parent_path().lexically_normal());
        if (updated.empty())
        {
            return false;
        }
        if (updated != path.lexically_normal())
        {
            reference = updated.generic_string();
        }
        return true;
    }
    catch (const std::exception&)
    {
        return false;
    }
}

bool CAssetReferences::UpdateFileText(std::string& text, const fs::path& file) const
{
    const std::string extension = GetExtension(file);
    if (IsModelTextFile(extension))
    {
        return UpdateModelText(text, file);
    }
    if (IsScriptFile(extension))
    {
        return UpdateScriptText(text, file);
    }
    if (extension == ".gltf")
    {
        return UpdateJsonStrings(text,
                                 [this, &file](const std::string& key, std::string& value)
                                 {
                                     if (key != "uri" || value.starts_with("data:"))
                                     {
                                         return false;
                                     }
                                     const std::string previous = DecodeUri(value);
                                     std::string path = previous;
                                     if (!UpdateRelativeReference(path, file))
                                     {
                                         return false;
                                     }
                                     if (path != previous)
                                     {
                                         value = EncodeUri(path);
                                     }
                                     return true;
                                 });
    }
    return UpdateJsonStrings(text,
                             [this, &file](const std::string& key, std::string& value)
                             {
                                 return UpdateReference(value) ||
                                     (key == "texture" && UpdateRelativeReference(value, file));
                             });
}

bool CAssetReferences::UpdateModelText(std::string& text, const fs::path& file) const
{
    constexpr std::array<std::string_view, 7> A_MAP_DIRECTIVES = { "bump", "norm", "disp",  "decal",
                                                                   "refl", "Bump", "mtllib" };
    constexpr std::string_view SPACES = " \t\r";
    const bool isModel = GetExtension(file) == ".obj";
    bool updated = false;
    std::string result;
    size_t copied = 0;
    size_t lineBegin = 0;
    while (lineBegin < text.size())
    {
        const size_t lineEnd = std::min(text.find('\n', lineBegin), text.size());
        const std::string_view line(text.data() + lineBegin, lineEnd - lineBegin);
        const size_t nameBegin = line.find_first_not_of(SPACES);
        const size_t nameEnd = nameBegin == std::string_view::npos ? nameBegin : line.find_first_of(SPACES, nameBegin);
        const size_t valueBegin = nameEnd == std::string_view::npos ? nameEnd : line.find_first_not_of(SPACES, nameEnd);
        if (valueBegin != std::string_view::npos)
        {
            const std::string_view directive = line.substr(nameBegin, nameEnd - nameBegin);
            if (isModel && directive == "f")
            {
                break;
            }
            const size_t valueEnd = line.find_last_not_of(SPACES) + 1;
            if (isModel ? directive == "mtllib"
                        : directive.starts_with("map_") || Contains(A_MAP_DIRECTIVES, directive))
            {
                size_t begin = valueBegin;
                std::string value(line.substr(begin, valueEnd - begin));
                std::string previous = value;
                bool matches = UpdateRelativeReference(value, file);
                while (!matches && begin < valueEnd)
                {
                    const size_t tokenEnd = std::min(line.find_first_of(SPACES, begin), valueEnd);
                    value = std::string(line.substr(begin, tokenEnd - begin));
                    previous = value;
                    matches = UpdateRelativeReference(value, file);
                    if (!matches)
                    {
                        begin = std::min(line.find_first_not_of(SPACES, tokenEnd), valueEnd);
                    }
                }
                updated = updated || matches;
                if (matches && value != previous)
                {
                    result.append(text, copied, lineBegin + begin - copied);
                    result += value;
                    copied = lineBegin + begin + previous.size();
                }
            }
        }
        lineBegin = lineEnd + 1;
    }
    if (copied > 0)
    {
        result.append(text, copied, std::string::npos);
        text = std::move(result);
    }
    return updated;
}

bool CAssetReferences::UpdateScriptText(std::string& text, const fs::path& file) const
{
    bool updated = false;
    std::string result;
    size_t copied = 0;
    size_t position = 0;
    while ((position = text.find("#include", position)) != std::string::npos)
    {
        position += 8;
        const size_t quote = text.find_first_not_of(" \t", position);
        if (quote == std::string::npos || text[quote] != '"')
        {
            continue;
        }
        const size_t begin = quote + 1;
        const size_t end = text.find_first_of("\"\n", begin);
        if (end == std::string::npos || text[end] != '"')
        {
            continue;
        }
        const std::string previous = text.substr(begin, end - begin);
        std::string value = previous;
        if (UpdateRelativeReference(value, file) || UpdateReference(value))
        {
            updated = true;
            if (value != previous)
            {
                result.append(text, copied, begin - copied);
                result += value;
                copied = end;
            }
        }
        position = end;
    }
    if (copied > 0)
    {
        result.append(text, copied, std::string::npos);
        text = std::move(result);
    }
    return updated;
}

void CAssetReferences::FindScriptMentions(const std::string& text, const fs::path& file,
                                          std::vector<SAssetMention>& vOutMentions) const
{
    int line = 1;
    size_t lineBegin = 0;
    while (lineBegin < text.size())
    {
        const size_t lineEnd = std::min(text.find('\n', lineBegin), text.size());
        const std::string source = text.substr(lineBegin, lineEnd - lineBegin);
        const size_t first = source.find_first_not_of(" \t");
        const bool isCode = first != std::string::npos && source[first] != '#' && source.compare(first, 2, "//") != 0;
        size_t position = isCode ? source.find('"') : std::string::npos;
        while (position != std::string::npos)
        {
            const size_t end = FindStringEnd(source, position + 1);
            if (end >= source.size())
            {
                break;
            }
            std::string value = DecodeJsonString(source.substr(position + 1, end - position - 1));
            if (UpdateReference(value))
            {
                vOutMentions.push_back({ file, line });
                break;
            }
            position = source.find('"', end + 1);
        }
        lineBegin = lineEnd + 1;
        ++line;
    }
}
