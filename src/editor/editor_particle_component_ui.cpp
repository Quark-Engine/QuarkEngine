#include "editor/editor_components_ui.h"

#include "editor/editor_component_widgets.h"
#include "editor/editor_curve_widgets.h"
#include "imgui.h"
#include "entity.h"
#include "engine/particle_settings.h"
#include "editor/editor.h"
#include "language_manager.h"

#include <algorithm>
#include <cfloat>
#include <string>
#include <vector>

#define lang CLanguageManager::Get()

using namespace component_widgets;

namespace
{
    const char* const A_SIMULATION_SPACE_KEYS[] = { "local", "world" };

    bool BeginParticleModule(SPropertyGrid& grid, const char* pLabel, bool* pEnabled, bool openByDefault = false)
    {
        ImGui::PushID(pLabel);
        const ImGuiStyle& style = ImGui::GetStyle();
        const float headerStartX = ImGui::GetCursorPosX();
        const std::string headerLabel = std::string(pEnabled ? "      " : "") + pLabel + "###ModuleHeader";
        const ImGuiTreeNodeFlags defaultOpen = openByDefault ? ImGuiTreeNodeFlags_DefaultOpen : ImGuiTreeNodeFlags_None;
        const bool open = ImGui::CollapsingHeader(headerLabel.c_str(), defaultOpen | ImGuiTreeNodeFlags_AllowOverlap);
        if (pEnabled)
        {
            const float headerY = ImGui::GetItemRectMin().y;
            const float headerHeight = ImGui::GetItemRectSize().y;
            const ImVec2 cursorAfterHeader = ImGui::GetCursorScreenPos();
            ImGui::SetCursorScreenPos(ImVec2(ImGui::GetWindowPos().x + headerStartX +
                                                 ImGui::GetTreeNodeToLabelSpacing() - ImGui::GetScrollX(),
                                             headerY + (headerHeight - ImGui::GetFontSize()) * 0.5f));
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(style.FramePadding.x, 0.0f));
            bool enabled = *pEnabled;
            if (ImGui::Checkbox("##ModuleEnabled", &enabled))
            {
                grid.m_pEditor->SaveState();
                *pEnabled = enabled;
                grid.m_Changed = true;
            }
            ImGui::PopStyleVar();
            ImGui::SetCursorScreenPos(cursorAfterHeader);
        }
        if (open)
        {
            ImGui::BeginDisabled(pEnabled && !*pEnabled);
            if (BeginPropertyGrid("##Module"))
            {
                return true;
            }
            ImGui::EndDisabled();
        }
        ImGui::PopID();
        return false;
    }

    void EndParticleModule()
    {
        ImGui::EndTable();
        ImGui::EndDisabled();
        ImGui::PopID();
    }

    bool DrawRandomModeButton(SPropertyGrid& grid, const char* pConstantLabel, const char* pRandomLabel, bool& random)
    {
        bool changed = false;
        if (ImGui::ArrowButton("##mode", ImGuiDir_Down))
        {
            ImGui::OpenPopup("##mode_popup");
        }
        if (ImGui::BeginPopup("##mode_popup"))
        {
            for (const bool option : { false, true })
            {
                if (ImGui::MenuItem(option ? pRandomLabel : pConstantLabel, nullptr, random == option) &&
                    random != option)
                {
                    grid.m_pEditor->SaveState();
                    random = option;
                    grid.m_Changed = true;
                    changed = true;
                }
            }
            ImGui::EndPopup();
        }
        return changed;
    }

    void PropertyParticleRange(SPropertyGrid& grid, const char* pLabel, quark::SParticleRange& range, float speed,
                               float minValue, float maxValue)
    {
        PropertyLabel(pLabel, 0);
        ImGui::PushID(pLabel);
        const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
        const float available = ImGui::GetContentRegionAvail().x - ImGui::GetFrameHeight() - spacing;
        const int fieldCount = range.m_Random ? 2 : 1;
        const float fieldWidth = std::max(
            24.0f, (available - spacing * static_cast<float>(fieldCount - 1)) / static_cast<float>(fieldCount));
        float* apValues[] = { &range.m_Min, &range.m_Max };
        for (int field = 0; field < fieldCount; ++field)
        {
            ImGui::PushID(field);
            ImGui::SetNextItemWidth(fieldWidth);
            float edited = *apValues[field];
            if (ImGui::DragFloat("##value", &edited, speed, minValue, maxValue, "%g"))
            {
                *apValues[field] = std::clamp(edited, minValue, maxValue);
                grid.m_Changed = true;
            }
            if (ImGui::IsItemActivated())
            {
                grid.m_pEditor->SaveState();
            }
            ImGui::PopID();
            ImGui::SameLine(0.0f, spacing);
        }
        const float constant = range.m_Min;
        if (DrawRandomModeButton(grid, lang.Word("constant"), lang.Word("random_between_two_constants"),
                                 range.m_Random) &&
            range.m_Random)
        {
            range.m_Max = constant;
        }
        ImGui::PopID();
    }

    void PropertyParticleColor(SPropertyGrid& grid, const char* pLabel, quark::SParticleColorRange& range)
    {
        PropertyColor(grid, pLabel, range.m_Min);
        if (range.m_Random)
        {
            PropertyColor(grid, "##second_color", range.m_Max);
        }
        PropertyLabel("", 0);
        ImGui::PushID("ColorMode");
        int mode = range.m_Random ? 1 : 0;
        const char* const apModes[] = { lang.Word("color"), lang.Word("random_between_two_colors") };
        if (ImGui::Combo("##mode", &mode, apModes, IM_ARRAYSIZE(apModes)) && (mode == 1) != range.m_Random)
        {
            grid.m_pEditor->SaveState();
            range.m_Random = mode == 1;
            grid.m_Changed = true;
        }
        ImGui::PopID();
    }

    void DrawParticleMain(SPropertyGrid& grid, quark::SParticleMainModule& main)
    {
        using namespace quark::particles;
        if (!BeginParticleModule(grid, lang.Word("main"), nullptr, true))
        {
            return;
        }
        PropertyFloat(grid, lang.Word("duration"), main.m_Duration, 0.05f, MIN_DURATION, MAX_DURATION);
        PropertyCheckbox(grid, lang.Word("looping"), main.m_Loop);
        ImGui::BeginDisabled(!main.m_Loop);
        PropertyCheckbox(grid, lang.Word("prewarm"), main.m_Prewarm);
        ImGui::EndDisabled();
        ImGui::BeginDisabled(main.m_Loop && main.m_Prewarm);
        PropertyParticleRange(grid, lang.Word("start_delay"), main.m_StartDelay, 0.05f, 0.0f, MAX_LIFETIME);
        ImGui::EndDisabled();
        PropertyParticleRange(grid, lang.Word("start_lifetime"), main.m_StartLifetime, 0.05f, 0.0f, MAX_LIFETIME);
        PropertyParticleRange(grid, lang.Word("start_speed"), main.m_StartSpeed, 0.05f, -VALUE_LIMIT, VALUE_LIMIT);
        PropertyParticleRange(grid, lang.Word("start_size"), main.m_StartSize, 0.01f, 0.0f, VALUE_LIMIT);
        PropertyParticleRange(grid, lang.Word("start_rotation"), main.m_StartRotation, 1.0f, -VALUE_LIMIT, VALUE_LIMIT);
        PropertyParticleColor(grid, lang.Word("start_color"), main.m_StartColor);
        PropertyFloat(grid, lang.Word("gravity_modifier"), main.m_GravityModifier, 0.01f, -VALUE_LIMIT, VALUE_LIMIT);
        PropertyEnum(grid, lang.Word("simulation_space"), main.m_SimulationSpace,
                     TranslatedNames(A_SIMULATION_SPACE_KEYS).data(), IM_ARRAYSIZE(A_SIMULATION_SPACE_KEYS));
        PropertyFloat(grid, lang.Word("simulation_speed"), main.m_SimulationSpeed, 0.01f, 0.0f, MAX_SIMULATION_SPEED);
        PropertyCheckbox(grid, lang.Word("play_on_awake"), main.m_PlayOnAwake);
        PropertyInt(grid, lang.Word("max_particles"), main.m_MaxParticles, 0, MAX_PARTICLE_LIMIT);
        PropertyCheckbox(grid, lang.Word("auto_random_seed"), main.m_AutoRandomSeed);
        if (!main.m_AutoRandomSeed)
        {
            PropertyInt(grid, lang.Word("random_seed"), main.m_RandomSeed, 0, 1000000000);
        }
        EndParticleModule();
    }

    void DrawParticleBursts(SPropertyGrid& grid, std::vector<quark::SParticleBurst>& vBursts)
    {
        using namespace quark::particles;
        int removed = -1;
        for (size_t i = 0; i < vBursts.size(); ++i)
        {
            quark::SParticleBurst& burst = vBursts[i];
            ImGui::PushID(static_cast<int>(i));
            PropertyLabel(TextFormat(lang.Word("burst_n"), static_cast<int>(i + 1)), 0);
            if (ImGui::Button(lang.Word("remove")))
            {
                removed = static_cast<int>(i);
            }
            PropertyFloat(grid, lang.Word("time"), burst.m_Time, 0.01f, 0.0f, MAX_DURATION, 1);
            PropertyInt(grid, lang.Word("count"), burst.m_Count, 0, MAX_PARTICLE_LIMIT, 1);
            PropertyInt(grid, lang.Word("cycles"), burst.m_Cycles, 1, MAX_BURST_CYCLES, 1);
            PropertyFloat(grid, lang.Word("interval"), burst.m_Interval, 0.01f, MIN_BURST_INTERVAL, MAX_DURATION, 1);
            PropertySlider(grid, lang.Word("probability"), burst.m_Probability, 0.0f, 1.0f, 1);
            ImGui::PopID();
        }
        if (removed >= 0)
        {
            grid.m_pEditor->SaveState();
            vBursts.erase(vBursts.begin() + removed);
            grid.m_Changed = true;
        }
        PropertyLabel(lang.Word("bursts"), 0);
        ImGui::BeginDisabled(vBursts.size() >= static_cast<size_t>(MAX_BURST_COUNT));
        if (ImGui::Button(lang.Word("add_burst"), ImVec2(-FLT_MIN, 0.0f)))
        {
            grid.m_pEditor->SaveState();
            vBursts.emplace_back();
            grid.m_Changed = true;
        }
        ImGui::EndDisabled();
    }

    void DrawParticleShape(SPropertyGrid& grid, quark::SParticleShapeModule& shape)
    {
        using quark::EParticleShape;
        using quark::particles::VALUE_LIMIT;
        if (!BeginParticleModule(grid, lang.Word("shape"), &shape.m_Enabled))
        {
            return;
        }
        const char* const apShapes[] = { lang.Word("sphere"), lang.Word("hemisphere_2"), lang.Word("cone"),
                                         lang.Word("box"),    lang.Word("circle"),       lang.Word("edge") };
        PropertyEnum(grid, lang.Word("shape"), shape.m_Shape, apShapes, IM_ARRAYSIZE(apShapes));
        const bool isBox = shape.m_Shape == EParticleShape::BOX;
        const bool isEdge = shape.m_Shape == EParticleShape::EDGE;
        if (shape.m_Shape == EParticleShape::CONE)
        {
            PropertySlider(grid, lang.Word("angle"), shape.m_Angle, 0.0f, 90.0f);
        }
        if (!isBox)
        {
            PropertyFloat(grid, lang.Word("radius"), shape.m_Radius, 0.01f, 0.0f, VALUE_LIMIT);
        }
        if (!isBox && !isEdge)
        {
            PropertySlider(grid, lang.Word("radius_thickness"), shape.m_RadiusThickness, 0.0f, 1.0f);
        }
        if (shape.m_Shape == EParticleShape::CONE || shape.m_Shape == EParticleShape::CIRCLE)
        {
            PropertySlider(grid, lang.Word("arc"), shape.m_Arc, 0.0f, 360.0f);
        }
        PropertyVec3(grid, lang.Word("position"), shape.m_Position, 0.01f);
        PropertyVec3(grid, lang.Word("rotation"), shape.m_Rotation, 1.0f);
        PropertyVec3(grid, lang.Word("scale"), shape.m_Scale, 0.01f);
        PropertySlider(grid, lang.Word("randomize_direction"), shape.m_RandomizeDirection, 0.0f, 1.0f);
        EndParticleModule();
    }

    void PropertyParticleCurve(SPropertyGrid& grid, const char* pLabel, quark::SParticleCurve& curve)
    {
        PropertyLabel(pLabel, 0);
        const SCurveWidgetResult result = CCurveWidgets::EditCurve(pLabel, curve);
        if (result.m_Started)
        {
            grid.m_pEditor->SaveState();
        }
        if (result.m_Changed)
        {
            curve.m_vKeys = result.m_vCurveKeys;
            grid.m_Changed = true;
        }
        PropertyFloat(grid, lang.Word("multiplier"), curve.m_Multiplier, 0.01f, 0.0f, quark::particles::VALUE_LIMIT, 1);
        PropertyCheckbox(grid, lang.Word("smooth"), curve.m_Smooth, 1);
    }

    void DrawParticleLifetimeModules(SPropertyGrid& grid, quark::SParticleSettings& settings)
    {
        using namespace quark::particles;
        if (BeginParticleModule(grid, lang.Word("velocity_over_lifetime"), &settings.m_Velocity.m_Enabled))
        {
            PropertyVec3(grid, lang.Word("linear"), settings.m_Velocity.m_Linear, 0.01f);
            PropertyEnum(grid, lang.Word("space"), settings.m_Velocity.m_Space,
                         TranslatedNames(A_SIMULATION_SPACE_KEYS).data(), IM_ARRAYSIZE(A_SIMULATION_SPACE_KEYS));
            PropertyFloat(grid, lang.Word("drag"), settings.m_Velocity.m_Drag, 0.01f, 0.0f, VALUE_LIMIT);
            PropertyParticleCurve(grid, lang.Word("speed_modifier"), settings.m_Velocity.m_SpeedModifier);
            EndParticleModule();
        }
        if (BeginParticleModule(grid, lang.Word("color_over_lifetime"), &settings.m_ColorOverLifetime.m_Enabled))
        {
            PropertyLabel(lang.Word("color"), 0);
            std::vector<quark::SParticleColorKey>& vKeys = settings.m_ColorOverLifetime.m_vKeys;
            const SCurveWidgetResult result = CCurveWidgets::EditGradient("Gradient", vKeys);
            if (result.m_Started)
            {
                grid.m_pEditor->SaveState();
            }
            if (result.m_Changed)
            {
                vKeys = result.m_vColorKeys;
                grid.m_Changed = true;
            }
            EndParticleModule();
        }
        if (BeginParticleModule(grid, lang.Word("size_over_lifetime"), &settings.m_SizeOverLifetime.m_Enabled))
        {
            PropertyParticleCurve(grid, lang.Word("size"), settings.m_SizeOverLifetime.m_Curve);
            EndParticleModule();
        }
        if (BeginParticleModule(grid, lang.Word("rotation_over_lifetime"), &settings.m_RotationOverLifetime.m_Enabled))
        {
            PropertyParticleRange(grid, lang.Word("angular_velocity"),
                                  settings.m_RotationOverLifetime.m_AngularVelocity, 1.0f, -VALUE_LIMIT, VALUE_LIMIT);
            EndParticleModule();
        }
        if (BeginParticleModule(grid, lang.Word("texture_sheet_animation"), &settings.m_TextureSheet.m_Enabled))
        {
            PropertyInt(grid, lang.Word("tiles_x"), settings.m_TextureSheet.m_TilesX, 1, MAX_SHEET_TILES);
            PropertyInt(grid, lang.Word("tiles_y"), settings.m_TextureSheet.m_TilesY, 1, MAX_SHEET_TILES);
            PropertyFloat(grid, lang.Word("cycles"), settings.m_TextureSheet.m_Cycles, 0.05f, 0.0f, MAX_RATE);
            PropertyCheckbox(grid, lang.Word("random_start_frame"), settings.m_TextureSheet.m_RandomStartFrame);
            EndParticleModule();
        }
    }

    void DrawParticleRenderer(SPropertyGrid& grid, quark::SParticleRendererModule& renderer)
    {
        using quark::particles::VALUE_LIMIT;
        if (!BeginParticleModule(grid, lang.Word("renderer"), &renderer.m_Enabled))
        {
            return;
        }
        const char* const apRenderModes[] = { lang.Word("billboard"), lang.Word("stretched_billboard"),
                                              lang.Word("horizontal_billboard"), lang.Word("vertical_billboard") };
        const char* const apBlendModes[] = { lang.Word("alpha"), lang.Word("additive") };
        const char* const apSortModes[] = { lang.Word("none"), lang.Word("by_distance"), lang.Word("oldest_in_front"),
                                            lang.Word("youngest_in_front") };
        PropertyEnum(grid, lang.Word("render_mode"), renderer.m_RenderMode, apRenderModes, IM_ARRAYSIZE(apRenderModes));
        if (renderer.m_RenderMode == quark::EParticleRenderMode::STRETCHED_BILLBOARD)
        {
            PropertyFloat(grid, lang.Word("speed_scale"), renderer.m_SpeedScale, 0.01f, 0.0f, VALUE_LIMIT);
            PropertyFloat(grid, lang.Word("length_scale"), renderer.m_LengthScale, 0.01f, 0.0f, VALUE_LIMIT);
        }
        PropertyTexture(grid, lang.Word("texture"), renderer.m_Texture, lang.Word("default_particle"));
        PropertyEnum(grid, lang.Word("blending"), renderer.m_BlendMode, apBlendModes, IM_ARRAYSIZE(apBlendModes));
        PropertyEnum(grid, lang.Word("sort_mode"), renderer.m_SortMode, apSortModes, IM_ARRAYSIZE(apSortModes));
        PropertySortingLayer(grid, renderer.m_SortingLayerId, renderer.m_OrderInLayer);
        EndParticleModule();
    }
} // anonymous

void CComponentUIHelper::DrawParticleSystemComponent(CEditor& editor, CEntity& entity,
                                                     CParticleSystemComponent* pParticles)
{
    if (!pParticles)
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    quark::SParticleSettings& settings = pParticles->m_Settings;
    DrawParticleMain(grid, settings.m_Main);
    if (BeginParticleModule(grid, lang.Word("emission"), &settings.m_Emission.m_Enabled))
    {
        PropertyFloat(grid, lang.Word("rate_over_time"), settings.m_Emission.m_RateOverTime, 0.1f, 0.0f,
                      quark::particles::MAX_RATE);
        PropertyFloat(grid, lang.Word("rate_over_distance"), settings.m_Emission.m_RateOverDistance, 0.1f, 0.0f,
                      quark::particles::MAX_RATE);
        DrawParticleBursts(grid, settings.m_Emission.m_vBursts);
        EndParticleModule();
    }
    DrawParticleShape(grid, settings.m_Shape);
    DrawParticleLifetimeModules(grid, settings);
    DrawParticleRenderer(grid, settings.m_Renderer);
    if (grid.m_Changed)
    {
        quark::particles::Sanitize(settings);
        editor.m_Ui.m_ParticlePreview.Resimulate(editor);
        editor.m_SceneDirty = true;
    }
}
