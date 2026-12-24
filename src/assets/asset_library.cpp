#include "assets/asset_library.h"

#include "models.h"
#include "scene.h"
#include "tex.h"
#include "text_mesh.h"
#include "engine/cpu_task_pool.h"
#include "engine/loading_progress.h"
#include "engine/scene_runtime.h"
#include "engine/skeletal_animation.h"
#include "engine/sprite_system.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <exception>
#include <fstream>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
#include <stdexcept>
namespace fs = std::filesystem;

namespace
{
    std::vector<fs::directory_entry> CollectResourceEntries(const fs::path& resourceDir)
    {
        std::vector<fs::directory_entry> vResult;
        std::error_code ec;
        fs::recursive_directory_iterator it(resourceDir, fs::directory_options::skip_permission_denied, ec);
        if (ec)
        {
            return vResult;
        }

        for (const auto& entry : it)
        {
            vResult.push_back(entry);
        }

        std::sort(vResult.begin(), vResult.end(),
                  [](const fs::directory_entry& lhs, const fs::directory_entry& rhs)
                  {
                      std::error_code lhsEc;
                      std::error_code rhsEc;
                      const bool lhsIsDir = lhs.is_directory(lhsEc) && !lhsEc;
                      const bool rhsIsDir = rhs.is_directory(rhsEc) && !rhsEc;

                      if (lhsIsDir != rhsIsDir)
                      {
                          return lhsIsDir;
                      }
                      return lhs.path().generic_string() < rhs.path().generic_string();
                  });

        return vResult;
    }

    std::vector<fs::path> CollectResourceFiles(const fs::path& resourceDir)
    {
        std::vector<fs::path> vResult;
        for (const auto& entry : CollectResourceEntries(resourceDir))
        {
            std::error_code ec;
            if (!entry.is_regular_file(ec) || ec)
            {
                continue;
            }

            vResult.push_back(entry.path());
        }

        return vResult;
    }

    std::vector<fs::path> CollectModelPaths(const fs::path& resourceDir)
    {
        std::vector<fs::path> vResult;
        std::error_code ec;
        fs::recursive_directory_iterator it(resourceDir, fs::directory_options::skip_permission_denied, ec);
        if (ec)
        {
            return vResult;
        }

        for (const auto& entry : it)
        {
            if (!entry.is_regular_file(ec) || ec)
            {
                ec.clear();
                continue;
            }

            if (CModelService::IsModelFile(entry.path()))
            {
                vResult.push_back(entry.path());
            }
        }

        return vResult;
    }

    std::string BuildFileFingerprint(const fs::path& path)
    {
        std::string fingerprint;
        const auto appendFileState = [&fingerprint](const fs::path& filePath)
        {
            std::error_code stateError;
            if (!fs::is_regular_file(filePath, stateError) || stateError)
            {
                fingerprint += "|missing";
                return;
            }

            stateError.clear();
            const uintmax_t size = fs::file_size(filePath, stateError);
            fingerprint += stateError ? "|size-error" : "|" + std::to_string(size);
            stateError.clear();
            const auto writeTime = fs::last_write_time(filePath, stateError);
            fingerprint += stateError
                ? "|time-error"
                : "|" + std::to_string(static_cast<long long>(writeTime.time_since_epoch().count()));
        };
        appendFileState(path);
        appendFileState(fs::path(path.string() + ".meta"));
        return fingerprint;
    }

    std::string BuildModelFingerprint(const fs::path& modelPath)
    {
        std::string fingerprint = BuildFileFingerprint(modelPath);
        std::string extension = modelPath.extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(),
                       [](unsigned char character)
                       {
                           return static_cast<char>(std::tolower(character));
                       });
        if (extension != ".obj")
        {
            return fingerprint;
        }

        std::ifstream modelFile(modelPath);
        std::string line;
        size_t scannedLines = 0;
        while (scannedLines < 4096 && std::getline(modelFile, line))
        {
            ++scannedLines;
            std::istringstream modelLine(line);
            std::string directive;
            modelLine >> directive;
            if (directive != "mtllib")
            {
                continue;
            }

            std::string materialName;
            while (modelLine >> materialName)
            {
                const fs::path materialPath = modelPath.parent_path() / materialName;
                fingerprint += "|" + BuildFileFingerprint(materialPath);

                std::ifstream materialFile(materialPath);
                std::string materialLine;
                while (std::getline(materialFile, materialLine))
                {
                    std::istringstream materialStream(materialLine);
                    std::string materialDirective;
                    materialStream >> materialDirective;
                    if (materialDirective != "map_Kd")
                    {
                        continue;
                    }

                    std::string textureName;
                    std::getline(materialStream >> std::ws, textureName);
                    if (!textureName.empty())
                    {
                        fingerprint += "|" + BuildFileFingerprint(materialPath.parent_path() / textureName);
                    }
                }
            }
        }

        return fingerprint;
    }

    std::string BuildResourceSignature(const fs::path& resourceDir)
    {
        std::vector<std::string> vEntries;
        std::error_code ec;
        fs::recursive_directory_iterator it(resourceDir, fs::directory_options::skip_permission_denied, ec);
        if (ec)
        {
            return {};
        }

        for (const auto& entry : it)
        {
            std::error_code entryEc;
            const fs::path relative = fs::relative(entry.path(), resourceDir, entryEc);
            if (entryEc)
            {
                continue;
            }

            std::string row = relative.generic_string();
            if (entry.is_regular_file(entryEc) && !entryEc)
            {
                std::error_code sizeEc;
                std::error_code timeEc;
                row += "|f|";
                const uintmax_t size = fs::file_size(entry.path(), sizeEc);
                row += sizeEc ? "0" : std::to_string(size);
                row += "|";
                const auto writeTime = fs::last_write_time(entry.path(), timeEc);
                row += timeEc ? "0" : std::to_string(static_cast<long long>(writeTime.time_since_epoch().count()));
            }
            else
            {
                row += "|d";
            }

            vEntries.push_back(std::move(row));
        }

        std::sort(vEntries.begin(), vEntries.end());

        std::string signature;
        for (const auto& entry : vEntries)
        {
            signature += entry;
            signature.push_back('\n');
        }

        return signature;
    }

    SResourceScanResult ScanResources(const fs::path& resourceDir,
                                      const std::unordered_map<std::string, std::string>& textureFingerprints)
    {
        std::error_code directoryError;
        if (!fs::is_directory(resourceDir, directoryError) || directoryError)
        {
            throw std::runtime_error("Project resources directory is unavailable");
        }

        SResourceScanResult scan;
        const std::vector<fs::directory_entry> vEntries = CollectResourceEntries(resourceDir);

        for (const fs::directory_entry& entry : vEntries)
        {
            std::error_code ec;
            if (!entry.is_regular_file(ec) || ec)
            {
                continue;
            }

            const fs::path path = entry.path();
            if (CModelService::IsModelFile(path))
            {
                scan.m_vModelPaths.push_back(path);
            }
            if (!CTextureMetadataStore::IsImageFile(path))
            {
                continue;
            }

            SScannedTexture texture;
            texture.m_Name = fs::relative(path, resourceDir, ec).generic_string();
            if (ec)
            {
                texture.m_Name = path.filename().generic_string();
                ec.clear();
            }
            const fs::path metadataPath(path.string() + ".meta");
            if (!fs::exists(metadataPath, ec))
            {
                CTextureMetadataStore::Ensure(path);
            }
            texture.m_Fingerprint = BuildFileFingerprint(path);

            const auto fingerprintIt = textureFingerprints.find(texture.m_Name);
            if (fingerprintIt != textureFingerprints.end() && fingerprintIt->second == texture.m_Fingerprint)
            {
                scan.m_vTextures.push_back(std::move(texture));
                continue;
            }

            if (!CTextureMetadataStore::Load(path, texture.m_Meta))
            {
                texture.m_Meta = {};
            }

            quark::CLoadingProgress::Get().Report(path.string());
            texture.m_ImageData = LoadImage(path.string().c_str());
            if (!IsImageValid(texture.m_ImageData))
            {
                texture.m_Error = "Failed to decode image";
            }
            else
            {
                ImageFormat(&texture.m_ImageData, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
                texture.m_HasImage = IsImageValid(texture.m_ImageData) &&
                    texture.m_ImageData.format == PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
                if (!texture.m_HasImage)
                {
                    texture.m_Error = "Failed to convert image to RGBA8";
                }
            }

            scan.m_vTextures.push_back(std::move(texture));
        }

        std::sort(scan.m_vModelPaths.begin(), scan.m_vModelPaths.end());
        scan.m_Signature = BuildResourceSignature(resourceDir);
        return scan;
    }

    void UnloadScannedImages(SResourceScanResult& scan)
    {
        for (SScannedTexture& texture : scan.m_vTextures)
        {
            if (texture.m_ImageData.data)
            {
                UnloadImage(texture.m_ImageData);
                texture.m_ImageData = {};
            }
            texture.m_HasImage = false;
        }
    }

    struct SScannedImageGuard
    {
        SResourceScanResult& m_Scan;

        ~SScannedImageGuard()
        {
            UnloadScannedImages(m_Scan);
        }
    };
} // anonymous

std::string CAssetLibrary::AssetNameForPath(const fs::path& projectPath, const fs::path& assetPath)
{
    std::error_code ec;
    const fs::path resourceDir = projectPath / "resources";
    const fs::path relative = fs::relative(assetPath, resourceDir, ec);
    if (!ec)
    {
        return relative.generic_string();
    }
    return assetPath.filename().generic_string();
}

CAssetLibrary::~CAssetLibrary()
{
    if (m_ResourceScanFuture.valid())
    {
        m_ResourceScanFuture.wait();
        try
        {
            SResourceScanResult scan = m_ResourceScanFuture.get();
            UnloadScannedImages(scan);
        }
        catch (const std::exception& exception)
        {
            TraceLog(LogLevel::Error, "ASSETS",
                     TextFormat("Resource scan failed during shutdown: %s", exception.what()));
        }
    }
}

void CAssetLibrary::SetTextMesh(CFreetypeTextMesh& textMesh)
{
    m_pTextMesh = &textMesh;
}

void CAssetLibrary::SetTaskPool(CTaskPool& taskPool)
{
    m_pTaskPool = &taskPool;
}

namespace
{
    Mesh GenerateCapsuleMesh(float radius, float totalHeight, int segments)
    {
        const int slices = std::clamp(segments, 6, 64);
        const int hemiRings = std::max(3, slices / 2);
        const float r = std::max(radius, 0.01f);
        const float halfCyl = std::max(0.0f, totalHeight * 0.5f - r);
        constexpr float PI_VAL = 3.14159265358979323846f;

        std::vector<float> vVertices;
        std::vector<float> vNormals;
        std::vector<float> vTexcoords;
        std::vector<unsigned short> vIndices;

        const int totalRings = hemiRings * 2 + 1;
        const int stride = slices + 1;

        const auto pushRing = [&](float y, float ringRadius, float ny, float nRad, float vCoord)
        {
            for (int s = 0; s <= slices; ++s)
            {
                const float u = static_cast<float>(s) / static_cast<float>(slices);
                const float phi = u * 2.0f * PI_VAL;
                const float cosP = std::cos(phi);
                const float sinP = std::sin(phi);

                vVertices.push_back(ringRadius * cosP);
                vVertices.push_back(y);
                vVertices.push_back(ringRadius * sinP);

                vNormals.push_back(nRad * cosP);
                vNormals.push_back(ny);
                vNormals.push_back(nRad * sinP);

                vTexcoords.push_back(u);
                vTexcoords.push_back(vCoord);
            }
        };

        for (int ring = 0; ring <= hemiRings; ++ring)
        {
            const float frac = static_cast<float>(ring) / static_cast<float>(hemiRings);
            const float theta = frac * (PI_VAL * 0.5f);
            const float sinT = std::sin(theta);
            const float cosT = std::cos(theta);
            pushRing(halfCyl + r * cosT, r * sinT, cosT, sinT, frac * 0.35f);
        }

        for (int ring = 0; ring <= hemiRings; ++ring)
        {
            const float frac = static_cast<float>(ring) / static_cast<float>(hemiRings);
            const float theta = (PI_VAL * 0.5f) + frac * (PI_VAL * 0.5f);
            const float sinT = std::sin(theta);
            const float cosT = std::cos(theta);
            pushRing(-halfCyl + r * cosT, r * sinT, cosT, sinT, 0.65f + frac * 0.35f);
        }

        for (int ring = 0; ring < totalRings; ++ring)
        {
            for (int s = 0; s < slices; ++s)
            {
                const unsigned short i0 = static_cast<unsigned short>(ring * stride + s);
                const unsigned short i1 = static_cast<unsigned short>(i0 + 1);
                const unsigned short i2 = static_cast<unsigned short>((ring + 1) * stride + s);
                const unsigned short i3 = static_cast<unsigned short>(i2 + 1);

                vIndices.push_back(i0);
                vIndices.push_back(i1);
                vIndices.push_back(i2);

                vIndices.push_back(i1);
                vIndices.push_back(i3);
                vIndices.push_back(i2);
            }
        }

        Mesh mesh{};
        mesh.vertexCount = static_cast<int>(vVertices.size() / 3);
        mesh.triangleCount = static_cast<int>(vIndices.size() / 3);
        mesh.vertices = new float[vVertices.size()];
        mesh.normals = new float[vNormals.size()];
        mesh.texcoords = new float[vTexcoords.size()];
        mesh.indices = new unsigned short[vIndices.size()];
        std::copy(vVertices.begin(), vVertices.end(), mesh.vertices);
        std::copy(vNormals.begin(), vNormals.end(), mesh.normals);
        std::copy(vTexcoords.begin(), vTexcoords.end(), mesh.texcoords);
        std::copy(vIndices.begin(), vIndices.end(), mesh.indices);
        UploadMesh(&mesh, false);
        return mesh;
    }
} // anonymous

void CAssetLibrary::RegisterProceduralAssets()
{
    CModelAsset cubeAsset;
    cubeAsset.m_Name = "Cube";
    cubeAsset.m_Type = OBJECT_CUBE;
    cubeAsset.m_IsProcedural = true;
    cubeAsset.pfnGenerator = [](int)
    {
        return LoadModelFromMesh(GenMeshCube(1.0f, 1.0f, 1.0f));
    };
    m_vModels.push_back(std::move(cubeAsset));

    CModelAsset sphereAsset;
    sphereAsset.m_Name = "Sphere";
    sphereAsset.m_Type = OBJECT_SPHERE;
    sphereAsset.m_IsProcedural = true;
    sphereAsset.pfnGenerator = [](int seg)
    {
        return LoadModelFromMesh(GenMeshSphere(1.0f, seg, seg));
    };
    m_vModels.push_back(std::move(sphereAsset));

    CModelAsset coneAsset;
    coneAsset.m_Name = "Cone";
    coneAsset.m_Type = OBJECT_CONE;
    coneAsset.m_IsProcedural = true;
    coneAsset.pfnGenerator = [](int seg)
    {
        return LoadModelFromMesh(GenMeshCone(1.0f, 1.0f, seg));
    };
    m_vModels.push_back(std::move(coneAsset));

    CModelAsset cylinderAsset;
    cylinderAsset.m_Name = "Cylinder";
    cylinderAsset.m_Type = OBJECT_CYLINDER;
    cylinderAsset.m_IsProcedural = true;
    cylinderAsset.pfnGenerator = [](int seg)
    {
        return LoadModelFromMesh(GenMeshCylinder(1.0f, 1.0f, seg));
    };
    m_vModels.push_back(std::move(cylinderAsset));

    CModelAsset hemisphereAsset;
    hemisphereAsset.m_Name = "HemiSphere";
    hemisphereAsset.m_Type = OBJECT_HEMISPHERE;
    hemisphereAsset.m_IsProcedural = true;
    hemisphereAsset.pfnGenerator = [](int seg)
    {
        return LoadModelFromMesh(GenMeshHemiSphere(1.0f, seg, seg));
    };
    m_vModels.push_back(std::move(hemisphereAsset));

    CModelAsset torusAsset;
    torusAsset.m_Name = "Torus";
    torusAsset.m_Type = OBJECT_TORUS;
    torusAsset.m_IsProcedural = true;
    torusAsset.pfnGenerator = [](int seg)
    {
        return LoadModelFromMesh(GenMeshTorus(1.0f, 1.0f, seg, seg));
    };
    m_vModels.push_back(std::move(torusAsset));

    CModelAsset capsuleAsset;
    capsuleAsset.m_Name = "Capsule";
    capsuleAsset.m_Type = OBJECT_CAPSULE;
    capsuleAsset.m_IsProcedural = true;
    capsuleAsset.pfnGenerator = [](int seg)
    {
        return LoadModelFromMesh(GenerateCapsuleMesh(0.5f, 2.0f, seg));
    };
    m_vModels.push_back(std::move(capsuleAsset));

    CModelAsset textAsset;
    textAsset.m_Name = "3D Text";
    textAsset.m_Type = OBJECT_CUBE;
    textAsset.m_IsProcedural = true;
    textAsset.pfnGenerator = [this](int)
    {
        if (!m_pTextMesh)
        {
            TraceLog(LogLevel::Warn, "ASSETS", "'3D Text' asset needs a CFreetypeTextMesh; generating an empty model");
            return Model{};
        }
        std::string fontPath = CFreetypeTextMesh::GetDefaultFontPath();
        return m_pTextMesh->Generate("Text", 0.3f, 0.15f, 0.2f, fontPath);
    };

    m_vModels.push_back(std::move(textAsset));
}

void CAssetLibrary::Load(const std::string& projectPath)
{
    RegisterProceduralAssets();
    LoadTexturesFromDisk(projectPath);
}

void CAssetLibrary::LoadTexturesFromDisk(const std::string& projectPath)
{
    fs::path resourceDir = fs::path(projectPath) / "resources";
    if (!fs::exists(resourceDir))
    {
        fs::create_directories(resourceDir);
    }

    UnloadTextures();
    m_vTextures.clear();
    m_TextureFingerprints.clear();
    m_vTextures.push_back({ "None", { 0 } });

    for (const auto& path : CollectResourceFiles(resourceDir))
    {
        if (!CTextureMetadataStore::IsImageFile(path))
        {
            continue;
        }

        CTextureMetadataStore::Ensure(path);
        const std::string name = fs::relative(path, resourceDir).generic_string();
        m_vTextures.push_back({ name, { 0 }, path.string(), false });
        m_TextureFingerprints[name] = BuildFileFingerprint(path);
    }
}

const Texture2D& CAssetLibrary::AcquireTexture(size_t index) const
{
    STextureOption& option = m_vTextures[index];
    if (!option.m_IsLoaded)
    {
        option.m_IsLoaded = true;
        quark::CLoadingProgress::Get().Report(option.m_SourcePath);
        option.m_Texture = LoadTexture(option.m_SourcePath.c_str());
        STextureMeta meta;
        if (option.m_Texture.id != 0 && CTextureMetadataStore::Load(option.m_SourcePath, meta))
        {
            CTextureMetadataStore::ApplyToTexture(option.m_Texture, meta);
        }
    }
    return option.m_Texture;
}

const Texture2D* CAssetLibrary::AcquireTextureByName(const std::string& textureName) const
{
    for (size_t i = 1; i < m_vTextures.size(); ++i)
    {
        if (m_vTextures[i].m_Name == textureName)
        {
            return &AcquireTexture(i);
        }
    }
    return nullptr;
}

void CAssetLibrary::UnloadTextures()
{
    std::unordered_set<unsigned int> releasedIds;
    for (auto& option : m_vTextures)
    {
        if (option.m_Texture.id == 0)
        {
            continue;
        }
        if (releasedIds.insert(option.m_Texture.id).second)
        {
            UnloadTexture(option.m_Texture);
        }
    }
    m_vTextures.clear();
}

void CAssetLibrary::RefreshTextures(const std::string& projectPath, CScene* pScene)
{
    fs::path resourceDir = fs::path(projectPath) / "resources";
    if (!fs::exists(resourceDir))
    {
        fs::create_directories(resourceDir);
    }

    std::unordered_map<std::string, Texture2D> oldByName;
    std::unordered_map<std::string, STextureOption> oldLazyByName;
    for (auto& option : m_vTextures)
    {
        if (!option.m_IsLoaded)
        {
            oldLazyByName[option.m_Name] = option;
        }
        else if (option.m_Texture.id != 0)
        {
            oldByName[option.m_Name] = option.m_Texture;
        }
    }

    std::vector<STextureOption> vNextOptions;
    std::unordered_map<std::string, std::string> nextFingerprints;
    vNextOptions.push_back({ "None", { 0 } });

    for (const auto& path : CollectResourceFiles(resourceDir))
    {
        if (!CTextureMetadataStore::IsImageFile(path))
        {
            continue;
        }

        const std::string textureName = fs::relative(path, resourceDir).generic_string();
        CTextureMetadataStore::Ensure(path);
        const std::string fingerprint = BuildFileFingerprint(path);
        auto oldIt = oldByName.find(textureName);
        if (oldIt != oldByName.end())
        {
            vNextOptions.push_back({ textureName, oldIt->second });
            oldByName.erase(oldIt);
            nextFingerprints[textureName] = fingerprint;
            continue;
        }

        vNextOptions.push_back({ textureName, { 0 }, path.string(), false });
        nextFingerprints[textureName] = fingerprint;
    }

    if (pScene)
    {
        for (const auto& [_, removedTex] : oldByName)
        {
            for (auto& entity : pScene->m_vEntities)
            {
                CMeshComponent* pMesh = entity.GetMeshComponent();
                CMaterialComponent* pMat = entity.GetMaterialComponent();
                if (pMesh && pMat && pMat->m_Texture.id == removedTex.id)
                {
                    pMat->m_Texture = { 0 };
                }
            }
        }
    }

    std::unordered_set<unsigned int> releasedIds;
    for (auto& [_, removedTex] : oldByName)
    {
        if (removedTex.id == 0)
        {
            continue;
        }
        if (releasedIds.insert(removedTex.id).second)
        {
            UnloadTexture(removedTex);
        }
    }

    m_vTextures = std::move(vNextOptions);
    m_TextureFingerprints = std::move(nextFingerprints);
    quark::CSpriteSystem::Get().Invalidate();
}

bool CAssetLibrary::RefreshModels(const std::string& projectPath, CScene& scene)
{
    return RefreshModels(projectPath, scene, CollectModelPaths(fs::path(projectPath) / "resources"));
}

bool CAssetLibrary::RefreshModels(const std::string& projectPath, CScene& scene,
                                  const std::vector<fs::path>& vModelPaths)
{
    std::unordered_map<std::string, Model> oldModels;
    const std::unordered_map<std::string, std::string> oldFingerprints = m_ModelFingerprints;

    for (auto& asset : m_vModels)
    {
        if (!asset.m_IsProcedural)
        {
            Model model = asset.TakeLoadedModel();
            if (model.meshCount > 0 && model.meshes)
            {
                oldModels[asset.m_Name] = model;
            }
            else
            {
                UnloadModel(model);
            }
        }
    }

    std::vector<CModelAsset> vNext;
    vNext.reserve(m_vModels.size());
    std::unordered_map<std::string, std::string> nextFingerprints;
    bool modelsChanged = false;

    for (auto& asset : m_vModels)
    {
        if (asset.m_IsProcedural)
        {
            vNext.push_back(std::move(asset));
        }
    }

    fs::path resourceDir = fs::path(projectPath) / "resources";
    if (!fs::exists(resourceDir))
    {
        fs::create_directories(resourceDir);
    }

    for (const auto& path : vModelPaths)
    {
        std::string name = fs::relative(path, resourceDir).generic_string();

        CModelAsset asset;
        asset.m_Name = name;
        asset.m_Type = OBJECT_CUBE;
        asset.m_IsProcedural = false;
        asset.m_FilePath = path.string();

        const std::string fingerprint = BuildModelFingerprint(path);
        nextFingerprints[name] = fingerprint;
        auto oldModel = oldModels.find(name);
        const auto oldFingerprint = oldFingerprints.find(name);
        if (oldModel != oldModels.end() && oldFingerprint != oldFingerprints.end() &&
            oldFingerprint->second == fingerprint)
        {
            asset.m_LoadedModel = oldModel->second;
            oldModels.erase(oldModel);
        }
        else
        {
            if (oldModel != oldModels.end())
            {
                UnloadModel(oldModel->second);
                oldModels.erase(oldModel);
            }
            modelsChanged = true;
            if (!CModelService::EnsureAssetLoaded(asset))
            {
                continue;
            }
        }

        if (!asset.m_LoadedModel.meshes)
        {
            if (!CModelService::EnsureAssetLoaded(asset))
            {
                continue;
            }
        }

        vNext.push_back(std::move(asset));
    }

    for (auto& [_, loadedModel] : oldModels)
    {
        UnloadModel(loadedModel);
        modelsChanged = true;
    }

    for (const auto& [name, _] : oldFingerprints)
    {
        if (nextFingerprints.find(name) == nextFingerprints.end())
        {
            modelsChanged = true;
            break;
        }
    }

    m_vModels = std::move(vNext);
    m_ModelFingerprints = std::move(nextFingerprints);

    for (auto& entity : scene.m_vEntities)
    {
        CMeshComponent* pMesh = entity.GetMeshComponent();
        if (!pMesh || pMesh->m_AssetName.empty())
        {
            continue;
        }
        pMesh->m_pAsset = nullptr;
        for (auto& asset : m_vModels)
        {
            if (asset.m_Name == pMesh->m_AssetName)
            {
                pMesh->m_pAsset = &asset;
                break;
            }
        }
    }

    if (modelsChanged)
    {
        quark::CSkeletonClips::Get().Invalidate();
    }
    return modelsChanged;
}

void CAssetLibrary::Refresh(const std::string& projectPath, CScene* pScene)
{
    ++m_ResourceScanGeneration;
    m_ForceResourceScan = false;
    m_RequestedRefreshPath.clear();
    RefreshTextures(projectPath, pScene);
    if (pScene)
    {
        RefreshModels(projectPath, *pScene);
    }
    m_LastResourceSignature = BuildResourceSignature(fs::path(projectPath) / "resources");
}

void CAssetLibrary::RequestRefresh(const std::string& projectPath)
{
    ++m_ResourceScanGeneration;
    m_RequestedRefreshPath = projectPath;
    m_ForceResourceScan = true;
}

void CAssetLibrary::StartResourceScan(const std::string& projectPath)
{
    if (!m_pTaskPool)
    {
        TraceLog(LogLevel::Error, "ASSETS", "Cannot scan resources asynchronously: CPU task pool is not configured");
        return;
    }

    const fs::path resourceDir = fs::path(projectPath) / "resources";
    const auto textureFingerprints = m_TextureFingerprints;
    m_ResourceScanPath = projectPath;
    m_ActiveScanGeneration = m_ResourceScanGeneration;
    m_ResourceScanFuture = m_pTaskPool->Submit("Scan project assets and decode changed textures",
                                               [resourceDir, textureFingerprints]()
                                               {
                                                   return ScanResources(resourceDir, textureFingerprints);
                                               });
}

bool CAssetLibrary::ApplyResourceScan(SResourceScanResult& scan, const std::string& projectPath, CScene& scene)
{
    SScannedImageGuard imageGuard{ scan };
    if (scan.m_Signature == m_LastResourceSignature)
    {
        return false;
    }

    std::unordered_map<std::string, Texture2D> oldByName;
    std::unordered_map<std::string, STextureOption> oldLazyByName;
    for (const STextureOption& option : m_vTextures)
    {
        if (!option.m_IsLoaded)
        {
            oldLazyByName[option.m_Name] = option;
        }
        else if (option.m_Texture.id != 0)
        {
            oldByName[option.m_Name] = option.m_Texture;
        }
    }

    std::vector<STextureOption> vNextTextures;
    std::unordered_map<std::string, std::string> nextFingerprints;
    std::unordered_map<unsigned int, Texture2D> textureReplacements;
    vNextTextures.push_back({ "None", { 0 } });

    for (SScannedTexture& scannedTexture : scan.m_vTextures)
    {
        const auto lazyIt = oldLazyByName.find(scannedTexture.m_Name);
        if (lazyIt != oldLazyByName.end())
        {
            if (!scannedTexture.m_Error.empty())
            {
                TraceLog(LogLevel::Error, "ASSETS",
                         TextFormat("%s: %s", scannedTexture.m_Name.c_str(), scannedTexture.m_Error.c_str()));
            }
            if (!scannedTexture.m_HasImage)
            {
                vNextTextures.push_back(lazyIt->second);
                const auto fingerprintIt = m_TextureFingerprints.find(scannedTexture.m_Name);
                if (fingerprintIt != m_TextureFingerprints.end())
                {
                    nextFingerprints[scannedTexture.m_Name] = fingerprintIt->second;
                }
                oldLazyByName.erase(lazyIt);
                continue;
            }
            oldLazyByName.erase(lazyIt);
        }
        const auto oldIt = oldByName.find(scannedTexture.m_Name);
        if (!scannedTexture.m_HasImage)
        {
            if (scannedTexture.m_Error.empty() && oldIt != oldByName.end())
            {
                vNextTextures.push_back({ scannedTexture.m_Name, oldIt->second });
                oldByName.erase(oldIt);
                const auto fingerprintIt = m_TextureFingerprints.find(scannedTexture.m_Name);
                if (fingerprintIt != m_TextureFingerprints.end())
                {
                    nextFingerprints[scannedTexture.m_Name] = fingerprintIt->second;
                }
            }
            else if (!scannedTexture.m_Error.empty())
            {
                TraceLog(LogLevel::Error, "ASSETS",
                         TextFormat("%s: %s", scannedTexture.m_Name.c_str(), scannedTexture.m_Error.c_str()));
                if (oldIt != oldByName.end())
                {
                    vNextTextures.push_back({ scannedTexture.m_Name, oldIt->second });
                    oldByName.erase(oldIt);
                    const auto fingerprintIt = m_TextureFingerprints.find(scannedTexture.m_Name);
                    if (fingerprintIt != m_TextureFingerprints.end())
                    {
                        nextFingerprints[scannedTexture.m_Name] = fingerprintIt->second;
                    }
                }
            }
            continue;
        }

        const auto fingerprintIt = m_TextureFingerprints.find(scannedTexture.m_Name);
        if (oldIt != oldByName.end() && fingerprintIt != m_TextureFingerprints.end() &&
            fingerprintIt->second == scannedTexture.m_Fingerprint)
        {
            vNextTextures.push_back({ scannedTexture.m_Name, oldIt->second });
            oldByName.erase(oldIt);
            nextFingerprints[scannedTexture.m_Name] = scannedTexture.m_Fingerprint;
            continue;
        }

        Texture2D texture = LoadTextureFromImage(scannedTexture.m_ImageData);
        if (texture.id == 0)
        {
            TraceLog(LogLevel::Error, "ASSETS",
                     TextFormat("%s: GPU texture creation failed", scannedTexture.m_Name.c_str()));
            if (oldIt != oldByName.end())
            {
                vNextTextures.push_back({ scannedTexture.m_Name, oldIt->second });
                oldByName.erase(oldIt);
                const auto fingerprintIt = m_TextureFingerprints.find(scannedTexture.m_Name);
                if (fingerprintIt != m_TextureFingerprints.end())
                {
                    nextFingerprints[scannedTexture.m_Name] = fingerprintIt->second;
                }
            }
            continue;
        }
        CTextureMetadataStore::ApplyToTexture(texture, scannedTexture.m_Meta);
        vNextTextures.push_back({ scannedTexture.m_Name, texture });
        nextFingerprints[scannedTexture.m_Name] = scannedTexture.m_Fingerprint;
        if (oldIt != oldByName.end())
        {
            textureReplacements[oldIt->second.id] = texture;
            oldByName.erase(oldIt);
        }
    }
    for (const auto& [_, removedTexture] : oldByName)
    {
        textureReplacements[removedTexture.id] = { 0 };
    }

    for (CEntity& entity : scene.m_vEntities)
    {
        CMaterialComponent* pMaterial = entity.GetMaterialComponent();
        if (pMaterial)
        {
            const auto replacement = textureReplacements.find(pMaterial->m_Texture.id);
            if (replacement != textureReplacements.end())
            {
                pMaterial->m_Texture = replacement->second;
            }
        }

        CMeshComponent* pMesh = entity.GetMeshComponent();
        if (!pMesh || !pMesh->m_Model.materials)
        {
            continue;
        }

        for (int materialIndex = 0; materialIndex < pMesh->m_Model.materialCount; ++materialIndex)
        {
            Material& material = pMesh->m_Model.materials[materialIndex];
            if (!material.maps)
            {
                continue;
            }

            Texture2D& texture = material.maps[MATERIAL_MAP_ALBEDO].texture;
            const auto replacement = textureReplacements.find(texture.id);
            if (replacement != textureReplacements.end())
            {
                texture = replacement->second;
            }
        }
    }

    std::unordered_set<unsigned int> releasedIds;
    for (const auto& [_, removedTexture] : oldByName)
    {
        if (removedTexture.id != 0 && releasedIds.insert(removedTexture.id).second)
        {
            UnloadTexture(removedTexture);
        }
    }

    m_vTextures = std::move(vNextTextures);
    if (m_TextureFingerprints != nextFingerprints)
    {
        quark::CSpriteSystem::Get().Invalidate();
    }
    m_TextureFingerprints = std::move(nextFingerprints);
    if (RefreshModels(projectPath, scene, scan.m_vModelPaths))
    {
        quark::CSceneRuntime::RestoreSceneEntityModels(scene, *this);
    }
    else
    {
        quark::CSceneRuntime::RestoreSceneEntityMaterials(scene, *this);
    }
    m_LastResourceSignature = scan.m_Signature;
    return true;
}

bool CAssetLibrary::PollResources(const std::string& projectPath, CScene& scene, double now)
{
    bool resourcesChanged = false;
    if (m_ResourceScanFuture.valid() &&
        m_ResourceScanFuture.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
    {
        SResourceScanResult scan;
        try
        {
            scan = m_ResourceScanFuture.get();
        }
        catch (const std::exception& exception)
        {
            TraceLog(LogLevel::Error, "ASSETS", TextFormat("Background resource scan failed: %s", exception.what()));
            m_ResourceScanFailed = true;
        }

        if (!m_ResourceScanFailed && m_ActiveScanGeneration == m_ResourceScanGeneration &&
            m_ResourceScanPath == projectPath)
        {
            resourcesChanged = ApplyResourceScan(scan, projectPath, scene);
        }
        else
        {
            UnloadScannedImages(scan);
        }
        m_ResourceScanFailed = false;
    }

    if (m_ResourceScanFuture.valid())
    {
        return resourcesChanged;
    }

    const bool requested = m_ForceResourceScan;
    if (!requested && now - m_LastPollTime <= POLL_INTERVAL_SECONDS)
    {
        return resourcesChanged;
    }

    m_LastPollTime = now;
    m_ForceResourceScan = false;
    const std::string scanPath = requested && !m_RequestedRefreshPath.empty() ? m_RequestedRefreshPath : projectPath;
    m_RequestedRefreshPath.clear();
    try
    {
        StartResourceScan(scanPath);
    }
    catch (const std::exception& exception)
    {
        TraceLog(LogLevel::Error, "ASSETS",
                 TextFormat("Failed to start background resource scan: %s", exception.what()));
    }
    return resourcesChanged;
}

void CAssetLibrary::Unload()
{
    ++m_ResourceScanGeneration;
    if (m_ResourceScanFuture.valid())
    {
        m_ResourceScanFuture.wait();
        try
        {
            SResourceScanResult scan = m_ResourceScanFuture.get();
            UnloadScannedImages(scan);
        }
        catch (const std::exception& exception)
        {
            TraceLog(LogLevel::Error, "ASSETS",
                     TextFormat("Background resource scan failed during unload: %s", exception.what()));
        }
    }
    m_ResourceScanPath.clear();
    m_RequestedRefreshPath.clear();
    m_ForceResourceScan = false;
    m_vModels.clear();
    m_ModelFingerprints.clear();
    UnloadTextures();
    m_TextureFingerprints.clear();
}

CModelAsset* CAssetLibrary::FindModelByName(const std::string& assetName)
{
    for (auto& asset : m_vModels)
    {
        if (asset.m_Name == assetName)
        {
            return &asset;
        }
    }
    return nullptr;
}

const CModelAsset* CAssetLibrary::FindModelByName(const std::string& assetName) const
{
    for (const auto& asset : m_vModels)
    {
        if (asset.m_Name == assetName)
        {
            return &asset;
        }
    }
    return nullptr;
}

CModelAsset* CAssetLibrary::FindModelByPath(const fs::path& fullPath, const fs::path& projectPath)
{
    return FindModelByName(AssetNameForPath(projectPath, fullPath));
}

const CModelAsset* CAssetLibrary::FindModelByPath(const fs::path& fullPath, const fs::path& projectPath) const
{
    return FindModelByName(AssetNameForPath(projectPath, fullPath));
}
