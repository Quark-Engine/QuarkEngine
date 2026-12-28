#ifndef __EDITOR_COMPONENT_WIDGETS_H__
#define __EDITOR_COMPONENT_WIDGETS_H__

#include "component.h"
#include "imgui.h"
#include "entity.h"
#include "editor/editor.h"
#include "language_manager.h"

#include <algorithm>
#include <array>
#include <filesystem>
#include <functional>
#include <span>
#include <string>
#include <vector>

namespace component_widgets
{
    std::string BrowseForFileDialog(const char* pFilterLabel, const char* pFilter);

    using TEntityFilter = std::function<bool(const CEntity&)>;
    using TEntityTypeLabel = std::function<std::string(const CEntity&)>;

    struct SPropertyGrid
    {
        CEditor* m_pEditor = nullptr;
        CEntity* m_pEntity = nullptr;
        bool m_Changed = false;
    };

    constexpr float PROPERTY_INDENT = 14.0f;
    constexpr int MIN_ORDER_IN_LAYER = -32768;
    constexpr int MAX_ORDER_IN_LAYER = 32767;

    template <size_t N> std::array<const char*, N> TranslatedNames(const char* const (&apKeys)[N])
    {
        std::array<const char*, N> apNames{};
        for (size_t i = 0; i < N; ++i)
        {
            apNames[i] = CLanguageManager::Get().Word(apKeys[i]);
        }
        return apNames;
    }

    bool BeginPropertyGrid(const char* pId);

    void PropertyLabel(const char* pLabel, int indentLevel);

    void PropertySpacer();

    void TrackActivation(SPropertyGrid& grid);

    bool PropertyCheckbox(SPropertyGrid& grid, const char* pLabel, bool& value, int indentLevel = 0);

    bool PropertyFloat(SPropertyGrid& grid, const char* pLabel, float& value, float speed, float minValue,
                       float maxValue, int indentLevel = 0);

    bool PropertyInt(SPropertyGrid& grid, const char* pLabel, int& value, int minValue, int maxValue,
                     int indentLevel = 0);

    bool PropertyDisplay(SPropertyGrid& grid, int& display);

    bool PropertySlider(SPropertyGrid& grid, const char* pLabel, float& value, float minValue, float maxValue,
                        int indentLevel = 0);

    float AxisFieldWidth(float labelsWidth, int fieldCount);

    bool PropertyPair(SPropertyGrid& grid, const char* pLabel, float& first, float& second, float speed,
                      const char* pFirstLabel, const char* pSecondLabel, int indentLevel = 0);

    bool PropertyVec2(SPropertyGrid& grid, const char* pLabel, Vec2& value, float speed, int indentLevel = 0);

    bool PropertyVec3(SPropertyGrid& grid, const char* pLabel, Vec3& value, float speed, int indentLevel = 0);

    bool PropertyColor(SPropertyGrid& grid, const char* pLabel, Color& value, int indentLevel = 0);

    template <typename TEnum>
    bool PropertyEnum(SPropertyGrid& grid, const char* pLabel, TEnum& value, const char* const* apNames, int count,
                      int indentLevel = 0)
    {
        PropertyLabel(pLabel, indentLevel);
        ImGui::PushID(pLabel);
        int index = std::clamp(static_cast<int>(value), 0, count - 1);
        const bool changed = ImGui::Combo("##value", &index, apNames, count);
        ImGui::PopID();
        if (!changed || index == static_cast<int>(value))
        {
            return false;
        }
        grid.m_pEditor->SaveState();
        value = static_cast<TEnum>(index);
        grid.m_Changed = true;
        return true;
    }

    bool AssignDroppedEntity(SPropertyGrid& grid, int& entityId, const TEntityFilter& fnFilter);

    bool EntityReferenceCombo(SPropertyGrid& grid, int& entityId, const std::string& noneLabel,
                              const TEntityFilter& fnFilter, const TEntityTypeLabel& fnTypeLabel);

    void RefreshProjectFiles(CEditor& editor, std::vector<std::string>& vPaths,
                             bool (*pfnAccept)(const std::string& extension));

    bool IsSpriteExtension(const std::string& extension);

    void RefreshSpritePaths(CEditor& editor);

    std::string ToResourceRelativePath(const CEditor& editor, const std::filesystem::path& path);

    bool DrawPersistentCalls(SPropertyGrid& grid, const char* pTitle, std::vector<SUiPersistentCall>& vCalls);

    std::string ToLowerAscii(const std::string& text);

    bool FitColliderToSprite(const CEntity& entity, CCollider2DComponent& collider);

    void PropertyTexture(SPropertyGrid& grid, const char* pLabel, std::string& texturePath, const char* pEmptyLabel,
                         std::span<const char* const> builtIns = {});

    void PropertySortingLayer(SPropertyGrid& grid, int& layerId, int& orderInLayer);

    bool DrawSpriteSheetPicker(const std::string& path, int& selectedIndex, int spriteCount);
} // component_widgets

#endif // __EDITOR_COMPONENT_WIDGETS_H__
