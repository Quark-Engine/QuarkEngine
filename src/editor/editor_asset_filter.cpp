#include "editor/editor_asset_filter.h"

#include "assets/texture_metadata_store.h"
#include "editor/editor_state.h"
#include "models.h"

#include <algorithm>
#include <cctype>
#include <string_view>
#include <system_error>
#include <utility>

namespace fs = std::filesystem;

namespace
{
    std::string ToLower(std::string text)
    {
        std::transform(text.begin(), text.end(), text.begin(),
                       [](unsigned char character)
                       {
                           return static_cast<char>(std::tolower(character));
                       });
        return text;
    }

    bool IsSpace(char character)
    {
        return std::isspace(static_cast<unsigned char>(character)) != 0;
    }

    bool MatchesType(const SLocalEntry& entry, EAssetFilter type)
    {
        switch (type)
        {
            case EAssetFilter::IMAGES_AND_MODELS:
                return entry.m_IsImage || entry.m_IsModel;
            case EAssetFilter::MATERIALS:
                return entry.m_IsMaterial;
            case EAssetFilter::TEXTURE_METADATA:
                return entry.m_IsTextureMeta;
            case EAssetFilter::PREFABS:
                return entry.m_IsPrefab;
            case EAssetFilter::IMAGES:
                return entry.m_IsImage;
            case EAssetFilter::MODELS:
                return entry.m_IsModel;
            case EAssetFilter::SCENES:
                return entry.m_IsScene;
            case EAssetFilter::SCRIPTS:
                return entry.m_IsScript;
            case EAssetFilter::ANIMATIONS:
                return entry.m_Extension == "anim" || entry.m_Extension == "controller";
            case EAssetFilter::AUDIO:
                return entry.m_Extension == "wav" || entry.m_Extension == "ogg" || entry.m_Extension == "mp3";
            case EAssetFilter::FONTS:
                return entry.m_Extension == "ttf" || entry.m_Extension == "otf";
            default:
                return true;
        }
    }

    bool MatchesTypeName(const SLocalEntry& entry, const std::string& name)
    {
        struct STypeName
        {
            std::string_view m_Name;
            EAssetFilter m_Type;
        };
        constexpr std::array<STypeName, 13> A_TYPE_NAMES = { { { "image", EAssetFilter::IMAGES },
                                                               { "texture", EAssetFilter::IMAGES },
                                                               { "sprite", EAssetFilter::IMAGES },
                                                               { "model", EAssetFilter::MODELS },
                                                               { "mesh", EAssetFilter::MODELS },
                                                               { "material", EAssetFilter::MATERIALS },
                                                               { "prefab", EAssetFilter::PREFABS },
                                                               { "scene", EAssetFilter::SCENES },
                                                               { "script", EAssetFilter::SCRIPTS },
                                                               { "animation", EAssetFilter::ANIMATIONS },
                                                               { "audio", EAssetFilter::AUDIO },
                                                               { "sound", EAssetFilter::AUDIO },
                                                               { "font", EAssetFilter::FONTS } } };
        if (entry.m_IsDirectory)
        {
            return std::string_view("folder").starts_with(name);
        }
        return entry.m_Extension == name ||
            std::any_of(A_TYPE_NAMES.begin(), A_TYPE_NAMES.end(),
                        [&entry, &name](const STypeName& typeName)
                        {
                            return typeName.m_Name.starts_with(name) && MatchesType(entry, typeName.m_Type);
                        });
    }

    bool ReadEntry(const fs::directory_entry& source, SLocalEntry& outEntry)
    {
        std::error_code error;
        const fs::path& path = source.path();
        outEntry = {};
        outEntry.m_FullPath = path;
        outEntry.m_FileName = path.filename().string();
        outEntry.m_DisplayLabel = outEntry.m_FileName;
        outEntry.m_IsDirectory = source.is_directory(error);
        if (outEntry.m_IsDirectory)
        {
            outEntry.m_IsDirectoryEmpty = fs::is_empty(path, error);
            return true;
        }

        outEntry.m_Extension = ToLower(path.extension().string());
        if (!outEntry.m_Extension.empty())
        {
            outEntry.m_Extension.erase(outEntry.m_Extension.begin());
        }
        const std::string& extension = outEntry.m_Extension;
        if (extension == "meta")
        {
            const fs::path imagePath = path.parent_path() / path.stem();
            outEntry.m_IsTextureMeta = CTextureMetadataStore::IsImageFile(imagePath) && fs::exists(imagePath, error);
            return outEntry.m_IsTextureMeta;
        }
        outEntry.m_IsImage = CTextureMetadataStore::IsImageFile(path);
        outEntry.m_IsModel = CModelService::IsModelFile(path);
        outEntry.m_IsMaterial = extension == "mtl";
        outEntry.m_IsPrefab = extension == "prefab";
        outEntry.m_IsScript = extension == "hpp" || extension == "h" || extension == "cpp";
        outEntry.m_IsScene = extension == "json" || extension == "scene";
        if (outEntry.m_IsPrefab || outEntry.m_IsMaterial || outEntry.m_IsScript || outEntry.m_IsScene ||
            outEntry.m_IsModel)
        {
            outEntry.m_DisplayLabel = path.stem().string();
            if (extension == "hpp" || extension == "h")
            {
                outEntry.m_DisplayLabel += " (Header)";
            }
        }
        return true;
    }
} // anonymous

CAssetFilter::CAssetFilter(EAssetFilter type, const std::string& query) : m_Type(type), m_vTerms(Parse(query))
{
}

bool CAssetFilter::IsActive() const
{
    return m_Type != EAssetFilter::ALL || !m_vTerms.empty();
}

bool CAssetFilter::Matches(const SLocalEntry& entry) const
{
    if (m_Type != EAssetFilter::ALL && (entry.m_IsDirectory || !MatchesType(entry, m_Type)))
    {
        return false;
    }
    const std::string fileName = ToLower(entry.m_FileName);
    bool isMetaRequested = m_Type == EAssetFilter::TEXTURE_METADATA;
    for (const STerm& term : m_vTerms)
    {
        if (term.m_IsType ? !MatchesTypeName(entry, term.m_Text) : fileName.find(term.m_Text) == std::string::npos)
        {
            return false;
        }
        isMetaRequested = isMetaRequested || (term.m_IsType && term.m_Text == "meta");
    }
    return !entry.m_IsTextureMeta || isMetaRequested;
}

const std::array<SAssetFilterOption, static_cast<size_t>(EAssetFilter::COUNT)>& CAssetFilter::GetOptions()
{
    static constexpr std::array<SAssetFilterOption, static_cast<size_t>(EAssetFilter::COUNT)> A_OPTIONS = {
        { { EAssetFilter::ALL, "all" },
          { EAssetFilter::IMAGES, "asset_type_images" },
          { EAssetFilter::MODELS, "asset_type_models" },
          { EAssetFilter::IMAGES_AND_MODELS, "images_models" },
          { EAssetFilter::MATERIALS, "materials" },
          { EAssetFilter::PREFABS, "prefabs" },
          { EAssetFilter::SCENES, "asset_type_scenes" },
          { EAssetFilter::SCRIPTS, "scripts" },
          { EAssetFilter::ANIMATIONS, "asset_type_animations" },
          { EAssetFilter::AUDIO, "audio" },
          { EAssetFilter::FONTS, "asset_type_fonts" },
          { EAssetFilter::TEXTURE_METADATA, "texture_metadata" } }
    };
    return A_OPTIONS;
}

std::vector<SLocalEntry> CAssetFilter::Scan(const fs::path& folder, bool recursive)
{
    std::vector<std::pair<std::string, SLocalEntry>> vNamedEntries;
    std::error_code error;
    fs::recursive_directory_iterator iterator(folder, fs::directory_options::skip_permission_denied, error);
    const fs::recursive_directory_iterator end;
    while (!error && iterator != end)
    {
        SLocalEntry entry;
        const bool isHidden = iterator->path().filename().string().starts_with('.');
        if (!recursive || isHidden)
        {
            iterator.disable_recursion_pending();
        }
        if ((!recursive || !isHidden) && ReadEntry(*iterator, entry))
        {
            std::string name = ToLower(entry.m_FileName);
            vNamedEntries.emplace_back(std::move(name), std::move(entry));
        }
        iterator.increment(error);
    }
    std::sort(vNamedEntries.begin(), vNamedEntries.end(),
              [](const std::pair<std::string, SLocalEntry>& lhs, const std::pair<std::string, SLocalEntry>& rhs)
              {
                  if (lhs.second.m_IsDirectory != rhs.second.m_IsDirectory)
                  {
                      return lhs.second.m_IsDirectory;
                  }
                  return lhs.first != rhs.first ? lhs.first < rhs.first : lhs.second.m_FullPath < rhs.second.m_FullPath;
              });

    std::vector<SLocalEntry> vEntries;
    vEntries.reserve(vNamedEntries.size());
    for (std::pair<std::string, SLocalEntry>& namedEntry : vNamedEntries)
    {
        vEntries.push_back(std::move(namedEntry.second));
    }
    return vEntries;
}

std::vector<CAssetFilter::STerm> CAssetFilter::Parse(const std::string& query)
{
    std::vector<STerm> vTerms;
    const std::string text = ToLower(query);
    size_t position = 0;
    while (position < text.size())
    {
        if (IsSpace(text[position]))
        {
            ++position;
            continue;
        }
        STerm term;
        if (text.compare(position, 2, "t:") == 0)
        {
            term.m_IsType = true;
            position += 2;
        }
        bool isQuoted = false;
        while (position < text.size() && (isQuoted || !IsSpace(text[position])))
        {
            if (text[position] == '"')
            {
                isQuoted = !isQuoted;
            }
            else
            {
                term.m_Text += text[position];
            }
            ++position;
        }
        if (!term.m_Text.empty())
        {
            vTerms.push_back(std::move(term));
        }
    }
    return vTerms;
}
