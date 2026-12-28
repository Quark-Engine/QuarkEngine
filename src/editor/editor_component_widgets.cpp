#include "editor/editor_component_widgets.h"

#include "editor/editor_desktop.h"
#include "imgui.h"
#include "entity.h"
#include "engine/scene_camera.h"
#include "engine/sorting_layers.h"
#include "engine/sprite_geometry.h"
#include "engine/sprite_system.h"
#include "editor/editor.h"
#include "language_manager.h"
#include "qcImGui.h"

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <span>
#include <cstdio>
#include <string>
#include <vector>

#define lang CLanguageManager::Get()

namespace component_widgets
{
    std::string BrowseForFileDialog(const char* pFilterLabel, const char* pFilter)
    {
        return CDesktopIntegration::OpenFileDialog(pFilterLabel, pFilter);
    }

    bool BeginPropertyGrid(const char* pId)
    {
        if (!ImGui::BeginTable(pId, 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoBordersInBody))
        {
            return false;
        }
        ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthStretch, 0.42f);
        ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch, 0.58f);
        return true;
    }

    void PropertyLabel(const char* pLabel, int indentLevel)
    {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        const float indent = static_cast<float>(indentLevel) * PROPERTY_INDENT;
        if (indent > 0.0f)
        {
            ImGui::Indent(indent);
        }
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(pLabel);
        if (indent > 0.0f)
        {
            ImGui::Unindent(indent);
        }
        ImGui::TableNextColumn();
        ImGui::SetNextItemWidth(-FLT_MIN);
    }

    void PropertySpacer()
    {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::Dummy(ImVec2(0.0f, ImGui::GetStyle().ItemSpacing.y));
        ImGui::TableNextColumn();
    }

    void TrackActivation(SPropertyGrid& grid)
    {
        if (ImGui::IsItemActivated())
        {
            grid.m_pEditor->SaveState();
        }
    }

    bool PropertyCheckbox(SPropertyGrid& grid, const char* pLabel, bool& value, int indentLevel)
    {
        PropertyLabel(pLabel, indentLevel);
        ImGui::PushID(pLabel);
        bool edited = value;
        const bool changed = ImGui::Checkbox("##value", &edited);
        ImGui::PopID();
        if (changed)
        {
            grid.m_pEditor->SaveState();
            value = edited;
            grid.m_Changed = true;
        }
        return changed;
    }

    bool PropertyFloat(SPropertyGrid& grid, const char* pLabel, float& value, float speed, float minValue,
                       float maxValue, int indentLevel)
    {
        PropertyLabel(pLabel, indentLevel);
        ImGui::PushID(pLabel);
        float edited = value;
        const bool changed = ImGui::DragFloat("##value", &edited, speed, minValue, maxValue, "%g");
        TrackActivation(grid);
        ImGui::PopID();
        if (changed)
        {
            value = minValue < maxValue ? std::clamp(edited, minValue, maxValue) : edited;
            grid.m_Changed = true;
        }
        return changed;
    }

    bool PropertyInt(SPropertyGrid& grid, const char* pLabel, int& value, int minValue, int maxValue, int indentLevel)
    {
        PropertyLabel(pLabel, indentLevel);
        ImGui::PushID(pLabel);
        int edited = value;
        const bool changed = ImGui::DragInt("##value", &edited, 0.2f, minValue, maxValue);
        TrackActivation(grid);
        ImGui::PopID();
        if (changed)
        {
            value = minValue < maxValue ? std::clamp(edited, minValue, maxValue) : edited;
            grid.m_Changed = true;
        }
        return changed;
    }

    bool PropertyDisplay(SPropertyGrid& grid, int& display)
    {
        std::array<std::string, quark::DISPLAY_COUNT> aLabels;
        std::array<const char*, quark::DISPLAY_COUNT> apLabels = {};
        for (size_t i = 0; i < aLabels.size(); ++i)
        {
            aLabels[i] = std::string(lang.Word("display")) + " " + std::to_string(i + 1);
            apLabels[i] = aLabels[i].c_str();
        }
        return PropertyEnum(grid, lang.Word("target_display"), display, apLabels.data(), quark::DISPLAY_COUNT);
    }

    bool PropertySlider(SPropertyGrid& grid, const char* pLabel, float& value, float minValue, float maxValue,
                        int indentLevel)
    {
        PropertyLabel(pLabel, indentLevel);
        ImGui::PushID(pLabel);
        float edited = value;
        const bool changed = ImGui::SliderFloat("##value", &edited, minValue, maxValue, "%g");
        TrackActivation(grid);
        ImGui::PopID();
        if (changed)
        {
            value = edited;
            grid.m_Changed = true;
        }
        return changed;
    }

    float AxisFieldWidth(float labelsWidth, int fieldCount)
    {
        const ImGuiStyle& style = ImGui::GetStyle();
        const float gaps = style.ItemInnerSpacing.x * static_cast<float>(fieldCount * 3 - 2);
        const float border = std::max(1.0f, style.FrameBorderSize) * 2.0f;
        const float available = ImGui::GetContentRegionAvail().x - labelsWidth - gaps - border;
        return std::max(24.0f, std::floor(available / static_cast<float>(fieldCount)));
    }

    bool PropertyPair(SPropertyGrid& grid, const char* pLabel, float& first, float& second, float speed,
                      const char* pFirstLabel, const char* pSecondLabel, int indentLevel)
    {
        PropertyLabel(pLabel, indentLevel);
        ImGui::PushID(pLabel);
        const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
        const float fieldWidth =
            AxisFieldWidth(ImGui::CalcTextSize(pFirstLabel).x + ImGui::CalcTextSize(pSecondLabel).x, 2);
        bool changed = false;
        ImGui::TextUnformatted(pFirstLabel);
        ImGui::SameLine(0.0f, spacing);
        ImGui::SetNextItemWidth(fieldWidth);
        changed |= ImGui::DragFloat("##first", &first, speed, 0.0f, 0.0f, "%g");
        TrackActivation(grid);
        ImGui::SameLine(0.0f, spacing * 2.0f);
        ImGui::TextUnformatted(pSecondLabel);
        ImGui::SameLine(0.0f, spacing);
        ImGui::SetNextItemWidth(fieldWidth);
        changed |= ImGui::DragFloat("##second", &second, speed, 0.0f, 0.0f, "%g");
        TrackActivation(grid);
        ImGui::PopID();
        if (changed)
        {
            grid.m_Changed = true;
        }
        return changed;
    }

    bool PropertyVec2(SPropertyGrid& grid, const char* pLabel, Vec2& value, float speed, int indentLevel)
    {
        return PropertyPair(grid, pLabel, value.x, value.y, speed, "X", "Y", indentLevel);
    }

    bool PropertyVec3(SPropertyGrid& grid, const char* pLabel, Vec3& value, float speed, int indentLevel)
    {
        PropertyLabel(pLabel, indentLevel);
        ImGui::PushID(pLabel);
        const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
        const char* apAxisLabels[3] = { "X", "Y", "Z" };
        float labelsWidth = 0.0f;
        for (const char* pAxisLabel : apAxisLabels)
        {
            labelsWidth += ImGui::CalcTextSize(pAxisLabel).x;
        }
        const float fieldWidth = AxisFieldWidth(labelsWidth, 3);
        float* apValues[3] = { &value.x, &value.y, &value.z };
        bool changed = false;
        for (int axis = 0; axis < 3; ++axis)
        {
            if (axis > 0)
            {
                ImGui::SameLine(0.0f, spacing * 2.0f);
            }
            ImGui::TextUnformatted(apAxisLabels[axis]);
            ImGui::SameLine(0.0f, spacing);
            ImGui::SetNextItemWidth(fieldWidth);
            ImGui::PushID(axis);
            changed |= ImGui::DragFloat("##axis", apValues[axis], speed, 0.0f, 0.0f, "%g");
            TrackActivation(grid);
            ImGui::PopID();
        }
        ImGui::PopID();
        if (changed)
        {
            grid.m_Changed = true;
        }
        return changed;
    }

    bool PropertyColor(SPropertyGrid& grid, const char* pLabel, Color& value, int indentLevel)
    {
        PropertyLabel(pLabel, indentLevel);
        ImGui::PushID(pLabel);
        const ImVec4 swatch(value.r / 255.0f, value.g / 255.0f, value.b / 255.0f, value.a / 255.0f);
        if (ImGui::ColorButton("##swatch", swatch, ImGuiColorEditFlags_AlphaPreviewHalf,
                               ImVec2(ImGui::GetContentRegionAvail().x, ImGui::GetFrameHeight())))
        {
            grid.m_pEditor->SaveState();
            ImGui::OpenPopup("##picker");
        }
        bool changed = false;
        if (ImGui::BeginPopup("##picker"))
        {
            float aRgba[4] = { value.r / 255.0f, value.g / 255.0f, value.b / 255.0f, value.a / 255.0f };
            if (ImGui::ColorPicker4("##picker4", aRgba,
                                    ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreviewHalf))
            {
                const auto toByte = [](float channel)
                {
                    return static_cast<unsigned char>(std::clamp(std::lround(channel * 255.0f), 0l, 255l));
                };
                value = { toByte(aRgba[0]), toByte(aRgba[1]), toByte(aRgba[2]), toByte(aRgba[3]) };
                changed = true;
            }
            ImGui::EndPopup();
        }
        ImGui::PopID();
        if (changed)
        {
            grid.m_Changed = true;
        }
        return changed;
    }

    bool AssignDroppedEntity(SPropertyGrid& grid, int& entityId, const TEntityFilter& fnFilter)
    {
        if (!ImGui::BeginDragDropTarget())
        {
            return false;
        }
        bool changed = false;
        if (const ImGuiPayload* pPayload = ImGui::AcceptDragDropPayload("ENTITY_INDEX"))
        {
            CScene& scene = grid.m_pEditor->m_Scene;
            const int droppedIndex = pPayload->DataSize == sizeof(int) ? *static_cast<const int*>(pPayload->Data) : -1;
            if (pPayload->IsDelivery() && droppedIndex >= 0 &&
                droppedIndex < static_cast<int>(scene.m_vEntities.size()) && fnFilter(scene.m_vEntities[droppedIndex]))
            {
                grid.m_pEditor->SaveState();
                entityId = scene.m_vEntities[droppedIndex].m_Id;
                changed = true;
            }
        }
        ImGui::EndDragDropTarget();
        return changed;
    }

    bool EntityReferenceCombo(SPropertyGrid& grid, int& entityId, const std::string& noneLabel,
                              const TEntityFilter& fnFilter, const TEntityTypeLabel& fnTypeLabel)
    {
        CScene& scene = grid.m_pEditor->m_Scene;
        const int currentIndex = scene.FindEntityIndexById(entityId);
        const std::string preview = currentIndex >= 0
            ? scene.m_vEntities[currentIndex].m_Name + " (" + fnTypeLabel(scene.m_vEntities[currentIndex]) + ")"
            : noneLabel;
        bool changed = false;
        if (ImGui::BeginCombo("##reference", preview.c_str()))
        {
            if (ImGui::Selectable(noneLabel.c_str(), currentIndex < 0) && entityId != -1)
            {
                grid.m_pEditor->SaveState();
                entityId = -1;
                changed = true;
            }
            for (int candidateIndex = 0; candidateIndex < static_cast<int>(scene.m_vEntities.size()); ++candidateIndex)
            {
                const CEntity& candidate = scene.m_vEntities[candidateIndex];
                if (!fnFilter(candidate))
                {
                    continue;
                }
                ImGui::PushID(candidateIndex);
                const std::string itemLabel = candidate.m_Name + " (" + fnTypeLabel(candidate) + ")";
                if (ImGui::Selectable(itemLabel.c_str(), candidateIndex == currentIndex) && candidate.m_Id != entityId)
                {
                    grid.m_pEditor->SaveState();
                    entityId = candidate.m_Id;
                    changed = true;
                }
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        changed |= AssignDroppedEntity(grid, entityId, fnFilter);
        if (changed)
        {
            grid.m_Changed = true;
        }
        return changed;
    }

    void RefreshProjectFiles(CEditor& editor, std::vector<std::string>& vPaths,
                             bool (*pfnAccept)(const std::string& extension))
    {
        vPaths.clear();
        std::error_code error;
        const std::filesystem::path projectPath(editor.m_ProjectPath);
        if (!std::filesystem::is_directory(projectPath, error))
        {
            return;
        }
        for (std::filesystem::recursive_directory_iterator it(projectPath, error), end; !error && it != end;
             it.increment(error))
        {
            if (!it->is_regular_file(error))
            {
                continue;
            }
            std::string extension = it->path().extension().string();
            std::transform(extension.begin(), extension.end(), extension.begin(),
                           [](unsigned char character)
                           {
                               return static_cast<char>(std::tolower(character));
                           });
            if (pfnAccept(extension))
            {
                vPaths.push_back(it->path().generic_string());
            }
        }
        std::sort(vPaths.begin(), vPaths.end());
    }

    bool IsSpriteExtension(const std::string& extension)
    {
        return extension == ".png" || extension == ".jpg" || extension == ".jpeg" || extension == ".bmp" ||
            extension == ".tga";
    }

    void RefreshSpritePaths(CEditor& editor)
    {
        RefreshProjectFiles(editor, editor.m_Ui.m_Inspector.m_vSpritePaths, &IsSpriteExtension);
    }

    std::string ToResourceRelativePath(const CEditor& editor, const std::filesystem::path& path)
    {
        const std::filesystem::path resourceDir = std::filesystem::path(editor.m_ProjectPath) / "resources";
        const std::string relative =
            path.lexically_normal().lexically_relative(resourceDir.lexically_normal()).generic_string();
        return relative.empty() || relative.rfind("..", 0) == 0 ? path.generic_string() : relative;
    }

    bool DrawPersistentCalls(SPropertyGrid& grid, const char* pTitle, std::vector<SUiPersistentCall>& vCalls)
    {
        CEditor& editor = *grid.m_pEditor;
        bool changed = false;
        ImGui::PushID(pTitle);
        const ImGuiStyle& style = ImGui::GetStyle();
        ImGui::Spacing();
        ImGui::TextUnformatted(pTitle);
        const int rowCount = std::max(1, static_cast<int>(vCalls.size()));
        const float boxHeight =
            static_cast<float>(rowCount) * ImGui::GetFrameHeightWithSpacing() + style.WindowPadding.y * 2.0f;
        ImGui::BeginChild("##calls", ImVec2(-FLT_MIN, boxHeight), ImGuiChildFlags_Borders,
                          ImGuiWindowFlags_NoScrollbar);
        if (vCalls.empty())
        {
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("%s", lang.Word("list_is_empty"));
        }
        const TEntityFilter fnHasScript = [](const CEntity& candidate)
        {
            return candidate.GetScriptComponent() != nullptr;
        };
        const TEntityTypeLabel fnScriptLabel = [](const CEntity&)
        {
            return std::string(lang.Word("script"));
        };
        for (size_t callIndex = 0; callIndex < vCalls.size(); ++callIndex)
        {
            SUiPersistentCall& call = vCalls[callIndex];
            ImGui::PushID(static_cast<int>(callIndex));
            const float halfWidth = (ImGui::GetContentRegionAvail().x - style.ItemSpacing.x) * 0.5f;
            ImGui::SetNextItemWidth(halfWidth);
            changed |=
                EntityReferenceCombo(grid, call.m_TargetEntityId, lang.Word("self_script"), fnHasScript, fnScriptLabel);
            ImGui::SameLine();
            ImGui::SetNextItemWidth(-FLT_MIN);
            char aAction[256] = {};
            std::snprintf(aAction, sizeof(aAction), "%s", call.m_Action.c_str());
            if (ImGui::InputTextWithHint("##action", lang.Word("action"), aAction, sizeof(aAction)))
            {
                call.m_Action = aAction;
                changed = true;
            }
            TrackActivation(grid);
            ImGui::PopID();
        }
        ImGui::EndChild();

        const float buttonWidth = ImGui::GetFrameHeight() * 1.4f;
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - buttonWidth * 2.0f -
                             style.ItemSpacing.x);
        if (ImGui::Button("+", ImVec2(buttonWidth, 0.0f)))
        {
            editor.SaveState();
            vCalls.push_back({});
            changed = true;
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(vCalls.empty());
        if (ImGui::Button("-", ImVec2(buttonWidth, 0.0f)))
        {
            editor.SaveState();
            vCalls.pop_back();
            changed = true;
        }
        ImGui::EndDisabled();
        ImGui::PopID();
        if (changed)
        {
            grid.m_Changed = true;
        }
        return changed;
    }

    std::string ToLowerAscii(const std::string& text)
    {
        std::string lower = text;
        std::transform(lower.begin(), lower.end(), lower.begin(),
                       [](unsigned char character)
                       {
                           return static_cast<char>(std::tolower(character));
                       });
        return lower;
    }

    bool FitColliderToSprite(const CEntity& entity, CCollider2DComponent& collider)
    {
        const CSpriteRendererComponent* pRenderer = entity.Get<CSpriteRendererComponent>();
        const quark::SSprite sprite = pRenderer ? quark::CSpriteSystem::Get().GetSprite(*pRenderer) : quark::SSprite{};
        if (!sprite.m_IsValid)
        {
            return false;
        }
        const Rectangle bounds = quark::sprites::LocalBounds(sprite, pRenderer->m_FlipX, pRenderer->m_FlipY);
        collider.m_Offset = { bounds.x + bounds.width * 0.5f, bounds.y + bounds.height * 0.5f };
        if (collider.GetType() == COMPONENT_BOX_COLLIDER_2D)
        {
            static_cast<CBoxCollider2DComponent&>(collider).m_Size = { bounds.width, bounds.height };
        }
        else
        {
            static_cast<CCircleCollider2DComponent&>(collider).m_Radius = std::max(bounds.width, bounds.height) * 0.5f;
        }
        return true;
    }

    void PropertyTexture(SPropertyGrid& grid, const char* pLabel, std::string& texturePath, const char* pEmptyLabel,
                         std::span<const char* const> builtIns)
    {
        PropertyLabel(pLabel, 0);
        ImGui::PushID(pLabel);
        CEditor& editor = *grid.m_pEditor;
        const ImGuiStyle& style = ImGui::GetStyle();
        const float spacing = style.ItemInnerSpacing.x;
        const float browseWidth = ImGui::CalcTextSize("...").x + style.FramePadding.x * 2.0f;
        const std::string preview =
            texturePath.empty() ? std::string(pEmptyLabel) : std::filesystem::path(texturePath).stem().string();
        const auto assign = [&](const std::string& newPath)
        {
            if (newPath != texturePath)
            {
                editor.SaveState();
                texturePath = newPath;
                grid.m_Changed = true;
            }
        };
        ImGui::SetNextItemWidth(std::max(40.0f, ImGui::GetContentRegionAvail().x - browseWidth - spacing));
        if (ImGui::BeginCombo("##texture", preview.c_str(), ImGuiComboFlags_HeightLarge))
        {
            if (ImGui::IsWindowAppearing())
            {
                RefreshSpritePaths(editor);
            }
            if (ImGui::Selectable(pEmptyLabel, texturePath.empty()))
            {
                assign("");
            }
            for (const char* pBuiltIn : builtIns)
            {
                if (ImGui::Selectable(pBuiltIn, texturePath == pBuiltIn))
                {
                    assign(pBuiltIn);
                }
            }
            for (const std::string& path : editor.m_Ui.m_Inspector.m_vSpritePaths)
            {
                const std::string relative = ToResourceRelativePath(editor, path);
                const std::string itemLabel = std::filesystem::path(path).filename().string() + "##" + path;
                if (ImGui::Selectable(itemLabel.c_str(), texturePath == relative))
                {
                    assign(relative);
                }
                ImGui::SetItemTooltip("%s", relative.c_str());
            }
            ImGui::EndCombo();
        }
        const std::filesystem::path& draggedAsset = editor.m_Ui.m_AssetBrowser.m_Drag.m_FilePath;
        if (editor.m_Ui.m_Layout.m_FileDragging && IsSpriteExtension(ToLowerAscii(draggedAsset.extension().string())) &&
            ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem))
        {
            ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
                                                ImGui::GetColorU32(ImGuiCol_DragDropTarget), style.FrameRounding, 2.0f);
            if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
            {
                assign(ToResourceRelativePath(editor, draggedAsset));
            }
        }
        ImGui::SameLine(0.0f, spacing);
        if (ImGui::Button("..."))
        {
            const std::string browsed = BrowseForFileDialog(
                "Image Files (*.png;*.jpg;*.jpeg;*.bmp;*.tga)",
                "Image Files (*.png;*.jpg;*.jpeg;*.bmp;*.tga)\0*.png;*.jpg;*.jpeg;*.bmp;*.tga\0All Files (*.*)\0*.*\0");
            if (!browsed.empty())
            {
                assign(ToResourceRelativePath(editor, browsed));
            }
        }
        ImGui::PopID();
    }

    void PropertySortingLayer(SPropertyGrid& grid, int& layerId, int& orderInLayer)
    {
        const quark::CSortingLayers& sortingLayers = quark::CSortingLayers::Get();
        PropertyLabel(lang.Word("sorting_layer"), 0);
        const std::string* pName = sortingLayers.FindName(layerId);
        const std::string preview = pName ? *pName : "(missing)";
        if (ImGui::BeginCombo("##SortingLayer", preview.c_str()))
        {
            for (const quark::SSortingLayer& layer : sortingLayers.GetSettings().m_vLayers)
            {
                ImGui::PushID(layer.m_Id);
                if (ImGui::Selectable(layer.m_Name.c_str(), layer.m_Id == layerId) && layer.m_Id != layerId)
                {
                    grid.m_pEditor->SaveState();
                    layerId = layer.m_Id;
                    grid.m_Changed = true;
                }
                ImGui::PopID();
            }
            ImGui::Separator();
            if (ImGui::Selectable(lang.Word("add_sorting_layer_2")))
            {
                grid.m_pEditor->OpenSortingLayerSettings();
            }
            ImGui::EndCombo();
        }
        PropertyInt(grid, lang.Word("order_in_layer"), orderInLayer, MIN_ORDER_IN_LAYER, MAX_ORDER_IN_LAYER);
    }

    bool DrawSpriteSheetPicker(const std::string& path, int& selectedIndex, int spriteCount)
    {
        constexpr float THUMBNAIL_SIZE = 36.0f;
        bool changed = false;
        constexpr float PICKER_HEIGHT = 140.0f;
        ImGui::BeginChild("##SpriteSheet", ImVec2(0.0f, PICKER_HEIGHT), ImGuiChildFlags_Borders);
        const float spacing = ImGui::GetStyle().ItemSpacing.x;
        const float buttonWidth = THUMBNAIL_SIZE + ImGui::GetStyle().FramePadding.x * 2.0f;
        const int columns =
            std::max(1, static_cast<int>((ImGui::GetContentRegionAvail().x + spacing) / (buttonWidth + spacing)));
        ImGuiListClipper clipper;
        clipper.Begin((spriteCount + columns - 1) / columns);
        while (clipper.Step())
        {
            for (int index = clipper.DisplayStart * columns;
                 index < std::min(clipper.DisplayEnd * columns, spriteCount); ++index)
            {
                const quark::SSprite sprite = quark::CSpriteSystem::Get().GetSprite(path, index);
                const ImTextureID textureId = QcImGuiGetTextureId(&sprite.m_Texture);
                if (textureId == ImTextureID_Invalid)
                {
                    continue;
                }
                if (index % columns != 0)
                {
                    ImGui::SameLine();
                }
                const ImVec2 uvMin(sprite.m_Source.x / static_cast<float>(sprite.m_Texture.width),
                                   sprite.m_Source.y / static_cast<float>(sprite.m_Texture.height));
                const ImVec2 uvMax(uvMin.x + sprite.m_Source.width / static_cast<float>(sprite.m_Texture.width),
                                   uvMin.y + sprite.m_Source.height / static_cast<float>(sprite.m_Texture.height));
                ImGui::PushID(index);
                const bool isSelected = index == selectedIndex;
                if (isSelected)
                {
                    ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
                }
                if (ImGui::ImageButton("##sprite", ImTextureRef(textureId), ImVec2(THUMBNAIL_SIZE, THUMBNAIL_SIZE),
                                       uvMin, uvMax) &&
                    !isSelected)
                {
                    selectedIndex = index;
                    changed = true;
                }
                if (isSelected)
                {
                    ImGui::PopStyleColor();
                    ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
                                                        ImGui::GetColorU32(ImGuiCol_CheckMark), 0.0f, 2.0f);
                }
                ImGui::SetItemTooltip("%d", index);
                ImGui::PopID();
            }
        }
        ImGui::EndChild();
        return changed;
    }
} // component_widgets
