#include "entity.h"
#include "component.h"
namespace
{
    bool OwnsLoadedModel(const CModelAsset& asset)
    {
        return !asset.m_IsProcedural && asset.m_LoadedModel.meshCount > 0 && asset.m_LoadedModel.meshes != nullptr;
    }
} // anonymous

CModelAsset::CModelAsset() = default;

CModelAsset::~CModelAsset()
{
    Unload();
}

CModelAsset::CModelAsset(CModelAsset&& other) noexcept
    : m_Name(std::move(other.m_Name)), m_FilePath(std::move(other.m_FilePath)), m_Type(other.m_Type),
      m_IsProcedural(other.m_IsProcedural), pfnGenerator(std::move(other.pfnGenerator)),
      m_LoadedModel(other.m_LoadedModel)
{
    other.m_LoadedModel = {};
}

CModelAsset& CModelAsset::operator=(CModelAsset&& other) noexcept
{
    if (this == &other)
    {
        return *this;
    }

    Unload();

    m_Name = std::move(other.m_Name);
    m_FilePath = std::move(other.m_FilePath);
    m_Type = other.m_Type;
    m_IsProcedural = other.m_IsProcedural;
    pfnGenerator = std::move(other.pfnGenerator);
    m_LoadedModel = other.m_LoadedModel;
    other.m_LoadedModel = {};

    return *this;
}

Model CModelAsset::TakeLoadedModel()
{
    Model model = m_LoadedModel;
    m_LoadedModel = {};
    return model;
}

void CModelAsset::Unload()
{
    if (OwnsLoadedModel(*this))
    {
        UnloadModel(m_LoadedModel);
    }

    m_LoadedModel = {};
}

const char* ObjectTypeName(EObjectType type)
{
    switch (type)
    {
        case OBJECT_CUBE:
            return "Cube";
        case OBJECT_SPHERE:
            return "Sphere";
        case OBJECT_CONE:
            return "Cone";
        case OBJECT_CYLINDER:
            return "Cylinder";
        case OBJECT_HEMISPHERE:
            return "Hemisphere";
        case OBJECT_TORUS:
            return "Torus";
        case OBJECT_CAPSULE:
            return "Capsule";
        default:
            return "Cube";
    }
}

CEntity::CEntity() : m_Id(0), m_Name(""), m_ParentId(-1), m_IsGroup(false)
{
    m_pComponents = std::make_unique<CComponentManager>();

    auto pTransform = std::make_shared<CTransformComponent>();
    m_pComponents->AddComponent(pTransform);

    auto pMesh = std::make_shared<CMeshComponent>();
    m_pComponents->AddComponent(pMesh);
}

CEntity::CEntity(int entityId) : m_Id(entityId), m_Name(ObjectTypeName(OBJECT_CUBE)), m_ParentId(-1), m_IsGroup(false)
{
    m_pComponents = std::make_unique<CComponentManager>();

    auto pTransform = std::make_shared<CTransformComponent>();
    m_pComponents->AddComponent(pTransform);

    auto pMesh = std::make_shared<CMeshComponent>();
    m_pComponents->AddComponent(pMesh);
}

CEntity::~CEntity() = default;

CEntity::CEntity(const CEntity& other)
    : m_Id(other.m_Id), m_Name(other.m_Name), m_vTags(other.m_vTags), m_Layer(other.m_Layer),
      m_ParentId(other.m_ParentId), m_IsGroup(other.m_IsGroup), m_PrefabPath(other.m_PrefabPath),
      m_LoadedSceneId(other.m_LoadedSceneId), m_pComponents(std::make_unique<CComponentManager>())
{
    if (other.m_pComponents)
    {
        m_pComponents->CloneInto(*other.m_pComponents);
    }
}

CEntity& CEntity::operator=(const CEntity& other)
{
    if (this == &other)
    {
        return *this;
    }

    m_Id = other.m_Id;
    m_Name = other.m_Name;
    m_vTags = other.m_vTags;
    m_Layer = other.m_Layer;
    m_ParentId = other.m_ParentId;
    m_IsGroup = other.m_IsGroup;
    m_PrefabPath = other.m_PrefabPath;
    m_LoadedSceneId = other.m_LoadedSceneId;

    m_pComponents = std::make_unique<CComponentManager>();
    if (other.m_pComponents)
    {
        m_pComponents->CloneInto(*other.m_pComponents);
    }

    return *this;
}

CComponentManager* CEntity::GetComponents()
{
    return m_pComponents.get();
}

const CComponentManager* CEntity::GetComponents() const
{
    return m_pComponents.get();
}

CTransformComponent* CEntity::GetTransformComponent()
{
    return m_pComponents ? m_pComponents->GetTransform() : nullptr;
}

const CTransformComponent* CEntity::GetTransformComponent() const
{
    return m_pComponents ? m_pComponents->GetTransform() : nullptr;
}

CMeshComponent* CEntity::GetMeshComponent()
{
    return m_pComponents ? m_pComponents->GetMesh() : nullptr;
}

const CMeshComponent* CEntity::GetMeshComponent() const
{
    return m_pComponents ? m_pComponents->GetMesh() : nullptr;
}

CLightComponent* CEntity::GetLightComponent()
{
    return m_pComponents ? m_pComponents->GetLight() : nullptr;
}

const CLightComponent* CEntity::GetLightComponent() const
{
    return m_pComponents ? m_pComponents->GetLight() : nullptr;
}

CMaterialComponent* CEntity::GetMaterialComponent()
{
    return m_pComponents ? m_pComponents->GetMaterial() : nullptr;
}

const CMaterialComponent* CEntity::GetMaterialComponent() const
{
    return m_pComponents ? m_pComponents->GetMaterial() : nullptr;
}

CCollisionComponent* CEntity::GetCollisionComponent()
{
    return m_pComponents ? m_pComponents->GetCollision() : nullptr;
}

const CCollisionComponent* CEntity::GetCollisionComponent() const
{
    return m_pComponents ? m_pComponents->GetCollision() : nullptr;
}

CRigidbodyComponent* CEntity::GetRigidbodyComponent()
{
    return m_pComponents ? m_pComponents->GetRigidbody() : nullptr;
}

const CRigidbodyComponent* CEntity::GetRigidbodyComponent() const
{
    return m_pComponents ? m_pComponents->GetRigidbody() : nullptr;
}

CCameraComponent* CEntity::GetCameraComponent()
{
    return m_pComponents ? m_pComponents->GetCamera() : nullptr;
}

CScriptComponent* CEntity::GetScriptComponent()
{
    return m_pComponents ? m_pComponents->GetScript() : nullptr;
}

const CScriptComponent* CEntity::GetScriptComponent() const
{
    return m_pComponents ? m_pComponents->GetScript() : nullptr;
}

const CCameraComponent* CEntity::GetCameraComponent() const
{
    return m_pComponents ? m_pComponents->GetCamera() : nullptr;
}

CUiComponent* CEntity::GetUiComponent()
{
    return m_pComponents ? m_pComponents->GetUiComponent() : nullptr;
}

const CUiComponent* CEntity::GetUiComponent() const
{
    return m_pComponents ? m_pComponents->GetUiComponent() : nullptr;
}

CCanvasComponent* CEntity::GetCanvasComponent()
{
    return m_pComponents ? m_pComponents->GetCanvas() : nullptr;
}

const CCanvasComponent* CEntity::GetCanvasComponent() const
{
    return m_pComponents ? m_pComponents->GetCanvas() : nullptr;
}

CUiRectTransformComponent* CEntity::GetRectTransformComponent()
{
    return m_pComponents ? m_pComponents->GetRectTransform() : nullptr;
}

const CUiRectTransformComponent* CEntity::GetRectTransformComponent() const
{
    return m_pComponents ? m_pComponents->GetRectTransform() : nullptr;
}

CImageComponent* CEntity::GetImageComponent()
{
    return m_pComponents ? m_pComponents->GetImage() : nullptr;
}

const CImageComponent* CEntity::GetImageComponent() const
{
    return m_pComponents ? m_pComponents->GetImage() : nullptr;
}

CPanelComponent* CEntity::GetPanelComponent()
{
    return m_pComponents ? m_pComponents->GetPanel() : nullptr;
}

const CPanelComponent* CEntity::GetPanelComponent() const
{
    return m_pComponents ? m_pComponents->GetPanel() : nullptr;
}

CButtonComponent* CEntity::GetButtonComponent()
{
    return m_pComponents ? m_pComponents->GetButton() : nullptr;
}

const CButtonComponent* CEntity::GetButtonComponent() const
{
    return m_pComponents ? m_pComponents->GetButton() : nullptr;
}

CTextComponent* CEntity::GetTextComponent()
{
    return m_pComponents ? m_pComponents->GetText() : nullptr;
}

const CTextComponent* CEntity::GetTextComponent() const
{
    return m_pComponents ? m_pComponents->GetText() : nullptr;
}

CSliderComponent* CEntity::GetSliderComponent()
{
    return m_pComponents ? m_pComponents->GetSlider() : nullptr;
}

const CSliderComponent* CEntity::GetSliderComponent() const
{
    return m_pComponents ? m_pComponents->GetSlider() : nullptr;
}

CToggleComponent* CEntity::GetToggleComponent()
{
    return m_pComponents ? m_pComponents->GetToggle() : nullptr;
}

const CToggleComponent* CEntity::GetToggleComponent() const
{
    return m_pComponents ? m_pComponents->GetToggle() : nullptr;
}

CProgressBarComponent* CEntity::GetProgressBarComponent()
{
    return m_pComponents ? m_pComponents->GetProgressBar() : nullptr;
}

const CProgressBarComponent* CEntity::GetProgressBarComponent() const
{
    return m_pComponents ? m_pComponents->GetProgressBar() : nullptr;
}

CScrollViewComponent* CEntity::GetScrollViewComponent()
{
    return m_pComponents ? m_pComponents->GetScrollView() : nullptr;
}

const CScrollViewComponent* CEntity::GetScrollViewComponent() const
{
    return m_pComponents ? m_pComponents->GetScrollView() : nullptr;
}

CHorizontalLayoutComponent* CEntity::GetHorizontalLayoutComponent()
{
    return m_pComponents ? m_pComponents->GetHorizontalLayout() : nullptr;
}

const CHorizontalLayoutComponent* CEntity::GetHorizontalLayoutComponent() const
{
    return m_pComponents ? m_pComponents->GetHorizontalLayout() : nullptr;
}

CVerticalLayoutComponent* CEntity::GetVerticalLayoutComponent()
{
    return m_pComponents ? m_pComponents->GetVerticalLayout() : nullptr;
}

const CVerticalLayoutComponent* CEntity::GetVerticalLayoutComponent() const
{
    return m_pComponents ? m_pComponents->GetVerticalLayout() : nullptr;
}

CGridLayoutComponent* CEntity::GetGridLayoutComponent()
{
    return m_pComponents ? m_pComponents->GetGridLayout() : nullptr;
}

const CGridLayoutComponent* CEntity::GetGridLayoutComponent() const
{
    return m_pComponents ? m_pComponents->GetGridLayout() : nullptr;
}

CCanvasGroupComponent* CEntity::GetCanvasGroupComponent()
{
    return m_pComponents ? m_pComponents->GetCanvasGroup() : nullptr;
}

const CCanvasGroupComponent* CEntity::GetCanvasGroupComponent() const
{
    return m_pComponents ? m_pComponents->GetCanvasGroup() : nullptr;
}

bool CEntity::HasUiComponent() const
{
    return GetUiComponent() != nullptr || GetCanvasComponent() != nullptr || GetRectTransformComponent() != nullptr ||
        GetImageComponent() != nullptr || GetPanelComponent() != nullptr || GetButtonComponent() != nullptr ||
        GetTextComponent() != nullptr || GetSliderComponent() != nullptr || GetToggleComponent() != nullptr ||
        GetProgressBarComponent() != nullptr || GetScrollViewComponent() != nullptr ||
        GetHorizontalLayoutComponent() != nullptr || GetVerticalLayoutComponent() != nullptr ||
        GetGridLayoutComponent() != nullptr || GetCanvasGroupComponent() != nullptr ||
        Get<CCanvasScalerComponent>() != nullptr || Get<CGraphicRaycasterComponent>() != nullptr ||
        Get<CMaskComponent>() != nullptr || Get<CRectMask2DComponent>() != nullptr ||
        Get<CAspectRatioFitterComponent>() != nullptr || Get<CContentSizeFitterComponent>() != nullptr ||
        Get<CLayoutElementComponent>() != nullptr || Get<COutlineComponent>() != nullptr ||
        Get<CShadowComponent>() != nullptr || Get<CToggleGroupComponent>() != nullptr ||
        Get<CEventTriggerComponent>() != nullptr;
}
