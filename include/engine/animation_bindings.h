#ifndef __ENGINE_ANIMATION_BINDINGS_H__
#define __ENGINE_ANIMATION_BINDINGS_H__

#include "engine/animation_clip.h"

#include <string>
#include <vector>

class CScene;

namespace quark::animation_bindings
{
    int ResolvePath(const CScene& scene, int rootIndex, const std::string& path);
    bool MakePath(const CScene& scene, int rootIndex, int targetIndex, std::string& outPath);
    bool HasProperty(const CScene& scene, int entityIndex, EAnimationProperty property);
    bool Read(const CScene& scene, int entityIndex, EAnimationProperty property, float& outValue);
    bool Write(CScene& scene, int entityIndex, EAnimationProperty property, float value);
    std::vector<EAnimationProperty> ListProperties(const CScene& scene, int entityIndex);
} // quark::animation_bindings

#endif // __ENGINE_ANIMATION_BINDINGS_H__
