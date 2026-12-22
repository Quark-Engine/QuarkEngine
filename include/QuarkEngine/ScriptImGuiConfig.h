#ifndef __QUARK_ENGINE_SCRIPT_IMGUI_CONFIG_H__
#define __QUARK_ENGINE_SCRIPT_IMGUI_CONFIG_H__

namespace quark::script
{
    void ImGuiAssertFailed(const char* pExpression, const char* pFile, int line);
} // quark::script

#define IM_ASSERT(_EXPR) ((_EXPR) ? (void)0 : ::quark::script::ImGuiAssertFailed(#_EXPR, __FILE__, __LINE__))

#endif // __QUARK_ENGINE_SCRIPT_IMGUI_CONFIG_H__
