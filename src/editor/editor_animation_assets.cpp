#include "editor/editor_animation_assets.h"

#include "component.h"
#include "editor/editor.h"
#include "editor/editor_animation_undo.h"
#include "engine/animation_assets.h"
#include "entity.h"
#include "scene.h"

#include <algorithm>
#include <cctype>
#include <map>
#include <system_error>

namespace fs = std::filesystem;

namespace animation_editor
{
    namespace
    {
        fs::path ProjectRoot(const CEditor& editor)
        {
            std::error_code error;
            const fs::path root = fs::absolute(fs::path(editor.m_ProjectPath), error);
            return error ? fs::path(editor.m_ProjectPath) : root.lexically_normal();
        }

        bool HasExtension(const fs::path& path, const char* pExtension)
        {
            std::string extension = path.extension().string();
            std::transform(extension.begin(), extension.end(), extension.begin(),
                           [](unsigned char character)
                           {
                               return static_cast<char>(std::tolower(character));
                           });
            return extension == pExtension;
        }
    } // anonymous

    std::string ToProjectPath(const CEditor& editor, const fs::path& path)
    {
        if (path.empty())
        {
            return "";
        }
        std::error_code error;
        const fs::path absolute = fs::absolute(path, error).lexically_normal();
        const std::string relative = absolute.lexically_relative(ProjectRoot(editor)).generic_string();
        return relative.empty() || relative.rfind("..", 0) == 0 ? absolute.generic_string() : relative;
    }

    fs::path ToAbsolutePath(const CEditor& editor, const std::string& path)
    {
        const fs::path value(path);
        return value.is_absolute() ? value : (ProjectRoot(editor) / value).lexically_normal();
    }

    fs::path UniquePath(const fs::path& directory, const std::string& stem, const char* pExtension)
    {
        const std::string base = SanitizeFileStem(stem);
        fs::path path = directory / (base + pExtension);
        std::error_code error;
        for (int suffix = 1; fs::exists(path, error); ++suffix)
        {
            path = directory / (base + " " + std::to_string(suffix) + pExtension);
        }
        return path;
    }

    std::string SanitizeFileStem(const std::string& name)
    {
        std::string stem;
        for (const char character : name)
        {
            const bool invalid = std::string_view("<>:\"/\\|?*").find(character) != std::string_view::npos ||
                static_cast<unsigned char>(character) < 32;
            stem.push_back(invalid ? '_' : character);
        }
        while (!stem.empty() && (stem.back() == ' ' || stem.back() == '.'))
        {
            stem.pop_back();
        }
        return stem.empty() ? std::string("New Animation") : stem;
    }

    fs::path GetAssetFolder(const CEditor& editor)
    {
        std::error_code error;
        if (!editor.m_CurrentAssetPath.empty() && fs::is_directory(editor.m_CurrentAssetPath, error))
        {
            return editor.m_CurrentAssetPath;
        }
        const fs::path resources = ProjectRoot(editor) / "resources";
        return fs::is_directory(resources, error) ? resources : ProjectRoot(editor);
    }

    void ListProjectAssets(const CEditor& editor, const char* pExtension, std::vector<std::string>& vOutPaths)
    {
        vOutPaths.clear();
        std::error_code error;
        const fs::path root = ProjectRoot(editor);
        if (!fs::is_directory(root, error))
        {
            return;
        }
        for (fs::recursive_directory_iterator it(root, error), end; !error && it != end; it.increment(error))
        {
            if (it->is_regular_file(error) && HasExtension(it->path(), pExtension))
            {
                vOutPaths.push_back(ToProjectPath(editor, it->path()));
            }
        }
        std::sort(vOutPaths.begin(), vOutPaths.end());
    }

    bool CreateClipAsset(CEditor& editor, const fs::path& path, const quark::SAnimationClip& clip, std::string& outPath)
    {
        quark::SAnimationClip named = clip;
        named.m_Name = path.stem().string();
        if (!quark::animation_clip::Save(path.string(), named))
        {
            return false;
        }
        outPath = ToProjectPath(editor, path);
        quark::CAnimationAssets::Get().Forget(outPath);
        editor.m_Assets.RequestRefresh(editor.m_ProjectPath);
        editor.m_Ui.m_AssetBrowser.m_AssetListCacheDirty = true;
        return true;
    }

    bool CreateControllerAsset(CEditor& editor, const fs::path& path, const quark::SAnimatorController& controller,
                               std::string& outPath)
    {
        if (!quark::animator::Save(path.string(), controller))
        {
            return false;
        }
        outPath = ToProjectPath(editor, path);
        quark::CAnimationAssets::Get().Forget(outPath);
        editor.m_Assets.RequestRefresh(editor.m_ProjectPath);
        editor.m_Ui.m_AssetBrowser.m_AssetListCacheDirty = true;
        return true;
    }

    CAnimatorComponent* FindAnimator(CEditor& editor, int entityId, int* pOutIndex)
    {
        const int index = entityId >= 0 ? editor.m_Scene.FindEntityIndexById(entityId) : -1;
        if (pOutIndex)
        {
            *pOutIndex = index;
        }
        return index >= 0 ? editor.m_Scene.m_vEntities[static_cast<size_t>(index)].Get<CAnimatorComponent>() : nullptr;
    }

    SAnimatorSource SourceForEntity(CEditor& editor, int entityId)
    {
        SAnimatorSource source;
        const CAnimatorComponent* pAnimator = FindAnimator(editor, entityId);
        if (!pAnimator)
        {
            return source;
        }
        source.m_ControllerPath = pAnimator->m_ControllerPath;
        source.m_EntityId = source.m_ControllerPath.empty() && pAnimator->m_HasEmbeddedController ? entityId : -1;
        return source;
    }

    const quark::SAnimatorController* GetController(CEditor& editor, const SAnimatorSource& source)
    {
        if (!source.m_ControllerPath.empty())
        {
            return quark::CAnimationAssets::Get().GetController(source.m_ControllerPath);
        }
        const CAnimatorComponent* pAnimator = FindAnimator(editor, source.m_EntityId);
        return pAnimator && pAnimator->m_HasEmbeddedController ? &pAnimator->m_EmbeddedController : nullptr;
    }

    void SetController(CEditor& editor, const SAnimatorSource& source, const quark::SAnimatorController& controller)
    {
        if (!source.m_ControllerPath.empty())
        {
            quark::CAnimationAssets::Get().SetController(source.m_ControllerPath, controller);
        }
        else if (CAnimatorComponent* pAnimator = FindAnimator(editor, source.m_EntityId))
        {
            pAnimator->m_EmbeddedController = quark::animator::Clamp(controller);
            pAnimator->m_HasEmbeddedController = true;
            quark::CAnimationAssets::Get().MarkChanged();
        }
        editor.RequestSceneRedraw();
    }

    bool SaveController(CEditor& editor, const SAnimatorSource& source)
    {
        if (!source.m_ControllerPath.empty())
        {
            return quark::CAnimationAssets::Get().SaveController(source.m_ControllerPath);
        }
        editor.m_SceneDirty = true;
        return true;
    }

    std::string GetSourceName(CEditor& editor, const SAnimatorSource& source)
    {
        if (!source.m_ControllerPath.empty())
        {
            return fs::path(source.m_ControllerPath).stem().string();
        }
        const int index = source.m_EntityId >= 0 ? editor.m_Scene.FindEntityIndexById(source.m_EntityId) : -1;
        return index >= 0 ? editor.m_Scene.m_vEntities[static_cast<size_t>(index)].m_Name : std::string();
    }

    bool IsEmbeddedMotion(const std::string& motion)
    {
        return !motion.empty() && motion.front() == quark::animator::EMBEDDED_PREFIX;
    }

    int GetEmbeddedIndex(const quark::SAnimatorController& controller, const std::string& motion)
    {
        const quark::SAnimationClip* pClip = quark::animator::FindEmbeddedClip(controller, motion);
        return pClip ? static_cast<int>(pClip - controller.m_vEmbeddedClips.data()) : -1;
    }

    std::string GetMotionName(const quark::SAnimatorController& controller, const std::string& motion)
    {
        if (motion.empty())
        {
            return "";
        }
        if (const int tree = quark::animator::FindBlendTree(controller, motion); tree >= 0)
        {
            return controller.m_vBlendTrees[static_cast<size_t>(tree)].m_Name;
        }
        if (IsEmbeddedMotion(motion))
        {
            const quark::SAnimationClip* pClip = quark::animator::FindEmbeddedClip(controller, motion);
            return pClip ? pClip->m_Name : motion;
        }
        return fs::path(motion).stem().string();
    }

    const quark::SAnimationClip* ResolveMotion(const quark::SAnimatorController& controller, const std::string& motion)
    {
        if (IsEmbeddedMotion(motion))
        {
            return quark::animator::FindEmbeddedClip(controller, motion);
        }
        return quark::CAnimationAssets::Get().GetClip(motion);
    }

    void EditMotion(CEditor& editor, const SAnimatorSource& source, const std::string& motion,
                    const quark::SAnimationClip& clip)
    {
        if (!IsEmbeddedMotion(motion))
        {
            editor.m_Ui.m_AnimationUndo.EditClip(editor, motion, clip);
            return;
        }
        const quark::SAnimatorController* pController = GetController(editor, source);
        const int index = pController ? GetEmbeddedIndex(*pController, motion) : -1;
        if (index < 0)
        {
            return;
        }
        quark::SAnimatorController controller = *pController;
        controller.m_vEmbeddedClips[static_cast<size_t>(index)] = clip;
        editor.m_Ui.m_AnimationUndo.EditController(editor, source, controller);
    }

    void CollectMotions(const quark::SAnimatorController& controller, std::vector<std::string>& vOutMotions)
    {
        vOutMotions.clear();
        const auto fnAdd = [&vOutMotions](const std::string& motion)
        {
            if (!motion.empty() && quark::blend_tree::ParseMotion(motion) < 0 &&
                std::find(vOutMotions.begin(), vOutMotions.end(), motion) == vOutMotions.end())
            {
                vOutMotions.push_back(motion);
            }
        };
        for (const quark::SAnimatorLayer& layer : controller.m_vLayers)
        {
            for (const quark::SAnimatorState& state : layer.m_vStates)
            {
                fnAdd(state.m_Motion);
            }
        }
        for (const quark::SBlendTree& tree : controller.m_vBlendTrees)
        {
            for (const quark::SBlendTreeChild& child : tree.m_vChildren)
            {
                fnAdd(child.m_Motion);
            }
        }
        for (size_t i = 0; i < controller.m_vEmbeddedClips.size(); ++i)
        {
            fnAdd(quark::animator::EmbeddedMotion(static_cast<int>(i)));
        }
    }

    bool ConvertEmbeddedToAssets(CEditor& editor, int entityId)
    {
        int entityIndex = -1;
        CAnimatorComponent* pAnimator = FindAnimator(editor, entityId, &entityIndex);
        if (!pAnimator || !pAnimator->m_HasEmbeddedController)
        {
            return false;
        }
        const std::string entityName = editor.m_Scene.m_vEntities[static_cast<size_t>(entityIndex)].m_Name;
        const fs::path folder = GetAssetFolder(editor);
        quark::SAnimatorController controller = pAnimator->m_EmbeddedController;
        std::map<std::string, std::string> motions;
        for (size_t i = 0; i < controller.m_vEmbeddedClips.size(); ++i)
        {
            const quark::SAnimationClip& clip = controller.m_vEmbeddedClips[i];
            std::string path;
            if (!CreateClipAsset(editor, UniquePath(folder, entityName + "_" + clip.m_Name, CLIP_EXTENSION), clip,
                                 path))
            {
                return false;
            }
            motions[quark::animator::EmbeddedMotion(static_cast<int>(i))] = path;
        }
        for (quark::SAnimatorLayer& layer : controller.m_vLayers)
        {
            for (quark::SAnimatorState& state : layer.m_vStates)
            {
                if (const auto it = motions.find(state.m_Motion); it != motions.end())
                {
                    state.m_Motion = it->second;
                }
            }
        }
        for (quark::SBlendTree& tree : controller.m_vBlendTrees)
        {
            for (quark::SBlendTreeChild& child : tree.m_vChildren)
            {
                if (const auto it = motions.find(child.m_Motion); it != motions.end())
                {
                    child.m_Motion = it->second;
                }
            }
        }
        controller.m_vEmbeddedClips.clear();
        std::string controllerPath;
        if (!CreateControllerAsset(editor, UniquePath(folder, entityName, CONTROLLER_EXTENSION), controller,
                                   controllerPath))
        {
            return false;
        }
        editor.SaveState();
        pAnimator->m_ControllerPath = controllerPath;
        pAnimator->m_EmbeddedController = {};
        pAnimator->m_HasEmbeddedController = false;
        pAnimator->ResetRuntime();
        editor.m_SceneDirty = true;
        editor.RequestSceneRedraw();
        return true;
    }
} // animation_editor
