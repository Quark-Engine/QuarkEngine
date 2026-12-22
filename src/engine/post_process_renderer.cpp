#include "engine/post_process_renderer.h"

#include "engine/profiler.h"

#include <string>
#include <utility>

namespace quark
{
    bool CPostProcessRenderer::EnsureTarget(RenderTexture2D& target, int width, int height)
    {
        if (target.id == 0 || target.texture.width != width || target.texture.height != height)
        {
            UnloadTarget(target);
            target = LoadRenderTexture(width, height);
        }
        return target.id != 0 && IsRenderTextureValid(target);
    }

    void CPostProcessRenderer::UnloadTarget(RenderTexture2D& target)
    {
        if (target.id != 0)
        {
            UnloadRenderTexture(target);
            target = {};
        }
    }

    void CPostProcessRenderer::DrawTarget(const RenderTexture2D& target, int width, int height)
    {
        const float sourceWidth = static_cast<float>(target.texture.width);
        const float sourceHeight = static_cast<float>(target.texture.height);
        DrawTexturePro(target.texture, Rectangle{ 0.0f, sourceHeight, sourceWidth, -sourceHeight },
                       Rectangle{ 0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height) },
                       Vec2{ 0.0f, 0.0f }, 0.0f, WHITE);
    }

    void CPostProcessRenderer::Initialize(const std::filesystem::path& shaderDirectory)
    {
        Unload();
        const RendererType backend = GetCurrentBackend();
        const bool direct3d = backend == RendererType::D3D11 || backend == RendererType::D3D12;
        const std::string suffix = backend == RendererType::Vulkan ? "_vulkan" : (direct3d ? "_d3d11" : "");
        const std::string vertexPath = (shaderDirectory / ("post_process" + suffix + ".vs")).string();
        const std::string fragmentPath = (shaderDirectory / ("post_process" + suffix + ".fs")).string();
        m_Shader = LoadShader(vertexPath.c_str(), fragmentPath.c_str());
        if (m_Shader.id == 0)
        {
            return;
        }
        m_GradeLoc = GetShaderLocation(m_Shader, "gradeParams");
        m_WhiteBalanceLoc = GetShaderLocation(m_Shader, "whiteBalance");
        m_ColorFilterLoc = GetShaderLocation(m_Shader, "colorFilter");
        m_VignetteLoc = GetShaderLocation(m_Shader, "vignetteParams");
    }

    void CPostProcessRenderer::Unload()
    {
        if (m_Shader.id != 0)
        {
            UnloadShader(m_Shader);
            m_Shader = {};
        }
    }

    void CPostProcessRenderer::Apply(RenderTexture2D& target, RenderTexture2D& scratch,
                                     const SPostProcessSettings& settings)
    {
        if (!settings.HasEffects() || m_Shader.id == 0 || target.id == 0 || !IsRenderTextureValid(target))
        {
            return;
        }
        const SProfilerScope profilerScope("Post-processing", EProfilerCategory::RENDERING);
        const int width = target.texture.width;
        const int height = target.texture.height;
        if (!EnsureTarget(scratch, width, height))
        {
            return;
        }
        const SPostProcessParameters parameters = post_process::BuildParameters(settings);
        BeginTextureMode(scratch);
        ClearBackground(BLACK);
        BeginShaderMode(m_Shader);
        SetShaderValue(m_Shader, m_GradeLoc, parameters.m_Grade);
        SetShaderValue(m_Shader, m_WhiteBalanceLoc, parameters.m_WhiteBalance);
        SetShaderValue(m_Shader, m_ColorFilterLoc, parameters.m_ColorFilter);
        SetShaderValue(m_Shader, m_VignetteLoc, parameters.m_Vignette);
        DrawTarget(target, width, height);
        EndShaderMode();
        EndTextureMode();
        std::swap(target, scratch);
    }
} // quark
