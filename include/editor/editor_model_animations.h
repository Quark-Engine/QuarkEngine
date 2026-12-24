#ifndef __EDITOR_EDITOR_MODEL_ANIMATIONS_H__
#define __EDITOR_EDITOR_MODEL_ANIMATIONS_H__

#include "engine/humanoid.h"
#include "engine/skeletal_animation.h"

#include <filesystem>
#include <future>
#include <string>
#include <vector>

class CEditor;

class CModelAnimationInspector
{
public:
    void Draw(CEditor& editor, const std::filesystem::path& path);

private:
    void Load(CEditor& editor, const std::filesystem::path& path);
    void DrawRig(const std::filesystem::path& path);
    bool DrawBones(const quark::SAvatar& avatar);
    std::string CreateClip(CEditor& editor, const std::filesystem::path& path, const quark::SSkeletonClip& clip) const;
    void CreateController(CEditor& editor, const std::filesystem::path& path,
                          const std::vector<quark::SSkeletonClip>& vClips) const;

    std::string m_ModelPath;
    std::future<quark::SSkeletonModel> m_ModelFuture;
    quark::SRigSettings m_RigSettings;
};

#endif // __EDITOR_EDITOR_MODEL_ANIMATIONS_H__
