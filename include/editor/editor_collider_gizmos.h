#ifndef __EDITOR_EDITOR_COLLIDER_GIZMOS_H__
#define __EDITOR_EDITOR_COLLIDER_GIZMOS_H__

#include <cstdint>

class CEntity;
class CPreferences;
class CScene;
struct Mat4;

class CColliderGizmos
{
public:
    static void DrawEntity2D(const CEntity& entity, const Mat4& world);
    static void DrawScene2D(const CScene& scene, std::uint32_t visibleLayers, bool skipSelected);
    static void DrawScene3D(CScene& scene, const CPreferences& preferences);
};

#endif // __EDITOR_EDITOR_COLLIDER_GIZMOS_H__
