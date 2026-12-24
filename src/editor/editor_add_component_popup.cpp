#include "editor/editor_components_ui.h"

#include "tex.h"
#include "editor/editor_component_widgets.h"
#include "scripting/script_component.h"
#include "scripting/script_engine.h"
#include "imgui.h"
#include "models.h"
#include "entity.h"
#include "editor/editor.h"
#include "language_manager.h"

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#define lang CLanguageManager::Get()

using namespace component_widgets;

namespace
{
    struct SAddComponentEntry
    {
        std::string m_Category;
        std::string m_Label;
        std::string m_TypeName;
        std::string m_ScriptClass;
        bool m_RequiresRect = false;
        bool m_Available = true;
    };

    std::vector<SAddComponentEntry> BuildAddComponentEntries(CEditor& editor, CComponentManager& components)
    {
        struct SBuiltInEntry
        {
            const char* m_pCategory;
            const char* m_pLabel;
            const char* m_pTypeName;
            bool m_RequiresRect;
        };
        const SBuiltInEntry aBuiltIns[] = {
            { "", "Mesh", "Mesh", false },
            { "", lang.Word("material"), "Material", false },
            { "physics", lang.Word("collision"), "Collision", false },
            { "physics", "Rigidbody", "Rigidbody", false },
            { "physics_2d", "Rigidbody 2D", "Rigidbody 2D", false },
            { "physics_2d", "Box Collider 2D", "Box Collider 2D", false },
            { "physics_2d", "Circle Collider 2D", "Circle Collider 2D", false },
            { "physics_2d", "Tilemap Collider 2D", "Tilemap Collider 2D", false },
            { "rendering", "Sprite Renderer", "Sprite Renderer", false },
            { "rendering", "Tilemap", "Tilemap", false },
            { "rendering", "Light 2D", "Light 2D", false },
            { "rendering", "Shadow Caster 2D", "Shadow Caster 2D", false },
            { "animation", "Animator", "Animator", false },
            { "rendering", "Camera", "Camera", false },
            { "rendering", lang.Word("light"), "Light", false },
            { "rendering", lang.Word("text"), "3D Text", false },
            { "rendering", "Pixel Perfect Camera", "Pixel Perfect Camera", false },
            { "audio", "Audio Source", "Audio Source", false },
            { "audio", "Audio Listener", "Audio Listener", false },
            { "effects", "Particle System", "Particle System", false },
            { "ui", "Canvas", "Canvas", false },
            { "ui", "Canvas Scaler", "Canvas Scaler", false },
            { "ui", "Rect Transform", "Rect Transform", true },
            { "ui", "Image", "Image", true },
            { "ui", "Panel", "Panel", true },
            { "ui", "Text", "Text", true },
            { "ui", "Button", "Button", true },
            { "ui", "Toggle", "Toggle", true },
            { "ui", "Toggle Group", "Toggle Group", false },
            { "ui", "Slider", "Slider", true },
            { "ui", "Input Field", "Input Field", true },
            { "ui", "Dropdown", "Dropdown", true },
            { "ui", "Scroll View", "Scroll View", true },
            { "ui", "Progress Bar", "Progress Bar", true },
            { "ui", "Mask", "Mask", true },
            { "ui", "Rect Mask 2D", "Rect Mask 2D", true },
            { "ui", "Canvas Group", "Canvas Group", false },
            { "ui_effects", "Shadow", "Shadow", true },
            { "ui_effects", "Outline", "Outline", true },
            { "layout", "Horizontal Layout Group", "Horizontal Layout Group", true },
            { "layout", "Vertical Layout Group", "Vertical Layout Group", true },
            { "layout", "Grid Layout Group", "Grid Layout Group", true },
            { "layout", "Layout Element", "Layout Element", true },
            { "layout", "Content Size Fitter", "Content Size Fitter", true },
            { "layout", "Aspect Ratio Fitter", "Aspect Ratio Fitter", true },
            { "event", "Graphic Raycaster", "Graphic Raycaster", false },
            { "event", "Event Trigger", "Event Trigger", false },
        };
        std::vector<SAddComponentEntry> vEntries;
        for (const SBuiltInEntry& builtIn : aBuiltIns)
        {
            SAddComponentEntry entry;
            entry.m_Category = *builtIn.m_pCategory ? lang.Word(builtIn.m_pCategory) : "";
            entry.m_Label = builtIn.m_pLabel;
            entry.m_TypeName = builtIn.m_pTypeName;
            entry.m_RequiresRect = builtIn.m_RequiresRect;
            const std::shared_ptr<IComponent> pProbe = editor.m_ComponentFactories.Create(builtIn.m_pTypeName);
            entry.m_Available = pProbe && !components.HasComponentOfType(pProbe->GetType());
            vEntries.push_back(entry);
        }
        const CScriptComponent* pScript = components.GetScript();
        const bool canAddScript = !pScript || pScript->m_ScriptName.empty();
        for (const quark::script::SParsedScriptInfo& info : quark::script::CScriptEngine::Get().GetAvailableScripts())
        {
            SAddComponentEntry entry;
            entry.m_Category = lang.Word("scripts");
            entry.m_Label = info.m_ClassName;
            entry.m_TypeName = "Script";
            entry.m_ScriptClass = info.m_ClassName;
            entry.m_Available = canAddScript;
            vEntries.push_back(entry);
        }
        return vEntries;
    }

    void AddComponentFromEntry(CEditor& editor, CEntity& entity, const SAddComponentEntry& entry)
    {
        CComponentManager* pComponents = entity.GetComponents();
        if (!pComponents || !entry.m_Available)
        {
            return;
        }
        if (!entry.m_ScriptClass.empty())
        {
            const auto& vScripts = quark::script::CScriptEngine::Get().GetAvailableScripts();
            const auto it = std::find_if(vScripts.begin(), vScripts.end(),
                                         [&entry](const quark::script::SParsedScriptInfo& info)
                                         {
                                             return info.m_ClassName == entry.m_ScriptClass;
                                         });
            CScriptComponent* pScript = pComponents->GetScript();
            if (!pScript)
            {
                pComponents->AddComponent(std::make_shared<CScriptComponent>());
                pScript = pComponents->GetScript();
            }
            if (pScript && it != vScripts.end())
            {
                pScript->m_ScriptName = it->m_ClassName;
                pScript->m_ScriptPath = it->m_HeaderPath;
                pScript->SyncWithHeaderFields(it->m_vFields);
            }
        }
        else if (entry.m_TypeName == "Mesh")
        {
            auto pMesh = std::make_shared<CMeshComponent>();
            pComponents->AddComponent(pMesh);
            if (!pComponents->HasComponentOfType(COMPONENT_MATERIAL))
            {
                pComponents->AddComponent(std::make_shared<CMaterialComponent>());
            }
            for (CModelAsset& asset : editor.m_Assets.Models())
            {
                if (asset.m_IsProcedural && asset.m_Type == OBJECT_CUBE)
                {
                    CMeshComponent* pAdded = entity.GetMeshComponent();
                    pAdded->m_Type = OBJECT_CUBE;
                    pAdded->m_pAsset = &asset;
                    pAdded->m_AssetName = asset.m_Name;
                    CModelService::UpdateModel(&entity, editor.m_Text);
                    CEntityTextureService::MarkEntityBoundsDirty(&entity);
                    CEntityTextureService::MarkEntityUVDirty(&entity);
                    CEntityTextureService::StoreUV(&entity);
                    CEntityTextureService::StoreMaterialTextures(&entity);
                    break;
                }
            }
        }
        else if (entry.m_TypeName == "Light")
        {
            auto pLight = std::make_shared<CLightComponent>();
            if (const CTransformComponent* pTransform = entity.GetTransformComponent())
            {
                pLight->m_Light.m_Position = pTransform->m_Position;
            }
            pComponents->AddComponent(pLight);
        }
        else
        {
            std::shared_ptr<IComponent> pCreated = editor.m_ComponentFactories.Create(entry.m_TypeName);
            if (!pCreated)
            {
                return;
            }
            const bool isCanvas = pCreated->GetType() == COMPONENT_CANVAS;
            if (entry.m_RequiresRect || isCanvas)
            {
                pComponents->RemoveMeshAndMaterialForUi(isCanvas);
            }
            if (entry.m_RequiresRect && !pComponents->GetComponentOfType<CUiRectTransformComponent>())
            {
                pComponents->AddComponent(std::make_shared<CUiRectTransformComponent>());
            }
            CComponentUIHelper::PrepareAddedUiComponent(entity, *pCreated);
            if (auto* pCollider = dynamic_cast<CCollider2DComponent*>(pCreated.get()))
            {
                FitColliderToSprite(entity, *pCollider);
            }
            pComponents->AddComponent(pCreated);
        }
        editor.m_SceneDirty = true;
    }

    void AddChosenComponent(CEditor& editor, CEntity& entity, const SAddComponentEntry& entry)
    {
        editor.SaveState();
        AddComponentFromEntry(editor, entity, entry);
    }

    bool FindAvailableEntry(CEditor& editor, CEntity& entity, const std::string& typeName,
                            const std::string& scriptName, SAddComponentEntry& outEntry)
    {
        CComponentManager* pComponents = entity.GetComponents();
        if (!pComponents)
        {
            return false;
        }
        for (const SAddComponentEntry& entry : BuildAddComponentEntries(editor, *pComponents))
        {
            if (entry.m_Available && entry.m_TypeName == typeName && entry.m_ScriptClass == scriptName)
            {
                outEntry = entry;
                return true;
            }
        }
        return false;
    }

    bool DrawAddComponentItem(const SAddComponentEntry& entry, bool selected)
    {
        ImGui::BeginDisabled(!entry.m_Available);
        const bool clicked = ImGui::Selectable(entry.m_Label.c_str(), selected);
        ImGui::EndDisabled();
        return clicked && entry.m_Available;
    }
} // anonymous

void CComponentUIHelper::DrawAddComponentPopup(CEditor& editor, CEntity& entity)
{
    CComponentManager* pComponents = entity.GetComponents();
    if (!pComponents)
    {
        return;
    }
    SInspectorUiState& state = editor.m_Ui.m_Inspector;
    if (ImGui::IsWindowAppearing())
    {
        state.m_aComponentSearch[0] = '\0';
        state.m_ComponentSearchSelection = 0;
        quark::script::CScriptEngine::Get().RefreshAvailableScripts(editor.m_ProjectPath);
        ImGui::SetKeyboardFocusHere();
    }
    ImGui::SetNavCursorVisible(false);
    ImGui::SetNextItemWidth(260.0f);
    if (ImGui::InputTextWithHint("##ComponentSearch", lang.Word("search_hint"), state.m_aComponentSearch,
                                 sizeof(state.m_aComponentSearch)))
    {
        state.m_ComponentSearchSelection = 0;
    }
    ImGui::Separator();

    const std::vector<SAddComponentEntry> vEntries = BuildAddComponentEntries(editor, *pComponents);
    const std::string query = ToLowerAscii(state.m_aComponentSearch);
    if (query.empty())
    {
        std::vector<std::string> vCategories;
        for (const SAddComponentEntry& entry : vEntries)
        {
            if (entry.m_Category.empty())
            {
                if (DrawAddComponentItem(entry, false))
                {
                    AddChosenComponent(editor, entity, entry);
                    ImGui::CloseCurrentPopup();
                }
            }
            else
            {
                const std::string root = entry.m_Category.substr(0, entry.m_Category.find('/'));
                if (std::find(vCategories.begin(), vCategories.end(), root) == vCategories.end())
                {
                    vCategories.push_back(root);
                }
            }
        }
        for (const std::string& category : vCategories)
        {
            if (!ImGui::BeginMenu(category.c_str()))
            {
                continue;
            }
            std::vector<std::string> vSubMenus;
            for (const SAddComponentEntry& entry : vEntries)
            {
                if (entry.m_Category == category)
                {
                    if (DrawAddComponentItem(entry, false))
                    {
                        AddChosenComponent(editor, entity, entry);
                        ImGui::CloseCurrentPopup();
                    }
                }
                else if (entry.m_Category.rfind(category + "/", 0) == 0)
                {
                    const std::string subMenu = entry.m_Category.substr(category.size() + 1);
                    if (std::find(vSubMenus.begin(), vSubMenus.end(), subMenu) == vSubMenus.end())
                    {
                        vSubMenus.push_back(subMenu);
                    }
                }
            }
            for (const std::string& subMenu : vSubMenus)
            {
                if (!ImGui::BeginMenu(subMenu.c_str()))
                {
                    continue;
                }
                for (const SAddComponentEntry& entry : vEntries)
                {
                    if (entry.m_Category == category + "/" + subMenu && DrawAddComponentItem(entry, false))
                    {
                        AddChosenComponent(editor, entity, entry);
                        ImGui::CloseCurrentPopup();
                    }
                }
                ImGui::EndMenu();
            }
            if (category == lang.Word("scripts") && quark::script::CScriptEngine::Get().GetAvailableScripts().empty())
            {
                ImGui::TextDisabled("%s", lang.Word("no_scripts"));
            }
            ImGui::EndMenu();
        }
        return;
    }

    std::vector<const SAddComponentEntry*> vMatches;
    std::vector<const SAddComponentEntry*> vContains;
    for (const SAddComponentEntry& entry : vEntries)
    {
        const std::string label = ToLowerAscii(entry.m_Label);
        const size_t found = label.find(query);
        if (found == 0)
        {
            vMatches.push_back(&entry);
        }
        else if (found != std::string::npos)
        {
            vContains.push_back(&entry);
        }
    }
    vMatches.insert(vMatches.end(), vContains.begin(), vContains.end());
    std::stable_partition(vMatches.begin(), vMatches.end(),
                          [](const SAddComponentEntry* pEntry)
                          {
                              return pEntry->m_Available;
                          });
    if (vMatches.empty())
    {
        ImGui::TextDisabled("%s", lang.Word("no_results"));
        return;
    }
    const int lastIndex = static_cast<int>(vMatches.size()) - 1;
    bool selectionMoved = false;
    if (ImGui::IsKeyPressed(ImGuiKey_DownArrow))
    {
        ++state.m_ComponentSearchSelection;
        selectionMoved = true;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_UpArrow))
    {
        --state.m_ComponentSearchSelection;
        selectionMoved = true;
    }
    state.m_ComponentSearchSelection = std::clamp(state.m_ComponentSearchSelection, 0, lastIndex);
    if (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter))
    {
        AddChosenComponent(editor, entity, *vMatches[static_cast<size_t>(state.m_ComponentSearchSelection)]);
        ImGui::CloseCurrentPopup();
        return;
    }
    const float resultsHeight =
        std::min(320.0f, ImGui::GetFrameHeightWithSpacing() * static_cast<float>(vMatches.size()));
    ImGui::BeginChild("##ComponentResults", ImVec2(260.0f, resultsHeight));
    for (int i = 0; i <= lastIndex; ++i)
    {
        const SAddComponentEntry& entry = *vMatches[static_cast<size_t>(i)];
        ImGui::PushID(i);
        const bool selected = i == state.m_ComponentSearchSelection;
        if (DrawAddComponentItem(entry, selected))
        {
            AddChosenComponent(editor, entity, entry);
            ImGui::CloseCurrentPopup();
        }
        if (selected && selectionMoved)
        {
            ImGui::SetScrollHereY(0.5f);
        }
        if (!entry.m_Category.empty())
        {
            ImGui::SameLine(180.0f);
            ImGui::TextDisabled("%s", entry.m_Category.c_str());
        }
        ImGui::PopID();
    }
    ImGui::EndChild();
}

bool CComponentUIHelper::CanAddComponentByType(CEditor& editor, CEntity& entity, const std::string& typeName,
                                               const std::string& scriptName)
{
    SAddComponentEntry entry;
    return FindAvailableEntry(editor, entity, typeName, scriptName, entry);
}

bool CComponentUIHelper::AddComponentByType(CEditor& editor, CEntity& entity, const std::string& typeName,
                                            const std::string& scriptName)
{
    SAddComponentEntry entry;
    if (!FindAvailableEntry(editor, entity, typeName, scriptName, entry))
    {
        return false;
    }
    AddComponentFromEntry(editor, entity, entry);
    return true;
}
