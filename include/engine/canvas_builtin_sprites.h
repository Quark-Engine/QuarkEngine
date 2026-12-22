#ifndef __CANVAS_BUILTIN_SPRITES_H__
#define __CANVAS_BUILTIN_SPRITES_H__

#include "QuarkCore/QuarkCore.hpp"

#include <array>
#include <string>

namespace quark::ui
{
    constexpr float BUILTIN_SPRITE_HIGH_RESOLUTION_THRESHOLD = 48.0f;

    bool IsBuiltinSpriteName(const std::string& name);
    std::array<float, 4> BuiltinSpriteBorder(const std::string& name);
    bool HasHighResolutionBuiltinSprite(const std::string& name);
    Texture2D CreateBuiltinSpriteTexture(const std::string& name, bool highResolution);
} // quark::ui

#endif // __CANVAS_BUILTIN_SPRITES_H__
