#include "assets/asset_references.h"
#include "test_harness.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace
{
    fs::path MakeProject(const std::string& name, const std::vector<std::pair<std::string, std::string>>& vFiles)
    {
        const fs::path root = fs::temp_directory_path() / name;
        fs::remove_all(root);
        for (const auto& [file, content] : vFiles)
        {
            fs::create_directories((root / file).parent_path());
            std::ofstream(root / file, std::ios::binary) << content;
        }
        return root;
    }

    std::string Read(const fs::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        return { std::istreambuf_iterator<char>{ file }, std::istreambuf_iterator<char>{} };
    }

    SAssetReferenceUpdate Move(const fs::path& root, const std::string& from, const std::string& to)
    {
        fs::create_directories((root / to).parent_path());
        fs::rename(root / from, root / to);
        return CAssetReferences(root, root / from, root / to).UpdateProject();
    }
} // anonymous

TEST(AssetReferences, UpdatesEveryFormOfThePath)
{
    const fs::path root = MakeProject("quark_references_forms", { { "resources/sprites/coin.png", "x" } });
    const std::string absolute = (root / "resources/sprites/coin.png").string();
    fs::rename(root / "resources/sprites/coin.png", root / "resources/sprites/gold.png");
    const CAssetReferences references(root, root / "resources/sprites/coin.png", root / "resources/sprites/gold.png");

    std::string value = "sprites/coin.png";
    CHECK(references.UpdateReference(value) && value == "sprites/gold.png");
    value = "resources/sprites/coin.png";
    CHECK(references.UpdateReference(value) && value == "resources/sprites/gold.png");
    value = absolute;
    CHECK(references.UpdateReference(value) && fs::path(value) == root / "resources/sprites/gold.png");
    value = "coin.png";
    CHECK(!references.UpdateReference(value) && value == "coin.png");
    value = "sprites/coin.png2";
    CHECK(!references.UpdateReference(value));

    fs::path path = root / "resources" / "sprites" / "coin.png";
    CHECK(references.UpdatePath(path) && path == root / "resources" / "sprites" / "gold.png");
    fs::remove_all(root);
}

TEST(AssetReferences, UpdatesScenesWithoutReformatting)
{
    const std::string scene = "{\"entities\": [ {\"name\": \"sprites/coin.png\",\r\n  \"data\": {\"sprite\": "
                              "\"sprites/coin.png\", \"speed\": 0.10000000149011612, \"text\": \"a \\\"b\\\" \\n\", "
                              "\"tilesets\": [\"sprites/tiles.png\", \"sprites/coin.png\"]}} ]}";
    std::string expected = scene;
    expected.replace(expected.find("\"sprite\": \"sprites/coin") + 11, 16, "sprites/items/coin.png");
    expected.replace(expected.rfind("sprites/coin.png"), 16, "sprites/items/coin.png");
    const fs::path root = MakeProject("quark_references_scene",
                                      { { "scene.json", scene },
                                        { "Build/Game/scene.json", scene },
                                        { "resources/hero.prefab", "{\"sprite\":\"sprites/coin.png\"}" },
                                        { "resources/other.prefab", "{\"sprite\":\"sprites/tiles.png\"}" },
                                        { "resources/sprites/coin.png", "x" },
                                        { "resources/sprites/tiles.png", "x" } });
    const SAssetReferenceUpdate update = Move(root, "resources/sprites/coin.png", "resources/sprites/items/coin.png");
    CHECK(update.m_vUpdatedFiles.size() == 2);
    CHECK(update.m_vFailedFiles.empty());
    CHECK(Read(root / "scene.json") == expected);
    CHECK(Read(root / "Build/Game/scene.json") == scene);
    CHECK(Read(root / "resources/hero.prefab") == "{\"sprite\":\"sprites/items/coin.png\"}");
    CHECK(!fs::exists(root / "scene.json.tmp"));
    fs::remove_all(root);
}

TEST(AssetReferences, UpdatesFolders)
{
    const fs::path root =
        MakeProject("quark_references_folder",
                    { { "resources/art/a.anim", "{\"sprite\":\"art/hero.png\"}" },
                      { "resources/art/hero.png", "x" },
                      { "resources/artist/hero.png", "x" },
                      { "scene.json",
                        "{\"a\":\"art/hero.png\",\"b\":\"artist/hero.png\",\"c\":\"resources/art/a.anim\","
                        "\"d\":\"art\",\"e\":\"art/missing.png\"}" } });
    Move(root, "resources/art", "resources/data/pictures");
    CHECK(Read(root / "scene.json") ==
          "{\"a\":\"data/pictures/hero.png\",\"b\":\"artist/hero.png\",\"c\":\"resources/data/pictures/a.anim\","
          "\"d\":\"art\",\"e\":\"art/missing.png\"}");
    CHECK(Read(root / "resources/data/pictures/a.anim") == "{\"sprite\":\"data/pictures/hero.png\"}");
    fs::remove_all(root);
}

TEST(AssetReferences, UpdatesModelsAndMaterials)
{
    const fs::path root = MakeProject(
        "quark_references_models",
        { { "resources/car/car.obj", "# car\r\nmtllib car.mtl\r\nv 0 0 0\r\nf 1 1 1\r\n" },
          { "resources/car/car.mtl", "newmtl a\nmap_Kd paint.png\nmap_Bump -bm 0.5 bump map.png\nKd 1 1 1\n" },
          { "resources/car/paint.png", "x" },
          { "resources/car/scene.gltf",
            "{\"images\":[{\"uri\":\"my%20tex.png\"}],\"buffers\":[{\"uri\":\"data:a;base64,AA\"}]}" },
          { "resources/car/my tex.png", "x" } });

    Move(root, "resources/car/paint.png", "resources/textures/red paint.png");
    CHECK(Read(root / "resources/car/car.mtl") ==
          "newmtl a\nmap_Kd ../textures/red paint.png\nmap_Bump -bm 0.5 bump map.png\nKd 1 1 1\n");

    Move(root, "resources/car/car.mtl", "resources/materials/body.mtl");
    CHECK(Read(root / "resources/car/car.obj") == "# car\r\nmtllib ../materials/body.mtl\r\nv 0 0 0\r\nf 1 1 1\r\n");

    Move(root, "resources/car/my tex.png", "resources/car/new tex.png");
    CHECK(Read(root / "resources/car/scene.gltf").find("\"new%20tex.png\"") != std::string::npos);

    Move(root, "resources/car", "resources/vehicles/fast/car");
    CHECK(Read(root / "resources/vehicles/fast/car/car.obj").find("mtllib ../../../materials/body.mtl\r\n") !=
          std::string::npos);
    CHECK(Read(root / "resources/vehicles/fast/car/scene.gltf").find("\"new%20tex.png\"") != std::string::npos);
    fs::remove_all(root);
}

TEST(AssetReferences, UpdatesIncludesAndReportsStrings)
{
    const fs::path root =
        MakeProject("quark_references_scripts",
                    { { "resources/Coin.hpp", "#include \"Base.hpp\"\n#include <string>\n" },
                      { "resources/Base.hpp", "\n" },
                      { "resources/Coin.cpp", "#include \"Coin.hpp\"\n// \"Coin.hpp\"\nauto p = \"level.json\";\n" },
                      { "resources/level.json", "{}" } });
    Move(root, "resources/Coin.hpp", "resources/items/Coin.hpp");
    CHECK(Read(root / "resources/Coin.cpp").starts_with("#include \"items/Coin.hpp\"\n// \"Coin.hpp\""));
    CHECK(Read(root / "resources/items/Coin.hpp").starts_with("#include \"../Base.hpp\"\n#include <string>"));

    const SAssetReferenceUpdate update = Move(root, "resources/level.json", "resources/first.json");
    CHECK(update.m_vScriptMentions.size() == 1);
    CHECK(update.m_vScriptMentions[0].m_Line == 3);
    CHECK(Read(root / "resources/Coin.cpp").find("\"level.json\"") != std::string::npos);
    fs::remove_all(root);
}

TEST(AssetReferences, FindsUsages)
{
    const fs::path root = MakeProject("quark_references_usages",
                                      { { "scene.json", "{\"sprite\":\"coin.png\"}" },
                                        { "resources/a.prefab", "{\"sprite\":\"resources/coin.png\"}" },
                                        { "resources/b.prefab", "{\"sprite\":\"hero.png\"}" },
                                        { "resources/c.mtl", "map_Kd coin.png\n" },
                                        { "resources/S.cpp", "auto a = \"coin.png\";\n" },
                                        { "resources/coin.png", "x" },
                                        { "resources/hero.png", "x" } });
    const std::vector<fs::path> vUsages = CAssetReferences::FindUsages(root, root / "resources/coin.png");
    CHECK(vUsages.size() == 4);
    CHECK(Read(root / "scene.json") == "{\"sprite\":\"coin.png\"}");
    CHECK(CAssetReferences::FindUsages(root, root / "resources/hero.png").size() == 1);
    fs::remove_all(root);
}
