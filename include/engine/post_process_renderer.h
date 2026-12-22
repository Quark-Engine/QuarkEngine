#ifndef __ENGINE_POST_PROCESS_RENDERER_H__
#define __ENGINE_POST_PROCESS_RENDERER_H__

#include "QuarkCore/QuarkCore.hpp"
#include "engine/post_process_settings.h"

#include <filesystem>

namespace quark
{
    class CPostProcessRenderer
    {
    public:
        static bool EnsureTarget(RenderTexture2D& target, int width, int height);
        static void UnloadTarget(RenderTexture2D& target);
        static void DrawTarget(const RenderTexture2D& target, int width, int height);

        void Initialize(const std::filesystem::path& shaderDirectory);
        void Unload();
        void Apply(RenderTexture2D& target, RenderTexture2D& scratch, const SPostProcessSettings& settings);

    private:
        Shader m_Shader = {};
        int m_GradeLoc = -1;
        int m_WhiteBalanceLoc = -1;
        int m_ColorFilterLoc = -1;
        int m_VignetteLoc = -1;
    };
} // quark

#endif // __ENGINE_POST_PROCESS_RENDERER_H__
