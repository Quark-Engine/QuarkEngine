#include "editor/editor_components_ui.h"

#include "editor/editor_component_widgets.h"
#include "editor/editor_theme.h"
#include "editor/editor_tilemap_brush.h"
#include "imgui.h"
#include "entity.h"
#include "engine/sprite_geometry.h"
#include "engine/sprite_system.h"
#include "editor/editor.h"
#include "language_manager.h"
#include "qcImGui.h"

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <filesystem>
#include <string>

#define lang CLanguageManager::Get()

using namespace component_widgets;

namespace
{
    bool TileSpriteThumbnail(const char* pId, const quark::SSprite& sprite, float size, int transform = 0)
    {
        const ImTextureID textureId = sprite.m_IsValid ? QcImGuiGetTextureId(&sprite.m_Texture) : ImTextureID_Invalid;
        const ImVec2 padding = ImGui::GetStyle().FramePadding;
        const bool pressed = ImGui::Button(pId, ImVec2(size + padding.x * 2.0f, size + padding.y * 2.0f));
        if (textureId == ImTextureID_Invalid)
        {
            return pressed;
        }
        const float width = static_cast<float>(sprite.m_Texture.width);
        const float height = static_cast<float>(sprite.m_Texture.height);
        float left = sprite.m_Source.x / width;
        float right = left + sprite.m_Source.width / width;
        float top = sprite.m_Source.y / height;
        float bottom = top + sprite.m_Source.height / height;
        if ((transform & quark::tilemaps::TRANSFORM_FLIP_X) != 0)
        {
            std::swap(left, right);
        }
        if ((transform & quark::tilemaps::TRANSFORM_FLIP_Y) != 0)
        {
            std::swap(top, bottom);
        }
        const std::array<ImVec2, 4> aTexCoords = { ImVec2(left, bottom), ImVec2(right, bottom), ImVec2(right, top),
                                                   ImVec2(left, top) };
        const ImVec2 min(ImGui::GetItemRectMin().x + padding.x, ImGui::GetItemRectMin().y + padding.y);
        const ImVec2 max(min.x + size, min.y + size);
        const std::array<ImVec2, 4> aCorners = { ImVec2(min.x, max.y), ImVec2(max.x, max.y), ImVec2(max.x, min.y),
                                                 ImVec2(min.x, min.y) };
        const size_t rotation = static_cast<size_t>(quark::tilemaps::GetRotation(transform));
        std::array<ImVec2, 4> aUv;
        for (size_t corner = 0; corner < aUv.size(); ++corner)
        {
            aUv[(corner + rotation) % aUv.size()] = aTexCoords[corner];
        }
        ImGui::GetWindowDrawList()->AddImageQuad(ImTextureRef(textureId), aCorners[3], aCorners[2], aCorners[1],
                                                 aCorners[0], aUv[3], aUv[2], aUv[1], aUv[0]);
        return pressed;
    }

    bool DrawTileTransformButtons(int& transform, float width)
    {
        const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
        const float buttonWidth = width > 0.0f ? std::floor((width - spacing * 3.0f) / 4.0f) : 0.0f;
        const int previous = transform;
        if (ImGui::Button(lang.Word("rot_l"), ImVec2(buttonWidth, 0.0f)))
        {
            transform = quark::tilemaps::RotateTransform(transform, 1);
        }
        ImGui::SetItemTooltip("%s", lang.Word("rotate_90_degrees_counterclockwise"));
        ImGui::SameLine(0.0f, spacing);
        if (ImGui::Button(lang.Word("rot_r"), ImVec2(buttonWidth, 0.0f)))
        {
            transform = quark::tilemaps::RotateTransform(transform, -1);
        }
        ImGui::SetItemTooltip("%s", lang.Word("rotate_90_degrees_clockwise"));
        ImGui::SameLine(0.0f, spacing);
        if (ImGui::Button(lang.Word("flip_x"), ImVec2(buttonWidth, 0.0f)))
        {
            transform = quark::tilemaps::FlipTransform(transform, true);
        }
        ImGui::SetItemTooltip("%s", lang.Word("mirror_horizontally_shift"));
        ImGui::SameLine(0.0f, spacing);
        if (ImGui::Button(lang.Word("flip_y"), ImVec2(buttonWidth, 0.0f)))
        {
            transform = quark::tilemaps::FlipTransform(transform, false);
        }
        ImGui::SetItemTooltip("%s", lang.Word("mirror_vertically_shift"));
        return transform != previous;
    }

    std::string TilesetLabel(const CTilemapComponent& tilemap, int tileset)
    {
        const std::string& path = tilemap.m_vTilesets[static_cast<size_t>(tileset)];
        const std::string name =
            path.empty() ? std::string(lang.Word("none")) : std::filesystem::path(path).stem().string();
        return std::to_string(tileset + 1) + ": " + name;
    }

    bool TileSpriteField(const char* pId, const CTilemapComponent& tilemap, quark::STileSprite& sprite, float size)
    {
        constexpr float POPUP_WIDTH = 320.0f;
        ImGui::PushID(pId);
        if (TileSpriteThumbnail("##sprite", CTilemapBrush::GetTileSprite(tilemap, sprite), size, sprite.m_Transform))
        {
            ImGui::OpenPopup("##TileSpritePopup");
        }
        ImGui::SetItemTooltip("%s", lang.Word("click_to_choose_the_sprite_rotation_and"));
        bool changed = false;
        ImGui::SetNextWindowSize(ImVec2(POPUP_WIDTH, 0.0f));
        if (ImGui::BeginPopup("##TileSpritePopup"))
        {
            const int tilesetCount = static_cast<int>(tilemap.m_vTilesets.size());
            if (tilesetCount == 0)
            {
                ImGui::TextDisabled("%s", lang.Word("add_a_tileset_first"));
            }
            else
            {
                int tileset = std::clamp(sprite.m_Tileset, 0, tilesetCount - 1);
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::BeginCombo("##Tileset", TilesetLabel(tilemap, tileset).c_str()))
                {
                    for (int i = 0; i < tilesetCount; ++i)
                    {
                        if (ImGui::Selectable(TilesetLabel(tilemap, i).c_str(), i == tileset))
                        {
                            tileset = i;
                        }
                    }
                    ImGui::EndCombo();
                }
                const std::string& path = tilemap.m_vTilesets[static_cast<size_t>(tileset)];
                const int spriteCount = quark::CSpriteSystem::Get().GetSpriteCount(path);
                changed |= DrawTileTransformButtons(sprite.m_Transform, ImGui::GetContentRegionAvail().x);
                int index = tileset == sprite.m_Tileset ? sprite.m_Sprite : -1;
                if (spriteCount > 0 && DrawSpriteSheetPicker(path, index, spriteCount))
                {
                    sprite = { tileset, index, sprite.m_Transform };
                    changed = true;
                    ImGui::CloseCurrentPopup();
                }
            }
            ImGui::EndPopup();
        }
        ImGui::PopID();
        return changed;
    }

    bool DrawNeighborGrid(const CTilemapComponent& tilemap, quark::STileRule& rule, float cellSize)
    {
        constexpr int CENTER_CELL = 4;
        const ImVec4 thisColor(0.45f, 0.9f, 0.45f, 1.0f);
        const ImVec4 notThisColor(1.0f, 0.4f, 0.4f, 1.0f);
        const float spacing = 2.0f;
        bool changed = false;
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(spacing, spacing));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, 0.0f));
        ImGui::BeginGroup();
        int neighbor = 0;
        for (int cell = 0; cell < quark::tilemaps::BLOCK_SIZE * quark::tilemaps::BLOCK_SIZE; ++cell)
        {
            if (cell % quark::tilemaps::BLOCK_SIZE != 0)
            {
                ImGui::SameLine();
            }
            ImGui::PushID(cell);
            if (cell == CENTER_CELL)
            {
                changed |= TileSpriteField("##output", tilemap, rule.m_Sprite, cellSize);
                ImGui::PopID();
                continue;
            }
            quark::ETileNeighbor& state = rule.m_aNeighbors[static_cast<size_t>(neighbor++)];
            const char* pLabel = state == quark::ETileNeighbor::SAME ? "+"
                : state == quark::ETileNeighbor::NOT_SAME            ? "x"
                                                                     : "";
            ImGui::PushStyleColor(ImGuiCol_Text, state == quark::ETileNeighbor::SAME ? thisColor : notThisColor);
            if (ImGui::Button(pLabel, ImVec2(cellSize, cellSize)))
            {
                state = static_cast<quark::ETileNeighbor>((static_cast<int>(state) + 1) % 3);
                changed = true;
            }
            ImGui::PopStyleColor();
            ImGui::SetItemTooltip("%s", lang.Word("empty_any_neighbor_same_rule_tile_x_anyt"));
            ImGui::PopID();
        }
        ImGui::EndGroup();
        ImGui::PopStyleVar(2);
        return changed;
    }

    bool DrawRuleTemplatePopup(CEditor& editor, CTilemapComponent& tilemap, quark::SRuleTile& ruleTile)
    {
        constexpr float POPUP_WIDTH = 340.0f;
        STilemapEditState& state = editor.m_Ui.m_TilemapEdit;
        bool changed = false;
        ImGui::SetNextWindowSize(ImVec2(POPUP_WIDTH, 0.0f));
        if (!ImGui::BeginPopup("##RuleTemplate"))
        {
            return false;
        }
        const int tilesetCount = static_cast<int>(tilemap.m_vTilesets.size());
        if (tilesetCount == 0)
        {
            ImGui::TextDisabled("%s", lang.Word("add_a_tileset_first"));
            ImGui::EndPopup();
            return false;
        }
        ImGui::TextWrapped("%s", lang.Word("pick_the_top_left_tile_of_a_3x3_block_co"));
        ImGui::Checkbox(lang.Word("inner_corners"), &state.m_RuleTemplateInnerCorners);
        ImGui::SetItemTooltip("%s", lang.Word("rule_template_inner_corners_hint"));
        state.m_RuleTemplateTileset = std::clamp(state.m_RuleTemplateTileset, 0, tilesetCount - 1);
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::BeginCombo("##TemplateTileset", TilesetLabel(tilemap, state.m_RuleTemplateTileset).c_str()))
        {
            for (int i = 0; i < tilesetCount; ++i)
            {
                if (ImGui::Selectable(TilesetLabel(tilemap, i).c_str(), i == state.m_RuleTemplateTileset))
                {
                    state.m_RuleTemplateTileset = i;
                }
            }
            ImGui::EndCombo();
        }
        const std::string& path = tilemap.m_vTilesets[static_cast<size_t>(state.m_RuleTemplateTileset)];
        const int spriteCount = quark::CSpriteSystem::Get().GetSpriteCount(path);
        const int columns = quark::CSpriteSystem::Get().GetSheetColumns(path);
        if (spriteCount > 0)
        {
            DrawSpriteSheetPicker(path, state.m_RuleTemplateSprite, spriteCount);
        }
        const bool canMake = quark::tilemaps::CanMakeBlockRules(state.m_RuleTemplateSprite, columns, spriteCount,
                                                                state.m_RuleTemplateInnerCorners);
        if (!canMake)
        {
            ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.3f, 1.0f), "%s",
                               state.m_RuleTemplateInnerCorners ? lang.Word("a_3x3_block_and_the_2x2_inner_corners_do")
                                                                : lang.Word("a_3x3_block_does_not_fit_from_this_tile"));
        }
        ImGui::BeginDisabled(!canMake);
        if (ImGui::Button(lang.Word("generate_rules"), ImVec2(ImGui::GetContentRegionAvail().x, 0.0f)))
        {
            editor.SaveState();
            ruleTile = quark::tilemaps::MakeBlockRuleTile(ruleTile.m_Name, state.m_RuleTemplateTileset,
                                                          state.m_RuleTemplateSprite, columns,
                                                          state.m_RuleTemplateInnerCorners);
            changed = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::EndPopup();
        return changed;
    }

    bool DrawRuleTileEditor(CEditor& editor, CTilemapComponent& tilemap, quark::SRuleTile& ruleTile)
    {
        constexpr float CELL_SIZE = 22.0f;
        bool changed = false;
        std::array<char, 64> aName = {};
        ruleTile.m_Name.copy(aName.data(), aName.size() - 1);
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::InputTextWithHint("##RuleTileName", lang.Word("name"), aName.data(), aName.size()))
        {
            ruleTile.m_Name = aName.data();
            editor.m_SceneDirty = true;
        }
        if (ImGui::IsItemActivated())
        {
            editor.SaveState();
        }
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(lang.Word("default_sprite"));
        ImGui::SameLine();
        quark::STileSprite defaultSprite = ruleTile.m_Default;
        if (TileSpriteField("##Default", tilemap, defaultSprite, CELL_SIZE))
        {
            editor.SaveState();
            ruleTile.m_Default = defaultSprite;
            changed = true;
        }
        ImGui::SameLine();
        if (ImGui::Button(lang.Word("n3x3_template")))
        {
            ImGui::OpenPopup("##RuleTemplate");
        }
        changed |= DrawRuleTemplatePopup(editor, tilemap, ruleTile);
        ImGui::TextDisabled("%s", lang.Word("rules_are_checked_from_the_top_the_first"));
        int movedRule = -1;
        int moveTarget = -1;
        int removedRule = -1;
        const int ruleCount = static_cast<int>(ruleTile.m_vRules.size());
        for (int i = 0; i < ruleCount; ++i)
        {
            ImGui::PushID(i);
            ImGui::Separator();
            quark::STileRule rule = ruleTile.m_vRules[static_cast<size_t>(i)];
            if (DrawNeighborGrid(tilemap, rule, CELL_SIZE))
            {
                editor.SaveState();
                ruleTile.m_vRules[static_cast<size_t>(i)] = rule;
                changed = true;
            }
            ImGui::SameLine();
            ImGui::BeginGroup();
            ImGui::BeginDisabled(i == 0);
            if (ImGui::ArrowButton("##up", ImGuiDir_Up))
            {
                movedRule = i;
                moveTarget = i - 1;
            }
            ImGui::EndDisabled();
            ImGui::BeginDisabled(i + 1 == ruleCount);
            if (ImGui::ArrowButton("##down", ImGuiDir_Down))
            {
                movedRule = i;
                moveTarget = i + 1;
            }
            ImGui::EndDisabled();
            if (ImGui::Button("-", ImVec2(ImGui::GetFrameHeight(), 0.0f)))
            {
                removedRule = i;
            }
            ImGui::EndGroup();
            ImGui::PopID();
        }
        if (movedRule >= 0)
        {
            editor.SaveState();
            std::swap(ruleTile.m_vRules[static_cast<size_t>(movedRule)],
                      ruleTile.m_vRules[static_cast<size_t>(moveTarget)]);
            changed = true;
        }
        if (removedRule >= 0)
        {
            editor.SaveState();
            ruleTile.m_vRules.erase(ruleTile.m_vRules.begin() + removedRule);
            changed = true;
        }
        if (ImGui::Button(lang.Word("add_rule"), ImVec2(ImGui::GetContentRegionAvail().x, 0.0f)))
        {
            editor.SaveState();
            quark::STileRule rule;
            rule.m_Sprite = ruleTile.m_Default;
            ruleTile.m_vRules.push_back(rule);
            changed = true;
        }
        return changed;
    }

    void DrawRuleTilePalette(CEditor& editor, const CEntity& entity, CTilemapComponent& tilemap, SPropertyGrid& grid)
    {
        constexpr float THUMBNAIL_SIZE = 36.0f;
        STilemapEditState& state = editor.m_Ui.m_TilemapEdit;
        const int ruleTileCount = static_cast<int>(tilemap.m_vRuleTiles.size());
        if (ruleTileCount == 0)
        {
            ImGui::TextDisabled("%s", lang.Word("no_rule_tiles_yet"));
        }
        const float buttonWidth = THUMBNAIL_SIZE + ImGui::GetStyle().FramePadding.x * 2.0f;
        const float itemSpacing = ImGui::GetStyle().ItemSpacing.x;
        const int columns = std::max(
            1, static_cast<int>((ImGui::GetContentRegionAvail().x + itemSpacing) / (buttonWidth + itemSpacing)));
        for (int i = 0; i < ruleTileCount; ++i)
        {
            if (i % columns != 0)
            {
                ImGui::SameLine();
            }
            ImGui::PushID(i);
            const quark::SRuleTile& ruleTile = tilemap.m_vRuleTiles[static_cast<size_t>(i)];
            const bool isSelected = state.m_Brush.m_RuleTile == i;
            if (TileSpriteThumbnail("##rule", CTilemapBrush::GetTileSprite(tilemap, ruleTile.m_Default), THUMBNAIL_SIZE,
                                    ruleTile.m_Default.m_Transform))
            {
                state.m_Brush = { ruleTile.m_Default, i };
                state.m_SelectedRuleTile = i;
                if (editor.m_Scene2DMode && !editor.m_IsPlaying && state.m_EntityId != entity.m_Id)
                {
                    CTilemapBrush::Start(editor, entity, ETilemapTool::PAINT);
                }
            }
            if (isSelected)
            {
                ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
                                                    ImGui::GetColorU32(ImGuiCol_CheckMark), 0.0f, 2.0f);
            }
            ImGui::SetItemTooltip("%s", ruleTile.m_Name.c_str());
            ImGui::PopID();
        }
        const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
        const float halfWidth = std::floor((ImGui::GetContentRegionAvail().x - spacing) * 0.5f);
        if (ImGui::Button(lang.Word("add_rule_tile"), ImVec2(halfWidth, 0.0f)))
        {
            editor.SaveState();
            quark::SRuleTile ruleTile;
            ruleTile.m_Name = "Rule Tile " + std::to_string(ruleTileCount + 1);
            tilemap.m_vRuleTiles.push_back(ruleTile);
            state.m_SelectedRuleTile = ruleTileCount;
            grid.m_Changed = true;
        }
        ImGui::SameLine(0.0f, spacing);
        const bool hasSelection = state.m_SelectedRuleTile >= 0 && state.m_SelectedRuleTile < ruleTileCount;
        ImGui::BeginDisabled(!hasSelection);
        if (ImGui::Button(lang.Word("remove_rule_tile"), ImVec2(halfWidth, 0.0f)))
        {
            editor.SaveState();
            tilemap.RemoveRuleTile(state.m_SelectedRuleTile);
            if (state.m_Brush.m_RuleTile >= state.m_SelectedRuleTile)
            {
                state.m_Brush.m_RuleTile = quark::tilemaps::NO_RULE_TILE;
            }
            state.m_SelectedRuleTile = -1;
            grid.m_Changed = true;
        }
        ImGui::EndDisabled();
        if (state.m_SelectedRuleTile >= 0 && state.m_SelectedRuleTile < static_cast<int>(tilemap.m_vRuleTiles.size()))
        {
            ImGui::SeparatorText(lang.Word("rule_tile"));
            ImGui::PushID(state.m_SelectedRuleTile);
            if (DrawRuleTileEditor(editor, tilemap,
                                   tilemap.m_vRuleTiles[static_cast<size_t>(state.m_SelectedRuleTile)]))
            {
                tilemap.RefreshRuleTiles();
                grid.m_Changed = true;
            }
            ImGui::PopID();
        }
    }

    bool DrawTileAnimationFrames(const CTilemapComponent& tilemap, quark::STileAnimation& animation, float size)
    {
        bool custom = !animation.m_vFrames.empty();
        bool changed = false;
        if (ImGui::Checkbox(lang.Word("custom_frames"), &custom))
        {
            animation.m_vFrames.clear();
            const int length = std::max(animation.m_FrameCount, 1);
            for (int frame = 0; custom && frame < length; ++frame)
            {
                animation.m_vFrames.push_back(animation.m_First.m_Sprite + frame);
            }
            changed = true;
        }
        ImGui::SetItemTooltip("%s", lang.Word("play_any_sprites_of_the_first_sprite_s_t"));
        if (!custom)
        {
            return changed;
        }
        const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
        const float buttonWidth = size + ImGui::GetStyle().FramePadding.x * 2.0f;
        const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
        int removed = -1;
        for (size_t frame = 0; frame < animation.m_vFrames.size(); ++frame)
        {
            ImGui::PushID(static_cast<int>(frame));
            quark::STileSprite sprite = { animation.m_First.m_Tileset, animation.m_vFrames[frame] };
            if (TileSpriteField("##frame", tilemap, sprite, size))
            {
                animation.m_vFrames[frame] = sprite.m_Sprite;
                changed = true;
            }
            if (ImGui::IsItemClicked(ImGuiMouseButton_Right) && animation.m_vFrames.size() > 1)
            {
                removed = static_cast<int>(frame);
            }
            ImGui::PopID();
            if (ImGui::GetItemRectMax().x + spacing + buttonWidth <= right)
            {
                ImGui::SameLine(0.0f, spacing);
            }
        }
        if (removed >= 0)
        {
            animation.m_vFrames.erase(animation.m_vFrames.begin() + removed);
            changed = true;
        }
        ImGui::BeginDisabled(animation.m_vFrames.size() >= static_cast<size_t>(quark::tilemaps::MAX_ANIMATION_FRAMES));
        if (ImGui::Button("+", ImVec2(buttonWidth, buttonWidth)))
        {
            animation.m_vFrames.push_back(animation.m_vFrames.back() + 1);
            changed = true;
        }
        ImGui::EndDisabled();
        ImGui::SetItemTooltip("%s", lang.Word("add_a_frame_right_click_a_frame_to_remov"));
        return changed;
    }

    void DrawTileAnimations(CEditor& editor, CTilemapComponent& tilemap, SPropertyGrid& grid)
    {
        constexpr float THUMBNAIL_SIZE = 22.0f;
        if (!ImGui::CollapsingHeader(lang.Word("animated_tiles")))
        {
            return;
        }
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("%s", lang.Word("tiles_with_the_first_sprite_play_the_nex"));
        ImGui::PopTextWrapPos();
        int removed = -1;
        for (int i = 0; i < static_cast<int>(tilemap.m_vAnimations.size()); ++i)
        {
            ImGui::PushID(i);
            quark::STileAnimation animation = tilemap.m_vAnimations[static_cast<size_t>(i)];
            bool spriteChanged = TileSpriteField("##first", tilemap, animation.m_First, THUMBNAIL_SIZE);
            bool changed = false;
            const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
            const float fieldWidth =
                std::floor((ImGui::GetContentRegionAvail().x - THUMBNAIL_SIZE - ImGui::GetFrameHeight() -
                            ImGui::GetStyle().FramePadding.x * 2.0f - spacing * 3.0f) *
                           0.5f);
            ImGui::SameLine(0.0f, spacing);
            ImGui::SetNextItemWidth(fieldWidth);
            ImGui::BeginDisabled(!animation.m_vFrames.empty());
            int frameCount = quark::tilemaps::GetAnimationLength(animation);
            if (ImGui::DragInt("##frames", &frameCount, 0.1f, 1, quark::tilemaps::MAX_ANIMATION_FRAMES, "%d frames"))
            {
                animation.m_FrameCount = frameCount;
                changed = true;
            }
            const bool framesActivated = ImGui::IsItemActivated();
            ImGui::EndDisabled();
            ImGui::SameLine(0.0f, spacing);
            ImGui::SetNextItemWidth(fieldWidth);
            changed |= ImGui::DragFloat("##fps", &animation.m_FramesPerSecond, 0.1f, quark::tilemaps::MIN_ANIMATION_FPS,
                                        quark::tilemaps::MAX_ANIMATION_FPS, "%.1f fps");
            if (framesActivated || ImGui::IsItemActivated())
            {
                editor.SaveState();
            }
            ImGui::SameLine(0.0f, spacing);
            if (ImGui::Button("-", ImVec2(ImGui::GetFrameHeight(), 0.0f)))
            {
                removed = i;
            }
            spriteChanged |= DrawTileAnimationFrames(tilemap, animation, THUMBNAIL_SIZE);
            if (spriteChanged)
            {
                editor.SaveState();
            }
            if (changed || spriteChanged)
            {
                tilemap.m_vAnimations[static_cast<size_t>(i)] = quark::tilemaps::ClampAnimation(animation);
                grid.m_Changed = true;
            }
            ImGui::PopID();
        }
        if (removed >= 0)
        {
            editor.SaveState();
            tilemap.m_vAnimations.erase(tilemap.m_vAnimations.begin() + removed);
            grid.m_Changed = true;
        }
        ImGui::BeginDisabled(tilemap.m_vTilesets.empty());
        if (ImGui::Button(lang.Word("add_animated_tile"), ImVec2(ImGui::GetContentRegionAvail().x, 0.0f)))
        {
            editor.SaveState();
            quark::STileAnimation animation;
            const quark::STile& brush = editor.m_Ui.m_TilemapEdit.m_Brush;
            animation.m_First = brush.IsRuleTile() ? quark::STileSprite{} : brush.m_Sprite;
            tilemap.m_vAnimations.push_back(quark::tilemaps::ClampAnimation(animation));
            grid.m_Changed = true;
        }
        ImGui::EndDisabled();
    }

    void DrawTilePalette(CEditor& editor, const CEntity& entity, CTilemapComponent& tilemap, SPropertyGrid& grid)
    {
        struct SToolButton
        {
            ETilemapTool m_Tool;
            const char* m_pLabel;
            const char* m_pTooltip;
        };
        const SToolButton aTools[] = {
            { ETilemapTool::PAINT, "Paint", "Paint tiles with the selected tile. Hold Shift to erase." },
            { ETilemapTool::BOX, "Box", "Fill a rectangle with the selected tile. Hold Shift to erase." },
            { ETilemapTool::FILL, "Fill", "Fill the connected area under the cursor. Hold Shift to erase it." },
            { ETilemapTool::ERASE, "Erase", "Erase tiles." },
            { ETilemapTool::PICK, "Pick", "Pick a tile from the Scene view." },
        };
        STilemapEditState& state = editor.m_Ui.m_TilemapEdit;
        const bool isEditing = state.m_Tool != ETilemapTool::NONE && state.m_EntityId == entity.m_Id;
        ImGui::SeparatorText(lang.Word("tile_palette"));
        const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
        const float toolCount = static_cast<float>(IM_ARRAYSIZE(aTools));
        const float buttonWidth =
            std::floor((ImGui::GetContentRegionAvail().x - spacing * (toolCount - 1.0f)) / toolCount);
        ImGui::BeginDisabled(!editor.m_Scene2DMode || editor.m_IsPlaying);
        for (const SToolButton& tool : aTools)
        {
            if (&tool != aTools)
            {
                ImGui::SameLine(0.0f, spacing);
            }
            const bool isActive = isEditing && state.m_Tool == tool.m_Tool;
            if (isActive)
            {
                CThemeManager::PushAccentButton();
            }
            if (ImGui::Button(tool.m_pLabel, ImVec2(buttonWidth, 0.0f)))
            {
                if (isActive)
                {
                    CTilemapBrush::Stop(editor);
                }
                else
                {
                    CTilemapBrush::Start(editor, entity, tool.m_Tool);
                }
            }
            if (isActive)
            {
                CThemeManager::PopVariant();
            }
            ImGui::SetItemTooltip(lang.Word("n_esc_stops_painting"), tool.m_pTooltip);
        }
        ImGui::EndDisabled();
        if (!editor.m_Scene2DMode)
        {
            ImGui::TextDisabled("%s", lang.Word("switch_the_scene_view_to_2d_to_paint_til"));
        }
        const int tilesetCount = static_cast<int>(tilemap.m_vTilesets.size());
        state.m_PaletteSource = std::clamp(state.m_PaletteSource, 0, tilesetCount);
        ImGui::SetNextItemWidth(-FLT_MIN);
        const std::string preview = state.m_PaletteSource == tilesetCount
            ? lang.Word("rule_tiles")
            : TilesetLabel(tilemap, state.m_PaletteSource);
        if (ImGui::BeginCombo("##PaletteSource", preview.c_str()))
        {
            for (int i = 0; i < tilesetCount; ++i)
            {
                if (ImGui::Selectable(TilesetLabel(tilemap, i).c_str(), i == state.m_PaletteSource))
                {
                    state.m_PaletteSource = i;
                }
            }
            if (ImGui::Selectable(lang.Word("rule_tiles"), state.m_PaletteSource == tilesetCount))
            {
                state.m_PaletteSource = tilesetCount;
            }
            ImGui::EndCombo();
        }
        if (state.m_PaletteSource == tilesetCount)
        {
            DrawRuleTilePalette(editor, entity, tilemap, grid);
        }
        else
        {
            const std::string& path = tilemap.m_vTilesets[static_cast<size_t>(state.m_PaletteSource)];
            const int spriteCount = quark::CSpriteSystem::Get().GetSpriteCount(path);
            if (spriteCount > 0)
            {
                int tile = !state.m_Brush.IsRuleTile() && state.m_Brush.m_Sprite.m_Tileset == state.m_PaletteSource
                    ? state.m_Brush.m_Sprite.m_Sprite
                    : -1;
                int transform = state.m_Brush.IsRuleTile() ? 0 : state.m_Brush.m_Sprite.m_Transform;
                if (DrawTileTransformButtons(transform, ImGui::GetContentRegionAvail().x) &&
                    !state.m_Brush.IsRuleTile())
                {
                    state.m_Brush.m_Sprite.m_Transform = transform;
                }
                if (DrawSpriteSheetPicker(path, tile, spriteCount))
                {
                    state.m_Brush = { { state.m_PaletteSource, tile, transform }, quark::tilemaps::NO_RULE_TILE };
                    if (editor.m_Scene2DMode && !editor.m_IsPlaying &&
                        (!isEditing || state.m_Tool == ETilemapTool::ERASE || state.m_Tool == ETilemapTool::PICK))
                    {
                        CTilemapBrush::Start(editor, entity, ETilemapTool::PAINT);
                    }
                }
            }
            else if (!path.empty())
            {
                ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.3f, 1.0f), lang.Word("tileset_not_found_n"), path.c_str());
            }
            else
            {
                ImGui::TextDisabled("%s", lang.Word("assign_an_image_to_this_tileset"));
            }
        }
        DrawTileAnimations(editor, tilemap, grid);
        ImGui::TextDisabled(lang.Word("tiles_n"), tilemap.m_Tiles.size());
        ImGui::BeginDisabled(tilemap.m_Tiles.empty());
        if (ImGui::Button(lang.Word("clear_all_tiles"), ImVec2(ImGui::GetContentRegionAvail().x, 0.0f)))
        {
            editor.SaveState();
            tilemap.ClearTiles();
            grid.m_Changed = true;
        }
        ImGui::EndDisabled();
    }
} // anonymous

void CComponentUIHelper::DrawTilemapComponent(CEditor& editor, CEntity& entity, CTilemapComponent* pTilemap)
{
    if (!pTilemap || !BeginPropertyGrid("##TilemapProperties"))
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    for (size_t i = 0; i < pTilemap->m_vTilesets.size(); ++i)
    {
        const std::string label = TextFormat(lang.Word("tileset_n"), static_cast<int>(i + 1));
        PropertyTexture(grid, label.c_str(), pTilemap->m_vTilesets[i], lang.Word("none_sprite"),
                        quark::CSpriteSystem::BUILTIN_SPRITES);
    }
    if (PropertyVec2(grid, lang.Word("cell_size"), pTilemap->m_CellSize, 0.01f))
    {
        pTilemap->m_CellSize = quark::tilemaps::ClampCellSize(pTilemap->m_CellSize);
    }
    PropertyColor(grid, lang.Word("color"), pTilemap->m_Color);
    PropertySpacer();
    PropertyCheckbox(grid, lang.Word("receives_light_2d"), pTilemap->m_IsLit);
    PropertySortingLayer(grid, pTilemap->m_SortingLayerId, pTilemap->m_OrderInLayer);
    ImGui::EndTable();
    STilemapEditState& state = editor.m_Ui.m_TilemapEdit;
    const int tilesetCount = static_cast<int>(pTilemap->m_vTilesets.size());
    const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
    const float halfWidth = std::floor((ImGui::GetContentRegionAvail().x - spacing) * 0.5f);
    if (ImGui::Button(lang.Word("add_tileset"), ImVec2(halfWidth, 0.0f)))
    {
        editor.SaveState();
        pTilemap->m_vTilesets.emplace_back();
        state.m_PaletteSource = tilesetCount;
        grid.m_Changed = true;
    }
    ImGui::SameLine(0.0f, spacing);
    ImGui::BeginDisabled(state.m_PaletteSource >= tilesetCount);
    if (ImGui::Button(lang.Word("remove_tileset"), ImVec2(halfWidth, 0.0f)))
    {
        editor.SaveState();
        const int removed = state.m_PaletteSource;
        pTilemap->RemoveTileset(removed);
        if (!state.m_Brush.IsRuleTile() && state.m_Brush.m_Sprite.m_Tileset >= removed)
        {
            state.m_Brush.m_Sprite = {};
        }
        grid.m_Changed = true;
    }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("%s", lang.Word("removes_the_tileset_shown_in_the_palette"));
    DrawTilePalette(editor, entity, *pTilemap, grid);
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
        editor.RequestSceneRedraw();
    }
}
