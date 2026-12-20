#ifndef __EDITOR_EDITOR_ANIMATION_ASSETS_H__
#define __EDITOR_EDITOR_ANIMATION_ASSETS_H__

#include "engine/animation_clip.h"
#include "engine/animator.h"

#include <filesystem>
#include <string>
#include <vector>

class CEditor;
class CAnimatorComponent;

struct SAnimatorSource
{
    std::string m_ControllerPath;
    int m_EntityId = -1;

    bool operator==(const SAnimatorSource& other) const = default;
};

namespace animation_editor
{
    constexpr const char* CLIP_EXTENSION = ".anim";
    constexpr const char* CONTROLLER_EXTENSION = ".controller";

    std::string ToProjectPath(const CEditor& editor, const std::filesystem::path& path);
    std::filesystem::path ToAbsolutePath(const CEditor& editor, const std::string& path);
    std::filesystem::path UniquePath(const std::filesystem::path& directory, const std::string& stem,
                                     const char* pExtension);
    std::string SanitizeFileStem(const std::string& name);
    std::filesystem::path GetAssetFolder(const CEditor& editor);
    void ListProjectAssets(const CEditor& editor, const char* pExtension, std::vector<std::string>& vOutPaths);

    bool CreateClipAsset(CEditor& editor, const std::filesystem::path& path, const quark::SAnimationClip& clip,
                         std::string& outPath);
    bool CreateControllerAsset(CEditor& editor, const std::filesystem::path& path,
                               const quark::SAnimatorController& controller, std::string& outPath);

    CAnimatorComponent* FindAnimator(CEditor& editor, int entityId, int* pOutIndex = nullptr);
    SAnimatorSource SourceForEntity(CEditor& editor, int entityId);
    const quark::SAnimatorController* GetController(CEditor& editor, const SAnimatorSource& source);
    void SetController(CEditor& editor, const SAnimatorSource& source, const quark::SAnimatorController& controller);
    bool SaveController(CEditor& editor, const SAnimatorSource& source);
    std::string GetSourceName(CEditor& editor, const SAnimatorSource& source);

    bool IsEmbeddedMotion(const std::string& motion);
    int GetEmbeddedIndex(const quark::SAnimatorController& controller, const std::string& motion);
    std::string GetMotionName(const quark::SAnimatorController& controller, const std::string& motion);
    const quark::SAnimationClip* ResolveMotion(const quark::SAnimatorController& controller, const std::string& motion);
    void EditMotion(CEditor& editor, const SAnimatorSource& source, const std::string& motion,
                    const quark::SAnimationClip& clip);
    void CollectMotions(const quark::SAnimatorController& controller, std::vector<std::string>& vOutMotions);
    bool ConvertEmbeddedToAssets(CEditor& editor, int entityId);
} // animation_editor

#endif // __EDITOR_EDITOR_ANIMATION_ASSETS_H__
