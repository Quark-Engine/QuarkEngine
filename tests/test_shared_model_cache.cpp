#include "test_harness.h"

#include "entity.h"
#include "shared_model_cache.h"

#include "QuarkCore/QuarkCore.hpp"

#include <string>

namespace
{
    static constexpr int MATERIAL_MAP_COUNT = MATERIAL_MAP_BRDF + 1;

    Model MakeCpuModel(float size)
    {
        Model model;
        model.meshCount = 1;
        model.meshes = new Mesh[1];
        model.meshes[0].vertexCount = 3;
        model.meshes[0].triangleCount = 1;
        model.meshes[0].vertices = new float[9]{ 0.0f, 0.0f, 0.0f, size, 0.0f, 0.0f, 0.0f, size, 0.0f };
        model.materialCount = 1;
        model.materials = new Material[1];
        model.materials[0].maps = new MaterialMap[MATERIAL_MAP_COUNT];
        model.meshMaterial = new int[1]{ 0 };
        return model;
    }

    void MakeProceduralAsset(CModelAsset& asset, const std::string& name, int* pGeneratedCount)
    {
        asset.m_Name = name;
        asset.m_IsProcedural = true;
        asset.pfnGenerator = [pGeneratedCount](int segments)
        {
            ++*pGeneratedCount;
            return MakeCpuModel(static_cast<float>(segments));
        };
    }
} // anonymous

TEST(SharedModelCache, SharesMeshesButNotMaterials)
{
    int generatedCount = 0;
    CModelAsset asset;
    MakeProceduralAsset(asset, "shared_model_cache_share", &generatedCount);

    Model first;
    Model second;
    CHECK(CSharedModelCache::Acquire(asset, 3, first));
    CHECK(CSharedModelCache::Acquire(asset, 3, second));

    CHECK(generatedCount == 1);
    CHECK(first.meshes == second.meshes);
    CHECK(first.materials != second.materials);
    CHECK(first.materials[0].maps != second.materials[0].maps);
    CHECK(first.meshMaterial != second.meshMaterial);
    CHECK(first.meshMaterial[0] == 0 && second.meshMaterial[0] == 0);
}

TEST(SharedModelCache, MaterialEditsStayPerInstance)
{
    int generatedCount = 0;
    CModelAsset asset;
    MakeProceduralAsset(asset, "shared_model_cache_materials", &generatedCount);

    Model first;
    Model second;
    CHECK(CSharedModelCache::Acquire(asset, 2, first));
    CHECK(CSharedModelCache::Acquire(asset, 2, second));

    first.materials[0].maps[MATERIAL_MAP_DIFFUSE].value = 0.25f;
    first.materials[0].params[0] = 7.0f;
    CHECK(second.materials[0].maps[MATERIAL_MAP_DIFFUSE].value != 0.25f);
    CHECK(second.materials[0].params[0] == 0.0f);
}

TEST(SharedModelCache, SegmentCountIsPartOfTheKey)
{
    int generatedCount = 0;
    CModelAsset asset;
    MakeProceduralAsset(asset, "shared_model_cache_segments", &generatedCount);

    Model low;
    Model high;
    CHECK(CSharedModelCache::Acquire(asset, 4, low));
    CHECK(CSharedModelCache::Acquire(asset, 8, high));

    CHECK(generatedCount == 2);
    CHECK(low.meshes != high.meshes);
    CHECK(low.meshes[0].vertices[3] == 4.0f);
    CHECK(high.meshes[0].vertices[3] == 8.0f);
}

TEST(SharedModelCache, ReleasingOneInstanceKeepsTheOthersMeshes)
{
    int generatedCount = 0;
    CModelAsset asset;
    MakeProceduralAsset(asset, "shared_model_cache_release", &generatedCount);

    Model first;
    Model second;
    CHECK(CSharedModelCache::Acquire(asset, 5, first));
    CHECK(CSharedModelCache::Acquire(asset, 5, second));
    Mesh* pSharedMeshes = second.meshes;

    CSharedModelCache::Release(first);
    CHECK(first.meshes == nullptr);
    CHECK(first.materials == nullptr);
    CHECK(second.meshes == pSharedMeshes);
    CHECK(second.meshes[0].vertices[3] == 5.0f);

    Model third;
    CHECK(CSharedModelCache::Acquire(asset, 5, third));
    CHECK(generatedCount == 1);
    CHECK(third.meshes == pSharedMeshes);
}

TEST(SharedModelCache, EmptyGeneratorFailsWithoutCaching)
{
    int generatedCount = 0;
    CModelAsset asset;
    asset.m_Name = "shared_model_cache_empty";
    asset.m_IsProcedural = true;
    asset.pfnGenerator = [&generatedCount](int)
    {
        ++generatedCount;
        return Model{};
    };

    Model model;
    CHECK(!CSharedModelCache::Acquire(asset, 1, model));
    CHECK(!CSharedModelCache::Acquire(asset, 1, model));
    CHECK(generatedCount == 2);
}
