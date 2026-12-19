#include "editor/editor_scene_drop.h"

#include "editor/editor.h"
#include "application_plugin_bridge.h"
#include "assets/texture_metadata_store.h"
#include "editor/editor_entity.h"
#include "editor/editor_scene_picker.h"
#include "editor/editor_scene_view2d.h"
#include "editor/editor_utils.h"
#include "editor/editor_viewers.h"
#include "engine/scene_document.h"
#include "engine/transform.h"
#include "models.h"
#include "scripting/script_component.h"
#include "scripting/script_engine.h"
#include "tex.h"
#include "ImGuizmo.h"
#include "imgui.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>

namespace fs = std::filesystem;

namespace
{
    fs::path ResolvePrefabDropPath(const CEditor& editor, const std::string& assetName)
    {
        std::error_code ec;
        const fs::path directPath(assetName);
        if (fs::is_regular_file(directPath, ec) && !ec)
        {
            return directPath;
        }

        if (!editor.m_CurrentAssetPath.empty())
        {
            const fs::path currentDirCandidate = editor.m_CurrentAssetPath / directPath;
            if (fs::is_regular_file(currentDirCandidate, ec) && !ec)
            {
                return currentDirCandidate;
            }
        }

        if (!editor.m_ProjectPath.empty())
        {
            const fs::path resourcesCandidate = fs::path(editor.m_ProjectPath) / "resources" / directPath;
            if (fs::is_regular_file(resourcesCandidate, ec) && !ec)
            {
                return resourcesCandidate;
            }
        }

        return directPath;
    }

    bool CanParsePrefabFile(const fs::path& prefabPath)
    {
        std::ifstream file(prefabPath);
        if (!file.is_open())
        {
            return false;
        }
        std::stringstream buffer;
        buffer << file.rdbuf();
        return quark::CSceneDocument::ParsePrefab(buffer.str()).m_IsValid;
    }

    bool IsInsideDirectory(const fs::path& path, const fs::path& directory)
    {
        std::error_code ec;
        const fs::path relative = fs::relative(fs::absolute(path, ec), fs::absolute(directory, ec), ec);
        return !ec && !relative.empty() && *relative.begin() != "..";
    }

    bool HaveSameContents(const fs::path& lhs, const fs::path& rhs)
    {
        std::error_code ec;
        if (fs::file_size(lhs, ec) != fs::file_size(rhs, ec) || ec)
        {
            return false;
        }
        std::ifstream lhsFile(lhs, std::ios::binary);
        std::ifstream rhsFile(rhs, std::ios::binary);
        return std::equal(std::istreambuf_iterator<char>(lhsFile), std::istreambuf_iterator<char>(),
                          std::istreambuf_iterator<char>(rhsFile));
    }

    fs::path ImportTextureIntoProject(const CEditor& editor, const fs::path& texturePath)
    {
        const fs::path resourceDir = fs::path(editor.m_ProjectPath) / "resources";
        if (editor.m_ProjectPath.empty() || IsInsideDirectory(texturePath, resourceDir))
        {
            return texturePath;
        }

        std::error_code ec;
        const std::string stem = texturePath.stem().string();
        const std::string ext = texturePath.extension().string();
        fs::path destination = resourceDir / texturePath.filename();
        for (int suffix = 1; fs::exists(destination, ec); ++suffix)
        {
            if (HaveSameContents(texturePath, destination))
            {
                return destination;
            }
            destination = resourceDir / (stem + "_" + std::to_string(suffix) + ext);
        }

        fs::create_directories(resourceDir, ec);
        if (!fs::copy_file(texturePath, destination, fs::copy_options::none, ec) || ec)
        {
            return {};
        }
        const fs::path metaSource = texturePath.string() + ".meta";
        if (fs::exists(metaSource, ec))
        {
            fs::copy_file(metaSource, destination.string() + ".meta", fs::copy_options::overwrite_existing, ec);
        }
        return destination;
    }

    std::string LowerExtension(const fs::path& path)
    {
        std::string ext = path.extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(),
                       [](unsigned char c)
                       {
                           return static_cast<char>(std::tolower(c));
                       });
        return ext;
    }

    CEntity* RaycastSceneEntity(CEditor& editor, const Camera3D& camera, const ImVec2& mouse)
    {
        const CViewportState& viewport = editor.m_Ui.m_Viewport;
        if (viewport.m_WindowSize.x <= 1.0f || viewport.m_WindowSize.y <= 1.0f)
        {
            return nullptr;
        }
        const Ray ray = CScenePicker::ScreenToWorldRay(viewport, { mouse.x, mouse.y }, camera);

        CEntity* pHitEntity = nullptr;
        float bestDistance = FLT_MAX;

        for (CEntity& entity : editor.m_Scene.m_vEntities)
        {
            float entityDistance = FLT_MAX;
            if (!CScenePicker::RaycastEntity(editor.m_Scene, entity, ray, entityDistance))
            {
                continue;
            }
            if (entityDistance < bestDistance)
            {
                bestDistance = entityDistance;
                pHitEntity = &entity;
            }
        }
        return pHitEntity;
    }

    void CreateSpriteFromTexture(CEditor& editor, const Camera3D& camera, const fs::path& texturePath)
    {
        STextureMeta meta;
        CTextureMetadataStore::Load(texturePath, meta);
        if (!editor.m_Scene2DMode && meta.m_TextureType != CTextureMetadataStore::TEXTURE_TYPE_SPRITE)
        {
            return;
        }
        editor.SaveState();
        CEntity entity = CEntityFactory::Sprite(
            editor.m_Scene, CAssetLibrary::AssetNameForPath(fs::path(editor.m_ProjectPath), texturePath));
        entity.GetTransformComponent()->m_Position = CSceneView2D::GetDropPosition(editor, camera);
        editor.m_Scene.m_vEntities.push_back(std::move(entity));
        const int entityIndex = static_cast<int>(editor.m_Scene.m_vEntities.size()) - 1;
        editor.m_Scene.SelectEntity(entityIndex, false);
        editor.m_SceneDirty = true;
        editor.RequestSceneRedraw();
        DispatchPluginEvent(PLUGIN_EVENT_ENTITY_CREATED, entityIndex);
    }
} // anonymous

bool CSceneAssetDrop::IsTextureExtension(const fs::path& path)
{
    const std::string ext = LowerExtension(path);
    return ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".bmp" || ext == ".tga";
}

bool CSceneAssetDrop::IsMaterialExtension(const fs::path& path)
{
    return LowerExtension(path) == ".mtl";
}

bool CSceneAssetDrop::IsScriptExtension(const fs::path& path)
{
    const std::string ext = LowerExtension(path);
    return ext == ".hpp" || ext == ".h" || ext == ".cpp";
}

bool CSceneAssetDrop::IsModelPath(const CEditor& editor, const std::string& assetName, const fs::path& path)
{
    if (CModelService::IsModelFile(path))
    {
        return true;
    }
    return editor.m_Assets.FindModelByName(assetName) != nullptr;
}

bool CSceneAssetDrop::ApplyTextureToEntity(CEditor& editor, CEntity& entity, const fs::path& texturePath,
                                           bool asNormalMap)
{
    return ApplyTextureToEntitySlot(editor, entity, texturePath,
                                    asNormalMap ? ETextureDropSlot::NORMAL : ETextureDropSlot::ALBEDO);
}

bool CSceneAssetDrop::ApplyTextureToEntitySlot(CEditor& editor, CEntity& entity, const fs::path& texturePath,
                                               ETextureDropSlot slot)
{
    CMaterialComponent* pMat = entity.GetMaterialComponent();
    if (!pMat)
    {
        return false;
    }

    const fs::path projectTexturePath = ImportTextureIntoProject(editor, texturePath);
    if (projectTexturePath.empty())
    {
        editor.SetStatusMessage(
            TextFormat("Could not import %s into the project", texturePath.filename().string().c_str()));
        return false;
    }
    const bool imported = projectTexturePath != texturePath;
    const std::string fileName = projectTexturePath.filename().string();
    const std::string assetName = CAssetLibrary::AssetNameForPath(fs::path(editor.m_ProjectPath), projectTexturePath);

    auto findTexture = [&]()
    {
        for (size_t i = 1; i < editor.m_Assets.TextureCount(); ++i)
        {
            if (editor.m_Assets.TextureByIndex(i).m_Name == assetName)
            {
                return static_cast<int>(i);
            }
        }
        return -1;
    };

    int matchedIndex = findTexture();
    if (matchedIndex < 0 && !editor.m_ProjectPath.empty())
    {
        editor.m_Assets.Refresh(editor.m_ProjectPath, editor.m_Scene);
        editor.m_Ui.m_AssetBrowser.m_AssetListCacheDirty = true;
        matchedIndex = findTexture();
    }
    if (imported)
    {
        TraceLog(LogLevel::Info, "EDITOR",
                 TextFormat("Imported %s into the project as %s", texturePath.string().c_str(), assetName.c_str()));
    }

    Texture2D tex = { 0 };
    std::string resolvedName = fileName;
    if (matchedIndex >= 0)
    {
        resolvedName = editor.m_Assets.TextureByIndex(matchedIndex).m_Name;
        tex = editor.m_Assets.AcquireTexture(static_cast<size_t>(matchedIndex));
    }
    else
    {
        std::error_code ec;
        if (!fs::is_regular_file(projectTexturePath, ec) || ec)
        {
            return false;
        }
        const Texture2D* pLoaded = editor.m_Textures.Load(projectTexturePath.string());
        if (!pLoaded || !pLoaded->valid)
        {
            return false;
        }
        tex = *pLoaded;
        resolvedName = assetName.empty() ? fileName : assetName;
    }

    editor.SaveState();
    auto bindModelMap = [&](int mapIndex)
    {
        if (CMeshComponent* pMesh = entity.GetMeshComponent())
        {
            for (int m = 0; m < pMesh->m_Model.materialCount; ++m)
            {
                if (pMesh->m_Model.materials && pMesh->m_Model.materials[m].maps)
                {
                    pMesh->m_Model.materials[m].maps[mapIndex].texture = tex;
                }
            }
        }
    };

    if (slot == ETextureDropSlot::NORMAL)
    {
        pMat->m_NormalTextureName = resolvedName;
        bindModelMap(MATERIAL_MAP_NORMAL);
    }
    else if (slot == ETextureDropSlot::ROUGHNESS)
    {
        pMat->m_RoughnessTextureName = resolvedName;
        bindModelMap(MATERIAL_MAP_ROUGHNESS);
    }
    else if (slot == ETextureDropSlot::METALLIC)
    {
        pMat->m_MetallicTextureName = resolvedName;
        bindModelMap(MATERIAL_MAP_METALNESS);
    }
    else
    {
        pMat->m_AlbedoTextureName = resolvedName;
        pMat->m_TextureName.clear();
        pMat->m_Texture = tex;
        pMat->m_TextureSource = TEXTURE_EXTERNAL;
        CEntityTextureService::MarkEntityUVDirty(&entity);
    }

    editor.m_SceneDirty = true;
    editor.RequestSceneRedraw();
    return true;
}

bool CSceneAssetDrop::ApplyMaterialToEntity(CEditor& editor, CEntity& entity, const fs::path& materialPath, int slot)
{
    CMaterialComponent* pMat = entity.GetMaterialComponent();
    if (!pMat)
    {
        return false;
    }

    std::error_code ec;
    fs::path resolvedPath = materialPath;
    if (!fs::is_regular_file(resolvedPath, ec) || ec)
    {
        return false;
    }

    editor.SaveState();
    if (slot >= 0)
    {
        LoadMaterialToEntity(&entity, resolvedPath.string(), slot);
        if (CMeshComponent* pMesh = entity.GetMeshComponent(); pMesh && pMesh->m_Model.materialCount > slot)
        {
            if (static_cast<int>(pMat->m_vMaterialSlotSources.size()) <= slot)
            {
                pMat->m_vMaterialSlotSources.resize(pMesh->m_Model.materialCount);
            }
            pMat->m_vMaterialSlotSources[slot] = resolvedPath.generic_string();
        }
    }
    else
    {
        LoadMaterialToEntity(&entity, resolvedPath.string());
    }
    CEntityTextureService::MarkEntityUVDirty(&entity);
    editor.m_SceneDirty = true;
    editor.RequestSceneRedraw();
    return true;
}

bool CSceneAssetDrop::ApplyScriptToEntity(CEditor& editor, CEntity& entity, const fs::path& scriptPath)
{
    std::error_code ec;
    fs::path headerPath = scriptPath;
    if (LowerExtension(headerPath) == ".cpp")
    {
        fs::path hppCandidate = headerPath;
        hppCandidate.replace_extension(".hpp");
        if (fs::is_regular_file(hppCandidate, ec) && !ec)
        {
            headerPath = hppCandidate;
        }
        else
        {
            fs::path hCandidate = headerPath;
            hCandidate.replace_extension(".h");
            if (fs::is_regular_file(hCandidate, ec) && !ec)
            {
                headerPath = hCandidate;
            }
        }
    }

    if (!fs::is_regular_file(headerPath, ec) || ec)
    {
        return false;
    }

    quark::script::SParsedScriptInfo parsed;
    if (!quark::script::CScriptHeaderParser::ParseHeader(headerPath.string(), parsed) || parsed.m_ClassName.empty())
    {
        return false;
    }

    editor.SaveState();
    CScriptComponent* pScript = entity.GetScriptComponent();
    if (!pScript)
    {
        auto pNewScript = std::make_shared<CScriptComponent>();
        entity.GetComponents()->AddComponent(pNewScript);
        pScript = pNewScript.get();
    }

    pScript->m_ScriptName = parsed.m_ClassName;
    pScript->m_ScriptPath = headerPath.string();
    pScript->SyncWithHeaderFields(parsed.m_vFields);

    quark::script::CScriptEngine::Get().RefreshAvailableScripts(editor.m_ProjectPath);
    editor.m_SceneDirty = true;
    editor.RequestSceneRedraw();
    return true;
}

bool CSceneAssetDrop::ApplyModelToEntity(CEditor& editor, CEntity& entity, const std::string& assetName,
                                         const fs::path& assetPath)
{
    CMeshComponent* pMesh = entity.GetMeshComponent();
    if (!pMesh)
    {
        return false;
    }

    CModelAsset* pAsset = editor.m_Assets.FindModelByName(assetName);
    if (!pAsset && !assetPath.empty())
    {
        const std::string normalizedName = CAssetLibrary::AssetNameForPath(fs::path(editor.m_ProjectPath), assetPath);
        pAsset = editor.m_Assets.FindModelByName(normalizedName);
    }
    if (!pAsset)
    {
        return false;
    }

    if (pAsset->m_IsProcedural && !pAsset->pfnGenerator)
    {
        return false;
    }

    Model newModel = {};
    CSharedModelCache::Acquire(*pAsset, pMesh->m_Segments, newModel);
    if (!HasValidModelData(newModel))
    {
        CSharedModelCache::Release(newModel);
        return false;
    }

    editor.SaveState();
    CEntityTextureService::RestoreModelTextures(&entity);
    pMesh->ReleaseOwnedResources();
    pMesh->m_Model = newModel;
    pMesh->m_OwnsModelInstance = true;
    pMesh->m_OwnsMaterials = false;
    pMesh->m_pAsset = pAsset;
    pMesh->m_AssetName = pAsset->m_Name;
    pMesh->m_Type = pAsset->m_Type;
    pMesh->m_IsEditableMesh = false;
    CEntityTextureService::StoreUV(&entity);
    CEntityTextureService::StoreMaterialTextures(&entity);
    CEntityTextureService::MarkEntityBoundsDirty(&entity);
    CEntityTextureService::MarkEntityUVDirty(&entity);
    CEntityTextureService::RefreshEntityRenderState(entity);

    editor.m_SceneDirty = true;
    editor.RequestSceneRedraw();
    return true;
}

bool CSceneAssetDrop::ApplyAssetToEntity(CEditor& editor, CEntity& entity, const std::string& assetName,
                                         const std::string& assetPath)
{
    const fs::path path = !assetPath.empty() ? fs::path(assetPath) : fs::path(assetName);
    if (IsMaterialExtension(path))
    {
        return ApplyMaterialToEntity(editor, entity, path);
    }
    if (IsTextureExtension(path))
    {
        return ApplyTextureToEntity(editor, entity, path, false);
    }
    if (IsScriptExtension(path))
    {
        return ApplyScriptToEntity(editor, entity, path);
    }
    if (IsModelPath(editor, assetName, path))
    {
        return ApplyModelToEntity(editor, entity, assetName, path);
    }
    return false;
}

void CSceneAssetDrop::Handle(CEditor& editor, const Camera3D& camera)
{
    CViewportState& viewport = editor.m_Ui.m_Viewport;
    if (!editor.m_Ui.m_Layout.m_SceneAssetDragging)
    {
        return;
    }

    const ImVec2 mouse = ImGui::GetMousePos();
    const bool mouseOverScene = mouse.x >= viewport.m_WindowPos.x &&
        mouse.x <= viewport.m_WindowPos.x + viewport.m_WindowSize.x && mouse.y >= viewport.m_WindowPos.y &&
        mouse.y <= viewport.m_WindowPos.y + viewport.m_WindowSize.y;

    const std::string activeAssetName = editor.m_Ui.m_Layout.m_DraggedSceneAssetName;
    const std::string activeAssetPath = editor.m_Ui.m_Layout.m_DraggedSceneAssetPath;
    const fs::path activeDropPath = !activeAssetPath.empty() ? fs::path(activeAssetPath) : fs::path(activeAssetName);

    if (!IsMouseButtonReleased(MOUSE_BUTTON_LEFT))
    {
        if (mouseOverScene && !ImGuizmo::IsUsing() &&
            (IsMaterialExtension(activeDropPath) || IsTextureExtension(activeDropPath) ||
             IsScriptExtension(activeDropPath)))
        {
            if (CEntity* pHoverEntity = RaycastSceneEntity(editor, camera, mouse))
            {
                ImGui::SetTooltip("%s -> %s", activeDropPath.filename().string().c_str(), pHoverEntity->m_Name.c_str());
            }
        }
        return;
    }

    const std::string assetName = activeAssetName;
    const std::string assetPath = activeAssetPath;
    editor.m_Ui.m_Layout.m_SceneAssetDragging = false;
    editor.m_Ui.m_Layout.m_DraggedSceneAssetName.clear();
    editor.m_Ui.m_Layout.m_DraggedSceneAssetPath.clear();

    if (ImGuizmo::IsUsing())
    {
        return;
    }

    if (!mouseOverScene)
    {
        return;
    }

    const fs::path dropPath = !assetPath.empty() ? fs::path(assetPath) : fs::path(assetName);

    if (IsMaterialExtension(dropPath) || IsTextureExtension(dropPath) || IsScriptExtension(dropPath))
    {
        CEntity* pHitEntity = RaycastSceneEntity(editor, camera, mouse);
        if (IsTextureExtension(dropPath) && (!pHitEntity || !pHitEntity->GetMaterialComponent()))
        {
            CreateSpriteFromTexture(editor, camera, dropPath);
            return;
        }
        if (pHitEntity)
        {
            if (ApplyAssetToEntity(editor, *pHitEntity, assetName, assetPath))
            {
                editor.SetStatusMessage(
                    TextFormat("Applied %s to %s", dropPath.filename().string().c_str(), pHitEntity->m_Name.c_str()));
            }
        }
        return;
    }

    if (assetName.size() >= 7 && assetName.substr(assetName.size() - 7) == ".prefab")
    {
        const fs::path prefabPath = ResolvePrefabDropPath(editor, assetName);
        if (!CanParsePrefabFile(prefabPath))
        {
            return;
        }

        editor.SaveState();
        const std::vector<int> vCreatedIndices = CEntityFactory::InstantiatePrefab(
            editor.m_Scene, editor.m_Assets, prefabPath, editor.m_ComponentFactories, -1);
        if (vCreatedIndices.empty())
        {
            return;
        }

        const int rootIndex = vCreatedIndices.front();
        CEntity& rootEntity = editor.m_Scene.m_vEntities[rootIndex];
        CTransformComponent* pRootTransform = rootEntity.GetTransformComponent();
        const Vec3 dropPosition = CSceneView2D::GetDropPosition(editor, camera);

        if (pRootTransform)
        {
            if (rootEntity.m_IsGroup && vCreatedIndices.size() > 1 && !pRootTransform->m_HasLocalMatrixOverride &&
                std::fabs(pRootTransform->m_Position.x) <= 0.0001f &&
                std::fabs(pRootTransform->m_Position.y) <= 0.0001f &&
                std::fabs(pRootTransform->m_Position.z) <= 0.0001f)
            {
                Vec3 childPivot = { 0.0f, 0.0f, 0.0f };
                int directChildCount = 0;
                for (size_t i = 1; i < vCreatedIndices.size(); ++i)
                {
                    const CEntity& child = editor.m_Scene.m_vEntities[vCreatedIndices[i]];
                    if (child.m_ParentId != rootIndex)
                    {
                        continue;
                    }
                    if (const CTransformComponent* pChildTransform = child.GetTransformComponent())
                    {
                        childPivot = childPivot + pChildTransform->m_Position;
                        ++directChildCount;
                    }
                }
                if (directChildCount > 0)
                {
                    childPivot = childPivot * (1.0f / static_cast<float>(directChildCount));
                    const Vec3 horizontalOffset = { childPivot.x, 0.0f, childPivot.z };
                    for (size_t i = 1; i < vCreatedIndices.size(); ++i)
                    {
                        CEntity& child = editor.m_Scene.m_vEntities[vCreatedIndices[i]];
                        if (child.m_ParentId != rootIndex)
                        {
                            continue;
                        }
                        if (CTransformComponent* pChildTransform = child.GetTransformComponent())
                        {
                            pChildTransform->m_Position = pChildTransform->m_Position - horizontalOffset;
                            if (pChildTransform->m_HasLocalMatrixOverride)
                            {
                                pChildTransform->m_LocalMatrixOverride.m[12] -= horizontalOffset.x;
                                pChildTransform->m_LocalMatrixOverride.m[14] -= horizontalOffset.z;
                            }
                        }
                    }
                }
            }

            pRootTransform->ClearLocalMatrixOverride();
            pRootTransform->m_Position = dropPosition;
        }

        editor.m_Scene.SelectEntity(rootIndex, false);
        for (int createdIndex : vCreatedIndices)
        {
            DispatchPluginEvent(PLUGIN_EVENT_ENTITY_CREATED, createdIndex);
        }
        editor.m_SceneDirty = true;
        editor.RequestSceneRedraw();

        return;
    }

    CModelAsset* pAsset = editor.m_Assets.FindModelByName(assetName);
    if (!pAsset)
    {
        return;
    }

    CEntity entity = CEntityFactory::FromAsset(editor.m_Scene, *pAsset);
    CMeshComponent* pMesh = entity.GetMeshComponent();
    CTransformComponent* pTransform = entity.GetTransformComponent();

    if (!pMesh || !pTransform || !HasValidModelData(pMesh->m_Model))
    {
        return;
    }

    editor.SaveState();
    pTransform->ClearLocalMatrixOverride();
    pTransform->m_Position = CSceneView2D::GetDropPosition(editor, camera);

    editor.m_Scene.m_vEntities.push_back(std::move(entity));
    const int entityIndex = static_cast<int>(editor.m_Scene.m_vEntities.size()) - 1;
    editor.m_Scene.SelectEntity(entityIndex, false);
    editor.m_SceneDirty = true;
    editor.RequestSceneRedraw();
    DispatchPluginEvent(PLUGIN_EVENT_ENTITY_CREATED, entityIndex);
}
