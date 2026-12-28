#include "editor/editor_entity.h"
#include "editor/editor_viewers.h"
#include "engine/entity_resources.h"
#include "engine/scene_document.h"
#include "engine/scene_runtime.h"
#include "engine/sprite_system.h"
#include "models.h"
#include "nlohmann/json.hpp"

#include <array>
#include <fstream>
#include <memory>
#include <sstream>

namespace
{
    std::string SanitizePrefabFileName(const std::string& rawName)
    {
        std::string sanitized;
        sanitized.reserve(rawName.size());
        for (unsigned char ch : rawName)
        {
            if (ch < 32 || ch == '<' || ch == '>' || ch == ':' || ch == '"' || ch == '/' || ch == '\\' || ch == '|' ||
                ch == '?' || ch == '*')
            {
                sanitized.push_back('_');
            }
            else
            {
                sanitized.push_back(static_cast<char>(ch));
            }
        }

        while (!sanitized.empty() && (sanitized.back() == ' ' || sanitized.back() == '.'))
        {
            sanitized.pop_back();
        }

        if (sanitized.empty())
        {
            return "Prefab";
        }
        return sanitized;
    }
} // anonymous

void CEntityFactory::AssignName(CEntity& entity, const char* pNewName)
{
    if (!pNewName || pNewName[0] == '\0')
    {
        return;
    }
    entity.m_Name = pNewName;
}

CEntity CEntityFactory::FromAsset(CScene& scene, CModelAsset& asset)
{
    CEntity entity;
    CMeshComponent* pMesh = entity.GetMeshComponent();
    if (!pMesh)
    {
        return entity;
    }

    entity.m_Id = static_cast<int>(scene.m_vEntities.size());
    pMesh->m_Type = asset.m_Type;
    pMesh->m_pAsset = &asset;
    pMesh->m_AssetName = asset.m_Name;
    pMesh->m_Segments = 16;
    const std::string baseName = asset.m_IsProcedural ? asset.m_Name : fs::path(asset.m_Name).stem().string();
    entity.m_Name = scene.MakeUniqueName(baseName.empty() ? "Model" : baseName);

    auto pMatComp = std::make_shared<CMaterialComponent>();
    entity.GetComponents()->AddComponent(pMatComp);
    CMaterialComponent* pMat = pMatComp.get();

    if (asset.m_IsProcedural)
    {
        CSharedModelCache::Acquire(asset, pMesh->m_Segments, pMesh->m_Model);
        pMesh->m_OwnsModelInstance = true;
        CMeshOverrideService::Clear(entity);
        CEntityTextureService::StoreUV(&entity);
        CEntityTextureService::StoreMaterialTextures(&entity);
        pMat->m_TextureSource = TEXTURE_NONE;
        pMat->m_TextureName.clear();

        if (asset.m_Name == "Text" || asset.m_Name == "3D Text")
        {
            auto pTextComp = std::make_shared<CText3DComponent>();
            entity.GetComponents()->AddComponent(pTextComp);
        }
    }
    else
    {
        if (!CSharedModelCache::Acquire(asset, pMesh->m_Segments, pMesh->m_Model))
        {
            pMesh->m_pAsset = nullptr;
            pMesh->m_AssetName.clear();
            pMesh->m_Model = {};
            return entity;
        }

        pMesh->m_OwnsModelInstance = true;
        CMeshOverrideService::Clear(entity);
        CEntityTextureService::StoreUV(&entity);
        CEntityTextureService::StoreMaterialTextures(&entity);

        bool hasEmbedded = false;
        for (int i = 0; i < pMesh->m_Model.materialCount; i++)
        {
            if (pMesh->m_Model.materials[i].maps[MATERIAL_MAP_DIFFUSE].texture.id != 0)
            {
                hasEmbedded = true;
                break;
            }
        }

        pMat->m_TextureSource = hasEmbedded ? TEXTURE_MODEL : TEXTURE_NONE;

        if (!asset.m_FilePath.empty())
        {
            std::filesystem::path modelPath(asset.m_FilePath);
            std::filesystem::path mtlPath = modelPath.parent_path() / (modelPath.stem().string() + ".mtl");

            if (std::filesystem::exists(mtlPath))
            {
                LoadMaterialToEntity(&entity, mtlPath);
                return entity;
            }
        }
    }

    pMat->m_Texture = { 0 };
    return entity;
}

CEntity CEntityFactory::Light(CScene& scene, int parentIndex)
{
    CEntity entity;
    entity.m_Name = scene.MakeUniqueName("Light");
    entity.m_Id = static_cast<int>(scene.m_vEntities.size());
    entity.m_ParentId = parentIndex;

    CComponentManager* pCm = entity.GetComponents();
    for (size_t i = 0; i < pCm->GetComponentCount(); ++i)
    {
        if (pCm->GetComponent(i)->GetType() == COMPONENT_MESH)
        {
            pCm->RemoveComponent(i);
            break;
        }
    }

    auto pLight = std::make_shared<CLightComponent>();
    pLight->m_Light = CreateLighting({ 0, 0, 0 }, WHITE);
    pCm->AddComponent(pLight);
    entity.GetTransformComponent()->m_Rotation = { -50.0f, -30.0f, 0.0f };

    return entity;
}

CEntity CEntityFactory::Sprite(CScene& scene, const std::string& sprite, int parentIndex)
{
    CEntity entity = Empty(scene, parentIndex);
    entity.m_Name = scene.MakeUniqueName(std::filesystem::path(sprite).stem().string());
    auto pRenderer = std::make_shared<CSpriteRendererComponent>();
    pRenderer->m_Sprite = sprite;
    entity.GetComponents()->AddComponent(std::move(pRenderer));
    return entity;
}

CEntity CEntityFactory::Light2D(CScene& scene, ELight2DType type, int parentIndex)
{
    constexpr std::array<const char*, 4> A_NAMES = { "Global Light 2D", "Point Light 2D", "Spot Light 2D",
                                                     "Directional Light 2D" };
    constexpr float DIRECTIONAL_ANGLE = -150.0f;
    CEntity entity = Empty(scene, parentIndex);
    entity.m_Name = scene.MakeUniqueName(A_NAMES[static_cast<size_t>(type)]);
    auto pLight = std::make_shared<CLight2DComponent>();
    pLight->m_Type = type;
    if (type == ELight2DType::DIRECTIONAL)
    {
        entity.GetTransformComponent()->m_Rotation = { 0.0f, 0.0f, DIRECTIONAL_ANGLE };
    }
    entity.GetComponents()->AddComponent(std::move(pLight));
    return entity;
}

CEntity CEntityFactory::Tilemap(CScene& scene, int parentIndex)
{
    CEntity entity = Empty(scene, parentIndex);
    entity.m_Name = scene.MakeUniqueName("Tilemap");
    auto pTilemap = std::make_shared<CTilemapComponent>();
    pTilemap->m_vTilesets = { quark::CSpriteSystem::BUILTIN_SPRITES[0] };
    entity.GetComponents()->AddComponent(std::move(pTilemap));
    return entity;
}

CEntity CEntityFactory::ParticleSystem(CScene& scene, int parentIndex)
{
    CEntity entity = Empty(scene, parentIndex);
    entity.m_Name = scene.MakeUniqueName("Particle System");
    entity.GetTransformComponent()->m_Rotation = { -90.0f, 0.0f, 0.0f };
    entity.GetComponents()->AddComponent(std::make_shared<CParticleSystemComponent>());
    return entity;
}

CEntity CEntityFactory::Camera(CScene& scene, int parentIndex)
{
    CEntity entity;
    entity.m_Name = scene.MakeUniqueName("Camera");
    entity.m_Id = static_cast<int>(scene.m_vEntities.size());
    entity.m_ParentId = parentIndex;
    entity.GetTransformComponent()->m_Position = { 0.0f, 1.5f, 6.0f };
    entity.GetTransformComponent()->m_Rotation = { -12.0f, 0.0f, 0.0f };

    CComponentManager* pCm = entity.GetComponents();
    for (size_t componentIndex = 0; componentIndex < pCm->GetComponentCount(); ++componentIndex)
    {
        if (pCm->GetComponent(componentIndex)->GetType() == COMPONENT_MESH)
        {
            pCm->RemoveComponent(componentIndex);
            break;
        }
    }

    auto pCamera = std::make_shared<CCameraComponent>();
    pCm->AddComponent(pCamera);
    return entity;
}

CEntity CEntityFactory::Empty(CScene& scene, int parentIndex)
{
    CEntity entity;
    entity.m_Name = scene.MakeUniqueName("GameObject");
    entity.m_Id = static_cast<int>(scene.m_vEntities.size());
    entity.m_ParentId = parentIndex;
    CComponentManager* pCm = entity.GetComponents();
    for (size_t componentIndex = pCm->GetComponentCount(); componentIndex > 0; --componentIndex)
    {
        if (pCm->GetComponent(componentIndex - 1)->GetType() != COMPONENT_TRANSFORM)
        {
            pCm->RemoveComponent(componentIndex - 1);
        }
    }
    return entity;
}

namespace
{
    constexpr Color UI_TEXT_COLOR = { 235, 235, 235, 255 };
    constexpr Color UI_CONTROL_COLOR = { 75, 78, 78, 255 };

    int PushUiEntity(CScene& scene, const std::string& name, int parentId)
    {
        CEntity entity;
        entity.m_Name = name;
        entity.m_Id = static_cast<int>(scene.m_vEntities.size());
        entity.m_ParentId = parentId;
        entity.GetComponents()->RemoveMeshAndMaterialForUi(false);
        scene.m_vEntities.push_back(std::move(entity));
        return static_cast<int>(scene.m_vEntities.size()) - 1;
    }

    std::shared_ptr<CUiRectTransformComponent> AddRect(CScene& scene, int entityIndex, const Vec2& anchorMin,
                                                       const Vec2& anchorMax, const Vec2& anchoredPosition,
                                                       const Vec2& sizeDelta)
    {
        auto pRect = std::make_shared<CUiRectTransformComponent>();
        pRect->m_AnchorMin = anchorMin;
        pRect->m_AnchorMax = anchorMax;
        pRect->m_AnchoredPosition = anchoredPosition;
        pRect->m_Size = sizeDelta;
        scene.m_vEntities[entityIndex].GetComponents()->AddComponent(pRect);
        return pRect;
    }

    std::shared_ptr<CImageComponent> AddImage(CScene& scene, int entityIndex, const std::string& sprite,
                                              EUiImageType imageType)
    {
        auto pImage = std::make_shared<CImageComponent>();
        pImage->m_SourceTexture = sprite;
        pImage->m_ImageType = imageType;
        scene.m_vEntities[entityIndex].GetComponents()->AddComponent(pImage);
        return pImage;
    }

    std::shared_ptr<CTextComponent> AddText(CScene& scene, int entityIndex, const std::string& text,
                                            EUiTextAlignment horizontal, EUiTextVerticalAlignment vertical,
                                            float fontSize)
    {
        auto pText = std::make_shared<CTextComponent>();
        pText->m_Text = text;
        pText->m_FontSize = fontSize;
        pText->m_Color = UI_TEXT_COLOR;
        pText->m_HorizontalAlignment = horizontal;
        pText->m_VerticalAlignment = vertical;
        scene.m_vEntities[entityIndex].GetComponents()->AddComponent(pText);
        return pText;
    }

    int CreateUiText(CScene& scene, int parentId)
    {
        const int rootIndex = PushUiEntity(scene, scene.MakeUniqueName("Text"), parentId);
        AddRect(scene, rootIndex, { 0.5f, 0.5f }, { 0.5f, 0.5f }, { 0.0f, 0.0f }, { 200.0f, 40.0f });
        AddText(scene, rootIndex, "New Text", EUiTextAlignment::CENTER, EUiTextVerticalAlignment::MIDDLE, 20.0f);
        return rootIndex;
    }

    int CreateUiImage(CScene& scene, int parentId)
    {
        const int rootIndex = PushUiEntity(scene, scene.MakeUniqueName("Image"), parentId);
        AddRect(scene, rootIndex, { 0.5f, 0.5f }, { 0.5f, 0.5f }, { 0.0f, 0.0f }, { 100.0f, 100.0f });
        AddImage(scene, rootIndex, "", EUiImageType::SIMPLE);
        return rootIndex;
    }

    int CreateUiPanel(CScene& scene, int parentId)
    {
        const int rootIndex = PushUiEntity(scene, scene.MakeUniqueName("Panel"), parentId);
        AddRect(scene, rootIndex, { 0.0f, 0.0f }, { 1.0f, 1.0f }, { 0.0f, 0.0f }, { 0.0f, 0.0f });
        auto pImage = AddImage(scene, rootIndex, "", EUiImageType::SIMPLE);
        pImage->m_Color = { 35, 35, 45, 200 };
        return rootIndex;
    }

    int CreateUiButton(CScene& scene, int parentId)
    {
        const int rootIndex = PushUiEntity(scene, scene.MakeUniqueName("Button"), parentId);
        const int rootId = scene.m_vEntities[rootIndex].m_Id;
        AddRect(scene, rootIndex, { 0.5f, 0.5f }, { 0.5f, 0.5f }, { 0.0f, 0.0f }, { 160.0f, 40.0f });
        auto pImage = AddImage(scene, rootIndex, "UISprite", EUiImageType::SLICED);
        pImage->m_Color = { 154, 154, 180, 255 };
        auto pButton = std::make_shared<CButtonComponent>();
        pButton->m_Selectable.m_TargetGraphicId = rootId;
        pButton->m_Selectable.m_Colors.m_NormalColor = { 199, 199, 194, 255 };
        pButton->m_Selectable.m_Colors.m_HighlightedColor = { 255, 255, 255, 255 };
        pButton->m_Selectable.m_Colors.m_PressedColor = { 142, 142, 146, 255 };
        pButton->m_Selectable.m_Colors.m_SelectedColor = { 255, 255, 255, 255 };
        pButton->m_Selectable.m_Colors.m_DisabledColor = { 199, 199, 194, 128 };
        scene.m_vEntities[rootIndex].GetComponents()->AddComponent(pButton);

        const int textIndex = PushUiEntity(scene, "Text", rootId);
        AddRect(scene, textIndex, { 0.0f, 0.0f }, { 1.0f, 1.0f }, { 0.0f, 0.0f }, { 0.0f, 0.0f });
        AddText(scene, textIndex, "Button", EUiTextAlignment::CENTER, EUiTextVerticalAlignment::MIDDLE, 18.0f);
        return rootIndex;
    }

    int CreateUiToggle(CScene& scene, int parentId)
    {
        const int rootIndex = PushUiEntity(scene, scene.MakeUniqueName("Toggle"), parentId);
        const int rootId = scene.m_vEntities[rootIndex].m_Id;
        AddRect(scene, rootIndex, { 0.5f, 0.5f }, { 0.5f, 0.5f }, { 0.0f, 0.0f }, { 140.0f, 26.0f });

        const int backgroundIndex = PushUiEntity(scene, "Background", rootId);
        const int backgroundId = scene.m_vEntities[backgroundIndex].m_Id;
        AddRect(scene, backgroundIndex, { 0.0f, 0.5f }, { 0.0f, 0.5f }, { 12.0f, 0.0f }, { 16.0f, 16.0f });
        auto pBackground = AddImage(scene, backgroundIndex, "UISprite", EUiImageType::SLICED);
        pBackground->m_Color = { 129, 129, 154, 255 };

        const int checkmarkIndex = PushUiEntity(scene, "Checkmark", backgroundId);
        const int checkmarkId = scene.m_vEntities[checkmarkIndex].m_Id;
        AddRect(scene, checkmarkIndex, { 0.5f, 0.5f }, { 0.5f, 0.5f }, { 0.0f, 0.0f }, { 16.0f, 16.0f });
        auto pCheckmark = AddImage(scene, checkmarkIndex, "Checkmark", EUiImageType::SIMPLE);
        pCheckmark->m_Color = { 226, 229, 226, 255 };

        const int labelIndex = PushUiEntity(scene, "Label", rootId);
        auto pLabelRect = AddRect(scene, labelIndex, { 0.0f, 0.0f }, { 1.0f, 1.0f }, { 0.0f, 0.0f }, { 0.0f, 0.0f });
        pLabelRect->SetOffsetMin({ 26.0f, 0.0f });
        auto pLabel =
            AddText(scene, labelIndex, "Toggle", EUiTextAlignment::LEFT, EUiTextVerticalAlignment::MIDDLE, 16.0f);
        pLabel->m_Color = { 235, 238, 245, 255 };

        auto pToggle = std::make_shared<CToggleComponent>();
        pToggle->m_IsOn = true;
        pToggle->m_Selectable.m_TargetGraphicId = backgroundId;
        pToggle->m_Selectable.m_Colors.m_NormalColor = { 122, 129, 110, 255 };
        pToggle->m_Selectable.m_Colors.m_HighlightedColor = { 255, 255, 255, 255 };
        pToggle->m_Selectable.m_Colors.m_PressedColor = { 135, 135, 142, 255 };
        pToggle->m_Selectable.m_Colors.m_SelectedColor = { 255, 255, 255, 255 };
        pToggle->m_Selectable.m_Colors.m_DisabledColor = { 135, 135, 128, 150 };
        pToggle->m_GraphicId = checkmarkId;
        scene.m_vEntities[rootIndex].GetComponents()->AddComponent(pToggle);
        return rootIndex;
    }

    int CreateUiSlider(CScene& scene, int parentId)
    {
        const int rootIndex = PushUiEntity(scene, scene.MakeUniqueName("Slider"), parentId);
        const int rootId = scene.m_vEntities[rootIndex].m_Id;
        AddRect(scene, rootIndex, { 0.5f, 0.5f }, { 0.5f, 0.5f }, { 0.0f, 0.0f }, { 180.0f, 24.0f });

        const int backgroundIndex = PushUiEntity(scene, "Background", rootId);
        AddRect(scene, backgroundIndex, { 0.0f, 0.5f }, { 1.0f, 0.5f }, { 0.0f, 0.0f }, { 0.0f, 4.0f });
        auto pBackground = AddImage(scene, backgroundIndex, "Background", EUiImageType::SLICED);
        pBackground->m_Color = { 75, 78, 78, 255 };

        const int fillAreaIndex = PushUiEntity(scene, "Fill Area", rootId);
        const int fillAreaId = scene.m_vEntities[fillAreaIndex].m_Id;
        AddRect(scene, fillAreaIndex, { 0.0f, 0.5f }, { 1.0f, 0.5f }, { 0.0f, 0.0f }, { 0.0f, 4.0f });

        const int fillIndex = PushUiEntity(scene, "Fill", fillAreaId);
        const int fillId = scene.m_vEntities[fillIndex].m_Id;
        AddRect(scene, fillIndex, { 0.0f, 0.0f }, { 0.0f, 1.0f }, { 0.0f, 0.0f }, { 0.0f, 0.0f });
        auto pFill = AddImage(scene, fillIndex, "Background", EUiImageType::SLICED);
        pFill->m_Color = { 198, 201, 196, 255 };

        const int handleAreaIndex = PushUiEntity(scene, "Handle Slide Area", rootId);
        const int handleAreaId = scene.m_vEntities[handleAreaIndex].m_Id;
        AddRect(scene, handleAreaIndex, { 0.0f, 0.5f }, { 1.0f, 0.5f }, { 0.0f, 0.0f }, { -16.0f, 16.0f });

        const int handleIndex = PushUiEntity(scene, "Handle", handleAreaId);
        const int handleId = scene.m_vEntities[handleIndex].m_Id;
        AddRect(scene, handleIndex, { 0.0f, 0.0f }, { 0.0f, 1.0f }, { 0.0f, 0.0f }, { 16.0f, 0.0f });
        auto pHandle = AddImage(scene, handleIndex, "Knob", EUiImageType::SIMPLE);
        pHandle->m_Color = { 112, 115, 114, 255 };

        auto pSlider = std::make_shared<CSliderComponent>();
        pSlider->m_Value = 0.5f;
        pSlider->m_Selectable.m_TargetGraphicId = handleId;
        pSlider->m_FillRectId = fillId;
        pSlider->m_HandleRectId = handleId;
        scene.m_vEntities[rootIndex].GetComponents()->AddComponent(pSlider);
        return rootIndex;
    }

    void SetInsets(CUiRectTransformComponent& rect, const Vec2& offsetMin, const Vec2& offsetMax)
    {
        rect.SetOffsetMin(offsetMin);
        rect.SetOffsetMax(offsetMax);
    }

    int CreateUiInputField(CScene& scene, int parentId)
    {
        const int rootIndex = PushUiEntity(scene, scene.MakeUniqueName("Input Field"), parentId);
        const int rootId = scene.m_vEntities[rootIndex].m_Id;
        AddRect(scene, rootIndex, { 0.5f, 0.5f }, { 0.5f, 0.5f }, { 0.0f, 0.0f }, { 200.0f, 36.0f });
        auto pBackground = AddImage(scene, rootIndex, "UISprite", EUiImageType::SLICED);
        pBackground->m_Color = UI_CONTROL_COLOR;

        const auto addLabel = [&](const char* pName, const char* pText, const Color& color)
        {
            const int labelIndex = PushUiEntity(scene, pName, rootId);
            auto pRect = AddRect(scene, labelIndex, { 0.0f, 0.0f }, { 1.0f, 1.0f }, { 0.0f, 0.0f }, { 0.0f, 0.0f });
            SetInsets(*pRect, { 10.0f, 6.0f }, { -10.0f, -6.0f });
            auto pLabel =
                AddText(scene, labelIndex, pText, EUiTextAlignment::LEFT, EUiTextVerticalAlignment::MIDDLE, 16.0f);
            pLabel->m_Color = color;
            return labelIndex;
        };
        const int placeholderIndex = addLabel("Placeholder", "Enter text...", { 150, 152, 152, 255 });
        scene.m_vEntities[placeholderIndex].GetTextComponent()->m_FontStyle = EUiTextFontStyle::ITALIC;
        const int textIndex = addLabel("Text", "", UI_TEXT_COLOR);
        scene.m_vEntities[textIndex].GetTextComponent()->m_RichText = false;

        auto pField = std::make_shared<CInputFieldComponent>();
        pField->m_Selectable.m_TargetGraphicId = rootId;
        pField->m_PlaceholderId = scene.m_vEntities[placeholderIndex].m_Id;
        pField->m_TextId = scene.m_vEntities[textIndex].m_Id;
        scene.m_vEntities[rootIndex].GetComponents()->AddComponent(pField);
        return rootIndex;
    }

    int CreateUiDropdown(CScene& scene, int parentId)
    {
        const int rootIndex = PushUiEntity(scene, scene.MakeUniqueName("Dropdown"), parentId);
        const int rootId = scene.m_vEntities[rootIndex].m_Id;
        AddRect(scene, rootIndex, { 0.5f, 0.5f }, { 0.5f, 0.5f }, { 0.0f, 0.0f }, { 180.0f, 36.0f });
        auto pBackground = AddImage(scene, rootIndex, "UISprite", EUiImageType::SLICED);
        pBackground->m_Color = UI_CONTROL_COLOR;

        const auto addLabel = [&](const char* pName, int ownerId, const Vec2& offsetMin, const Vec2& offsetMax)
        {
            const int labelIndex = PushUiEntity(scene, pName, ownerId);
            auto pRect = AddRect(scene, labelIndex, { 0.0f, 0.0f }, { 1.0f, 1.0f }, { 0.0f, 0.0f }, { 0.0f, 0.0f });
            SetInsets(*pRect, offsetMin, offsetMax);
            AddText(scene, labelIndex, "Option A", EUiTextAlignment::LEFT, EUiTextVerticalAlignment::MIDDLE, 16.0f);
            return scene.m_vEntities[labelIndex].m_Id;
        };
        const int captionId = addLabel("Label", rootId, { 10.0f, 4.0f }, { -30.0f, -4.0f });

        const int arrowIndex = PushUiEntity(scene, "Arrow", rootId);
        AddRect(scene, arrowIndex, { 1.0f, 0.5f }, { 1.0f, 0.5f }, { -17.0f, 0.0f }, { 20.0f, 20.0f });
        AddImage(scene, arrowIndex, "DropdownArrow", EUiImageType::SIMPLE);

        const int templateIndex = PushUiEntity(scene, "Template", rootId);
        const int templateId = scene.m_vEntities[templateIndex].m_Id;
        auto pTemplateRect =
            AddRect(scene, templateIndex, { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 0.0f, -2.0f }, { 0.0f, 150.0f });
        pTemplateRect->m_Pivot = { 0.5f, 1.0f };
        auto pScrollView = std::make_shared<CScrollViewComponent>();
        pScrollView->m_ContentSize = { 180.0f, 36.0f };
        pScrollView->m_BackgroundColor = { 45, 47, 47, 255 };
        scene.m_vEntities[templateIndex].GetComponents()->AddComponent(pScrollView);

        const int itemIndex = PushUiEntity(scene, "Item", templateId);
        const int itemId = scene.m_vEntities[itemIndex].m_Id;
        AddRect(scene, itemIndex, { 0.0f, 1.0f }, { 1.0f, 1.0f }, { 0.0f, -18.0f }, { -8.0f, 28.0f });
        const int itemBackgroundIndex = PushUiEntity(scene, "Item Background", itemId);
        const int itemBackgroundId = scene.m_vEntities[itemBackgroundIndex].m_Id;
        AddRect(scene, itemBackgroundIndex, { 0.0f, 0.0f }, { 1.0f, 1.0f }, { 0.0f, 0.0f }, { 0.0f, 0.0f });
        AddImage(scene, itemBackgroundIndex, "", EUiImageType::SIMPLE);
        const int checkmarkIndex = PushUiEntity(scene, "Item Checkmark", itemId);
        AddRect(scene, checkmarkIndex, { 0.0f, 0.5f }, { 0.0f, 0.5f }, { 13.0f, 0.0f }, { 16.0f, 16.0f });
        AddImage(scene, checkmarkIndex, "Checkmark", EUiImageType::SIMPLE);
        const int itemTextId = addLabel("Item Label", itemId, { 26.0f, 1.0f }, { -10.0f, -1.0f });

        auto pItem = std::make_shared<CToggleComponent>();
        pItem->m_IsOn = true;
        pItem->m_Selectable.m_TargetGraphicId = itemBackgroundId;
        pItem->m_Selectable.m_Colors.m_NormalColor = { 45, 47, 47, 255 };
        pItem->m_Selectable.m_Colors.m_HighlightedColor = { 72, 76, 76, 255 };
        pItem->m_Selectable.m_Colors.m_PressedColor = { 58, 61, 61, 255 };
        pItem->m_Selectable.m_Colors.m_SelectedColor = { 62, 66, 66, 255 };
        pItem->m_GraphicId = scene.m_vEntities[checkmarkIndex].m_Id;
        scene.m_vEntities[itemIndex].GetComponents()->AddComponent(pItem);

        auto pDropdown = std::make_shared<CDropdownComponent>();
        pDropdown->m_Selectable.m_TargetGraphicId = rootId;
        pDropdown->m_TemplateId = templateId;
        pDropdown->m_CaptionTextId = captionId;
        pDropdown->m_ItemTextId = itemTextId;
        pDropdown->m_vOptions = { { "Option A", "" }, { "Option B", "" }, { "Option C", "" } };
        scene.m_vEntities[rootIndex].GetComponents()->AddComponent(pDropdown);
        return rootIndex;
    }

    int CreateUiProgressBar(CScene& scene, int parentId)
    {
        const int rootIndex = PushUiEntity(scene, scene.MakeUniqueName("Progress Bar"), parentId);
        AddRect(scene, rootIndex, { 0.5f, 0.5f }, { 0.5f, 0.5f }, { 0.0f, 0.0f }, { 200.0f, 24.0f });
        auto pProgressBar = std::make_shared<CProgressBarComponent>();
        pProgressBar->m_MinValue = 0.0f;
        pProgressBar->m_MaxValue = 100.0f;
        pProgressBar->m_Value = 65.0f;
        scene.m_vEntities[rootIndex].GetComponents()->AddComponent(pProgressBar);
        return rootIndex;
    }

    int CreateUiScrollView(CScene& scene, int parentId)
    {
        const int rootIndex = PushUiEntity(scene, scene.MakeUniqueName("Scroll View"), parentId);
        AddRect(scene, rootIndex, { 0.5f, 0.5f }, { 0.5f, 0.5f }, { 0.0f, 0.0f }, { 260.0f, 220.0f });
        auto pScrollView = std::make_shared<CScrollViewComponent>();
        pScrollView->m_ContentSize = { 260.0f, 500.0f };
        scene.m_vEntities[rootIndex].GetComponents()->AddComponent(pScrollView);
        return rootIndex;
    }
} // anonymous

CEntity CEntityFactory::Canvas(CScene& scene, ECanvasRenderMode mode, int parentIndex)
{
    CEntity entity;
    entity.m_Name = scene.MakeUniqueName("Canvas");
    entity.m_Id = static_cast<int>(scene.m_vEntities.size());
    entity.m_ParentId = parentIndex;

    CComponentManager* pCm = entity.GetComponents();
    pCm->RemoveMeshAndMaterialForUi(false);

    auto pTransform = std::make_shared<CTransformComponent>();
    pTransform->m_Position = { 0.0f, 1.5f, 0.0f };
    pTransform->m_Rotation = { 0.0f, 0.0f, 0.0f };
    pTransform->m_Scale = { 0.005f, 0.005f, 0.005f };

    auto pCanvas = std::make_shared<CCanvasComponent>();
    pCanvas->m_RenderMode = mode;
    pCanvas->m_Width = 800.0f;
    pCanvas->m_Height = 600.0f;

    auto pRectTransform = std::make_shared<CUiRectTransformComponent>();
    pRectTransform->m_Size = { 800.0f, 600.0f };

    pCm->AddComponent(pTransform);
    pCm->AddComponent(pRectTransform);
    pCm->AddComponent(pCanvas);
    pCm->AddComponent(std::make_shared<CCanvasScalerComponent>());
    pCm->AddComponent(std::make_shared<CGraphicRaycasterComponent>());
    return entity;
}

int CEntityFactory::CreateUiObject(CScene& scene, EUiObjectKind kind, int parentId)
{
    switch (kind)
    {
        case EUiObjectKind::CANVAS:
        {
            CEntity canvas = Canvas(scene, ECanvasRenderMode::SCREEN_SPACE_OVERLAY, parentId);
            scene.m_vEntities.push_back(std::move(canvas));
            return static_cast<int>(scene.m_vEntities.size()) - 1;
        }
        case EUiObjectKind::PANEL:
            return CreateUiPanel(scene, parentId);
        case EUiObjectKind::BUTTON:
            return CreateUiButton(scene, parentId);
        case EUiObjectKind::TEXT:
            return CreateUiText(scene, parentId);
        case EUiObjectKind::IMAGE:
            return CreateUiImage(scene, parentId);
        case EUiObjectKind::SLIDER:
            return CreateUiSlider(scene, parentId);
        case EUiObjectKind::TOGGLE:
            return CreateUiToggle(scene, parentId);
        case EUiObjectKind::INPUT_FIELD:
            return CreateUiInputField(scene, parentId);
        case EUiObjectKind::DROPDOWN:
            return CreateUiDropdown(scene, parentId);
        case EUiObjectKind::PROGRESS_BAR:
            return CreateUiProgressBar(scene, parentId);
        case EUiObjectKind::SCROLL_VIEW:
            return CreateUiScrollView(scene, parentId);
    }
    return -1;
}

bool CEntityFactory::SavePrefabToFile(const CScene& scene, int rootEntityIndex, const fs::path& filePath)
{
    if (rootEntityIndex < 0 || rootEntityIndex >= static_cast<int>(scene.m_vEntities.size()))
    {
        return false;
    }

    const std::string document = quark::CSceneDocument::SerializePrefab(scene, rootEntityIndex, 4);
    if (document.empty())
    {
        return false;
    }

    if (filePath.has_parent_path())
    {
        std::error_code ec;
        fs::create_directories(filePath.parent_path(), ec);
    }

    std::ofstream f(filePath);
    if (!f.is_open())
    {
        TraceLog(LogLevel::Error, "PREFAB", TextFormat("Failed to open %s", filePath.string().c_str()));
        return false;
    }

    f << document;
    f.close();
    if (!f)
    {
        TraceLog(LogLevel::Error, "PREFAB", TextFormat("Failed to write %s", filePath.string().c_str()));
        return false;
    }

    const_cast<CScene&>(scene).m_vEntities[rootEntityIndex].m_PrefabPath = filePath.generic_string();
    TraceLog(LogLevel::Info, "PREFAB", TextFormat("Saved prefab: %s", filePath.string().c_str()));
    return true;
}

bool CEntityFactory::SavePrefab(const CScene& scene, int rootEntityIndex, const fs::path& directoryPath,
                                fs::path* pOutFilePath)
{
    if (rootEntityIndex < 0 || rootEntityIndex >= static_cast<int>(scene.m_vEntities.size()))
    {
        return false;
    }

    const std::string baseFileName = SanitizePrefabFileName(scene.m_vEntities[rootEntityIndex].m_Name);
    const fs::path filePath = directoryPath / (baseFileName + ".prefab");
    if (!SavePrefabToFile(scene, rootEntityIndex, filePath))
    {
        return false;
    }

    if (pOutFilePath)
    {
        *pOutFilePath = filePath;
    }
    return true;
}

void CEntityFactory::SavePrefab(CEntity entity, const fs::path path)
{
    CScene tempScene;
    entity.m_Id = 0;
    entity.m_ParentId = -1;
    tempScene.m_vEntities.push_back(std::move(entity));
    SavePrefab(tempScene, 0, path);
}

std::vector<int> CEntityFactory::InstantiatePrefab(CScene& scene, CAssetLibrary& assets, const fs::path& filename,
                                                   const CComponentFactoryRegistry& factories, int parentIndex)
{
    std::ifstream f(filename);
    if (!f.is_open())
    {
        TraceLog(LogLevel::Error, "PREFAB", TextFormat("Failed to open prefab %s", filename.string().c_str()));
        return {};
    }

    std::stringstream buffer;
    buffer << f.rdbuf();

    std::vector<int> vCreatedIndices;
    if (!quark::CSceneDocument::InstantiatePrefab(buffer.str(), scene, factories, parentIndex, &vCreatedIndices))
    {
        TraceLog(LogLevel::Error, "PREFAB", TextFormat("Failed to parse prefab %s", filename.string().c_str()));
        return {};
    }

    if (!vCreatedIndices.empty())
    {
        const int rootCreatedIdx = vCreatedIndices.front();
        if (rootCreatedIdx >= 0 && rootCreatedIdx < static_cast<int>(scene.m_vEntities.size()))
        {
            scene.m_vEntities[rootCreatedIdx].m_PrefabPath = filename.generic_string();
        }
    }

    for (int createdIndex : vCreatedIndices)
    {
        if (createdIndex < 0 || createdIndex >= static_cast<int>(scene.m_vEntities.size()))
        {
            continue;
        }
        CEntity& entity = scene.m_vEntities[createdIndex];
        quark::CSceneRuntime::RestoreEntityModel(entity, assets);
        quark::CSceneRuntime::ResetEntityLightRuntime(entity);
    }

    return vCreatedIndices;
}

namespace
{
    void CollectSubtreeChildrenInOrder(const CScene& scene, int parentIndex, std::vector<int>& vOutIndices)
    {
        for (int i = 0; i < static_cast<int>(scene.m_vEntities.size()); ++i)
        {
            if (scene.m_vEntities[i].m_ParentId == parentIndex)
            {
                vOutIndices.push_back(i);
                CollectSubtreeChildrenInOrder(scene, i, vOutIndices);
            }
        }
    }

    bool PathsReferToSamePrefab(const std::string& pathA, const fs::path& pathB)
    {
        if (pathA.empty() || pathB.empty())
        {
            return false;
        }
        const fs::path normA = fs::path(pathA).lexically_normal();
        const fs::path normB = pathB.lexically_normal();
        if (normA == normB || normA.generic_string() == normB.generic_string())
        {
            return true;
        }
        std::error_code ec;
        if (fs::exists(normA, ec) && fs::exists(normB, ec) && fs::equivalent(normA, normB, ec))
        {
            return true;
        }
        return false;
    }
} // anonymous

bool CEntityFactory::RevertPrefabInstance(CScene& scene, CAssetLibrary& assets, int rootEntityIndex,
                                          const CComponentFactoryRegistry& factories)
{
    if (rootEntityIndex < 0 || rootEntityIndex >= static_cast<int>(scene.m_vEntities.size()))
    {
        return false;
    }

    const std::string prefabPathStr = scene.m_vEntities[rootEntityIndex].m_PrefabPath;
    if (prefabPathStr.empty())
    {
        return false;
    }

    std::ifstream f(prefabPathStr);
    if (!f.is_open())
    {
        TraceLog(LogLevel::Error, "PREFAB", TextFormat("Failed to open prefab %s", prefabPathStr.c_str()));
        return false;
    }

    std::stringstream buffer;
    buffer << f.rdbuf();

    CScene tempPrefabScene;
    std::vector<int> vPrefabIndices;
    if (!quark::CSceneDocument::InstantiatePrefab(buffer.str(), tempPrefabScene, factories, -1, &vPrefabIndices) ||
        tempPrefabScene.m_vEntities.empty())
    {
        return false;
    }

    CEntity& rootTarget = scene.m_vEntities[rootEntityIndex];
    const std::string savedName = rootTarget.m_Name;
    const int savedParentId = rootTarget.m_ParentId;
    const int savedId = rootTarget.m_Id;
    bool hasSavedTransform = false;
    CTransformComponent savedTransform;
    if (const CTransformComponent* pOldTransform = rootTarget.GetTransformComponent())
    {
        savedTransform = *pOldTransform;
        hasSavedTransform = true;
    }
    bool hasSavedRectPos = false;
    Vec2 savedAnchoredPos = { 0.0f, 0.0f };
    if (const CUiRectTransformComponent* pOldRect = rootTarget.GetRectTransformComponent())
    {
        savedAnchoredPos = pOldRect->m_AnchoredPosition;
        hasSavedRectPos = true;
    }

    quark::ReleaseEntityResources(rootTarget);
    rootTarget = tempPrefabScene.m_vEntities[0];
    rootTarget.m_Id = savedId;
    rootTarget.m_Name = savedName;
    rootTarget.m_ParentId = savedParentId;
    rootTarget.m_PrefabPath = prefabPathStr;
    if (hasSavedTransform && rootTarget.GetTransformComponent())
    {
        rootTarget.GetTransformComponent()->m_Position = savedTransform.m_Position;
        rootTarget.GetTransformComponent()->m_Rotation = savedTransform.m_Rotation;
        rootTarget.GetTransformComponent()->m_Scale = savedTransform.m_Scale;
    }
    if (hasSavedRectPos && rootTarget.GetRectTransformComponent())
    {
        rootTarget.GetRectTransformComponent()->SetAnchoredPosition(savedAnchoredPos);
    }
    quark::CSceneRuntime::RestoreEntityModel(rootTarget, assets);
    quark::CSceneRuntime::ResetEntityLightRuntime(rootTarget);

    std::vector<int> vExistingChildren;
    CollectSubtreeChildrenInOrder(scene, rootEntityIndex, vExistingChildren);

    const size_t prefabChildCount = tempPrefabScene.m_vEntities.size() - 1;
    std::vector<int> vMappedSceneIndices(tempPrefabScene.m_vEntities.size(), rootEntityIndex);

    for (size_t childIdx = 0; childIdx < prefabChildCount; ++childIdx)
    {
        const size_t prefabEntityIndex = childIdx + 1;
        CEntity prefabChild = tempPrefabScene.m_vEntities[prefabEntityIndex];
        const int prefabParentIdx =
            (prefabChild.m_ParentId >= 0 && prefabChild.m_ParentId < static_cast<int>(vMappedSceneIndices.size()))
            ? prefabChild.m_ParentId
            : 0;
        const int mappedParentSceneIdx = vMappedSceneIndices[prefabParentIdx];

        if (childIdx < vExistingChildren.size())
        {
            const int targetSceneIdx = vExistingChildren[childIdx];
            vMappedSceneIndices[prefabEntityIndex] = targetSceneIdx;
            prefabChild.m_Id = scene.m_vEntities[targetSceneIdx].m_Id;
            prefabChild.m_Name = scene.m_vEntities[targetSceneIdx].m_Name;
            prefabChild.m_ParentId = mappedParentSceneIdx;
            quark::ReleaseEntityResources(scene.m_vEntities[targetSceneIdx]);
            scene.m_vEntities[targetSceneIdx] = std::move(prefabChild);
            quark::CSceneRuntime::RestoreEntityModel(scene.m_vEntities[targetSceneIdx], assets);
            quark::CSceneRuntime::ResetEntityLightRuntime(scene.m_vEntities[targetSceneIdx]);
        }
        else
        {
            const int newSceneIdx = static_cast<int>(scene.m_vEntities.size());
            vMappedSceneIndices[prefabEntityIndex] = newSceneIdx;
            prefabChild.m_Id = newSceneIdx;
            prefabChild.m_Name = scene.MakeUniqueName(prefabChild.m_Name);
            prefabChild.m_ParentId = mappedParentSceneIdx;
            scene.m_vEntities.push_back(std::move(prefabChild));
            quark::CSceneRuntime::RestoreEntityModel(scene.m_vEntities[newSceneIdx], assets);
            quark::CSceneRuntime::ResetEntityLightRuntime(scene.m_vEntities[newSceneIdx]);
        }
    }

    const int mappedCount = static_cast<int>(vMappedSceneIndices.size());
    for (int sceneIndex : vMappedSceneIndices)
    {
        if (CComponentManager* pComponents = scene.m_vEntities[sceneIndex].GetComponents())
        {
            pComponents->ForEachEntityReference(
                [&vMappedSceneIndices, mappedCount](int& entityId)
                {
                    entityId = entityId >= 0 && entityId < mappedCount ? vMappedSceneIndices[entityId] : -1;
                });
        }
    }

    return true;
}

int CEntityFactory::SyncPrefabInstances(CScene& scene, CAssetLibrary& assets, const fs::path& prefabPath,
                                        const CComponentFactoryRegistry& factories, int skipRootEntityIndex)
{
    int syncedCount = 0;
    const int initialCount = static_cast<int>(scene.m_vEntities.size());
    for (int i = 0; i < initialCount; ++i)
    {
        if (i == skipRootEntityIndex)
        {
            continue;
        }
        if (PathsReferToSamePrefab(scene.m_vEntities[i].m_PrefabPath, prefabPath))
        {
            if (RevertPrefabInstance(scene, assets, i, factories))
            {
                ++syncedCount;
            }
        }
    }
    return syncedCount;
}

CEntity CEntityFactory::FromPrefab(CScene& scene, const CAssetLibrary& assets, const fs::path filename,
                                   const CComponentFactoryRegistry& factories)
{
    std::ifstream f(filename);
    if (!f.is_open())
    {
        TraceLog(LogLevel::Error, "PREFAB", TextFormat("Failed to open prefab %s", filename.string().c_str()));
        return {};
    }

    std::stringstream buffer;
    buffer << f.rdbuf();

    CScene tempScene;
    std::vector<int> vCreatedIndices;
    if (!quark::CSceneDocument::InstantiatePrefab(buffer.str(), tempScene, factories, -1, &vCreatedIndices) ||
        vCreatedIndices.empty())
    {
        return {};
    }

    CEntity& entity = tempScene.m_vEntities.front();
    entity.m_Id = static_cast<int>(scene.m_vEntities.size());
    entity.m_Name = scene.MakeUniqueName(entity.m_Name);
    quark::CSceneRuntime::RestoreEntityModel(entity, const_cast<CAssetLibrary&>(assets));
    quark::CSceneRuntime::ResetEntityLightRuntime(entity);
    return std::move(entity);
}
