#ifndef __SCRIPTING_SCRIPT_SCENE_LOADER_H__
#define __SCRIPTING_SCRIPT_SCENE_LOADER_H__

#include "QuarkEngine/SDK.h"
#include "engine/scene_document.h"
#include "scene.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace quark::script
{
    class CScriptSceneLoader
    {
    public:
        using FRestoreEntity = std::function<void(CEntity&)>;

        struct SLoadedScene
        {
            std::uint64_t m_OperationId = 0;
            std::string m_Path;
            ESceneLoadMode m_Mode = ESceneLoadMode::SINGLE;
            CScene m_Scene;
        };

        CScriptSceneLoader() = default;
        ~CScriptSceneLoader();

        CScriptSceneLoader(const CScriptSceneLoader&) = delete;
        CScriptSceneLoader& operator=(const CScriptSceneLoader&) = delete;

        static bool Load(const std::string& path, const FRestoreEntity& restoreEntity, CScene& outScene,
                         std::string& outError);

        static bool Load(SParsedSceneDocument document, const FRestoreEntity& restoreEntity, CScene& outScene,
                         std::string& outError);

        std::uint64_t Start(const std::string& path, ESceneLoadMode mode, CComponentFactoryRegistry* pRegistry);
        ESceneLoadState GetState(std::uint64_t operationId, float& outProgress) const;
        void SetActivationAllowed(std::uint64_t operationId, bool allowed);
        std::vector<std::string> Update(const FRestoreEntity& restoreEntity, float budgetSeconds);
        std::optional<SLoadedScene> TakeReady();
        void Clear();

    private:
        struct SOperation
        {
            SLoadedScene m_Result;
            std::future<SParsedSceneDocument> m_Parsing;
            SParsedSceneDocument m_Document;
            size_t m_NextEntity = 0;
            ESceneLoadState m_State = ESceneLoadState::LOADING;
            bool m_Parsed = false;
            bool m_ActivationAllowed = true;
        };

        static void PrepareEntities(SOperation& operation, const FRestoreEntity& restoreEntity, double deadline);

        std::vector<std::unique_ptr<SOperation>> m_vOperations;
        std::unordered_map<std::uint64_t, ESceneLoadState> m_FinishedStates;
        std::uint64_t m_NextId = 1;
    };
} // quark::script

#endif // __SCRIPTING_SCRIPT_SCENE_LOADER_H__
