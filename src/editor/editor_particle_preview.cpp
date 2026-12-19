#include "editor/editor_particle_preview.h"

#include "component.h"
#include "editor/editor.h"
#include "editor/editor_state.h"
#include "engine/particle_emitter.h"
#include "engine/particle_geometry.h"
#include "engine/transform.h"
#include "entity.h"
#include "imgui.h"
#include "language_manager.h"
#include "scene.h"

#include <algorithm>
#include <cstddef>
#include <vector>

namespace
{
    constexpr int MAX_HIERARCHY_DEPTH = 64;
    constexpr Color SHAPE_COLOR = { 120, 200, 255, 255 };

    bool IsInSelectedHierarchy(const CScene& scene, int entityIndex)
    {
        int current = entityIndex;
        for (int depth = 0; depth < MAX_HIERARCHY_DEPTH; ++depth)
        {
            if (current < 0 || current >= static_cast<int>(scene.m_vEntities.size()))
            {
                return false;
            }
            if (scene.IsSelected(current))
            {
                return true;
            }
            current = scene.m_vEntities[static_cast<size_t>(current)].m_ParentId;
        }
        return false;
    }

    CParticleSystemComponent* FindParticleSystem(CEditor& editor, int entityIndex)
    {
        std::vector<CEntity>& vEntities = editor.m_Scene.m_vEntities;
        return entityIndex >= 0 && entityIndex < static_cast<int>(vEntities.size())
            ? vEntities[static_cast<size_t>(entityIndex)].Get<CParticleSystemComponent>()
            : nullptr;
    }
} // anonymous

void CParticlePreview::Update(CEditor& editor, float deltaTime)
{
    if (editor.m_IsPlaying)
    {
        m_vEntities.clear();
        m_Selected = -1;
        m_Stopped = false;
        return;
    }
    CScene& scene = editor.m_Scene;
    if (scene.m_Selected != m_Selected)
    {
        m_Selected = scene.m_Selected;
        m_Stopped = false;
    }
    m_vEntities.clear();
    for (int i = 0; i < static_cast<int>(scene.m_vEntities.size()); ++i)
    {
        CParticleSystemComponent* pComponent = FindParticleSystem(editor, i);
        if (!pComponent)
        {
            continue;
        }
        if (!pComponent->m_Enabled || !IsInSelectedHierarchy(scene, i))
        {
            pComponent->ResetEmitter();
            continue;
        }
        m_vEntities.push_back(i);
        if (m_Stopped)
        {
            pComponent->ResetEmitter();
            continue;
        }
        if (!pComponent->GetEmitter())
        {
            pComponent->EnsureEmitter().Play(pComponent->m_Settings);
        }
        pComponent->EnsureEmitter().Update(pComponent->m_Settings, quark::ComposeWorld(scene, i),
                                           editor.m_BuildSettings.m_Gravity, deltaTime);
    }
}

void CParticlePreview::Restart(CEditor& editor)
{
    m_Stopped = false;
    for (const int entityIndex : m_vEntities)
    {
        if (CParticleSystemComponent* pComponent = FindParticleSystem(editor, entityIndex))
        {
            pComponent->ResetEmitter();
        }
    }
}

bool CParticlePreview::IsPaused(const CEditor& editor) const
{
    return std::any_of(
        m_vEntities.begin(), m_vEntities.end(),
        [&editor](int entityIndex)
        {
            const CParticleSystemComponent* pComponent =
                editor.m_Scene.m_vEntities[static_cast<size_t>(entityIndex)].Get<CParticleSystemComponent>();
            return pComponent && pComponent->GetEmitter() && pComponent->GetEmitter()->IsPaused();
        });
}

void CParticlePreview::DrawGizmos(const CEditor& editor) const
{
    const CScene& scene = editor.m_Scene;
    std::vector<Vec3> vPoints;
    for (int i = 0; i < static_cast<int>(scene.m_vEntities.size()); ++i)
    {
        const CParticleSystemComponent* pComponent =
            scene.m_vEntities[static_cast<size_t>(i)].Get<CParticleSystemComponent>();
        if (pComponent && pComponent->m_Enabled && pComponent->m_Settings.m_Shape.m_Enabled && scene.IsSelected(i))
        {
            quark::particles::BuildShapeLines(pComponent->m_Settings.m_Shape, quark::ComposeWorld(scene, i), vPoints);
        }
    }
    for (size_t i = 0; i + 1 < vPoints.size(); i += 2)
    {
        DrawLine3D(vPoints[i], vPoints[i + 1], SHAPE_COLOR);
    }
}

void CParticlePreview::DrawOverlay(CEditor& editor, const CViewportState& viewport)
{
    const bool valid = std::all_of(m_vEntities.begin(), m_vEntities.end(),
                                   [&editor](int entityIndex)
                                   {
                                       return FindParticleSystem(editor, entityIndex) != nullptr;
                                   });
    if (editor.m_IsPlaying || m_vEntities.empty() || !valid)
    {
        return;
    }
    const ImGuiStyle& style = ImGui::GetStyle();
    const float fontSize = ImGui::GetFontSize();
    const ImVec2 size(fontSize * 15.0f,
                      ImGui::GetTextLineHeightWithSpacing() * 3.0f + ImGui::GetFrameHeightWithSpacing() + 18.0f);
    if (viewport.m_WindowSize.x < size.x + 40.0f || viewport.m_WindowSize.y < size.y + 40.0f)
    {
        return;
    }
    const CViewportState& cameraPreview = editor.m_Ui.m_CameraPreview;
    const float cameraPreviewHeight =
        cameraPreview.m_Visible ? cameraPreview.m_WindowSize.y + ImGui::GetTextLineHeight() + 16.0f : 0.0f;
    ImGui::SetCursorScreenPos(
        ImVec2(viewport.m_WindowPos.x + viewport.m_WindowSize.x - size.x - 10.0f,
               viewport.m_WindowPos.y + viewport.m_WindowSize.y - size.y - 10.0f - cameraPreviewHeight));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(18, 20, 26, 235));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 4.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 8.0f));
    if (ImGui::BeginChild("##ParticlePreview", size, ImGuiChildFlags_Borders,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
    {
        int particleCount = 0;
        float time = 0.0f;
        for (const int entityIndex : m_vEntities)
        {
            if (const quark::CParticleEmitter* pEmitter = FindParticleSystem(editor, entityIndex)->GetEmitter())
            {
                particleCount += static_cast<int>(pEmitter->GetParticles().size());
                time = std::max(time, pEmitter->GetTime());
            }
        }
        ImGui::TextUnformatted(CLanguageManager::Get().Word("particle_effect"));
        const float buttonWidth = (ImGui::GetContentRegionAvail().x - style.ItemSpacing.x * 2.0f) / 3.0f;
        const bool paused = IsPaused(editor);
        ImGui::PushID("particles");
        if (ImGui::Button(paused || m_Stopped ? CLanguageManager::Get().Word("play")
                                              : CLanguageManager::Get().Word("pause"),
                          ImVec2(buttonWidth, 0.0f)))
        {
            m_Stopped = false;
            for (const int entityIndex : m_vEntities)
            {
                CParticleSystemComponent* pComponent = FindParticleSystem(editor, entityIndex);
                if (quark::CParticleEmitter* pEmitter = pComponent->GetEmitter())
                {
                    if (paused)
                    {
                        pEmitter->Play(pComponent->m_Settings);
                    }
                    else
                    {
                        pEmitter->Pause();
                    }
                }
            }
        }
        ImGui::SameLine();
        if (ImGui::Button(CLanguageManager::Get().Word("restart"), ImVec2(buttonWidth, 0.0f)))
        {
            Restart(editor);
        }
        ImGui::SameLine();
        if (ImGui::Button(CLanguageManager::Get().Word("stop"), ImVec2(buttonWidth, 0.0f)))
        {
            Restart(editor);
            m_Stopped = true;
        }
        ImGui::PopID();
        ImGui::Text(CLanguageManager::Get().Word("playback_time_n"), time);
        ImGui::Text(CLanguageManager::Get().Word("particles_n"), particleCount);
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
}
