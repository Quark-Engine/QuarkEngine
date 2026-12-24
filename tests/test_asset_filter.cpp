#include "editor/editor_asset_filter.h"
#include "editor/editor_state.h"
#include "test_harness.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace
{
    fs::path MakeAssets(const std::string& name)
    {
        const fs::path root = fs::temp_directory_path() / name;
        fs::remove_all(root);
        for (const char* pFile : { "Hero.png", "Hero.png.meta", "lost.png.meta", "art/Tree.obj", "art/tree.mtl",
                                   "art/deep/tree.png", "art/deep/jump sound.wav", "scripts/Tree.hpp", "walk.anim",
                                   "level.json", "font.ttf", ".hidden/tree.png", "enemy.prefab" })
        {
            fs::create_directories((root / pFile).parent_path());
            std::ofstream(root / pFile) << "x";
        }
        return root;
    }

    std::vector<std::string> Find(const std::vector<SLocalEntry>& vEntries, EAssetFilter type, const std::string& query)
    {
        const CAssetFilter filter(type, query);
        std::vector<std::string> vNames;
        for (const SLocalEntry& entry : vEntries)
        {
            if (filter.Matches(entry))
            {
                vNames.push_back(entry.m_FileName);
            }
        }
        return vNames;
    }

    using TNames = std::vector<std::string>;
} // anonymous

TEST(AssetFilter, ScansFolders)
{
    const fs::path root = MakeAssets("quark_asset_filter_scan");
    const std::vector<SLocalEntry> vFolder = CAssetFilter::Scan(root, false);
    CHECK(Find(vFolder, EAssetFilter::ALL, "") ==
          TNames({ ".hidden", "art", "scripts", "enemy.prefab", "font.ttf", "Hero.png", "level.json", "walk.anim" }));
    const std::vector<SLocalEntry> vAll = CAssetFilter::Scan(root, true);
    CHECK(Find(vAll, EAssetFilter::ALL, "tree") == TNames({ "tree.mtl", "Tree.hpp", "Tree.obj", "tree.png" }) ||
          Find(vAll, EAssetFilter::ALL, "tree") == TNames({ "Tree.hpp", "tree.mtl", "Tree.obj", "tree.png" }));
    CHECK(Find(vAll, EAssetFilter::TEXTURE_METADATA, "") == TNames({ "Hero.png.meta" }));
    CHECK(CAssetFilter::Scan(root / "missing", true).empty());
    fs::remove_all(root);
}

TEST(AssetFilter, FiltersByType)
{
    const fs::path root = MakeAssets("quark_asset_filter_type");
    const std::vector<SLocalEntry> vAll = CAssetFilter::Scan(root, true);
    CHECK(Find(vAll, EAssetFilter::IMAGES, "") == TNames({ "Hero.png", "tree.png" }));
    CHECK(Find(vAll, EAssetFilter::MODELS, "") == TNames({ "Tree.obj" }));
    CHECK(Find(vAll, EAssetFilter::MATERIALS, "") == TNames({ "tree.mtl" }));
    CHECK(Find(vAll, EAssetFilter::PREFABS, "") == TNames({ "enemy.prefab" }));
    CHECK(Find(vAll, EAssetFilter::SCENES, "") == TNames({ "level.json" }));
    CHECK(Find(vAll, EAssetFilter::SCRIPTS, "") == TNames({ "Tree.hpp" }));
    CHECK(Find(vAll, EAssetFilter::ANIMATIONS, "") == TNames({ "walk.anim" }));
    CHECK(Find(vAll, EAssetFilter::AUDIO, "") == TNames({ "jump sound.wav" }));
    CHECK(Find(vAll, EAssetFilter::FONTS, "") == TNames({ "font.ttf" }));
    CHECK(Find(vAll, EAssetFilter::IMAGES, "hero") == TNames({ "Hero.png" }));
    CHECK(Find(vAll, EAssetFilter::IMAGES_AND_MODELS, "").size() == 3);
    fs::remove_all(root);
}

TEST(AssetFilter, UnderstandsQueries)
{
    const fs::path root = MakeAssets("quark_asset_filter_query");
    const std::vector<SLocalEntry> vAll = CAssetFilter::Scan(root, true);
    CHECK(Find(vAll, EAssetFilter::ALL, "t:material") == TNames({ "tree.mtl" }));
    CHECK(Find(vAll, EAssetFilter::ALL, "  T:Tex TREE ") == TNames({ "tree.png" }));
    CHECK(Find(vAll, EAssetFilter::ALL, "t:obj") == TNames({ "Tree.obj" }));
    CHECK(Find(vAll, EAssetFilter::ALL, "t:folder") == TNames({ "art", "deep", "scripts" }));
    CHECK(Find(vAll, EAssetFilter::ALL, "sound jump") == TNames({ "jump sound.wav" }));
    CHECK(Find(vAll, EAssetFilter::ALL, "\"jump sound\"") == TNames({ "jump sound.wav" }));
    CHECK(Find(vAll, EAssetFilter::ALL, "\"sound jump\"").empty());
    CHECK(Find(vAll, EAssetFilter::ALL, "t:meta") == TNames({ "Hero.png.meta" }));
    CHECK(Find(vAll, EAssetFilter::ALL, "t:m") == TNames({ "tree.mtl", "Tree.obj" }));
    CHECK(Find(vAll, EAssetFilter::ALL, "t:nothing").empty());
    CHECK(!CAssetFilter(EAssetFilter::ALL, "  t: ").IsActive());
    CHECK(CAssetFilter(EAssetFilter::FONTS, "").IsActive());
    fs::remove_all(root);
}

TEST(AssetFilter, OffersEveryTypeOnce)
{
    std::vector<int> vValues;
    for (const SAssetFilterOption& option : CAssetFilter::GetOptions())
    {
        vValues.push_back(static_cast<int>(option.m_Filter));
    }
    std::sort(vValues.begin(), vValues.end());
    for (int i = 0; i < static_cast<int>(vValues.size()); ++i)
    {
        CHECK(vValues[static_cast<size_t>(i)] == i);
    }
}
