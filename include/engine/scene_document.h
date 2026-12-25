#ifndef __ENGINE_SCENE_DOCUMENT_H__
#define __ENGINE_SCENE_DOCUMENT_H__
#include "../entity.h"
#include "../scene.h"
#include "../editable_mesh.h"
#include "component_factory_registry.h"
#include "fog_settings.h"
#include "nlohmann/json.hpp"
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

namespace quark
{
    struct SSceneSnapshot
    {
        std::vector<std::shared_ptr<const std::string>> m_vEntities;
        std::vector<int> m_vEntityIds;
        SFogSettings m_Fog;
        std::uint64_t m_Revision = 0;
        int m_Selected = -1;
        std::vector<int> m_vSelectedEntities;

        std::string Document() const;
        bool HasSameContent(const SSceneSnapshot& other) const;
    };

    struct SParsedSceneDocument
    {
        nlohmann::json m_Document;
        struct SEditableMeshSnapshot
        {
            size_t m_EntityIndex = 0;
            CEditableMesh m_Mesh;
        };
        std::vector<SEditableMeshSnapshot> m_vEditableMeshes;
        bool m_IsValid = false;
    };

    class CSceneDocument
    {
    public:
        static nlohmann::json ToJson(const CScene& scene);

        static std::string Serialize(const CScene& scene, int indent = 4);

        static SParsedSceneDocument Parse(const std::string& document);

        static bool Deserialize(const SParsedSceneDocument& document, CScene& scene,
                                const CComponentFactoryRegistry& factories);

        static bool Deserialize(const std::string& document, CScene& scene, const CComponentFactoryRegistry& factories);

        static void DeserializeRenderSettings(const nlohmann::json& document, CScene& scene);

        static CEntity DeserializeEntity(const nlohmann::json& document, int entityId,
                                         const CComponentFactoryRegistry& factories);

        static std::string SerializePrefab(const CScene& scene, int rootEntityIndex, int indent = 4);

        static SParsedSceneDocument ParsePrefab(const std::string& document);

        static bool InstantiatePrefab(const SParsedSceneDocument& parsedPrefab, CScene& scene,
                                      const CComponentFactoryRegistry& factories, int parentEntityIndex = -1,
                                      std::vector<int>* pvOutCreatedIndices = nullptr);

        static bool InstantiatePrefab(const std::string& document, CScene& scene,
                                      const CComponentFactoryRegistry& factories, int parentEntityIndex = -1,
                                      std::vector<int>* pvOutCreatedIndices = nullptr);

        static std::string SerializeEntity(const CEntity& entity, int indent = -1);
        static SSceneSnapshot CaptureSnapshot(const CScene& scene, const SSceneSnapshot* pPrevious = nullptr,
                                              const std::unordered_set<int>* pChangedIds = nullptr);

    private:
        static std::atomic<std::uint64_t> s_SnapshotRevision;
    };
} // quark

#endif // __ENGINE_SCENE_DOCUMENT_H__
