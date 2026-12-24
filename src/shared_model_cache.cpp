#include "shared_model_cache.h"

#include "entity.h"
#include "engine/loading_progress.h"

#include <algorithm>
#include <string>
#include <unordered_map>

namespace
{
    struct SSharedModelEntry
    {
        Model m_Source;
        int m_RefCount = 0;
    };

    struct SSharedModelInstance
    {
        std::string m_Key;
        bool m_OwnsMeshes = false;
    };

    static constexpr int MATERIAL_MAP_COUNT = MATERIAL_MAP_BRDF + 1;

    std::string BuildModelKey(const CModelAsset& asset, int segments)
    {
        if (asset.m_IsProcedural)
        {
            return "procedural:" + asset.m_Name + ":" + std::to_string(segments);
        }
        return "file:" + asset.m_FilePath;
    }

    Model LoadSourceModel(const CModelAsset& asset, int segments)
    {
        if (asset.m_IsProcedural)
        {
            return asset.pfnGenerator ? asset.pfnGenerator(segments) : Model{};
        }
        if (asset.m_FilePath.empty())
        {
            return Model{};
        }
        quark::CLoadingProgress::Get().Report(asset.m_FilePath);
        return LoadModel(asset.m_FilePath.c_str());
    }

    bool HasModelData(const Model& model)
    {
        return model.meshCount > 0 && model.meshes != nullptr;
    }

    bool CanShareModel(const Model& model)
    {
        if (!HasModelData(model) || !model.materials || model.materialCount <= 0 || model.skeleton.boneCount > 0)
        {
            return false;
        }
        for (int i = 0; i < model.meshCount; ++i)
        {
            const Mesh& mesh = model.meshes[i];
            if (mesh.boneCount > 0 || mesh.boneIndices || mesh.animVertices)
            {
                return false;
            }
        }
        return true;
    }

    template <typename T> T* CopyArray(const T* pSource, int count)
    {
        if (!pSource || count <= 0)
        {
            return nullptr;
        }
        T* pCopy = new T[count];
        std::copy(pSource, pSource + count, pCopy);
        return pCopy;
    }

    Model CreateInstance(const Model& source)
    {
        Model instance = source;
        instance.materials = new Material[source.materialCount];
        for (int i = 0; i < source.materialCount; ++i)
        {
            instance.materials[i] = source.materials[i];
            instance.materials[i].maps = CopyArray(source.materials[i].maps, MATERIAL_MAP_COUNT);
        }
        instance.meshMaterial = CopyArray(source.meshMaterial, source.meshCount);
        return instance;
    }

    void DestroyInstanceMaterials(Model& model)
    {
        for (int i = 0; i < model.materialCount; ++i)
        {
            delete[] model.materials[i].maps;
        }
        delete[] model.materials;
        delete[] model.meshMaterial;
        model.materials = nullptr;
        model.meshMaterial = nullptr;
    }

    Mesh CopyMesh(const Mesh& source)
    {
        Mesh copy = source;
        const int vertexCount = source.vertexCount;
        copy.vertices = CopyArray(source.vertices, vertexCount * 3);
        copy.texcoords = CopyArray(source.texcoords, vertexCount * 2);
        copy.texcoords2 = CopyArray(source.texcoords2, vertexCount * 2);
        copy.normals = CopyArray(source.normals, vertexCount * 3);
        copy.tangents = CopyArray(source.tangents, vertexCount * 4);
        copy.colors = CopyArray(source.colors, vertexCount * 4);
        copy.indices = CopyArray(source.indices, source.triangleCount * 3);
        copy.bindVertices = nullptr;
        copy.bindNormals = nullptr;
        copy.bindTangents = nullptr;
        copy.vaoId = 0;
        copy.vboId = 0;
        copy.eboId = 0;
        return copy;
    }
} // anonymous

static std::unordered_map<std::string, SSharedModelEntry> s_SharedModels;
static std::unordered_map<const Material*, SSharedModelInstance> s_SharedInstances;

bool CSharedModelCache::Acquire(const CModelAsset& asset, int segments, Model& model)
{
    const std::string key = BuildModelKey(asset, segments);
    auto entryIt = s_SharedModels.find(key);
    if (entryIt == s_SharedModels.end())
    {
        Model source = LoadSourceModel(asset, segments);
        if (!CanShareModel(source))
        {
            model = source;
            return HasModelData(model);
        }
        entryIt = s_SharedModels.emplace(key, SSharedModelEntry{ source, 0 }).first;
    }

    model = CreateInstance(entryIt->second.m_Source);
    ++entryIt->second.m_RefCount;
    s_SharedInstances[model.materials] = SSharedModelInstance{ key, false };
    return true;
}

void CSharedModelCache::Release(Model& model)
{
    const auto instanceIt = model.materials ? s_SharedInstances.find(model.materials) : s_SharedInstances.end();
    if (instanceIt == s_SharedInstances.end())
    {
        if (HasModelData(model))
        {
            UnloadModel(model);
        }
        model = {};
        return;
    }

    if (instanceIt->second.m_OwnsMeshes)
    {
        for (int i = 0; i < model.meshCount; ++i)
        {
            UnloadMesh(model.meshes[i]);
        }
        delete[] model.meshes;
    }

    const std::string key = instanceIt->second.m_Key;
    s_SharedInstances.erase(instanceIt);
    DestroyInstanceMaterials(model);
    model = {};

    const auto entryIt = s_SharedModels.find(key);
    if (entryIt != s_SharedModels.end() && --entryIt->second.m_RefCount <= 0)
    {
        UnloadModel(entryIt->second.m_Source);
        s_SharedModels.erase(entryIt);
    }
}

void CSharedModelCache::MakeUnique(Model& model)
{
    const auto instanceIt = model.materials ? s_SharedInstances.find(model.materials) : s_SharedInstances.end();
    if (instanceIt == s_SharedInstances.end() || instanceIt->second.m_OwnsMeshes)
    {
        return;
    }

    Mesh* pMeshes = new Mesh[model.meshCount];
    for (int i = 0; i < model.meshCount; ++i)
    {
        pMeshes[i] = CopyMesh(model.meshes[i]);
        UploadMesh(&pMeshes[i], false);
    }
    model.meshes = pMeshes;
    instanceIt->second.m_OwnsMeshes = true;
}
