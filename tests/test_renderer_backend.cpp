#include "test_harness.h"

#include "QuarkCore/QuarkCore.hpp"

TEST(RendererBackend, auto_prefers_the_platform_backend_and_falls_back)
{
#if defined(_WIN32)
    CHECK(GetAutoRendererType(false) == RendererType::D3D11);
    CHECK(GetAutoRendererType(true) == RendererType::OpenGL);
#elif defined(__APPLE__)
    CHECK(GetAutoRendererType(false) == RendererType::Vulkan);
    CHECK(GetAutoRendererType(true) == RendererType::OpenGL);
#else
    CHECK(GetAutoRendererType(false) == RendererType::OpenGL);
    CHECK(GetAutoRendererType(true) == RendererType::Vulkan);
#endif
}
