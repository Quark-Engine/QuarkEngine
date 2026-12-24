#include "engine/component_factory_registry.h"
#include "scripting/script_component.h"

#include <algorithm>

CComponentFactoryRegistry::CComponentFactoryRegistry()
{
    SeedBuiltIns();
}

CComponentFactoryRegistry::~CComponentFactoryRegistry() = default;

void CComponentFactoryRegistry::SeedBuiltIns()
{
    const auto seed = [this](const char* pTypeName, FComponentFactory pfnCreate)
    {
        m_Factories[pTypeName] = SEntry{ std::move(pfnCreate), true };
    };

    seed("Transform",
         []()
         {
             return std::make_shared<CTransformComponent>();
         });
    seed("Mesh",
         []()
         {
             return std::make_shared<CMeshComponent>();
         });
    seed("Material",
         []()
         {
             return std::make_shared<CMaterialComponent>();
         });
    seed("Light",
         []()
         {
             return std::make_shared<CLightComponent>();
         });
    seed("Collision",
         []()
         {
             return std::make_shared<CCollisionComponent>();
         });
    seed("Rigidbody",
         []()
         {
             return std::make_shared<CRigidbodyComponent>();
         });
    seed("Camera",
         []()
         {
             return std::make_shared<CCameraComponent>();
         });

    seed("Text",
         []()
         {
             return std::make_shared<CTextComponent>();
         });
    const FComponentFactory pfnText3dFactory = []()
    {
        return std::make_shared<CText3DComponent>();
    };
    seed("3D Text", pfnText3dFactory);
    seed("Rect Transform",
         []()
         {
             return std::make_shared<CUiRectTransformComponent>();
         });
    seed("Canvas",
         []()
         {
             return std::make_shared<CCanvasComponent>();
         });
    seed("Image",
         []()
         {
             return std::make_shared<CImageComponent>();
         });
    seed("Panel",
         []()
         {
             return std::make_shared<CPanelComponent>();
         });
    seed("Button",
         []()
         {
             return std::make_shared<CButtonComponent>();
         });
    seed("Slider",
         []()
         {
             return std::make_shared<CSliderComponent>();
         });
    seed("Toggle",
         []()
         {
             return std::make_shared<CToggleComponent>();
         });
    seed("Input Field",
         []()
         {
             return std::make_shared<CInputFieldComponent>();
         });
    seed("Dropdown",
         []()
         {
             return std::make_shared<CDropdownComponent>();
         });
    seed("Progress Bar",
         []()
         {
             return std::make_shared<CProgressBarComponent>();
         });
    seed("Scroll View",
         []()
         {
             return std::make_shared<CScrollViewComponent>();
         });
    seed("Horizontal Layout Group",
         []()
         {
             return std::make_shared<CHorizontalLayoutComponent>();
         });
    seed("Vertical Layout Group",
         []()
         {
             return std::make_shared<CVerticalLayoutComponent>();
         });
    seed("Grid Layout Group",
         []()
         {
             return std::make_shared<CGridLayoutComponent>();
         });
    seed("Canvas Group",
         []()
         {
             return std::make_shared<CCanvasGroupComponent>();
         });
    seed("Canvas Scaler",
         []()
         {
             return std::make_shared<CCanvasScalerComponent>();
         });
    seed("Graphic Raycaster",
         []()
         {
             return std::make_shared<CGraphicRaycasterComponent>();
         });
    seed("Mask",
         []()
         {
             return std::make_shared<CMaskComponent>();
         });
    seed("Rect Mask 2D",
         []()
         {
             return std::make_shared<CRectMask2DComponent>();
         });
    seed("Pixel Perfect Camera",
         []()
         {
             return std::make_shared<CPixelPerfectCameraComponent>();
         });
    seed("Audio Source",
         []()
         {
             return std::make_shared<CAudioSourceComponent>();
         });
    seed("Audio Listener",
         []()
         {
             return std::make_shared<CAudioListenerComponent>();
         });
    seed("Particle System",
         []()
         {
             return std::make_shared<CParticleSystemComponent>();
         });
    seed("Sprite Renderer",
         []()
         {
             return std::make_shared<CSpriteRendererComponent>();
         });
    seed("Rigidbody 2D",
         []()
         {
             return std::make_shared<CRigidbody2DComponent>();
         });
    seed("Box Collider 2D",
         []()
         {
             return std::make_shared<CBoxCollider2DComponent>();
         });
    seed("Circle Collider 2D",
         []()
         {
             return std::make_shared<CCircleCollider2DComponent>();
         });
    seed("Tilemap",
         []()
         {
             return std::make_shared<CTilemapComponent>();
         });
    seed("Tilemap Collider 2D",
         []()
         {
             return std::make_shared<CTilemapCollider2DComponent>();
         });
    seed("Light 2D",
         []()
         {
             return std::make_shared<CLight2DComponent>();
         });
    seed("Shadow Caster 2D",
         []()
         {
             return std::make_shared<CShadowCaster2DComponent>();
         });
    seed("Animator",
         []()
         {
             return std::make_shared<CAnimatorComponent>();
         });
    seed("Aspect Ratio Fitter",
         []()
         {
             return std::make_shared<CAspectRatioFitterComponent>();
         });
    seed("Content Size Fitter",
         []()
         {
             return std::make_shared<CContentSizeFitterComponent>();
         });
    seed("Layout Element",
         []()
         {
             return std::make_shared<CLayoutElementComponent>();
         });
    seed("Outline",
         []()
         {
             return std::make_shared<COutlineComponent>();
         });
    seed("Shadow",
         []()
         {
             return std::make_shared<CShadowComponent>();
         });
    seed("Toggle Group",
         []()
         {
             return std::make_shared<CToggleGroupComponent>();
         });
    seed("Event Trigger",
         []()
         {
             return std::make_shared<CEventTriggerComponent>();
         });
    seed("Script",
         []()
         {
             return std::make_shared<CScriptComponent>();
         });
}

bool CComponentFactoryRegistry::Register(const std::string& typeName, FComponentFactory pfnCreate)
{
    if (typeName.empty() || !pfnCreate)
    {
        return false;
    }

    const auto existing = m_Factories.find(typeName);
    if (existing != m_Factories.end() && existing->second.m_BuiltIn)
    {
        return false;
    }

    m_Factories[typeName] = SEntry{ std::move(pfnCreate), false };
    return true;
}

void CComponentFactoryRegistry::Unregister(const std::string& typeName)
{
    const auto existing = m_Factories.find(typeName);
    if (existing != m_Factories.end() && !existing->second.m_BuiltIn)
    {
        m_Factories.erase(existing);
    }
}

std::shared_ptr<IComponent> CComponentFactoryRegistry::Create(const std::string& typeName) const
{
    const auto found = m_Factories.find(typeName);
    if (found == m_Factories.end() || !found->second.pfnCreate)
    {
        return nullptr;
    }
    return found->second.pfnCreate();
}

bool CComponentFactoryRegistry::IsBuiltIn(const std::string& typeName) const
{
    const auto found = m_Factories.find(typeName);
    return found != m_Factories.end() && found->second.m_BuiltIn;
}

std::vector<std::string> CComponentFactoryRegistry::TypeNames() const
{
    std::vector<std::string> vNames;
    vNames.reserve(m_Factories.size());
    for (const auto& [typeName, entry] : m_Factories)
    {
        vNames.push_back(typeName);
    }
    std::sort(vNames.begin(), vNames.end());
    return vNames;
}
