#ifndef __EDITOR_EDITOR_TILEMAP_BRUSH_H__
#define __EDITOR_EDITOR_TILEMAP_BRUSH_H__

#include "QuarkCore/QuarkCore.hpp"
#include "editor/editor.h"
#include "engine/sprite_geometry.h"
#include "engine/tilemap_geometry.h"

#include <optional>

class CTilemapComponent;

class CTilemapBrush
{
public:
    static CTilemapComponent* FindEditedTilemap(CEditor& editor, int& outEntityIndex);
    static bool IsActive(CEditor& editor);
    static void Start(CEditor& editor, const CEntity& entity, ETilemapTool tool);
    static void Stop(CEditor& editor);
    static quark::SSprite GetTileSprite(const CTilemapComponent& tilemap, const quark::STileSprite& sprite);
    static std::optional<quark::STile> GetBrush(const CEditor& editor, const CTilemapComponent& tilemap);
    static void Update(CEditor& editor, const Camera3D& camera);
    static void Draw(const CEditor& editor);
};

#endif // __EDITOR_EDITOR_TILEMAP_BRUSH_H__
