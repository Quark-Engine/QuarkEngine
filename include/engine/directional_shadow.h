#ifndef __ENGINE_DIRECTIONAL_SHADOW_H__
#define __ENGINE_DIRECTIONAL_SHADOW_H__

#include "QuarkCore/QuarkCore.hpp"

#include <cstddef>
#include <vector>

namespace quark
{
    enum class EShadowView
    {
        SCENE = 0,
        PREVIEW = 1,
        GAME = 2,
        COUNT = 3
    };

    inline constexpr std::size_t SHADOW_VIEW_COUNT = static_cast<std::size_t>(EShadowView::COUNT);

    std::vector<BoundingBox> SelectShadowCasters(const std::vector<BoundingBox>& vBounds);

    Camera3D FitDirectionalShadowCamera(const Vec3& direction, const Camera3D& viewer, float aspectRatio,
                                        const std::vector<BoundingBox>& vCasters, int mapSize);
} // quark

#endif // __ENGINE_DIRECTIONAL_SHADOW_H__
