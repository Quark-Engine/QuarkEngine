#include "editor/editor_components_ui.h"

#include "editor/editor_component_widgets.h"
#include "scripting/script_component.h"
#include "scripting/script_engine.h"
#include "editor/editor_desktop.h"
#include "imgui.h"
#include "entity.h"
#include "editor/editor.h"
#include "language_manager.h"

#include <algorithm>
#include <cfloat>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

#define lang CLanguageManager::Get()

using namespace component_widgets;

void CComponentUIHelper::DrawScriptComponent(CEditor& editor, CEntity& entity, CScriptComponent* pScript)
{
    if (!pScript)
    {
        return;
    }

    auto& scriptEngine = quark::script::CScriptEngine::Get();

    static double s_LastAutoRefreshTime = -10.0;
    static std::unordered_map<std::string, std::filesystem::file_time_type> s_HeaderWriteTimes;
    const double nowTime = GetTime();
    if (scriptEngine.GetAvailableScripts().empty() || (nowTime - s_LastAutoRefreshTime) >= 0.5)
    {
        s_LastAutoRefreshTime = nowTime;
        scriptEngine.RefreshAvailableScripts(editor.m_ProjectPath);
    }

    const auto& vAvailable = scriptEngine.GetAvailableScripts();

    if (!pScript->m_ScriptName.empty())
    {
        std::string headerPath = scriptEngine.FindScriptHeaderPath(pScript->m_ScriptName);
        if (headerPath.empty() && !pScript->m_ScriptPath.empty())
        {
            headerPath = pScript->m_ScriptPath;
        }
        if (!headerPath.empty())
        {
            std::error_code ec;
            const auto writeTime = std::filesystem::last_write_time(headerPath, ec);
            if (!ec)
            {
                const auto it = s_HeaderWriteTimes.find(headerPath);
                const bool needsSync =
                    (it == s_HeaderWriteTimes.end() || it->second != writeTime || pScript->m_vFields.empty());
                if (needsSync)
                {
                    s_HeaderWriteTimes[headerPath] = writeTime;
                    quark::script::SParsedScriptInfo headerInfo;
                    if (quark::script::CScriptHeaderParser::ParseHeader(headerPath, headerInfo))
                    {
                        pScript->SyncWithHeaderFields(headerInfo.m_vFields);
                    }
                }
            }
        }
    }

    auto formatFieldLabel = [](const std::string& rawName) -> std::string
    {
        std::string src = rawName;
        if (src.size() > 2 && src[0] == 'm' && src[1] == '_')
        {
            src = src.substr(2);
        }
        std::string pretty;
        pretty.reserve(src.size() + 8);
        for (size_t i = 0; i < src.size(); ++i)
        {
            const char ch = src[i];
            if (ch == '_')
            {
                if (!pretty.empty() && pretty.back() != ' ')
                {
                    pretty.push_back(' ');
                }
                continue;
            }
            if (i > 0 && ch >= 'A' && ch <= 'Z' && src[i - 1] >= 'a' && src[i - 1] <= 'z')
            {
                pretty.push_back(' ');
            }
            if (pretty.empty() || pretty.back() == ' ')
            {
                pretty.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(ch))));
            }
            else
            {
                pretty.push_back(ch);
            }
        }
        return pretty.empty() ? rawName : pretty;
    };

    std::vector<std::string> vScriptNames;
    vScriptNames.push_back(lang.Word("none_script"));
    int selectedIndex = 0;

    for (size_t i = 0; i < vAvailable.size(); ++i)
    {
        vScriptNames.push_back(vAvailable[i].m_ClassName);
        if (vAvailable[i].m_ClassName == pScript->m_ScriptName)
        {
            selectedIndex = static_cast<int>(i) + 1;
        }
    }

    std::vector<const char*> vScriptNamePtrs;
    vScriptNamePtrs.reserve(vScriptNames.size());
    for (const auto& name : vScriptNames)
    {
        vScriptNamePtrs.push_back(name.c_str());
    }

    bool valueChanged = false;
    const ImGuiTableFlags tableFlags = ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoBordersInBody;
    if (ImGui::BeginTable("##ScriptPropsTable", 2, tableFlags))
    {
        ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthStretch, 0.42f);
        ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch, 0.58f);

        auto drawRowLabel = [](const char* pLabel, bool muted = false)
        {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::AlignTextToFramePadding();
            if (muted)
            {
                ImGui::TextDisabled("%s", pLabel);
            }
            else
            {
                ImGui::TextUnformatted(pLabel);
            }
            ImGui::TableSetColumnIndex(1);
        };

        drawRowLabel(lang.Word("script"), true);
        ImGui::SetNextItemWidth(-FLT_MIN);
        int comboIndex = selectedIndex;
        if (ImGui::Combo("##script_class", &comboIndex, vScriptNamePtrs.data(),
                         static_cast<int>(vScriptNamePtrs.size())))
        {
            editor.SaveState();
            if (comboIndex == 0)
            {
                pScript->m_ScriptName.clear();
                pScript->m_ScriptPath.clear();
                pScript->m_vFields.clear();
            }
            else
            {
                const auto& selectedInfo = vAvailable[comboIndex - 1];
                pScript->m_ScriptName = selectedInfo.m_ClassName;
                pScript->m_ScriptPath = selectedInfo.m_HeaderPath;
                pScript->SyncWithHeaderFields(selectedInfo.m_vFields);
            }
            editor.m_SceneDirty = true;
        }

        if (!pScript->m_ScriptName.empty())
        {
            for (size_t fIdx = 0; fIdx < pScript->m_vFields.size(); ++fIdx)
            {
                auto& field = pScript->m_vFields[fIdx];
                ImGui::PushID(static_cast<int>(fIdx));
                const std::string fieldLabel = formatFieldLabel(field.m_Name);
                drawRowLabel(fieldLabel.c_str());

                switch (field.m_Type)
                {
                    case quark::script::EScriptFieldType::FLOAT:
                    {
                        ImGui::SetNextItemWidth(-FLT_MIN);
                        float val = field.m_FloatValue;
                        if (ImGui::DragFloat("##val", &val, 0.05f, 0.0f, 0.0f, "%g"))
                        {
                            field.m_FloatValue = val;
                            valueChanged = true;
                        }
                        if (ImGui::IsItemActivated())
                        {
                            editor.SaveState();
                        }
                        break;
                    }
                    case quark::script::EScriptFieldType::INT:
                    {
                        ImGui::SetNextItemWidth(-FLT_MIN);
                        int val = field.m_IntValue;
                        if (ImGui::DragInt("##val", &val, 1))
                        {
                            field.m_IntValue = val;
                            valueChanged = true;
                        }
                        if (ImGui::IsItemActivated())
                        {
                            editor.SaveState();
                        }
                        break;
                    }
                    case quark::script::EScriptFieldType::BOOL:
                    {
                        bool val = field.m_BoolValue;
                        if (ImGui::Checkbox("##val", &val))
                        {
                            editor.SaveState();
                            field.m_BoolValue = val;
                            valueChanged = true;
                        }
                        break;
                    }
                    case quark::script::EScriptFieldType::STRING:
                    {
                        ImGui::SetNextItemWidth(-FLT_MIN);
                        char aBuf[256];
                        size_t copied = field.m_StringValue.copy(aBuf, sizeof(aBuf) - 1);
                        aBuf[copied] = '\0';
                        if (ImGui::InputText("##val", aBuf, sizeof(aBuf)))
                        {
                            field.m_StringValue = aBuf;
                            valueChanged = true;
                        }
                        if (ImGui::IsItemActivated())
                        {
                            editor.SaveState();
                        }
                        break;
                    }
                    case quark::script::EScriptFieldType::VEC3:
                    {
                        const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
                        const float labelW = ImGui::CalcTextSize("X").x + 4.0f;
                        const float availW = ImGui::GetContentRegionAvail().x;
                        const float fieldW = std::max(28.0f, (availW - (labelW + spacing) * 3.0f) / 3.0f);
                        float* apCoords[3] = { &field.m_Vec3Value.x, &field.m_Vec3Value.y, &field.m_Vec3Value.z };
                        const char* apAxes[3] = { "X", "Y", "Z" };
                        for (int a = 0; a < 3; ++a)
                        {
                            if (a > 0)
                            {
                                ImGui::SameLine(0.0f, spacing);
                            }
                            ImGui::AlignTextToFramePadding();
                            ImGui::TextUnformatted(apAxes[a]);
                            ImGui::SameLine(0.0f, 3.0f);
                            ImGui::SetNextItemWidth(fieldW);
                            ImGui::PushID(a);
                            if (ImGui::DragFloat("##axis", apCoords[a], 0.05f, 0.0f, 0.0f, "%g"))
                            {
                                valueChanged = true;
                            }
                            if (ImGui::IsItemActivated())
                            {
                                editor.SaveState();
                            }
                            ImGui::PopID();
                        }
                        break;
                    }
                    case quark::script::EScriptFieldType::COLOR:
                    {
                        ImGui::SetNextItemWidth(-FLT_MIN);
                        float aCol[4] = { field.m_ColorValue.r / 255.0f, field.m_ColorValue.g / 255.0f,
                                          field.m_ColorValue.b / 255.0f, field.m_ColorValue.a / 255.0f };
                        if (ImGui::ColorEdit4("##val", aCol))
                        {
                            field.m_ColorValue = {
                                static_cast<unsigned char>(std::clamp(aCol[0] * 255.0f, 0.0f, 255.0f)),
                                static_cast<unsigned char>(std::clamp(aCol[1] * 255.0f, 0.0f, 255.0f)),
                                static_cast<unsigned char>(std::clamp(aCol[2] * 255.0f, 0.0f, 255.0f)),
                                static_cast<unsigned char>(std::clamp(aCol[3] * 255.0f, 0.0f, 255.0f))
                            };
                            valueChanged = true;
                        }
                        break;
                    }
                    case quark::script::EScriptFieldType::ENTITY_REF:
                    {
                        std::string currentLabel = lang.Word("none_entity");
                        if (field.m_EntityIdValue >= 0)
                        {
                            for (const auto& candidate : editor.m_Scene.m_vEntities)
                            {
                                if (candidate.m_Id == field.m_EntityIdValue)
                                {
                                    currentLabel = candidate.m_Name;
                                    break;
                                }
                            }
                        }
                        ImGui::SetNextItemWidth(-FLT_MIN);
                        if (ImGui::BeginCombo("##entity_ref", currentLabel.c_str()))
                        {
                            if (ImGui::Selectable(lang.Word("none_entity"), field.m_EntityIdValue < 0))
                            {
                                editor.SaveState();
                                field.m_EntityIdValue = -1;
                                valueChanged = true;
                            }
                            for (const auto& candidate : editor.m_Scene.m_vEntities)
                            {
                                const std::string itemLabel =
                                    candidate.m_Name + " (#" + std::to_string(candidate.m_Id) + ")";
                                const bool isSelected = (field.m_EntityIdValue == candidate.m_Id);
                                if (ImGui::Selectable(itemLabel.c_str(), isSelected))
                                {
                                    editor.SaveState();
                                    field.m_EntityIdValue = candidate.m_Id;
                                    valueChanged = true;
                                }
                            }
                            ImGui::EndCombo();
                        }
                        if (ImGui::BeginDragDropTarget())
                        {
                            if (const ImGuiPayload* pPayload = ImGui::AcceptDragDropPayload("ENTITY_INDEX"))
                            {
                                if (pPayload->IsDelivery() && pPayload->DataSize == sizeof(int))
                                {
                                    const int droppedIndex = *static_cast<const int*>(pPayload->Data);
                                    if (droppedIndex >= 0 &&
                                        droppedIndex < static_cast<int>(editor.m_Scene.m_vEntities.size()))
                                    {
                                        editor.SaveState();
                                        field.m_EntityIdValue = editor.m_Scene.m_vEntities[droppedIndex].m_Id;
                                        valueChanged = true;
                                    }
                                }
                            }
                            ImGui::EndDragDropTarget();
                        }
                        break;
                    }
                    case quark::script::EScriptFieldType::ASSET_REF:
                    {
                        char aAssetBuf[512] = {};
                        const size_t copied = field.m_AssetPathValue.copy(aAssetBuf, sizeof(aAssetBuf) - 1);
                        aAssetBuf[copied] = '\0';
                        ImGui::SetNextItemWidth(std::max(40.0f, ImGui::GetContentRegionAvail().x - 32.0f));
                        if (ImGui::InputText("##asset_ref_path", aAssetBuf, sizeof(aAssetBuf)))
                        {
                            field.m_AssetPathValue = aAssetBuf;
                            valueChanged = true;
                        }
                        const bool prefabOnly = field.m_AssetFilter == ".prefab";
                        if (prefabOnly && field.m_AssetPathValue.empty() && !ImGui::IsItemActive())
                        {
                            const ImVec2 hintMin = ImGui::GetItemRectMin();
                            ImGui::GetWindowDrawList()->AddText(ImVec2(hintMin.x + ImGui::GetStyle().FramePadding.x,
                                                                       hintMin.y + ImGui::GetStyle().FramePadding.y),
                                                                ImGui::GetColorU32(ImGuiCol_TextDisabled),
                                                                lang.Word("none_prefab"));
                        }
                        const std::filesystem::path& draggedAsset = editor.m_Ui.m_AssetBrowser.m_Drag.m_FilePath;
                        if (editor.m_Ui.m_Layout.m_FileDragging &&
                            ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) &&
                            ImGui::IsMouseReleased(ImGuiMouseButton_Left) && !draggedAsset.empty() &&
                            (field.m_AssetFilter.empty() || draggedAsset.extension() == field.m_AssetFilter))
                        {
                            editor.SaveState();
                            const std::filesystem::path resourceDir =
                                std::filesystem::path(editor.m_ProjectPath) / "resources";
                            const std::string relativeAsset = draggedAsset.lexically_normal()
                                                                  .lexically_relative(resourceDir.lexically_normal())
                                                                  .generic_string();
                            field.m_AssetPathValue = relativeAsset.empty() || relativeAsset.rfind("..", 0) == 0
                                ? draggedAsset.generic_string()
                                : relativeAsset;
                            valueChanged = true;
                        }
                        ImGui::SameLine(0.0f, 4.0f);
                        if (ImGui::Button("...##browse_asset_ref"))
                        {
                            const std::string browsed = prefabOnly
                                ? BrowseForFileDialog("Prefab Files (*.prefab)",
                                                      "Prefab Files (*.prefab)\0*.prefab\0All Files (*.*)\0*.*\0")
                                : BrowseForFileDialog(
                                      "Asset Files (*.prefab;*.png;*.jpg;*.wav;*.ogg;*.obj;*.glb)",
                                      "Asset Files "
                                      "(*.prefab;*.png;*.jpg;*.wav;*.ogg;*.obj;*.glb)\0*.prefab;*.png;*."
                                      "jpg;*.wav;*.ogg;*.obj;*.glb\0All Files (*.*)\0*.*\0");
                            if (!browsed.empty())
                            {
                                editor.SaveState();
                                field.m_AssetPathValue = browsed;
                                valueChanged = true;
                            }
                        }
                        break;
                    }
                }

                ImGui::PopID();
            }
        }

        ImGui::EndTable();
    }

    if (!pScript->m_ScriptName.empty())
    {
        std::string resolvedHeader = scriptEngine.FindScriptHeaderPath(pScript->m_ScriptName);
        if (resolvedHeader.empty())
        {
            resolvedHeader = pScript->m_ScriptPath;
        }
        std::string openTarget = resolvedHeader;
        if (!openTarget.empty())
        {
            std::filesystem::path p(openTarget);
            std::error_code ec;
            const std::filesystem::path cppCandidate = p.parent_path() / (p.stem().string() + ".cpp");
            if (std::filesystem::is_regular_file(cppCandidate, ec) && !ec)
            {
                openTarget = cppCandidate.string();
            }
        }

        ImGui::Spacing();
        ImGui::BeginDisabled(openTarget.empty());
        if (ImGui::Button(lang.Word("open_in_editor")))
        {
            if (CDesktopIntegration::OpenFileInCodeEditor(openTarget))
            {
                editor.SetStatusMessage(
                    TextFormat("Opened script: %s", std::filesystem::path(openTarget).filename().string().c_str()));
            }
        }
        ImGui::EndDisabled();

        ImGui::SameLine();
        ImGui::BeginDisabled(pScript->m_vFields.empty() || resolvedHeader.empty());
        if (ImGui::Button(lang.Word("reset_fields")))
        {
            quark::script::SParsedScriptInfo headerInfo;
            if (quark::script::CScriptHeaderParser::ParseHeader(resolvedHeader, headerInfo))
            {
                editor.SaveState();
                pScript->m_vFields.clear();
                pScript->SyncWithHeaderFields(headerInfo.m_vFields);
                valueChanged = true;
                editor.SetStatusMessage(TextFormat("Reset fields for %s", pScript->m_ScriptName.c_str()));
            }
        }
        ImGui::EndDisabled();
    }

    if (valueChanged)
    {
        editor.m_SceneDirty = true;
        if (editor.m_IsPlaying && pScript->m_pInstance)
        {
            quark::script::CScriptEngine::Get().ApplyScriptFields(*pScript);
        }
    }
}
