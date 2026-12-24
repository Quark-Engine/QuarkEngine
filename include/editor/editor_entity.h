#ifndef __EDITOR_ENTITY_H__
#define __EDITOR_ENTITY_H__

#include "assets/asset_library.h"
#include "engine/component_factory_registry.h"
#include "entity.h"
#include "scene.h"

#include <filesystem>
#include <vector>

namespace fs = std::filesystem;

enum class EUiObjectKind
{
    CANVAS,
    PANEL,
    BUTTON,
    TEXT,
    IMAGE,
    SLIDER,
    TOGGLE,
    INPUT_FIELD,
    DROPDOWN,
    PROGRESS_BAR,
    SCROLL_VIEW
};

class CEntityFactory
{
public:
    static CEntity FromAsset(CScene& scene, CModelAsset& asset);

    static CEntity Light(CScene& scene, int parentIndex);
    static CEntity Camera(CScene& scene, int parentIndex);
    static CEntity ParticleSystem(CScene& scene, int parentIndex);
    static CEntity Sprite(CScene& scene, const std::string& sprite, int parentIndex = -1);
    static CEntity Tilemap(CScene& scene, int parentIndex);
    static CEntity Light2D(CScene& scene, ELight2DType type, int parentIndex);
    static CEntity Empty(CScene& scene, int parentIndex);
    static CEntity Canvas(CScene& scene, ECanvasRenderMode mode = ECanvasRenderMode::WORLD_SPACE, int parentIndex = -1);
    static int CreateUiObject(CScene& scene, EUiObjectKind kind, int parentId);

    static void AssignName(CEntity& entity, const char* pNewName);

    static bool SavePrefab(const CScene& scene, int rootEntityIndex, const fs::path& directoryPath,
                           fs::path* pOutFilePath = nullptr);
    static bool SavePrefabToFile(const CScene& scene, int rootEntityIndex, const fs::path& filePath);
    static void SavePrefab(CEntity entity, const fs::path path);

    static std::vector<int> InstantiatePrefab(CScene& scene, CAssetLibrary& assets, const fs::path& filename,
                                              const CComponentFactoryRegistry& factories, int parentIndex = -1);

    static bool RevertPrefabInstance(CScene& scene, CAssetLibrary& assets, int rootEntityIndex,
                                     const CComponentFactoryRegistry& factories);
    static int SyncPrefabInstances(CScene& scene, CAssetLibrary& assets, const fs::path& prefabPath,
                                   const CComponentFactoryRegistry& factories, int skipRootEntityIndex = -1);

    static CEntity FromPrefab(CScene& scene, const CAssetLibrary& assets, const fs::path filename,
                              const CComponentFactoryRegistry& factories);
};

#endif // __EDITOR_ENTITY_H__
