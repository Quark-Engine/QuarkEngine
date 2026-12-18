#include "test_harness.h"

#include "assets/texture_metadata_store.h"
#include "component.h"
#include "engine/sorted_renderer.h"
#include "engine/sorting_layers.h"
#include "engine/sprite_geometry.h"
#include "entity.h"
#include "scene.h"

#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <system_error>
#include <vector>

namespace
{
    constexpr int SPRITE_MODE_MULTIPLE = 2;
    constexpr int SLICE_BY_CELL_COUNT = 1;

    class CTemporaryDirectory
    {
    public:
        explicit CTemporaryDirectory(const std::string& name) : m_Path(std::filesystem::temp_directory_path() / name)
        {
            std::filesystem::remove_all(m_Path);
            std::filesystem::create_directories(m_Path);
        }
        ~CTemporaryDirectory()
        {
            std::error_code error;
            std::filesystem::remove_all(m_Path, error);
        }

        CTemporaryDirectory(const CTemporaryDirectory&) = delete;
        CTemporaryDirectory& operator=(const CTemporaryDirectory&) = delete;

        const std::filesystem::path& GetPath() const
        {
            return m_Path;
        }

    private:
        std::filesystem::path m_Path;
    };

    void AddSprite(CScene& scene, int layerId, int order, float depth)
    {
        CEntity entity(static_cast<int>(scene.m_vEntities.size()));
        entity.GetTransformComponent()->m_Position = { 0.0f, 0.0f, depth };
        auto pRenderer = std::make_shared<CSpriteRendererComponent>();
        pRenderer->m_Sprite = "Square";
        pRenderer->m_SortingLayerId = layerId;
        pRenderer->m_OrderInLayer = order;
        entity.GetComponents()->AddComponent(pRenderer);
        scene.m_vEntities.push_back(std::move(entity));
    }
} // anonymous

TEST(sprites, slice_by_cell_size)
{
    STextureMeta meta;
    meta.m_SpriteMode = SPRITE_MODE_MULTIPLE;
    meta.m_CellWidth = 16;
    meta.m_CellHeight = 32;
    meta.m_SliceOffsetX = 2;
    meta.m_SlicePaddingX = 1;
    CHECK(quark::sprites::CountSprites(meta, 53, 64) == 6);
    const Rectangle source = quark::sprites::SpriteSource(meta, 53, 64, 4);
    CHECK_NEAR(source.x, 19.0f, 1e-6f);
    CHECK_NEAR(source.y, 32.0f, 1e-6f);
    CHECK_NEAR(source.width, 16.0f, 1e-6f);
    CHECK_NEAR(source.height, 32.0f, 1e-6f);
    const Rectangle last = quark::sprites::SpriteSource(meta, 53, 64, 100);
    CHECK_NEAR(last.x, 36.0f, 1e-6f);
}

TEST(sprites, slice_by_cell_count)
{
    STextureMeta meta;
    meta.m_SpriteMode = SPRITE_MODE_MULTIPLE;
    meta.m_SliceType = SLICE_BY_CELL_COUNT;
    meta.m_SliceColumns = 4;
    meta.m_SliceRows = 2;
    CHECK(quark::sprites::CountSprites(meta, 128, 64) == 8);
    const Rectangle source = quark::sprites::SpriteSource(meta, 128, 64, 5);
    CHECK_NEAR(source.x, 32.0f, 1e-6f);
    CHECK_NEAR(source.y, 32.0f, 1e-6f);
    CHECK_NEAR(source.width, 32.0f, 1e-6f);
}

TEST(sprites, oversized_cell_falls_back_to_whole_texture)
{
    STextureMeta meta;
    meta.m_SpriteMode = SPRITE_MODE_MULTIPLE;
    meta.m_CellWidth = 500;
    CHECK(quark::sprites::CountSprites(meta, 64, 64) == 1);
    CHECK_NEAR(quark::sprites::SpriteSource(meta, 64, 64, 0).width, 64.0f, 1e-6f);
}

TEST(sprites, size_pivot_and_flip)
{
    Texture2D texture = {};
    texture.id = 1;
    texture.width = 200;
    texture.height = 100;
    STextureMeta meta;
    meta.m_PivotX = 0.0f;
    meta.m_PivotY = 1.0f;
    const quark::SSprite sprite = quark::sprites::MakeSprite(texture, meta, 0);
    CHECK(sprite.m_IsValid);
    CHECK_NEAR(sprite.m_Size.x, 2.0f, 1e-6f);
    CHECK_NEAR(sprite.m_Size.y, 1.0f, 1e-6f);
    const Rectangle bounds = quark::sprites::LocalBounds(sprite, false, false);
    CHECK_NEAR(bounds.x, 0.0f, 1e-6f);
    CHECK_NEAR(bounds.y, -1.0f, 1e-6f);
    const Rectangle flipped = quark::sprites::LocalBounds(sprite, true, true);
    CHECK_NEAR(flipped.x, -2.0f, 1e-6f);
    CHECK_NEAR(flipped.y, 0.0f, 1e-6f);
    std::vector<ColoredVertex3D> vVertices;
    quark::sprites::AppendQuad(sprite, false, false, WHITE, Mat4::identity(), vVertices);
    CHECK(vVertices.size() == 6);
    quark::sprites::AppendQuad(quark::SSprite{}, false, false, WHITE, Mat4::identity(), vVertices);
    CHECK(vVertices.size() == 6);
}

TEST(sprites, texture_meta_round_trip)
{
    const CTemporaryDirectory directory("quark_sprite_meta_test");
    const std::filesystem::path texturePath = directory.GetPath() / "sheet.png";
    std::ofstream(texturePath) << "image";
    STextureMeta meta;
    meta.m_TextureType = CTextureMetadataStore::TEXTURE_TYPE_SPRITE;
    meta.m_SpriteMode = SPRITE_MODE_MULTIPLE;
    meta.m_PixelsPerUnit = 16.0f;
    meta.m_PivotY = 0.25f;
    meta.m_SliceType = SLICE_BY_CELL_COUNT;
    meta.m_SliceColumns = 7;
    meta.m_SlicePaddingY = 3;
    CTextureMetadataStore::Save(texturePath, meta);
    STextureMeta loaded;
    CHECK(CTextureMetadataStore::Load(texturePath, loaded));
    CHECK(loaded.m_TextureType == CTextureMetadataStore::TEXTURE_TYPE_SPRITE);
    CHECK(loaded.m_SpriteMode == SPRITE_MODE_MULTIPLE);
    CHECK_NEAR(loaded.m_PixelsPerUnit, 16.0f, 1e-6f);
    CHECK_NEAR(loaded.m_PivotY, 0.25f, 1e-6f);
    CHECK(loaded.m_SliceType == SLICE_BY_CELL_COUNT);
    CHECK(loaded.m_SliceColumns == 7);
    CHECK(loaded.m_SlicePaddingY == 3);
}

TEST(sprites, draw_order)
{
    quark::SSortingLayerSettings layers;
    layers.FromJson({ "Background", "Default", "Front" });
    quark::CSortingLayers::Get().SetSettings(layers);
    const int background = layers.m_vLayers[0].m_Id;
    const int front = layers.m_vLayers[2].m_Id;
    CScene scene;
    AddSprite(scene, front, 0, -5.0f);
    AddSprite(scene, quark::DEFAULT_SORTING_LAYER_ID, 5, 0.0f);
    AddSprite(scene, quark::DEFAULT_SORTING_LAYER_ID, 0, 1.0f);
    AddSprite(scene, quark::DEFAULT_SORTING_LAYER_ID, 0, 0.0f);
    AddSprite(scene, background, 100, 5.0f);
    AddSprite(scene, 99, 0, 2.0f);
    Camera3D camera = {};
    camera.position = { 0.0f, 0.0f, 10.0f };
    camera.up = { 0.0f, 1.0f, 0.0f };
    camera.fovy = 10.0f;
    camera.projection = CAMERA_ORTHOGRAPHIC;
    std::vector<int> vOrder;
    for (const quark::SSortedItem& item : quark::CSortedRenderer::Collect(scene, camera, 0xFFFFFFFFu))
    {
        vOrder.push_back(item.m_EntityIndex);
    }
    quark::CSortingLayers::Get().SetSettings({});
    CHECK((vOrder == std::vector<int>{ 4, 3, 2, 5, 1, 0 }));
}

TEST(sprites, renderer_round_trip)
{
    quark::SSortingLayerSettings layers;
    const int front = layers.AddLayer("Front");
    quark::CSortingLayers::Get().SetSettings(layers);
    CSpriteRendererComponent renderer;
    renderer.m_Sprite = "hero.png";
    renderer.m_SpriteIndex = 3;
    renderer.m_Color = { 10, 20, 30, 40 };
    renderer.m_FlipX = true;
    renderer.m_SortingLayerId = front;
    renderer.m_OrderInLayer = -4;
    nlohmann::json json = nlohmann::json::object();
    renderer.Serialize(json);
    CSpriteRendererComponent loaded;
    loaded.Deserialize(json);
    CHECK(loaded.m_Sprite == "hero.png");
    CHECK(loaded.m_SpriteIndex == 3);
    CHECK(loaded.m_Color.g == 20 && loaded.m_Color.a == 40);
    CHECK(loaded.m_FlipX && !loaded.m_FlipY);
    CHECK(json["sorting_layer"] == "Front");
    CHECK(loaded.m_SortingLayerId == front);
    CHECK(loaded.m_OrderInLayer == -4);
    quark::CSortingLayers::Get().SetSettings({});
}

TEST(sprites, renamed_sorting_layer_keeps_objects)
{
    quark::SSortingLayerSettings layers;
    const int front = layers.AddLayer("Front");
    quark::CSortingLayers::Get().SetSettings(layers);
    CSpriteRendererComponent renderer;
    renderer.m_SortingLayerId = front;
    nlohmann::json json = nlohmann::json::object();
    renderer.Serialize(json);
    CHECK(layers.Rename(front, "Top"));
    CHECK(!layers.Rename(front, quark::DEFAULT_SORTING_LAYER));
    CHECK(!layers.Rename(quark::DEFAULT_SORTING_LAYER_ID, "Base"));
    quark::CSortingLayers::Get().SetSettings(layers);
    CSpriteRendererComponent loaded;
    loaded.Deserialize(json);
    CHECK(loaded.m_SortingLayerId == front);
    CHECK(*quark::CSortingLayers::Get().FindName(loaded.m_SortingLayerId) == "Top");
    quark::CSortingLayers::Get().SetSettings({});
}

TEST(sprites, sorting_layer_read_from_old_name)
{
    quark::SSortingLayerSettings layers;
    layers.FromJson({ "Back", "Default", "Front" });
    quark::CSortingLayers::Get().SetSettings(layers);
    CHECK(quark::CSortingLayers::Get().ReadLayer({ { "sorting_layer", "Front" } }) == layers.m_vLayers[2].m_Id);
    CHECK(quark::CSortingLayers::Get().ReadLayer({ { "sorting_layer", "Gone" } }) == quark::DEFAULT_SORTING_LAYER_ID);
    CHECK(quark::CSortingLayers::Get().ReadLayer({ { "sorting_layer_id", 42 } }) == 42);
    CHECK(quark::CSortingLayers::Get().FindName(42) == nullptr);
    CHECK(quark::CSortingLayers::Get().GetRank(42) == 1);
    quark::CSortingLayers::Get().SetSettings({});
}

TEST(sprites, sorting_layers_from_json)
{
    quark::SSortingLayerSettings layers;
    layers.FromJson({ "Back", "", "Back", 5, "Front" });
    CHECK((layers.m_vLayers == std::vector<quark::SSortingLayer>{ { "Default", 0 }, { "Back", 1 }, { "Front", 2 } }));
    CHECK(layers.MakeUniqueName("Back") == "Back 1");
    layers.FromJson(layers.ToJson());
    CHECK((layers.m_vLayers == std::vector<quark::SSortingLayer>{ { "Default", 0 }, { "Back", 1 }, { "Front", 2 } }));
    layers.FromJson(nlohmann::json::array({ { { "name", "Top" }, { "id", 7 } },
                                            { { "name", "Default" }, { "id", 3 } },
                                            { { "name", "Low" }, { "id", 7 } } }));
    CHECK((layers.m_vLayers == std::vector<quark::SSortingLayer>{ { "Top", 7 }, { "Default", 0 }, { "Low", 8 } }));
    layers.FromJson(nlohmann::json());
    CHECK((layers.m_vLayers == std::vector<quark::SSortingLayer>{ { "Default", 0 } }));
}
