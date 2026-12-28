#ifndef __EDITOR_EDITOR_LIGHT_GIZMOS_H__
#define __EDITOR_EDITOR_LIGHT_GIZMOS_H__

class CScene;
struct Camera3D;

class CLightGizmos
{
public:
    static void DrawScene(const CScene& scene, const Camera3D& camera, bool showAll);
};

#endif // __EDITOR_EDITOR_LIGHT_GIZMOS_H__
