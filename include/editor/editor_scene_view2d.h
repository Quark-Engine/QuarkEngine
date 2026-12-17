#ifndef __EDITOR_EDITOR_SCENE_VIEW2D_H__
#define __EDITOR_EDITOR_SCENE_VIEW2D_H__

#include "QuarkCore/QuarkCore.hpp"
#include "editor/editor.h"

class CSceneView2D
{
public:
    static void Update(CEditor& editor, Camera3D& camera);
    static void FrameSelection(CEditor& editor);
    static void CenterOn(CEditor& editor, const Vec3& position);
    static Vec3 GetDropPosition(const CEditor& editor, const Camera3D& camera);
    static int PickEntity(const CEditor& editor, const Camera3D& camera);
    static void DrawGrid(const CEditor& editor);
    static void DrawSelection(const CEditor& editor);
};

#endif // __EDITOR_EDITOR_SCENE_VIEW2D_H__
