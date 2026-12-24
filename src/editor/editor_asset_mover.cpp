#include "editor/editor_asset_mover.h"

#include "assets/asset_references.h"
#include "editor/editor.h"
#include "engine/animation_assets.h"
#include "engine/asset_paths.h"
#include "engine/scene_document.h"
#include "language_manager.h"
#include "scripting/script_engine.h"

#include <exception>
#include <memory>
#include <stack>
#include <system_error>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace
{
    using TEntityDocuments = std::unordered_map<const std::string*, std::shared_ptr<const std::string>>;
    using quark::script::CScriptEngine;
    using quark::script::EScriptLogLevel;

    void UpdateSnapshot(quark::SSceneSnapshot& snapshot, const CAssetReferences& references,
                        TEntityDocuments& documents)
    {
        for (std::shared_ptr<const std::string>& pEntity : snapshot.m_vEntities)
        {
            const auto it = documents.find(pEntity.get());
            if (it != documents.end())
            {
                pEntity = it->second;
                continue;
            }
            std::string document = *pEntity;
            if (references.UpdateDocument(document))
            {
                const std::shared_ptr<const std::string> pUpdated =
                    std::make_shared<const std::string>(std::move(document));
                documents.emplace(pEntity.get(), pUpdated);
                documents.emplace(pUpdated.get(), pUpdated);
                pEntity = pUpdated;
            }
        }
    }

    void UpdateHistory(std::stack<quark::SSceneSnapshot>& history, const CAssetReferences& references,
                       TEntityDocuments& documents)
    {
        std::vector<quark::SSceneSnapshot> vSnapshots;
        while (!history.empty())
        {
            vSnapshots.push_back(std::move(history.top()));
            history.pop();
        }
        while (!vSnapshots.empty())
        {
            UpdateSnapshot(vSnapshots.back(), references, documents);
            history.push(std::move(vSnapshots.back()));
            vSnapshots.pop_back();
        }
    }

    void UpdateComponent(IComponent& component, const CAssetReferences& references)
    {
        nlohmann::json previous = nlohmann::json::object();
        component.Serialize(previous);
        std::string document = previous.dump();
        if (!references.UpdateDocument(document))
        {
            return;
        }
        try
        {
            component.Deserialize(nlohmann::json::parse(document));
        }
        catch (const std::exception& exception)
        {
            component.Deserialize(previous);
            TraceLog(LogLevel::Error, "ASSETS",
                     TextFormat("Failed to update %s: %s", component.GetTypeName().c_str(), exception.what()));
        }
    }

    void UpdateScene(CScene& scene, const CAssetReferences& references)
    {
        for (CEntity& entity : scene.m_vEntities)
        {
            references.UpdateReference(entity.m_PrefabPath);
            if (const CComponentManager* pComponents = entity.GetComponents())
            {
                for (const std::shared_ptr<IComponent>& pComponent : pComponents->GetAllComponents())
                {
                    if (pComponent)
                    {
                        UpdateComponent(*pComponent, references);
                    }
                }
            }
        }
    }

    void UpdateEditor(CEditor& editor, const CAssetReferences& references)
    {
        UpdateScene(editor.m_Scene, references);

        TEntityDocuments documents;
        UpdateHistory(editor.m_UndoStack, references, documents);
        UpdateHistory(editor.m_RedoStack, references, documents);
        SPrefabStageState& stage = editor.m_PrefabStage;
        UpdateSnapshot(stage.m_SceneSnapshot, references, documents);
        UpdateHistory(stage.m_UndoStack, references, documents);
        UpdateHistory(stage.m_RedoStack, references, documents);
        references.UpdatePath(stage.m_PrefabPath);
        references.UpdatePath(stage.m_ScenePath);

        references.UpdatePath(editor.m_ActiveScenePath);
        references.UpdatePath(editor.m_CurrentAssetPath);
        references.UpdatePath(editor.m_Ui.m_MaterialViewer.m_CurrentPath);
        references.UpdateReference(editor.m_BuildSettings.m_StartScene);
        references.UpdateReference(editor.m_BuildSettings.m_IconPath);
        editor.m_Ui.m_AnimatorWindow.UpdateReferences(references);
        editor.m_Ui.m_AnimationWindow.UpdateReferences(references);
        editor.m_Ui.m_AnimationUndo.UpdateReferences(references);
    }

    void ReportUpdate(CEditor& editor, const fs::path& to, const SAssetReferenceUpdate& update)
    {
        CLanguageManager& lang = CLanguageManager::Get();
        CScriptEngine& scriptEngine = CScriptEngine::Get();
        for (const fs::path& file : update.m_vFailedFiles)
        {
            scriptEngine.LogMessage(EScriptLogLevel::ERR,
                                    std::string(lang.Word("asset_references_failed")) + " " + file.generic_string());
        }
        for (const SAssetMention& mention : update.m_vScriptMentions)
        {
            scriptEngine.LogMessageAt(EScriptLogLevel::WARNING,
                                      std::string(lang.Word("asset_mentioned_in_script")) + " " +
                                          mention.m_File.filename().string() + ":" + std::to_string(mention.m_Line),
                                      mention.m_File.string().c_str(), mention.m_Line);
        }
        editor.SetStatusMessage(TextFormat("%s. %s %d", to.filename().string().c_str(),
                                           lang.Word("asset_references_updated"),
                                           static_cast<int>(update.m_vUpdatedFiles.size())));
    }
} // anonymous

bool CAssetMover::Rename(CEditor& editor, const fs::path& path, const std::string& name)
{
    if (name.empty())
    {
        return false;
    }
    fs::path fileName = name;
    std::error_code error;
    if (!fileName.has_extension() && fs::is_regular_file(path, error))
    {
        fileName += path.extension();
    }
    return Move(editor, path, path.parent_path() / fileName);
}

bool CAssetMover::MoveToFolder(CEditor& editor, const fs::path& path, const fs::path& folder)
{
    return Move(editor, path, folder / path.filename());
}

bool CAssetMover::Move(CEditor& editor, const fs::path& from, const fs::path& to)
{
    CLanguageManager& lang = CLanguageManager::Get();
    const fs::path source = fs::absolute(from).lexically_normal();
    const fs::path destination = fs::absolute(to).lexically_normal();
    std::error_code error;
    if (source == destination || !fs::exists(source, error) ||
        destination.generic_string().starts_with(source.generic_string() + '/'))
    {
        return false;
    }
    if (editor.m_IsPlaying || editor.IsHistoryRestorePending())
    {
        editor.SetStatusMessage(lang.Word("asset_move_busy"));
        return false;
    }
    SAssetBrowserState& browser = editor.m_Ui.m_AssetBrowser;
    if (fs::exists(destination, error) && !fs::equivalent(source, destination, error))
    {
        browser.m_DuplicatePopupOpen = true;
        browser.m_DuplicateName = destination.filename().string();
        return false;
    }

    editor.m_Ui.m_AnimatorPreview.Stop(editor);
    editor.m_Ui.m_AnimationUndo.Flush(editor);
    fs::rename(source, destination, error);
    if (error)
    {
        editor.SetStatusMessage(TextFormat("Rename failed: %s", error.message().c_str()));
        return false;
    }
    const fs::path sourceMeta = source.string() + ".meta";
    if (fs::exists(sourceMeta, error))
    {
        fs::rename(sourceMeta, destination.string() + ".meta", error);
    }

    const CAssetReferences references(editor.m_ProjectPath, source, destination);
    const SAssetReferenceUpdate update = references.UpdateProject();
    UpdateEditor(editor, references);
    quark::CAnimationAssets::Get().Invalidate();
    quark::CAssetPaths::Get().Invalidate();
    editor.m_Previews.InvalidateModelPreviews();
    editor.m_Previews.InvalidateMaterialPreviews();
    editor.m_Assets.RequestRefresh(editor.m_ProjectPath);
    browser.m_AssetListCacheDirty = true;
    browser.m_DependencyCachePath.clear();
    editor.m_SelectedAssetIndex = -1;
    editor.m_SelectedAssetName.clear();
    editor.RequestSceneRedraw();
    ReportUpdate(editor, destination, update);
    return true;
}
