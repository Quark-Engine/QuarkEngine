#ifndef __EDITOR_EDITOR_ASSET_FILTER_H__
#define __EDITOR_EDITOR_ASSET_FILTER_H__

#include <array>
#include <filesystem>
#include <string>
#include <vector>

struct SLocalEntry;

enum class EAssetFilter
{
    ALL = 0,
    IMAGES_AND_MODELS = 1,
    MATERIALS = 2,
    TEXTURE_METADATA = 3,
    PREFABS = 4,
    IMAGES = 5,
    MODELS = 6,
    SCENES = 7,
    SCRIPTS = 8,
    ANIMATIONS = 9,
    AUDIO = 10,
    FONTS = 11,
    COUNT = 12
};

struct SAssetFilterOption
{
    EAssetFilter m_Filter = EAssetFilter::ALL;
    const char* m_pWord = "";
};

class CAssetFilter
{
public:
    CAssetFilter(EAssetFilter type, const std::string& query);

    bool IsActive() const;
    bool Matches(const SLocalEntry& entry) const;

    static const std::array<SAssetFilterOption, static_cast<size_t>(EAssetFilter::COUNT)>& GetOptions();
    static std::vector<SLocalEntry> Scan(const std::filesystem::path& folder, bool recursive);

private:
    struct STerm
    {
        bool m_IsType = false;
        std::string m_Text;
    };

    static std::vector<STerm> Parse(const std::string& query);

    EAssetFilter m_Type = EAssetFilter::ALL;
    std::vector<STerm> m_vTerms;
};

#endif // __EDITOR_EDITOR_ASSET_FILTER_H__
