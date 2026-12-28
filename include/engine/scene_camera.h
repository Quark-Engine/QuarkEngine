#ifndef __ENGINE_SCENE_CAMERA_H__
#define __ENGINE_SCENE_CAMERA_H__

class CScene;

namespace quark
{
    constexpr int DISPLAY_COUNT = 8;

    class CSceneCamera
    {
    public:
        static bool IsActive(const CScene& scene, int entityIndex, int display);
        static int FindActive(const CScene& scene, int display);
        static int FindMain(const CScene& scene);
    };
} // quark

#endif // __ENGINE_SCENE_CAMERA_H__
