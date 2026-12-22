#include "editor/editor_components_ui.h"

#include "editor/editor_component_widgets.h"
#include "editor/editor_viewers.h"
#include "engine/localization.h"
#include "engine/ui_text_editor.h"
#include "imgui.h"
#include "text_mesh.h"
#include "entity.h"
#include "editor/editor.h"
#include "language_manager.h"

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <filesystem>
#include <cstdio>
#include <string>
#include <vector>

#define lang CLanguageManager::Get()

using namespace component_widgets;

namespace
{
    constexpr size_t TEXT_AREA_CAPACITY = 4096;
    const char* const A_BUILTIN_SPRITES[] = {
        "UISprite", "Background", "Knob", "Checkmark", "UIMask", "DropdownArrow"
    };

    bool PropertyText(SPropertyGrid& grid, const char* pLabel, std::string& value, int indentLevel = 0)
    {
        PropertyLabel(pLabel, indentLevel);
        ImGui::PushID(pLabel);
        char aBuffer[512] = {};
        std::snprintf(aBuffer, sizeof(aBuffer), "%s", value.c_str());
        const bool changed = ImGui::InputText("##value", aBuffer, sizeof(aBuffer));
        TrackActivation(grid);
        ImGui::PopID();
        if (changed)
        {
            value = aBuffer;
            grid.m_Changed = true;
        }
        return changed;
    }

    std::string GraphicTypeLabel(const CEntity& entity)
    {
        if (entity.GetImageComponent())
        {
            return "Image";
        }
        if (entity.GetTextComponent())
        {
            return "Text";
        }
        if (entity.GetPanelComponent())
        {
            return "Panel";
        }
        return "Graphic";
    }

    bool IsGraphicEntity(const CEntity& entity)
    {
        return entity.GetImageComponent() || entity.GetTextComponent() || entity.GetPanelComponent();
    }

    bool IsSelectableEntity(const CEntity& entity)
    {
        return entity.GetButtonComponent() || entity.GetSliderComponent() || entity.GetToggleComponent() ||
            entity.Get<CInputFieldComponent>() || entity.Get<CDropdownComponent>();
    }

    void DrawLocalizationKeyRow(SPropertyGrid& grid, std::string& key)
    {
        static std::array<char, 128> s_aSearch = {};
        const quark::CLocalization& localization = quark::CLocalization::Get();
        const auto choose = [&grid, &key](const std::string& newKey)
        {
            if (newKey != key)
            {
                grid.m_pEditor->SaveState();
                key = newKey;
                grid.m_Changed = true;
            }
            ImGui::CloseCurrentPopup();
        };
        PropertyLabel(lang.Word("localization_key"), 0);
        const float buttonWidth = ImGui::GetFrameHeight();
        ImGui::SetNextItemWidth(-buttonWidth - ImGui::GetStyle().ItemInnerSpacing.x);
        const bool missing = !key.empty() && !localization.HasKey(key);
        if (missing)
        {
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.95f, 0.45f, 0.4f, 1.0f));
        }
        const bool open = ImGui::BeginCombo("##LocalizationKey", key.empty() ? lang.Word("none") : key.c_str(),
                                            ImGuiComboFlags_HeightLarge);
        if (missing)
        {
            ImGui::PopStyleColor();
        }
        if (open)
        {
            if (ImGui::IsWindowAppearing())
            {
                s_aSearch[0] = '\0';
                ImGui::SetKeyboardFocusHere();
            }
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::InputTextWithHint("##KeySearch", lang.Word("search_hint"), s_aSearch.data(), s_aSearch.size());
            if (ImGui::Selectable(lang.Word("none"), key.empty()))
            {
                choose("");
            }
            const std::string needle = ToLowerAscii(s_aSearch.data());
            for (const quark::SLocalizationEntry& entry : localization.GetEntries())
            {
                if (ToLowerAscii(entry.m_Key).find(needle) != std::string::npos &&
                    ImGui::Selectable(entry.m_Key.c_str(), entry.m_Key == key))
                {
                    choose(entry.m_Key);
                }
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
        if (ImGui::Button("...##OpenLocalization", ImVec2(buttonWidth, 0.0f)))
        {
            grid.m_pEditor->m_Ui.m_LocalizationWindow.ShowKey(key);
        }
        ImGui::SetItemTooltip("%s", lang.Word("localization"));
    }

    bool PropertyEntityReference(SPropertyGrid& grid, const char* pLabel, int& entityId, const char* pTypeLabel,
                                 const TEntityFilter& fnFilter, int indentLevel = 0,
                                 const TEntityTypeLabel& fnTypeLabel = {})
    {
        PropertyLabel(pLabel, indentLevel);
        ImGui::PushID(pLabel);
        const std::string typeLabel = pTypeLabel;
        const TEntityTypeLabel fnLabel = fnTypeLabel ? fnTypeLabel : [typeLabel](const CEntity&)
        {
            return typeLabel;
        };
        const bool changed = EntityReferenceCombo(
            grid, entityId, TextFormat(lang.Word("none_of_type"), typeLabel.c_str()), fnFilter, fnLabel);
        ImGui::PopID();
        return changed;
    }

    bool PropertySprite(SPropertyGrid& grid, const char* pLabel, std::string& spritePath, int indentLevel = 0)
    {
        PropertyLabel(pLabel, indentLevel);
        ImGui::PushID(pLabel);
        CEditor& editor = *grid.m_pEditor;
        const std::string preview = spritePath.empty() ? std::string(lang.Word("none_sprite"))
                                                       : std::filesystem::path(spritePath).stem().string();
        const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
        const float browseWidth = ImGui::CalcTextSize("...").x + ImGui::GetStyle().FramePadding.x * 2.0f;
        ImGui::SetNextItemWidth(std::max(40.0f, ImGui::GetContentRegionAvail().x - browseWidth - spacing));
        bool changed = false;
        const auto assign = [&](const std::string& newPath)
        {
            if (newPath != spritePath)
            {
                editor.SaveState();
                spritePath = newPath;
                changed = true;
            }
        };
        if (ImGui::BeginCombo("##sprite", preview.c_str(), ImGuiComboFlags_HeightLarge))
        {
            if (ImGui::IsWindowAppearing())
            {
                RefreshSpritePaths(editor);
            }
            if (ImGui::Selectable(lang.Word("none_sprite"), spritePath.empty()))
            {
                assign("");
            }
            for (const char* pBuiltin : A_BUILTIN_SPRITES)
            {
                if (ImGui::Selectable(pBuiltin, spritePath == pBuiltin))
                {
                    assign(pBuiltin);
                }
            }
            if (!editor.m_Ui.m_Inspector.m_vSpritePaths.empty())
            {
                ImGui::Separator();
            }
            for (const std::string& path : editor.m_Ui.m_Inspector.m_vSpritePaths)
            {
                const std::string itemLabel = std::filesystem::path(path).filename().string() + "##" + path;
                if (ImGui::Selectable(itemLabel.c_str(), spritePath == path))
                {
                    assign(path);
                }
                if (ImGui::IsItemHovered())
                {
                    ImGui::SetTooltip("%s", path.c_str());
                }
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine(0.0f, spacing);
        if (ImGui::Button("..."))
        {
            const std::string browsed = BrowseForFileDialog(
                "Image Files (*.png;*.jpg;*.jpeg;*.bmp;*.tga)",
                "Image Files (*.png;*.jpg;*.jpeg;*.bmp;*.tga)\0*.png;*.jpg;*.jpeg;*.bmp;*.tga\0All Files (*.*)\0*.*\0");
            if (!browsed.empty())
            {
                assign(browsed);
            }
        }
        ImGui::PopID();
        if (changed)
        {
            grid.m_Changed = true;
        }
        return changed;
    }

    const char* const A_TRANSITION_KEYS[] = { "none", "color_tint", "sprite_swap", "animation" };

    const char* const A_NAVIGATION_KEYS[] = { "none", "horizontal", "vertical", "automatic", "explicit" };

    bool HasText(const CEntity& entity)
    {
        return entity.GetTextComponent() != nullptr;
    }

    bool InputTextArea(const char* pLabel, std::string& text)
    {
        std::vector<char> vBuffer(text.begin(), text.end());
        vBuffer.resize(text.size() + TEXT_AREA_CAPACITY, '\0');
        if (!ImGui::InputTextMultiline(pLabel, vBuffer.data(), vBuffer.size(), ImVec2(-FLT_MIN, 54.0f)))
        {
            return false;
        }
        text = vBuffer.data();
        return true;
    }

    void DrawDropdownOptions(SPropertyGrid& grid, CDropdownComponent& dropdown)
    {
        ImGui::Spacing();
        ImGui::TextUnformatted(lang.Word("options"));
        int removedIndex = -1;
        for (int i = 0; i < static_cast<int>(dropdown.m_vOptions.size()); ++i)
        {
            SUiDropdownOption& option = dropdown.m_vOptions[static_cast<size_t>(i)];
            ImGui::PushID(i);
            ImGui::Separator();
            const float buttonWidth = ImGui::GetFrameHeight();
            char aText[512] = {};
            std::snprintf(aText, sizeof(aText), "%s", option.m_Text.c_str());
            ImGui::SetNextItemWidth(-buttonWidth - ImGui::GetStyle().ItemInnerSpacing.x);
            if (ImGui::InputText("##OptionText", aText, sizeof(aText)))
            {
                option.m_Text = aText;
                grid.m_Changed = true;
            }
            TrackActivation(grid);
            ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
            if (ImGui::Button("-", ImVec2(buttonWidth, 0.0f)))
            {
                removedIndex = i;
            }
            if (BeginPropertyGrid("##Option"))
            {
                PropertySprite(grid, lang.Word("sprite"), option.m_Sprite);
                ImGui::EndTable();
            }
            ImGui::PopID();
        }
        if (removedIndex >= 0)
        {
            grid.m_pEditor->SaveState();
            dropdown.m_vOptions.erase(dropdown.m_vOptions.begin() + removedIndex);
            dropdown.m_Value = dropdown.ClampValue(dropdown.m_Value);
            grid.m_Changed = true;
        }
        if (ImGui::Button(lang.Word("add_item"), ImVec2(-FLT_MIN, 0.0f)))
        {
            grid.m_pEditor->SaveState();
            dropdown.m_vOptions.push_back(
                { TextFormat("Option %d", static_cast<int>(dropdown.m_vOptions.size()) + 1), "" });
            grid.m_Changed = true;
        }
    }

    void DrawSelectableProperties(SPropertyGrid& grid, SUiSelectable& selectable)
    {
        PropertyCheckbox(grid, lang.Word("interactable"), selectable.m_Interactable);
        PropertyEnum(grid, lang.Word("transition"), selectable.m_Transition, TranslatedNames(A_TRANSITION_KEYS).data(),
                     IM_ARRAYSIZE(A_TRANSITION_KEYS));
        const TEntityFilter fnImageFilter = [](const CEntity& candidate)
        {
            return candidate.GetImageComponent() != nullptr;
        };
        switch (selectable.m_Transition)
        {
            case EUiTransition::NONE:
                break;
            case EUiTransition::COLOR_TINT:
                PropertyEntityReference(grid, lang.Word("target_graphic"), selectable.m_TargetGraphicId, "Graphic",
                                        IsGraphicEntity, 1, GraphicTypeLabel);
                PropertyColor(grid, lang.Word("normal_color"), selectable.m_Colors.m_NormalColor, 1);
                PropertyColor(grid, lang.Word("highlighted_color"), selectable.m_Colors.m_HighlightedColor, 1);
                PropertyColor(grid, lang.Word("pressed_color"), selectable.m_Colors.m_PressedColor, 1);
                PropertyColor(grid, lang.Word("selected_color"), selectable.m_Colors.m_SelectedColor, 1);
                PropertyColor(grid, lang.Word("disabled_color"), selectable.m_Colors.m_DisabledColor, 1);
                PropertySlider(grid, lang.Word("color_multiplier"), selectable.m_Colors.m_ColorMultiplier, 1.0f, 5.0f,
                               1);
                PropertyFloat(grid, lang.Word("fade_duration"), selectable.m_Colors.m_FadeDuration, 0.01f, 0.0f, 10.0f,
                              1);
                break;
            case EUiTransition::SPRITE_SWAP:
                PropertyEntityReference(grid, lang.Word("target_graphic"), selectable.m_TargetGraphicId, "Image",
                                        fnImageFilter, 1);
                PropertySprite(grid, lang.Word("highlighted_sprite"), selectable.m_SpriteState.m_HighlightedSprite, 1);
                PropertySprite(grid, lang.Word("pressed_sprite"), selectable.m_SpriteState.m_PressedSprite, 1);
                PropertySprite(grid, lang.Word("selected_sprite"), selectable.m_SpriteState.m_SelectedSprite, 1);
                PropertySprite(grid, lang.Word("disabled_sprite"), selectable.m_SpriteState.m_DisabledSprite, 1);
                break;
            case EUiTransition::ANIMATION:
                PropertyText(grid, lang.Word("normal_trigger"), selectable.m_AnimationTriggers.m_NormalTrigger, 1);
                PropertyText(grid, lang.Word("highlighted_trigger"),
                             selectable.m_AnimationTriggers.m_HighlightedTrigger, 1);
                PropertyText(grid, lang.Word("pressed_trigger"), selectable.m_AnimationTriggers.m_PressedTrigger, 1);
                PropertyText(grid, lang.Word("selected_trigger"), selectable.m_AnimationTriggers.m_SelectedTrigger, 1);
                PropertyText(grid, lang.Word("disabled_trigger"), selectable.m_AnimationTriggers.m_DisabledTrigger, 1);
                break;
        }

        PropertySpacer();
        SUiNavigation& navigation = selectable.m_Navigation;
        PropertyEnum(grid, lang.Word("navigation"), navigation.m_Mode, TranslatedNames(A_NAVIGATION_KEYS).data(),
                     IM_ARRAYSIZE(A_NAVIGATION_KEYS));
        if (navigation.m_Mode == EUiNavigation::HORIZONTAL || navigation.m_Mode == EUiNavigation::VERTICAL)
        {
            PropertyCheckbox(grid, lang.Word("wrap_around"), navigation.m_WrapAround, 1);
        }
        if (navigation.m_Mode == EUiNavigation::EXPLICIT)
        {
            PropertyEntityReference(grid, lang.Word("select_on_up"), navigation.m_aSelectOnIds[0], "Selectable",
                                    IsSelectableEntity, 1);
            PropertyEntityReference(grid, lang.Word("select_on_down"), navigation.m_aSelectOnIds[2], "Selectable",
                                    IsSelectableEntity, 1);
            PropertyEntityReference(grid, lang.Word("select_on_left"), navigation.m_aSelectOnIds[3], "Selectable",
                                    IsSelectableEntity, 1);
            PropertyEntityReference(grid, lang.Word("select_on_right"), navigation.m_aSelectOnIds[1], "Selectable",
                                    IsSelectableEntity, 1);
        }
    }

    bool DrawFontRow(SPropertyGrid& grid, std::string& font)
    {
        CEditor& editor = *grid.m_pEditor;
        SFontPickerState& fonts = editor.m_Ui.m_FontPicker;
        if (!fonts.m_Scanned)
        {
            fonts.m_vFonts = CFreetypeTextMesh::GetSystemFonts();
            fonts.m_Scanned = true;
        }
        const auto equalsIgnoreCase = [](const std::string& first, const std::string& second)
        {
            return first.size() == second.size() &&
                std::equal(first.begin(), first.end(), second.begin(),
                           [](char firstChar, char secondChar)
                           {
                               return std::tolower(static_cast<unsigned char>(firstChar)) ==
                                   std::tolower(static_cast<unsigned char>(secondChar));
                           });
        };
        const bool isDefault = font.empty() || equalsIgnoreCase(font, "Default (Rubik)") || font == "Arial";
        const std::string fontStem = std::filesystem::path(font).stem().string();
        int selectedIndex = -1;
        for (size_t i = 0; !isDefault && i < fonts.m_vFonts.size(); ++i)
        {
            if (fonts.m_vFonts[i].second == font || equalsIgnoreCase(fonts.m_vFonts[i].first, font) ||
                (!fontStem.empty() && equalsIgnoreCase(fonts.m_vFonts[i].first, fontStem)))
            {
                selectedIndex = static_cast<int>(i);
                break;
            }
        }
        const std::string preview = isDefault ? std::string(lang.Word("default_rubik"))
                                              : (selectedIndex >= 0 ? fonts.m_vFonts[selectedIndex].first : fontStem);

        PropertyLabel(lang.Word("font"), 0);
        ImGui::PushID("Font");
        bool changed = false;
        const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
        const float browseWidth = ImGui::CalcTextSize("...").x + ImGui::GetStyle().FramePadding.x * 2.0f;
        ImGui::SetNextItemWidth(std::max(40.0f, ImGui::GetContentRegionAvail().x - browseWidth - spacing));
        if (ImGui::BeginCombo("##font", preview.c_str(), ImGuiComboFlags_HeightLarge))
        {
            if (ImGui::Selectable(lang.Word("default_rubik"), isDefault) && !isDefault)
            {
                editor.SaveState();
                font = "Default (Rubik)";
                changed = true;
            }
            for (size_t i = 0; i < fonts.m_vFonts.size(); ++i)
            {
                ImGui::PushID(static_cast<int>(i));
                if (ImGui::Selectable(fonts.m_vFonts[i].first.c_str(), static_cast<int>(i) == selectedIndex) &&
                    fonts.m_vFonts[i].second != font)
                {
                    editor.SaveState();
                    font = fonts.m_vFonts[i].second;
                    changed = true;
                }
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        if (!isDefault && ImGui::IsItemHovered())
        {
            ImGui::SetTooltip("%s", font.c_str());
        }
        ImGui::SameLine(0.0f, spacing);
        if (ImGui::Button("..."))
        {
            const std::string browsedFont = BrowseForFileDialog(
                "Font Files (*.ttf;*.otf)", "Font Files (*.ttf;*.otf)\0*.ttf;*.otf\0All Files (*.*)\0*.*\0");
            if (!browsedFont.empty())
            {
                editor.SaveState();
                font = browsedFont;
                changed = true;
            }
        }
        ImGui::PopID();
        if (changed)
        {
            grid.m_Changed = true;
        }
        return changed;
    }

    bool DrawMaterialRow(SPropertyGrid& grid, std::string& material)
    {
        CEditor& editor = *grid.m_pEditor;
        SMaterialPickerState& picker = editor.m_Ui.m_MaterialPicker;
        if (picker.m_NeedsUpdate)
        {
            picker.m_vMaterialPaths = GetAllMaterialsInProject(editor.m_ProjectPath);
            picker.m_NeedsUpdate = false;
        }
        const bool isNone = material.empty() || material == "None" || material == "None (Material)";
        const std::string preview = isNone ? std::string(lang.Word("none_material"))
                                           : std::filesystem::path(material).filename().generic_string();
        PropertyLabel(lang.Word("material"), 0);
        ImGui::PushID("Material");
        bool changed = false;
        if (ImGui::BeginCombo("##material", preview.c_str()))
        {
            if (ImGui::Selectable(lang.Word("none_material"), isNone) && !isNone)
            {
                editor.SaveState();
                material = "None (Material)";
                changed = true;
            }
            for (size_t i = 0; i < picker.m_vMaterialPaths.size(); ++i)
            {
                const std::string& path = picker.m_vMaterialPaths[i];
                if (path == "None" || path == "None (Material)")
                {
                    continue;
                }
                ImGui::PushID(static_cast<int>(i));
                const std::string itemLabel = std::filesystem::path(path).filename().generic_string();
                if (ImGui::Selectable(itemLabel.c_str(), path == material) && path != material)
                {
                    editor.SaveState();
                    material = path;
                    changed = true;
                }
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        ImGui::PopID();
        if (changed)
        {
            grid.m_Changed = true;
        }
        return changed;
    }

    bool HasComponentType(const CEntity& entity, EComponentType type)
    {
        const CComponentManager* pComponents = entity.GetComponents();
        return pComponents && pComponents->HasComponentOfType(type);
    }
} // anonymous

void CComponentUIHelper::DrawCanvasComponent(CEditor& editor, CEntity& entity, CCanvasComponent* pCanvas)
{
    if (!pCanvas || !BeginPropertyGrid("##Canvas"))
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    const char* const apRenderModes[] = { lang.Word("screen_space_overlay"), lang.Word("screen_space_camera"),
                                          lang.Word("world_space") };
    PropertyEnum(grid, lang.Word("render_mode"), pCanvas->m_RenderMode, apRenderModes, IM_ARRAYSIZE(apRenderModes));
    const TEntityFilter fnCameraFilter = [](const CEntity& candidate)
    {
        return candidate.GetCameraComponent() != nullptr;
    };
    const char* const apShaderChannels[] = { "Nothing", "TexCoord1", "TexCoord2", "TexCoord3", "Normal", "Tangent" };
    switch (pCanvas->m_RenderMode)
    {
        case ECanvasRenderMode::SCREEN_SPACE_OVERLAY:
            PropertyCheckbox(grid, lang.Word("pixel_perfect"), pCanvas->m_PixelPerfect);
            PropertyInt(grid, lang.Word("sort_order"), pCanvas->m_SortingOrder, 0, 0);
            PropertyInt(grid, lang.Word("target_display"), pCanvas->m_TargetDisplay, 0, 7);
            break;
        case ECanvasRenderMode::SCREEN_SPACE_CAMERA:
            PropertyCheckbox(grid, lang.Word("pixel_perfect"), pCanvas->m_PixelPerfect);
            PropertyEntityReference(grid, lang.Word("render_camera"), pCanvas->m_RenderCameraEntityId, "Camera",
                                    fnCameraFilter);
            if (pCanvas->m_RenderCameraEntityId >= 0)
            {
                PropertyFloat(grid, lang.Word("plane_distance"), pCanvas->m_PlaneDistance, 0.5f, 0.01f, 100000.0f);
                PropertyText(grid, lang.Word("sorting_layer"), pCanvas->m_SortingLayer);
                PropertyInt(grid, lang.Word("order_in_layer"), pCanvas->m_SortingOrder, 0, 0);
            }
            break;
        case ECanvasRenderMode::WORLD_SPACE:
            PropertyEntityReference(grid, lang.Word("event_camera"), pCanvas->m_EventCameraEntityId, "Camera",
                                    fnCameraFilter);
            PropertyText(grid, lang.Word("sorting_layer"), pCanvas->m_SortingLayer);
            PropertyInt(grid, lang.Word("order_in_layer"), pCanvas->m_SortingOrder, 0, 0);
            break;
    }
    int channel = std::clamp(pCanvas->m_AdditionalShaderChannels, 0, IM_ARRAYSIZE(apShaderChannels) - 1);
    PropertyEnum(grid, lang.Word("additional_shader_channels"), channel, apShaderChannels,
                 IM_ARRAYSIZE(apShaderChannels));
    pCanvas->m_AdditionalShaderChannels = channel;
    PropertyEntityReference(grid, lang.Word("first_selected"), pCanvas->m_FirstSelectedId, "Selectable",
                            IsSelectableEntity);
    ImGui::EndTable();
    if (grid.m_Changed)
    {
        pCanvas->m_CanvasDirty = true;
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawCanvasScalerComponent(CEditor& editor, CEntity& entity, CCanvasScalerComponent* pScaler)
{
    if (!pScaler || !BeginPropertyGrid("##CanvasScaler"))
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    const CCanvasComponent* pCanvas = entity.GetCanvasComponent();
    const bool worldSpace = pCanvas && pCanvas->m_RenderMode == ECanvasRenderMode::WORLD_SPACE;
    if (worldSpace)
    {
        PropertyFloat(grid, lang.Word("dynamic_pixels_per_unit"), pScaler->m_DynamicPixelsPerUnit, 0.05f, 0.01f,
                      1000.0f);
        PropertyFloat(grid, lang.Word("reference_pixels_per_unit"), pScaler->m_ReferencePixelsPerUnit, 1.0f, 0.01f,
                      100000.0f);
        ImGui::EndTable();
        if (grid.m_Changed)
        {
            editor.m_SceneDirty = true;
        }
        return;
    }
    const char* const apScaleModes[] = { lang.Word("constant_pixel_size"), lang.Word("scale_with_screen_size"),
                                         lang.Word("constant_physical_size") };
    PropertyEnum(grid, lang.Word("ui_scale_mode"), pScaler->m_ScaleMode, apScaleModes, IM_ARRAYSIZE(apScaleModes));
    switch (pScaler->m_ScaleMode)
    {
        case ECanvasScaleMode::CONSTANT_PIXEL_SIZE:
            PropertyFloat(grid, lang.Word("scale_factor"), pScaler->m_ScaleFactor, 0.01f, 0.01f, 100.0f);
            break;
        case ECanvasScaleMode::SCALE_WITH_SCREEN_SIZE:
        {
            PropertyVec2(grid, lang.Word("reference_resolution"), pScaler->m_ReferenceResolution, 1.0f);
            pScaler->m_ReferenceResolution.x = std::max(1.0f, pScaler->m_ReferenceResolution.x);
            pScaler->m_ReferenceResolution.y = std::max(1.0f, pScaler->m_ReferenceResolution.y);
            const char* const apMatchModes[] = { lang.Word("match_width_or_height"), lang.Word("expand"),
                                                 lang.Word("shrink") };
            PropertyEnum(grid, lang.Word("screen_match_mode"), pScaler->m_ScreenMatchMode, apMatchModes,
                         IM_ARRAYSIZE(apMatchModes));
            if (pScaler->m_ScreenMatchMode == ECanvasScreenMatchMode::MATCH_WIDTH_OR_HEIGHT)
            {
                PropertySlider(grid, lang.Word("match"), pScaler->m_MatchWidthOrHeight, 0.0f, 1.0f, 1);
                PropertyLabel("", 1);
                const float captionStart = ImGui::GetCursorPosX();
                const float captionWidth = ImGui::GetContentRegionAvail().x;
                ImGui::TextDisabled("%s", lang.Word("width"));
                ImGui::SameLine(captionStart + std::max(0.0f, captionWidth - ImGui::CalcTextSize("Height").x));
                ImGui::TextDisabled("%s", lang.Word("height"));
            }
            break;
        }
        case ECanvasScaleMode::CONSTANT_PHYSICAL_SIZE:
        {
            const char* const apUnits[] = { lang.Word("centimeters"), lang.Word("millimeters"), lang.Word("inches"),
                                            lang.Word("points"), lang.Word("picas") };
            PropertyEnum(grid, lang.Word("physical_unit"), pScaler->m_PhysicalUnit, apUnits, IM_ARRAYSIZE(apUnits));
            PropertyFloat(grid, lang.Word("fallback_screen_dpi"), pScaler->m_FallbackScreenDpi, 1.0f, 1.0f, 10000.0f);
            PropertyFloat(grid, lang.Word("default_sprite_dpi"), pScaler->m_DefaultSpriteDpi, 1.0f, 1.0f, 10000.0f);
            break;
        }
    }
    PropertyFloat(grid, lang.Word("reference_pixels_per_unit"), pScaler->m_ReferencePixelsPerUnit, 1.0f, 0.01f,
                  100000.0f);
    ImGui::EndTable();
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawGraphicRaycasterComponent(CEditor& editor, CEntity& entity,
                                                       CGraphicRaycasterComponent* pRaycaster)
{
    if (!pRaycaster || !BeginPropertyGrid("##GraphicRaycaster"))
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    PropertyCheckbox(grid, lang.Word("ignore_reversed_graphics"), pRaycaster->m_IgnoreReversedGraphics);
    const char* const apBlocking[] = { lang.Word("none"), lang.Word("two_d"), lang.Word("three_d"), lang.Word("all") };
    PropertyEnum(grid, lang.Word("blocking_objects"), pRaycaster->m_BlockingObjects, apBlocking,
                 IM_ARRAYSIZE(apBlocking));
    const char* const apMask[] = { lang.Word("nothing"), lang.Word("everything") };
    int maskIndex = pRaycaster->m_BlockingMask == 0 ? 0 : 1;
    if (PropertyEnum(grid, lang.Word("blocking_mask"), maskIndex, apMask, IM_ARRAYSIZE(apMask)))
    {
        pRaycaster->m_BlockingMask = maskIndex == 0 ? 0 : -1;
    }
    ImGui::EndTable();
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawImageComponent(CEditor& editor, CEntity& entity, CImageComponent* pImage)
{
    if (!pImage || !BeginPropertyGrid("##Image"))
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    PropertySprite(grid, lang.Word("source_image"), pImage->m_SourceTexture);
    PropertyColor(grid, lang.Word("color"), pImage->m_Color);
    DrawMaterialRow(grid, pImage->m_Material);
    PropertyCheckbox(grid, lang.Word("raycast_target"), pImage->m_RaycastTarget);
    if (ImGui::IsItemHovered())
    {
        ImGui::SetTooltip("%s", lang.Word("left_bottom_right_top"));
    }
    PropertyLabel(lang.Word("raycast_padding"), 0);
    ImGui::PushID("RaycastPadding");
    float aPadding[4] = { pImage->m_aRaycastPadding[0], pImage->m_aRaycastPadding[1], pImage->m_aRaycastPadding[2],
                          pImage->m_aRaycastPadding[3] };
    if (ImGui::DragFloat4("##padding", aPadding, 0.5f, 0.0f, 0.0f, "%g"))
    {
        std::copy(std::begin(aPadding), std::end(aPadding), pImage->m_aRaycastPadding.begin());
        grid.m_Changed = true;
    }
    TrackActivation(grid);
    ImGui::PopID();
    PropertyCheckbox(grid, lang.Word("maskable"), pImage->m_Maskable);

    if (!pImage->m_SourceTexture.empty())
    {
        const char* const apImageTypes[] = { lang.Word("simple"), lang.Word("sliced"), lang.Word("tiled"),
                                             lang.Word("filled") };
        PropertyEnum(grid, lang.Word("image_type"), pImage->m_ImageType, apImageTypes, IM_ARRAYSIZE(apImageTypes));
        switch (pImage->m_ImageType)
        {
            case EUiImageType::SIMPLE:
                PropertyCheckbox(grid, lang.Word("use_sprite_mesh"), pImage->m_UseSpriteMesh, 1);
                PropertyCheckbox(grid, lang.Word("preserve_aspect"), pImage->m_PreserveAspect, 1);
                break;
            case EUiImageType::SLICED:
            case EUiImageType::TILED:
            {
                PropertyCheckbox(grid, lang.Word("fill_center"), pImage->m_FillCenter, 1);
                PropertyFloat(grid, lang.Word("pixels_per_unit_multiplier"), pImage->m_PixelsPerUnitMultiplier, 0.01f,
                              0.01f, 1000.0f, 1);
                PropertyLabel(lang.Word("border_l_b_r_t"), 1);
                ImGui::PushID("Border");
                float aBorder[4] = { pImage->m_aBorder[0], pImage->m_aBorder[1], pImage->m_aBorder[2],
                                     pImage->m_aBorder[3] };
                if (ImGui::DragFloat4("##border", aBorder, 0.5f, 0.0f, 4096.0f, "%g"))
                {
                    for (int i = 0; i < 4; ++i)
                    {
                        pImage->m_aBorder[i] = std::max(0.0f, aBorder[i]);
                    }
                    grid.m_Changed = true;
                }
                TrackActivation(grid);
                ImGui::PopID();
                break;
            }
            case EUiImageType::FILLED:
            {
                const char* const apFillMethods[] = { lang.Word("horizontal"), lang.Word("vertical"),
                                                      lang.Word("radial_90"), lang.Word("radial_180"),
                                                      lang.Word("radial_360") };
                if (PropertyEnum(grid, lang.Word("fill_method"), pImage->m_FillMethod, apFillMethods,
                                 IM_ARRAYSIZE(apFillMethods), 1))
                {
                    pImage->m_FillOrigin = 0;
                }
                const char* const apHorizontalOrigins[] = { lang.Word("left"), lang.Word("right") };
                const char* const apVerticalOrigins[] = { lang.Word("bottom"), lang.Word("top") };
                const char* const apRadial90Origins[] = { lang.Word("bottom_left"), lang.Word("top_left"),
                                                          lang.Word("top_right"), lang.Word("bottom_right") };
                const char* const apRadial180Origins[] = { lang.Word("bottom"), lang.Word("left"), lang.Word("top"),
                                                           lang.Word("right") };
                const char* const apRadial360Origins[] = { lang.Word("bottom"), lang.Word("right"), lang.Word("top"),
                                                           lang.Word("left") };
                const char* const* apOrigins = apRadial360Origins;
                int originCount = 4;
                switch (pImage->m_FillMethod)
                {
                    case EUiFillMethod::HORIZONTAL:
                        apOrigins = apHorizontalOrigins;
                        originCount = 2;
                        break;
                    case EUiFillMethod::VERTICAL:
                        apOrigins = apVerticalOrigins;
                        originCount = 2;
                        break;
                    case EUiFillMethod::RADIAL_90:
                        apOrigins = apRadial90Origins;
                        break;
                    case EUiFillMethod::RADIAL_180:
                        apOrigins = apRadial180Origins;
                        break;
                    case EUiFillMethod::RADIAL_360:
                        break;
                }
                PropertyEnum(grid, lang.Word("fill_origin"), pImage->m_FillOrigin, apOrigins, originCount, 1);
                PropertySlider(grid, lang.Word("fill_amount"), pImage->m_FillAmount, 0.0f, 1.0f, 1);
                if (pImage->m_FillMethod != EUiFillMethod::HORIZONTAL &&
                    pImage->m_FillMethod != EUiFillMethod::VERTICAL)
                {
                    PropertyCheckbox(grid, lang.Word("clockwise"), pImage->m_FillClockwise, 1);
                }
                PropertyCheckbox(grid, lang.Word("preserve_aspect"), pImage->m_PreserveAspect, 1);
                break;
            }
        }
    }
    ImGui::EndTable();

    if (!pImage->m_SourceTexture.empty() && pImage->m_ImageType == EUiImageType::SIMPLE)
    {
        const float buttonWidth =
            ImGui::CalcTextSize(lang.Word("set_native_size")).x + ImGui::GetStyle().FramePadding.x * 2.0f;
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - buttonWidth);
        const bool hasTexture = pImage->m_TextureLoaded && pImage->m_RuntimeTexture.width > 0;
        ImGui::BeginDisabled(!hasTexture);
        if (ImGui::Button(lang.Word("set_native_size")))
        {
            if (auto* pRect = entity.GetRectTransformComponent())
            {
                editor.SaveState();
                pRect->m_AnchorMax = pRect->m_AnchorMin;
                pRect->m_Size = { static_cast<float>(pImage->m_RuntimeTexture.width),
                                  static_cast<float>(pImage->m_RuntimeTexture.height) };
                grid.m_Changed = true;
            }
        }
        ImGui::EndDisabled();
    }
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawPanelComponent(CEditor& editor, CEntity& entity, CPanelComponent* pPanel)
{
    if (!pPanel || !BeginPropertyGrid("##Panel"))
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    PropertySprite(grid, lang.Word("source_image"), pPanel->m_BackgroundImage);
    PropertyColor(grid, lang.Word("color"), pPanel->m_BackgroundColor);
    PropertyCheckbox(grid, lang.Word("raycast_target"), pPanel->m_RaycastTarget);
    ImGui::EndTable();
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawUiTextComponent(CEditor& editor, CEntity& entity, CTextComponent* pText)
{
    if (!pText)
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    ImGui::TextUnformatted(lang.Word("text"));
    const bool localized = quark::CLocalization::Get().HasKey(pText->m_LocalizationKey);
    char aText[4096] = {};
    std::snprintf(aText, sizeof(aText), "%s", (localized ? pText->GetDisplayText() : pText->m_Text).c_str());
    ImGui::BeginDisabled(localized);
    if (ImGui::InputTextMultiline("##Text", aText, sizeof(aText), ImVec2(-FLT_MIN, 82.0f)))
    {
        pText->m_Text = aText;
        grid.m_Changed = true;
    }
    TrackActivation(grid);
    ImGui::EndDisabled();
    if (BeginPropertyGrid("##TextLocalization"))
    {
        DrawLocalizationKeyRow(grid, pText->m_LocalizationKey);
        ImGui::EndTable();
    }

    ImGui::Spacing();
    ImGui::TextUnformatted(lang.Word("character"));
    if (BeginPropertyGrid("##TextCharacter"))
    {
        DrawFontRow(grid, pText->m_Font);
        const char* const apFontStyles[] = { lang.Word("normal"), lang.Word("bold"), lang.Word("italic"),
                                             lang.Word("bold_and_italic") };
        PropertyEnum(grid, lang.Word("font_style"), pText->m_FontStyle, apFontStyles, IM_ARRAYSIZE(apFontStyles));
        PropertyFloat(grid, lang.Word("font_size"), pText->m_FontSize, 0.2f, 1.0f, 512.0f);
        PropertyFloat(grid, lang.Word("line_spacing"), pText->m_LineSpacing, 0.01f, 0.0f, 10.0f);
        PropertyCheckbox(grid, lang.Word("rich_text"), pText->m_RichText);
        ImGui::EndTable();
    }

    ImGui::Spacing();
    ImGui::TextUnformatted(lang.Word("paragraph"));
    if (BeginPropertyGrid("##TextParagraph"))
    {
        PropertyLabel(lang.Word("alignment"), 0);
        ImGui::PushID("Alignment");
        const char* const apHorizontalIcons[] = { "L", "C", "R" };
        const char* const apVerticalIcons[] = { "T", "M", "B" };
        const auto alignmentButton = [&](const char* pIcon, bool active) -> bool
        {
            if (active)
            {
                ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
            }
            const bool clicked = ImGui::Button(pIcon, ImVec2(ImGui::GetFrameHeight(), 0.0f));
            if (active)
            {
                ImGui::PopStyleColor();
            }
            return clicked && !active;
        };
        for (int i = 0; i < 3; ++i)
        {
            ImGui::PushID(i);
            if (alignmentButton(apHorizontalIcons[i], static_cast<int>(pText->m_HorizontalAlignment) == i))
            {
                editor.SaveState();
                pText->m_HorizontalAlignment = static_cast<EUiTextAlignment>(i);
                grid.m_Changed = true;
            }
            ImGui::PopID();
            ImGui::SameLine(0.0f, 2.0f);
        }
        ImGui::SameLine(0.0f, ImGui::GetStyle().ItemSpacing.x * 2.0f);
        for (int i = 0; i < 3; ++i)
        {
            ImGui::PushID(10 + i);
            if (alignmentButton(apVerticalIcons[i], static_cast<int>(pText->m_VerticalAlignment) == i))
            {
                editor.SaveState();
                pText->m_VerticalAlignment = static_cast<EUiTextVerticalAlignment>(i);
                grid.m_Changed = true;
            }
            ImGui::PopID();
            if (i < 2)
            {
                ImGui::SameLine(0.0f, 2.0f);
            }
        }
        ImGui::PopID();
        PropertyCheckbox(grid, lang.Word("align_by_geometry"), pText->m_AlignByGeometry);
        const char* const apHorizontalOverflow[] = { lang.Word("wrap"), lang.Word("overflow") };
        const char* const apVerticalOverflow[] = { lang.Word("truncate"), lang.Word("overflow") };
        int horizontalOverflow = pText->m_HorizontalOverflow == EUiTextOverflow::WRAP ? 0 : 1;
        if (PropertyEnum(grid, lang.Word("horizontal_overflow"), horizontalOverflow, apHorizontalOverflow,
                         IM_ARRAYSIZE(apHorizontalOverflow)))
        {
            pText->m_HorizontalOverflow = horizontalOverflow == 0 ? EUiTextOverflow::WRAP : EUiTextOverflow::TRUNCATE;
        }
        int verticalOverflow = pText->m_VerticalOverflow == EUiTextOverflow::TRUNCATE ? 0 : 1;
        if (PropertyEnum(grid, lang.Word("vertical_overflow"), verticalOverflow, apVerticalOverflow,
                         IM_ARRAYSIZE(apVerticalOverflow)))
        {
            pText->m_VerticalOverflow = verticalOverflow == 0 ? EUiTextOverflow::TRUNCATE : EUiTextOverflow::WRAP;
        }
        PropertyCheckbox(grid, lang.Word("best_fit"), pText->m_BestFit);
        if (pText->m_BestFit)
        {
            PropertyInt(grid, lang.Word("min_size"), pText->m_BestFitMinSize, 0, 300, 1);
            PropertyInt(grid, lang.Word("max_size"), pText->m_BestFitMaxSize, 1, 300, 1);
            pText->m_BestFitMaxSize = std::max(pText->m_BestFitMaxSize, pText->m_BestFitMinSize);
        }
        PropertySpacer();
        PropertyColor(grid, lang.Word("color"), pText->m_Color);
        DrawMaterialRow(grid, pText->m_Material);
        PropertyCheckbox(grid, lang.Word("raycast_target"), pText->m_RaycastTarget);
        PropertyCheckbox(grid, lang.Word("maskable"), pText->m_Maskable);
        ImGui::EndTable();
    }
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawButtonComponent(CEditor& editor, CEntity& entity, CButtonComponent* pButton)
{
    if (!pButton)
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    if (BeginPropertyGrid("##Button"))
    {
        DrawSelectableProperties(grid, pButton->m_Selectable);
        ImGui::EndTable();
    }
    DrawPersistentCalls(grid, lang.Word("on_click"), pButton->m_vOnClick);
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawSliderComponent(CEditor& editor, CEntity& entity, CSliderComponent* pSlider)
{
    if (!pSlider)
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    if (BeginPropertyGrid("##Slider"))
    {
        DrawSelectableProperties(grid, pSlider->m_Selectable);
        PropertySpacer();
        const TEntityFilter fnRectFilter = [](const CEntity& candidate)
        {
            return candidate.GetRectTransformComponent() != nullptr;
        };
        PropertyEntityReference(grid, lang.Word("fill_rect"), pSlider->m_FillRectId, "Rect Transform", fnRectFilter);
        PropertyEntityReference(grid, lang.Word("handle_rect"), pSlider->m_HandleRectId, "Rect Transform",
                                fnRectFilter);
        PropertySpacer();
        const char* const apDirections[] = { lang.Word("left_to_right"), lang.Word("right_to_left"),
                                             lang.Word("bottom_to_top"), lang.Word("top_to_bottom") };
        PropertyEnum(grid, lang.Word("direction"), pSlider->m_Direction, apDirections, IM_ARRAYSIZE(apDirections));
        float minValue = pSlider->m_MinValue;
        float maxValue = pSlider->m_MaxValue;
        const bool minChanged = PropertyFloat(grid, lang.Word("min_value"), minValue, 0.01f, 0.0f, 0.0f);
        const bool maxChanged = PropertyFloat(grid, lang.Word("max_value"), maxValue, 0.01f, 0.0f, 0.0f);
        if (minChanged || maxChanged)
        {
            pSlider->m_MinValue = pSlider->m_WholeNumbers ? std::round(minValue) : minValue;
            pSlider->m_MaxValue = pSlider->m_WholeNumbers ? std::round(maxValue) : maxValue;
            pSlider->m_Value = pSlider->ClampValue(pSlider->m_Value);
        }
        if (PropertyCheckbox(grid, lang.Word("whole_numbers"), pSlider->m_WholeNumbers))
        {
            pSlider->m_Value = pSlider->ClampValue(pSlider->m_Value);
        }
        float value = pSlider->m_Value;
        if (PropertySlider(grid, lang.Word("value"), value, std::min(pSlider->m_MinValue, pSlider->m_MaxValue),
                           std::max(pSlider->m_MinValue, pSlider->m_MaxValue)))
        {
            pSlider->m_Value = pSlider->ClampValue(value);
        }
        ImGui::EndTable();
    }
    DrawPersistentCalls(grid, lang.Word("on_value_changed_single"), pSlider->m_vOnValueChanged);
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawInputFieldComponent(CEditor& editor, CEntity& entity, CInputFieldComponent* pField)
{
    if (!pField)
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    if (BeginPropertyGrid("##InputField"))
    {
        DrawSelectableProperties(grid, pField->m_Selectable);
        PropertySpacer();
        PropertyEntityReference(grid, lang.Word("text_component"), pField->m_TextId, "Text", HasText);
        PropertyEntityReference(grid, lang.Word("placeholder"), pField->m_PlaceholderId, "Graphic", IsGraphicEntity);
        ImGui::EndTable();
    }

    ImGui::Spacing();
    ImGui::TextUnformatted(lang.Word("text"));
    std::string text = pField->m_Text;
    if (InputTextArea("##InputText", text))
    {
        quark::ui::CUiTextEditor textEditor(*pField);
        textEditor.SelectAll();
        textEditor.EraseSelection();
        textEditor.Insert(text);
        grid.m_Changed = true;
    }
    TrackActivation(grid);

    if (BeginPropertyGrid("##InputFieldText"))
    {
        PropertyInt(grid, lang.Word("character_limit"), pField->m_CharacterLimit, 0, 100000);
        const char* const apContentTypes[] = { lang.Word("standard"),       lang.Word("integer_number"),
                                               lang.Word("decimal_number"), lang.Word("alphanumeric"),
                                               lang.Word("name"),           lang.Word("email_address"),
                                               lang.Word("password"),       lang.Word("pin_code") };
        PropertyEnum(grid, lang.Word("content_type"), pField->m_ContentType, apContentTypes,
                     IM_ARRAYSIZE(apContentTypes));
        const char* const apLineTypes[] = { lang.Word("single_line"), lang.Word("multi_line_submit"),
                                            lang.Word("multi_line_newline") };
        PropertyEnum(grid, lang.Word("line_type"), pField->m_LineType, apLineTypes, IM_ARRAYSIZE(apLineTypes));
        PropertySpacer();
        PropertyFloat(grid, lang.Word("caret_blink_rate"), pField->m_CaretBlinkRate, 0.01f, 0.0f, 4.0f);
        PropertyInt(grid, lang.Word("caret_width"), pField->m_CaretWidth, 1, 5);
        PropertyCheckbox(grid, lang.Word("custom_caret_color"), pField->m_CustomCaretColor);
        if (pField->m_CustomCaretColor)
        {
            PropertyColor(grid, lang.Word("caret_color"), pField->m_CaretColor, 1);
        }
        PropertyColor(grid, lang.Word("selection_color"), pField->m_SelectionColor);
        PropertyCheckbox(grid, lang.Word("read_only"), pField->m_ReadOnly);
        ImGui::EndTable();
    }
    DrawPersistentCalls(grid, lang.Word("on_value_changed_string"), pField->m_vOnValueChanged);
    DrawPersistentCalls(grid, lang.Word("on_submit_string"), pField->m_vOnSubmit);
    DrawPersistentCalls(grid, lang.Word("on_end_edit_string"), pField->m_vOnEndEdit);
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawDropdownComponent(CEditor& editor, CEntity& entity, CDropdownComponent* pDropdown)
{
    if (!pDropdown)
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    if (BeginPropertyGrid("##Dropdown"))
    {
        DrawSelectableProperties(grid, pDropdown->m_Selectable);
        PropertySpacer();
        const TEntityFilter fnRectFilter = [](const CEntity& candidate)
        {
            return candidate.GetRectTransformComponent() != nullptr;
        };
        const TEntityFilter fnImageFilter = [](const CEntity& candidate)
        {
            return candidate.GetImageComponent() != nullptr;
        };
        PropertyEntityReference(grid, lang.Word("template"), pDropdown->m_TemplateId, "Rect Transform", fnRectFilter);
        PropertyEntityReference(grid, lang.Word("caption_text"), pDropdown->m_CaptionTextId, "Text", HasText);
        PropertyEntityReference(grid, lang.Word("caption_image"), pDropdown->m_CaptionImageId, "Image", fnImageFilter);
        PropertyEntityReference(grid, lang.Word("item_text"), pDropdown->m_ItemTextId, "Text", HasText);
        PropertyEntityReference(grid, lang.Word("item_image"), pDropdown->m_ItemImageId, "Image", fnImageFilter);
        PropertySpacer();
        PropertyInt(grid, lang.Word("value"), pDropdown->m_Value, 0,
                    std::max(0, static_cast<int>(pDropdown->m_vOptions.size()) - 1));
        ImGui::EndTable();
    }
    DrawDropdownOptions(grid, *pDropdown);
    DrawPersistentCalls(grid, lang.Word("on_value_changed_integer"), pDropdown->m_vOnValueChanged);
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawToggleComponent(CEditor& editor, CEntity& entity, CToggleComponent* pToggle)
{
    if (!pToggle)
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    if (BeginPropertyGrid("##Toggle"))
    {
        DrawSelectableProperties(grid, pToggle->m_Selectable);
        PropertySpacer();
        PropertyCheckbox(grid, lang.Word("is_on"), pToggle->m_IsOn);
        const char* const apToggleTransitions[] = { lang.Word("none"), lang.Word("fade") };
        PropertyEnum(grid, lang.Word("toggle_transition"), pToggle->m_ToggleTransition, apToggleTransitions,
                     IM_ARRAYSIZE(apToggleTransitions));
        PropertyEntityReference(grid, lang.Word("graphic"), pToggle->m_GraphicId, "Graphic", IsGraphicEntity, 0,
                                GraphicTypeLabel);
        const TEntityFilter fnGroupFilter = [](const CEntity& candidate)
        {
            return HasComponentType(candidate, COMPONENT_TOGGLE_GROUP);
        };
        PropertyEntityReference(grid, lang.Word("group"), pToggle->m_GroupId, "Toggle Group", fnGroupFilter);
        ImGui::EndTable();
    }
    DrawPersistentCalls(grid, lang.Word("on_value_changed_boolean"), pToggle->m_vOnValueChanged);
    if (grid.m_Changed)
    {
        pToggle->m_GraphicStateApplied = false;
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawToggleGroupComponent(CEditor& editor, CEntity& entity, CToggleGroupComponent* pGroup)
{
    if (!pGroup || !BeginPropertyGrid("##ToggleGroup"))
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    PropertyCheckbox(grid, lang.Word("allow_switch_off"), pGroup->m_AllowSwitchOff);
    ImGui::EndTable();
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawProgressBarComponent(CEditor& editor, CEntity& entity, CProgressBarComponent* pProgressBar)
{
    if (!pProgressBar || !BeginPropertyGrid("##ProgressBar"))
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    const char* const apDirections[] = { lang.Word("left_to_right"), lang.Word("right_to_left"),
                                         lang.Word("bottom_to_top"), lang.Word("top_to_bottom") };
    PropertyEnum(grid, lang.Word("direction"), pProgressBar->m_Direction, apDirections, IM_ARRAYSIZE(apDirections));
    PropertyFloat(grid, lang.Word("min_value"), pProgressBar->m_MinValue, 0.01f, 0.0f, 0.0f);
    PropertyFloat(grid, lang.Word("max_value"), pProgressBar->m_MaxValue, 0.01f, 0.0f, 0.0f);
    PropertySlider(grid, lang.Word("value"), pProgressBar->m_Value,
                   std::min(pProgressBar->m_MinValue, pProgressBar->m_MaxValue),
                   std::max(pProgressBar->m_MinValue, pProgressBar->m_MaxValue));
    PropertySpacer();
    PropertyColor(grid, lang.Word("background_color"), pProgressBar->m_BackgroundColor);
    PropertyColor(grid, lang.Word("fill_color"), pProgressBar->m_FillColor);
    PropertyColor(grid, lang.Word("border_color"), pProgressBar->m_BorderColor);
    PropertyCheckbox(grid, lang.Word("show_percentage"), pProgressBar->m_ShowPercentageText);
    if (pProgressBar->m_ShowPercentageText)
    {
        PropertyColor(grid, lang.Word("text_color"), pProgressBar->m_TextColor, 1);
    }
    PropertyCheckbox(grid, lang.Word("raycast_target"), pProgressBar->m_RaycastTarget);
    ImGui::EndTable();
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawScrollViewComponent(CEditor& editor, CEntity& entity, CScrollViewComponent* pScrollView)
{
    if (!pScrollView || !BeginPropertyGrid("##ScrollView"))
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    const TEntityFilter fnRectFilter = [](const CEntity& candidate)
    {
        return candidate.GetRectTransformComponent() != nullptr;
    };
    PropertyEntityReference(grid, lang.Word("content"), pScrollView->m_ContentEntityId, "Rect Transform", fnRectFilter);
    PropertyCheckbox(grid, lang.Word("horizontal"), pScrollView->m_Horizontal);
    PropertyCheckbox(grid, lang.Word("vertical"), pScrollView->m_Vertical);
    const char* const apMovementTypes[] = { lang.Word("unrestricted"), lang.Word("elastic"), lang.Word("clamped") };
    PropertyEnum(grid, lang.Word("movement_type"), pScrollView->m_MovementType, apMovementTypes,
                 IM_ARRAYSIZE(apMovementTypes));
    if (pScrollView->m_MovementType == 1)
    {
        PropertyFloat(grid, lang.Word("elasticity"), pScrollView->m_Elasticity, 0.01f, 0.0f, 10.0f, 1);
    }
    PropertyCheckbox(grid, lang.Word("inertia"), pScrollView->m_Inertia);
    if (pScrollView->m_Inertia)
    {
        PropertyFloat(grid, lang.Word("deceleration_rate"), pScrollView->m_DecelerationRate, 0.001f, 0.0f, 1.0f, 1);
    }
    PropertyFloat(grid, lang.Word("scroll_sensitivity"), pScrollView->m_ScrollSensitivity, 0.5f, 0.0f, 1000.0f);
    if (pScrollView->m_ContentEntityId < 0)
    {
        PropertyVec2(grid, lang.Word("content_size"), pScrollView->m_ContentSize, 1.0f);
    }
    PropertySpacer();
    PropertyCheckbox(grid, lang.Word("horizontal_scrollbar"), pScrollView->m_ShowHorizontalScrollbar);
    PropertyCheckbox(grid, lang.Word("vertical_scrollbar"), pScrollView->m_ShowVerticalScrollbar);
    PropertyColor(grid, lang.Word("background_color"), pScrollView->m_BackgroundColor);
    PropertyColor(grid, lang.Word("scrollbar_track_color"), pScrollView->m_ScrollbarTrackColor);
    PropertyColor(grid, lang.Word("scrollbar_thumb_color"), pScrollView->m_ScrollbarThumbColor);
    PropertyCheckbox(grid, lang.Word("raycast_target"), pScrollView->m_RaycastTarget);
    ImGui::EndTable();
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}
