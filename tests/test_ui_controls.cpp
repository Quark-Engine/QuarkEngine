#include "component.h"
#include "engine/canvas_system.h"
#include "engine/component_factory_registry.h"
#include "engine/scene_document.h"
#include "engine/ui_text.h"
#include "engine/ui_text_editor.h"
#include "scene.h"
#include "test_harness.h"

#include <memory>
#include <string>
#include <utility>

namespace
{
    using quark::ui::CUiTextEditor;

    const Vec2 VIEWPORT = { 800.0f, 600.0f };

    int AddElement(CScene& scene, const std::string& name, int parentIndex)
    {
        CEntity entity;
        entity.m_Name = name;
        entity.m_Id = static_cast<int>(scene.m_vEntities.size()) + 2000;
        entity.m_ParentId = parentIndex >= 0 ? scene.m_vEntities[parentIndex].m_Id : -1;
        entity.GetComponents()->RemoveMeshAndMaterialForUi(false);
        entity.GetComponents()->AddComponent(std::make_shared<CUiRectTransformComponent>());
        scene.m_vEntities.push_back(std::move(entity));
        return static_cast<int>(scene.m_vEntities.size()) - 1;
    }

    CUiRectTransformComponent& PlaceElement(CScene& scene, int index, const Vec2& anchorMin, const Vec2& anchorMax,
                                            const Vec2& position, const Vec2& size)
    {
        CUiRectTransformComponent& rect = *scene.m_vEntities[index].GetRectTransformComponent();
        rect.m_AnchorMin = anchorMin;
        rect.m_AnchorMax = anchorMax;
        rect.m_AnchoredPosition = position;
        rect.m_Size = size;
        return rect;
    }

    template <typename TComponent> TComponent& AddTo(CScene& scene, int index)
    {
        auto pComponent = std::make_shared<TComponent>();
        scene.m_vEntities[index].GetComponents()->AddComponent(pComponent);
        return *pComponent;
    }

    struct SDropdownScene
    {
        CScene m_Scene;
        int m_Dropdown = -1;
        int m_Template = -1;
        int m_Item = -1;
    };

    void BuildDropdown(SDropdownScene& out, float dropdownY, int optionCount)
    {
        const int canvas = AddElement(out.m_Scene, "Canvas", -1);
        AddTo<CCanvasComponent>(out.m_Scene, canvas);
        out.m_Dropdown = AddElement(out.m_Scene, "Dropdown", canvas);
        PlaceElement(out.m_Scene, out.m_Dropdown, { 0.5f, 0.0f }, { 0.5f, 0.0f }, { 0.0f, dropdownY },
                     { 200.0f, 40.0f });
        out.m_Template = AddElement(out.m_Scene, "Template", out.m_Dropdown);
        PlaceElement(out.m_Scene, out.m_Template, { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 0.0f, 0.0f }, { 0.0f, 150.0f })
            .m_Pivot = { 0.5f, 1.0f };
        AddTo<CScrollViewComponent>(out.m_Scene, out.m_Template);
        out.m_Item = AddElement(out.m_Scene, "Item", out.m_Template);
        PlaceElement(out.m_Scene, out.m_Item, { 0.0f, 1.0f }, { 1.0f, 1.0f }, { 0.0f, -14.0f }, { 0.0f, 20.0f });
        AddTo<CToggleComponent>(out.m_Scene, out.m_Item);
        CDropdownComponent& dropdown = AddTo<CDropdownComponent>(out.m_Scene, out.m_Dropdown);
        dropdown.m_TemplateId = out.m_Scene.m_vEntities[out.m_Template].m_Id;
        for (int i = 0; i < optionCount; ++i)
        {
            dropdown.m_vOptions.push_back({ "Option " + std::to_string(i), "" });
        }
    }

    std::string TypeInto(EUiInputContentType contentType, const std::string& text)
    {
        CInputFieldComponent field;
        field.m_ContentType = contentType;
        CUiTextEditor(field).Insert(text);
        return field.m_Text;
    }
} // anonymous

TEST(UiTextEditor, EditsCyrillicByWholeCharacters)
{
    CInputFieldComponent field;
    CUiTextEditor editor(field);
    CHECK(editor.Insert("Привет мир"));
    CHECK(editor.Erase(-1, false));
    CHECK(field.m_Text == "Привет ми");
    editor.Move(-1, true, false);
    CHECK(editor.Insert("наш "));
    CHECK(field.m_Text == "Привет наш ми");
    editor.SetCaret(0, false);
    CHECK(editor.Erase(1, true));
    CHECK(field.m_Text == "наш ми");
    editor.SelectWord(2);
    CHECK(editor.GetSelectedText() == "наш");
    editor.SelectAll();
    CHECK(editor.Insert("я"));
    CHECK(field.m_Text == "я" && !editor.HasSelection());
    CHECK(!editor.Erase(1, false));
}

TEST(UiTextEditor, MoveCollapsesTheSelectionToItsEdge)
{
    CInputFieldComponent field;
    field.m_Text = "abcdef";
    CUiTextEditor editor(field);
    editor.SetCaret(2, false);
    editor.Move(1, false, true);
    editor.Move(1, false, true);
    CHECK(editor.GetSelectedText() == "cd");
    editor.Move(-1, false, false);
    CHECK(field.m_CaretPosition == 2 && !editor.HasSelection());
}

TEST(UiTextEditor, ContentTypesFilterCharacters)
{
    CHECK(TypeInto(EUiInputContentType::INTEGER_NUMBER, "-1a2.3-") == "-123");
    CHECK(TypeInto(EUiInputContentType::DECIMAL_NUMBER, "1.5.2") == "1.52");
    CHECK(TypeInto(EUiInputContentType::ALPHANUMERIC, "a_1 b!") == "a1b");
    CHECK(TypeInto(EUiInputContentType::NAME, "иВАН  o'neil") == "Иван O'neil");
    CHECK(TypeInto(EUiInputContentType::EMAIL_ADDRESS, "a b@c@d..e") == "ab@cd.e");
    CHECK(TypeInto(EUiInputContentType::PIN, "-12x3") == "123");
    CHECK(TypeInto(EUiInputContentType::STANDARD, "a\nb\tc") == "abc");
}

TEST(UiTextEditor, LimitAndLinesAreRespected)
{
    CInputFieldComponent field;
    field.m_CharacterLimit = 4;
    field.m_LineType = EUiInputLineType::MULTI_LINE_NEWLINE;
    CUiTextEditor(field).Insert("яя\nяяя");
    CHECK(field.m_Text == "яя\nя");
}

TEST(UiTextEditor, PasswordHidesTheTextAndKeepsPositions)
{
    CInputFieldComponent field;
    field.m_ContentType = EUiInputContentType::PASSWORD;
    field.m_Text = "aяb";
    CHECK(CUiTextEditor::GetDisplayText(field) == "***");
    CHECK(CUiTextEditor::ToDisplayPosition(field, 3) == 2);
    CHECK(CUiTextEditor::FromDisplayPosition(field, 2) == 3);
}

TEST(UiText, CaretPositionsRoundTripThroughWrappedLines)
{
    quark::ui::STextBlock block;
    block.m_Text = "first line\nsecond longer line\n";
    block.m_FontSize = 10.0f;
    block.m_Editable = true;
    block.m_VerticalAlignment = EUiTextVerticalAlignment::TOP;
    block.m_Box = { 0.0f, 0.0f, 60.0f, 200.0f };
    const quark::ui::STextLayout layout = quark::ui::LayoutTextBlock(block);
    CHECK(layout.m_vLines.size() >= 4);
    const int end = static_cast<int>(block.m_Text.size());
    CHECK(quark::ui::FindTextLine(layout, end) == static_cast<int>(layout.m_vLines.size()) - 1);
    for (int position = 0; position <= end; ++position)
    {
        const Vec2 caret = quark::ui::GetCaretPosition(block, layout, position);
        const int found = quark::ui::FindCaretPosition(block, layout, { caret.x + 0.1f, caret.y + 1.0f });
        const Vec2 foundCaret = quark::ui::GetCaretPosition(block, layout, found);
        CHECK_NEAR(foundCaret.x, caret.x, 0.01f);
        CHECK_NEAR(foundCaret.y, caret.y, 0.01f);
    }
}

TEST(UiText, EditableTextBreaksWordsWiderThanTheBox)
{
    quark::ui::STextBlock block;
    block.m_Text = "aaaaaaaaaaaaaaaaaaaaaaaa";
    block.m_FontSize = 10.0f;
    block.m_Editable = true;
    block.m_Box = { 0.0f, 0.0f, 60.0f, 200.0f };
    const quark::ui::STextLayout layout = quark::ui::LayoutTextBlock(block);
    CHECK(layout.m_vLines.size() > 1);
    CHECK(layout.m_Size.x <= 60.0f);
}

TEST(UiControls, InputFieldAndDropdownSurviveSaving)
{
    CInputFieldComponent field;
    field.m_TextId = 4;
    field.m_PlaceholderId = 5;
    field.m_Text = "имя";
    field.m_CharacterLimit = 12;
    field.m_ContentType = EUiInputContentType::PIN;
    field.m_LineType = EUiInputLineType::MULTI_LINE_SUBMIT;
    field.m_ReadOnly = true;
    field.m_vOnEndEdit.push_back({});
    nlohmann::json fieldJson;
    field.Serialize(fieldJson);
    CInputFieldComponent loadedField;
    loadedField.Deserialize(fieldJson);
    CHECK(loadedField.m_TextId == 4 && loadedField.m_PlaceholderId == 5 && loadedField.m_Text == "имя");
    CHECK(loadedField.m_CharacterLimit == 12 && loadedField.m_ReadOnly);
    CHECK(loadedField.m_ContentType == EUiInputContentType::PIN);
    CHECK(loadedField.m_LineType == EUiInputLineType::MULTI_LINE_SUBMIT);
    CHECK(loadedField.m_vOnEndEdit.size() == 1);

    CDropdownComponent dropdown;
    dropdown.m_TemplateId = 7;
    dropdown.m_ItemTextId = 8;
    dropdown.m_vOptions = { { "A", "" }, { "B", "Knob" } };
    dropdown.m_Value = 1;
    nlohmann::json dropdownJson;
    dropdown.Serialize(dropdownJson);
    CDropdownComponent loadedDropdown;
    loadedDropdown.Deserialize(dropdownJson);
    CHECK(loadedDropdown.m_TemplateId == 7 && loadedDropdown.m_ItemTextId == 8 && loadedDropdown.m_Value == 1);
    CHECK(loadedDropdown.m_vOptions.size() == 2 && loadedDropdown.m_vOptions[1].m_Sprite == "Knob");
}

TEST(UiControls, DropdownListFitsItsOptionsAndRestoresTheTemplate)
{
    SDropdownScene setup;
    BuildDropdown(setup, 400.0f, 3);
    quark::ui::CCanvasSystem& canvas = quark::ui::CCanvasSystem::Get();
    CHECK(canvas.IsHiddenElement(setup.m_Scene, setup.m_Item));
    CHECK(!canvas.IsHiddenElement(setup.m_Scene, setup.m_Item, setup.m_Template));
    CHECK(!canvas.IsHiddenElement(setup.m_Scene, setup.m_Dropdown));

    CHECK(canvas.OpenDropdown(setup.m_Scene, setup.m_Dropdown, VIEWPORT));
    const quark::ui::CUiDropdownList& list = canvas.GetDropdownList();
    Rectangle rect = canvas.ComputeElementCanvasRect(setup.m_Scene, setup.m_Template, VIEWPORT);
    CHECK_NEAR(rect.height, 68.0f, 0.01f);
    CHECK_NEAR(rect.y + rect.height, 380.0f, 0.01f);
    CHECK(list.FindOption(setup.m_Scene, { 400.0f, 366.0f }, VIEWPORT) == 0);
    CHECK(list.FindOption(setup.m_Scene, { 400.0f, 326.0f }, VIEWPORT) == 2);
    CHECK(list.FindOption(setup.m_Scene, { 400.0f, 378.0f }, VIEWPORT) == -1);
    CHECK(!list.ContainsPoint(setup.m_Scene, { 400.0f, 300.0f }, VIEWPORT));

    canvas.CloseDropdown(setup.m_Scene);
    CHECK(!list.IsOpen());
    CHECK_NEAR(setup.m_Scene.m_vEntities[setup.m_Template].GetRectTransformComponent()->m_Size.y, 150.0f, 0.01f);
}

TEST(UiControls, DropdownListFlipsAndScrollsToTheSelectedOption)
{
    SDropdownScene setup;
    BuildDropdown(setup, 40.0f, 20);
    setup.m_Scene.m_vEntities[setup.m_Dropdown].Get<CDropdownComponent>()->m_Value = 15;
    quark::ui::CCanvasSystem& canvas = quark::ui::CCanvasSystem::Get();
    CHECK(canvas.OpenDropdown(setup.m_Scene, setup.m_Dropdown, VIEWPORT));
    const Rectangle rect = canvas.ComputeElementCanvasRect(setup.m_Scene, setup.m_Template, VIEWPORT);
    CHECK_NEAR(rect.y, 60.0f, 0.01f);
    CHECK_NEAR(rect.height, 150.0f, 0.01f);
    CHECK(canvas.GetDropdownList().GetFocusedOption() == 15);
    CHECK(canvas.GetDropdownList().FindOption(setup.m_Scene, { 400.0f, 74.0f }, VIEWPORT) == 15);
    canvas.CloseDropdown(setup.m_Scene);
}

TEST(UiControls, SelectingAnotherElementClosesTheList)
{
    SDropdownScene setup;
    BuildDropdown(setup, 400.0f, 3);
    const int fieldIndex = AddElement(setup.m_Scene, "Field", 0);
    AddTo<CInputFieldComponent>(setup.m_Scene, fieldIndex);
    quark::ui::CCanvasSystem& canvas = quark::ui::CCanvasSystem::Get();
    canvas.SetSelected(setup.m_Scene, setup.m_Dropdown);
    CHECK(canvas.OpenDropdown(setup.m_Scene, setup.m_Dropdown, VIEWPORT));
    canvas.ActivateInputField(setup.m_Scene, fieldIndex);
    CHECK(!canvas.GetDropdownList().IsOpen());
    CHECK(!setup.m_Scene.m_vEntities[setup.m_Dropdown].Get<CDropdownComponent>()->m_IsOpen);
    canvas.SetSelected(setup.m_Scene, -1);
}

TEST(UiControls, SelectionMovesTheInputFieldFocus)
{
    CScene scene;
    const int canvasIndex = AddElement(scene, "Canvas", -1);
    AddTo<CCanvasComponent>(scene, canvasIndex);
    const int fieldIndex = AddElement(scene, "Field", canvasIndex);
    CInputFieldComponent& field = AddTo<CInputFieldComponent>(scene, fieldIndex);
    field.m_Text = "abc";
    quark::ui::CCanvasSystem& canvas = quark::ui::CCanvasSystem::Get();
    canvas.ActivateInputField(scene, fieldIndex);
    CHECK(field.m_IsFocused && canvas.GetSelectedIndex() == fieldIndex);
    CHECK(CUiTextEditor(field).GetSelectedText() == "abc");
    canvas.SetSelected(scene, -1);
    CHECK(!field.m_IsFocused);
    field.m_Selectable.m_Interactable = false;
    canvas.ActivateInputField(scene, fieldIndex);
    CHECK(!field.m_IsFocused);
}
