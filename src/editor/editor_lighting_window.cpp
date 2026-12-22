#include "editor/editor_lighting_window.h"

#include "editor/editor.h"
#include "editor/editor_component_widgets.h"
#include "engine/fog_settings.h"
#include "language_manager.h"

#include "imgui.h"
#include "imgui_internal.h"

#include <string>

#define lang CLanguageManager::Get()

using namespace component_widgets;

void CLightingWindow::Draw(CEditor& editor)
{
    if (!m_Visible)
    {
        return;
    }
    ImGui::SetNextWindowSize(ImVec2(380.0f, 420.0f), ImGuiCond_FirstUseEver);
    const ImGuiWindow* pInspector = ImGui::FindWindowByName(lang.Word("inspector"));
    if (pInspector && pInspector->DockId != 0)
    {
        ImGui::SetNextWindowDockID(pInspector->DockId, ImGuiCond_FirstUseEver);
    }
    const std::string title = std::string(lang.Word("lighting")) + "###LightingWindow";
    if (ImGui::Begin(title.c_str(), &m_Visible) &&
        ImGui::CollapsingHeader(lang.Word("environment"), ImGuiTreeNodeFlags_DefaultOpen))
    {
        DrawFog(editor);
    }
    ImGui::End();
}

void CLightingWindow::DrawFog(CEditor& editor)
{
    if (!BeginPropertyGrid("##Fog"))
    {
        return;
    }
    SPropertyGrid grid{ &editor, nullptr };
    quark::SFogSettings& fog = editor.m_Scene.m_Fog;
    PropertyCheckbox(grid, lang.Word("fog"), fog.m_Enabled);
    if (fog.m_Enabled)
    {
        PropertyColor(grid, lang.Word("color"), fog.m_Color, 1);
        const char* const apTypes[] = { lang.Word("linear"), lang.Word("exponential"),
                                        lang.Word("exponential_squared") };
        PropertyEnum(grid, lang.Word("mode"), fog.m_Type, apTypes, IM_ARRAYSIZE(apTypes), 1);
        if (fog.m_Type == quark::EFogType::LINEAR)
        {
            constexpr float DISTANCE = quark::fog::MAX_DISTANCE;
            PropertyFloat(grid, lang.Word("start"), fog.m_Start, 0.25f, -DISTANCE, DISTANCE, 1);
            PropertyFloat(grid, lang.Word("end"), fog.m_End, 0.25f, -DISTANCE, DISTANCE, 1);
        }
        else
        {
            PropertyFloat(grid, lang.Word("density"), fog.m_Density, 0.0005f, 0.0f, quark::fog::MAX_DENSITY, 1);
        }
    }
    ImGui::EndTable();
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
        editor.RequestSceneRedraw();
    }
}
