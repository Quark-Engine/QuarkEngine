#ifndef __COMPONENT_H__
#define __COMPONENT_H__

#include "QuarkCore/QuarkCore.hpp"
#include "lighting.h"
#include "nlohmann/json.hpp"
#include "editable_mesh.h"
#include "shared_model_cache.h"
#include "engine/animator.h"
#include "engine/animator_ik.h"
#include "engine/particle_settings.h"
#include "engine/post_process_settings.h"
#include "engine/root_motion.h"
#include "engine/sorting_layers.h"
#include "engine/tilemap_rules.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <map>
#include <string>
#include <vector>
#include <memory>
#include <functional>
#include <typeinfo>
#include <unordered_map>
#include <cstdlib>

class CEntity;
class CModelAsset;
class CScene;
class CComponentFactoryRegistry;
namespace quark
{
    class CParticleEmitter;
} // quark
namespace quark::script
{
    class CScriptComponent;
} // quark::script
using CScriptComponent = ::quark::script::CScriptComponent;

enum EObjectType
{
    OBJECT_CUBE = 0,
    OBJECT_SPHERE = 1,
    OBJECT_CONE = 2,
    OBJECT_CYLINDER = 3,
    OBJECT_HEMISPHERE = 4,
    OBJECT_TORUS = 5,
    OBJECT_CAPSULE = 6
};

enum ETextureSource
{
    TEXTURE_NONE,
    TEXTURE_EXTERNAL,
    TEXTURE_MODEL
};

enum EComponentType
{
    COMPONENT_TRANSFORM,
    COMPONENT_MESH,
    COMPONENT_MATERIAL,
    COMPONENT_LIGHT,
    COMPONENT_COLLISION,
    COMPONENT_RIGIDBODY,
    COMPONENT_CUSTOM,
    COMPONENT_CAMERA,
    COMPONENT_SCRIPT,
    COMPONENT_TEXT,
    COMPONENT_UI_RECT_TRANSFORM,
    COMPONENT_CANVAS,
    COMPONENT_IMAGE,
    COMPONENT_PANEL,
    COMPONENT_BUTTON,
    COMPONENT_SLIDER,
    COMPONENT_TOGGLE,
    COMPONENT_INPUT_FIELD,
    COMPONENT_DROPDOWN,
    COMPONENT_PROGRESS_BAR,
    COMPONENT_SCROLL_VIEW,
    COMPONENT_HORIZONTAL_LAYOUT,
    COMPONENT_VERTICAL_LAYOUT,
    COMPONENT_GRID_LAYOUT,
    COMPONENT_CANVAS_GROUP,
    COMPONENT_CANVAS_SCALER,
    COMPONENT_GRAPHIC_RAYCASTER,
    COMPONENT_MASK,
    COMPONENT_ASPECT_RATIO_FITTER,
    COMPONENT_CONTENT_SIZE_FITTER,
    COMPONENT_LAYOUT_ELEMENT,
    COMPONENT_OUTLINE,
    COMPONENT_SHADOW,
    COMPONENT_TOGGLE_GROUP,
    COMPONENT_EVENT_TRIGGER,
    COMPONENT_RECT_MASK_2D,
    COMPONENT_PIXEL_PERFECT_CAMERA,
    COMPONENT_AUDIO_SOURCE,
    COMPONENT_AUDIO_LISTENER,
    COMPONENT_PARTICLE_SYSTEM,
    COMPONENT_SPRITE_RENDERER,
    COMPONENT_RIGIDBODY_2D,
    COMPONENT_BOX_COLLIDER_2D,
    COMPONENT_CIRCLE_COLLIDER_2D,
    COMPONENT_TILEMAP,
    COMPONENT_TILEMAP_COLLIDER_2D,
    COMPONENT_ANIMATOR,
    COMPONENT_LIGHT_2D,
    COMPONENT_SHADOW_CASTER_2D,
    COMPONENT_COUNT
};

enum class ECanvasRenderMode
{
    SCREEN_SPACE_OVERLAY = 0,
    SCREEN_SPACE_CAMERA = 1,
    WORLD_SPACE = 2
};

enum class ECanvasScaleMode : int
{
    CONSTANT_PIXEL_SIZE = 0,
    SCALE_WITH_SCREEN_SIZE = 1,
    CONSTANT_PHYSICAL_SIZE = 2
};

enum class ECanvasScreenMatchMode : int
{
    MATCH_WIDTH_OR_HEIGHT = 0,
    EXPAND = 1,
    SHRINK = 2
};

enum class ECanvasPhysicalUnit : int
{
    CENTIMETERS = 0,
    MILLIMETERS = 1,
    INCHES = 2,
    POINTS = 3,
    PICAS = 4
};

enum class EUiBlockingObjects : int
{
    NONE = 0,
    TWO_D = 1,
    THREE_D = 2,
    ALL = 3
};

enum class EUiAspectMode : int
{
    NONE = 0,
    WIDTH_CONTROLS_HEIGHT = 1,
    HEIGHT_CONTROLS_WIDTH = 2,
    FIT_IN_PARENT = 3,
    ENVELOPE_PARENT = 4
};

enum class EUiFitMode : int
{
    UNCONSTRAINED = 0,
    MIN_SIZE = 1,
    PREFERRED_SIZE = 2
};

enum class EUiToggleTransition : int
{
    NONE = 0,
    FADE = 1
};

enum class EUiFillMethod : int
{
    HORIZONTAL = 0,
    VERTICAL = 1,
    RADIAL_90 = 2,
    RADIAL_180 = 3,
    RADIAL_360 = 4
};

enum class EUiSelectionState : int
{
    NORMAL = 0,
    HIGHLIGHTED = 1,
    PRESSED = 2,
    SELECTED = 3,
    DISABLED = 4
};

enum class EUiCanvasViewport
{
    EDITOR_SCENE = 0,
    EDITOR_GAME = 1,
    RUNTIME = 2
};

enum class EUiImageType
{
    SIMPLE = 0,
    SLICED = 1,
    TILED = 2,
    FILLED = 3
};

enum class EUiTransition
{
    NONE = 0,
    COLOR_TINT = 1,
    SPRITE_SWAP = 2,
    ANIMATION = 3
};

enum class EUiNavigation
{
    NONE = 0,
    HORIZONTAL = 1,
    VERTICAL = 2,
    AUTOMATIC = 3,
    EXPLICIT = 4
};

enum class EUiSliderDirection : int
{
    LEFT_TO_RIGHT = 0,
    RIGHT_TO_LEFT = 1,
    BOTTOM_TO_TOP = 2,
    TOP_TO_BOTTOM = 3
};

enum class EUiLayoutChildAlignment : int
{
    UPPER_LEFT = 0,
    UPPER_CENTER = 1,
    UPPER_RIGHT = 2,
    MIDDLE_LEFT = 3,
    MIDDLE_CENTER = 4,
    MIDDLE_RIGHT = 5,
    LOWER_LEFT = 6,
    LOWER_CENTER = 7,
    LOWER_RIGHT = 8
};

enum class EUiGridStartCorner : int
{
    UPPER_LEFT = 0,
    UPPER_RIGHT = 1,
    LOWER_LEFT = 2,
    LOWER_RIGHT = 3
};

enum class EUiGridStartAxis : int
{
    HORIZONTAL = 0,
    VERTICAL = 1
};

enum class EUiGridConstraint : int
{
    FLEXIBLE = 0,
    FIXED_COLUMN_COUNT = 1,
    FIXED_ROW_COUNT = 2
};

struct SUiLayoutPadding
{
    float m_Left = 0.0f;
    float m_Right = 0.0f;
    float m_Top = 0.0f;
    float m_Bottom = 0.0f;
};

enum class EUiEventType
{
    POINTER_ENTER = 0,
    POINTER_EXIT = 1,
    POINTER_DOWN = 2,
    POINTER_UP = 3,
    CLICK = 4,
    BEGIN_DRAG = 5,
    DRAG = 6,
    END_DRAG = 7,
    DROP = 8,
    SELECT = 9,
    DESELECT = 10,
    SUBMIT = 11,
    CANCEL = 12
};

struct SUiPersistentCall
{
    int m_TargetEntityId = -1;
    std::string m_Action;
};

struct SUiEventTriggerEntry
{
    EUiEventType m_Event = EUiEventType::POINTER_ENTER;
    std::vector<SUiPersistentCall> m_vCalls;
};

struct SUiColorBlock
{
    Color m_NormalColor = { 255, 255, 255, 255 };
    Color m_HighlightedColor = { 245, 245, 245, 255 };
    Color m_PressedColor = { 200, 200, 200, 255 };
    Color m_SelectedColor = { 245, 245, 245, 255 };
    Color m_DisabledColor = { 200, 200, 200, 128 };
    float m_ColorMultiplier = 1.0f;
    float m_FadeDuration = 0.1f;
};

struct SUiSpriteState
{
    std::string m_HighlightedSprite;
    std::string m_PressedSprite;
    std::string m_SelectedSprite;
    std::string m_DisabledSprite;
};

struct SUiAnimationTriggers
{
    std::string m_NormalTrigger = "Normal";
    std::string m_HighlightedTrigger = "Highlighted";
    std::string m_PressedTrigger = "Pressed";
    std::string m_SelectedTrigger = "Selected";
    std::string m_DisabledTrigger = "Disabled";
};

struct SUiNavigation
{
    EUiNavigation m_Mode = EUiNavigation::AUTOMATIC;
    bool m_WrapAround = false;
    std::array<int, 4> m_aSelectOnIds = { -1, -1, -1, -1 };
};

struct SUiColorTween
{
    Color m_From = { 255, 255, 255, 255 };
    Color m_To = { 255, 255, 255, 255 };
    double m_StartTime = 0.0;
    float m_Duration = 0.0f;

    Color Evaluate(double now) const;
    void Start(const Color& target, float duration, double now);
};

struct SUiGraphicRuntime
{
    SUiColorTween m_ColorTween;
    SUiColorTween m_AlphaTween;
    std::string m_OverrideSprite;

    Color RendererColor(double now) const;
};

struct SUiSelectable
{
    bool m_Interactable = true;
    EUiTransition m_Transition = EUiTransition::COLOR_TINT;
    int m_TargetGraphicId = -1;
    SUiColorBlock m_Colors;
    SUiSpriteState m_SpriteState;
    SUiAnimationTriggers m_AnimationTriggers;
    SUiNavigation m_Navigation;

    bool m_IsPointerInside = false;
    bool m_IsPointerDown = false;
    bool m_HasSelection = false;
    bool m_StateApplied = false;
    EUiSelectionState m_AppliedState = EUiSelectionState::NORMAL;

    void Serialize(nlohmann::json& json) const;
    void Deserialize(const nlohmann::json& json);
    void ForEachEntityReference(const std::function<void(int&)>& fnVisit);
};

enum EColliderType
{
    COLLIDER_BOX,
    COLLIDER_SPHERE,
    COLLIDER_CAPSULE,
    COLLIDER_MESH
};

enum class ECapsuleDirection : int
{
    X_AXIS = 0,
    Y_AXIS = 1,
    Z_AXIS = 2
};

enum class EPhysicMaterialPreset : int
{
    NONE = 0,
    DEFAULT = 1,
    BOUNCY = 2,
    ICE = 3,
    RUBBER = 4,
    METAL = 5
};

class IComponent
{
public:
    std::string m_Name;
    bool m_Enabled = true;
    EComponentType m_Type;

    IComponent() = default;
    IComponent(EComponentType typeVal, const std::string& nameVal) : m_Name(nameVal), m_Type(typeVal)
    {
    }

    virtual ~IComponent() = default;
    virtual void Serialize(nlohmann::json& json) const
    {
    }
    virtual void Deserialize(const nlohmann::json& json)
    {
    }
    virtual EComponentType GetType() const
    {
        return COMPONENT_CUSTOM;
    }
    virtual std::string GetTypeName() const
    {
        return "Custom";
    }
    virtual void OnEntityTransformChanged()
    {
    }
    virtual void ForEachEntityReference(const std::function<void(int&)>& fnVisit)
    {
    }
};

using FComponentFactory = std::function<std::shared_ptr<IComponent>()>;

class CTransformComponent : public IComponent
{
public:
    Vec3 m_Position = { 0, 0, 0 };
    Vec3 m_Rotation = { 0, 0, 0 };
    Vec3 m_Scale = { 1, 1, 1 };
    Mat4 m_LocalMatrixOverride = Mat4::identity();
    bool m_HasLocalMatrixOverride = false;

    CTransformComponent()
    {
        m_Name = "Transform";
        m_Type = COMPONENT_TRANSFORM;
    }

    EComponentType GetType() const override
    {
        return COMPONENT_TRANSFORM;
    }
    std::string GetTypeName() const override
    {
        return "Transform";
    }

    void SetLocalMatrixOverride(const Mat4& matrix)
    {
        m_LocalMatrixOverride = matrix;
        m_HasLocalMatrixOverride = true;
    }

    void ClearLocalMatrixOverride()
    {
        m_HasLocalMatrixOverride = false;
    }

    void Serialize(nlohmann::json& json) const override
    {
        json["position"] = { m_Position.x, m_Position.y, m_Position.z };
        json["rotation"] = { m_Rotation.x, m_Rotation.y, m_Rotation.z };
        json["scale"] = { m_Scale.x, m_Scale.y, m_Scale.z };
        if (m_HasLocalMatrixOverride)
        {
            json["local_matrix_override"] = m_LocalMatrixOverride.m;
        }
    }

    void Deserialize(const nlohmann::json& json) override
    {
        if (json.contains("position"))
        {
            auto& p = json["position"];
            m_Position = { p[0], p[1], p[2] };
        }
        if (json.contains("rotation"))
        {
            auto& r = json["rotation"];
            m_Rotation = { r[0], r[1], r[2] };
        }
        if (json.contains("scale"))
        {
            auto& s = json["scale"];
            m_Scale = { s[0], s[1], s[2] };
        }
        if (json.contains("local_matrix_override") && json["local_matrix_override"].is_array() &&
            json["local_matrix_override"].size() == 16)
        {
            for (size_t index = 0; index < 16; ++index)
            {
                m_LocalMatrixOverride.m[index] = json["local_matrix_override"][index].get<float>();
            }
            m_HasLocalMatrixOverride = true;
        }
        else
        {
            ClearLocalMatrixOverride();
        }
    }
};

class CMeshComponent : public IComponent
{
public:
    Model m_Model;
    bool m_OwnsModelInstance = false;
    CModelAsset* m_pAsset = nullptr;
    std::string m_AssetName;
    bool m_MeshTrianglesDetached = false;
    std::vector<std::vector<float>> m_vMeshVertexOverrides;

    int m_Segments = 16;
    EObjectType m_Type = OBJECT_CUBE;

    bool m_ShaderAssigned = false;
    bool m_OwnsMaterials = false;
    bool m_UvDirty = true;
    bool m_BoundsDirty = true;
    BoundingBox m_CachedLocalBounds = { { 0, 0, 0 }, { 0, 0, 0 } };
    std::vector<Transform> m_vSkeletonPose;
    bool m_SkeletonPosePending = false;

    CEditableMesh m_EditableMesh;
    bool m_IsEditableMesh = false;
    bool m_VertexGizmo = false;

    CMeshComponent()
    {
        m_Name = "Mesh";
    }

    CMeshComponent(const CMeshComponent& other)
        : IComponent(other), m_Model{}, m_OwnsModelInstance(false), m_pAsset(other.m_pAsset),
          m_AssetName(other.m_AssetName), m_MeshTrianglesDetached(false),
          m_vMeshVertexOverrides(other.m_vMeshVertexOverrides), m_Segments(other.m_Segments), m_Type(other.m_Type),
          m_ShaderAssigned(false), m_OwnsMaterials(false), m_UvDirty(other.m_UvDirty),
          m_BoundsDirty(other.m_BoundsDirty), m_CachedLocalBounds(other.m_CachedLocalBounds),
          m_EditableMesh(other.m_EditableMesh), m_IsEditableMesh(other.m_IsEditableMesh),
          m_VertexGizmo(other.m_VertexGizmo)
    {
    }

    CMeshComponent& operator=(const CMeshComponent& other)
    {
        if (this == &other)
        {
            return *this;
        }

        ReleaseOwnedResources();
        IComponent::operator=(other);
        m_Model = {};
        m_OwnsModelInstance = false;
        m_pAsset = other.m_pAsset;
        m_AssetName = other.m_AssetName;
        m_MeshTrianglesDetached = false;
        m_vMeshVertexOverrides = other.m_vMeshVertexOverrides;
        m_Segments = other.m_Segments;
        m_Type = other.m_Type;
        m_ShaderAssigned = false;
        m_OwnsMaterials = false;
        m_UvDirty = other.m_UvDirty;
        m_BoundsDirty = other.m_BoundsDirty;
        m_CachedLocalBounds = other.m_CachedLocalBounds;
        m_EditableMesh = other.m_EditableMesh;
        m_IsEditableMesh = other.m_IsEditableMesh;
        m_VertexGizmo = other.m_VertexGizmo;
        return *this;
    }

    EComponentType GetType() const override
    {
        return COMPONENT_MESH;
    }
    std::string GetTypeName() const override
    {
        return "Mesh";
    }

    void ReleaseOwnedResources()
    {
        ClearRuntimeShadowMapBindings();

        if (m_OwnsMaterials)
        {
            if (m_Model.materials)
            {
                free(m_Model.materials);
                m_Model.materials = nullptr;
            }

            if (m_Model.meshMaterial)
            {
                free(m_Model.meshMaterial);
                m_Model.meshMaterial = nullptr;
            }

            m_Model.materialCount = 0;
            m_OwnsMaterials = false;
        }

        if (m_OwnsModelInstance && m_Model.meshCount > 0 && m_Model.meshes)
        {
            CSharedModelCache::Release(m_Model);
        }

        m_vSkeletonPose.clear();
        m_SkeletonPosePending = false;
        m_Model = {};
        m_OwnsModelInstance = false;
    }

    void ClearRuntimeShadowMapBindings()
    {
        if (!m_Model.materials)
        {
            return;
        }

        for (int materialIndex = 0; materialIndex < m_Model.materialCount; ++materialIndex)
        {
            Material& material = m_Model.materials[materialIndex];
            if (!material.maps)
            {
                continue;
            }

            for (int shadowIndex = 0; shadowIndex < QC_MAX_LIGHTS; ++shadowIndex)
            {
                material.maps[MATERIAL_MAP_HEIGHT + shadowIndex].texture = {};
            }
        }
    }

    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;
};

class CMaterialComponent : public IComponent
{
public:
    Texture2D m_Texture = { 0 };
    ETextureSource m_TextureSource = TEXTURE_NONE;
    std::string m_AlbedoTextureName;
    std::string m_TextureName;
    std::string m_NormalTextureName;
    std::string m_RoughnessTextureName;
    std::string m_MetallicTextureName;
    std::vector<std::string> m_vMaterialSlotSources;

    Color m_Color = WHITE;
    Color m_OutlineColor = LIGHTGRAY;
    Color m_EmissionColor = { 0, 0, 0, 255 };
    float m_EmissionIntensity = 0.0f;
    float m_Metallic = 0.0f;
    float m_Roughness = 0.5f;

    bool m_AutoUv = false;
    bool m_TextureStretch = true;
    float m_TextureRepeatU = 1.0f;
    float m_TextureRepeatV = 1.0f;

    Vec2 m_UvScale = { 1, 1 };
    std::vector<std::vector<float>> m_vOriginalTexcoords;
    std::vector<Texture2D> m_vOriginalMaterialTextures;

    CMaterialComponent()
    {
        m_Name = "Material";
        m_Type = COMPONENT_MATERIAL;
    }

    EComponentType GetType() const override
    {
        return COMPONENT_MATERIAL;
    };
    std::string GetTypeName() const override
    {
        return "Material";
    };

    void Serialize(nlohmann::json& json) const override
    {
        json["color"] = { m_Color.r, m_Color.g, m_Color.b, m_Color.a };
        json["outline_color"] = { m_OutlineColor.r, m_OutlineColor.g, m_OutlineColor.b, m_OutlineColor.a };
        json["emission_color"] = { m_EmissionColor.r, m_EmissionColor.g, m_EmissionColor.b, m_EmissionColor.a };
        json["emission_intensity"] = m_EmissionIntensity;
        json["metallic"] = m_Metallic;
        json["roughness"] = m_Roughness;

        json["texture_source"] = static_cast<int>(m_TextureSource);
        json["albedo_texture_name"] = m_AlbedoTextureName;
        json["texture_name"] = m_TextureName;
        json["normal_texture_name"] = m_NormalTextureName;
        json["roughness_texture_name"] = m_RoughnessTextureName;
        json["metallic_texture_name"] = m_MetallicTextureName;
        json["material_slot_sources"] = m_vMaterialSlotSources;
        json["texture_stretch"] = m_TextureStretch;

        json["auto_uv"] = m_AutoUv;
        json["repeat_u"] = m_TextureRepeatU;
        json["repeat_v"] = m_TextureRepeatV;
        json["uv_scale"] = { m_UvScale.x, m_UvScale.y };
    }

    void Deserialize(const nlohmann::json& json) override
    {
        if (json.contains("color"))
        {
            auto& c = json["color"];
            m_Color = { c[0], c[1], c[2], c[3] };
        }

        if (json.contains("outline_color"))
        {
            auto& c = json["outline_color"];
            m_OutlineColor = { c[0], c[1], c[2], c[3] };
        }
        if (json.contains("emission_color") && json["emission_color"].is_array() && json["emission_color"].size() >= 3)
        {
            auto& c = json["emission_color"];
            m_EmissionColor = { static_cast<unsigned char>(c[0].get<int>()),
                                static_cast<unsigned char>(c[1].get<int>()),
                                static_cast<unsigned char>(c[2].get<int>()),
                                c.size() >= 4 ? static_cast<unsigned char>(c[3].get<int>())
                                              : static_cast<unsigned char>(255) };
        }
        if (json.contains("emission_intensity") && json["emission_intensity"].is_number())
        {
            m_EmissionIntensity = std::clamp(json["emission_intensity"].get<float>(), 0.0f, 20.0f);
        }
        if (json.contains("metallic") && json["metallic"].is_number())
        {
            m_Metallic = std::clamp(json["metallic"].get<float>(), 0.0f, 1.0f);
        }
        if (json.contains("roughness") && json["roughness"].is_number())
        {
            m_Roughness = std::clamp(json["roughness"].get<float>(), 0.04f, 1.0f);
        }

        if (json.contains("texture_source"))
        {
            m_TextureSource = static_cast<ETextureSource>(json["texture_source"].get<int>());
        }
        if (json.contains("albedo_texture_name"))
        {
            m_AlbedoTextureName = json["albedo_texture_name"];
        }
        if (json.contains("texture_name"))
        {
            m_TextureName = json["texture_name"];
        }
        if (json.contains("normal_texture_name"))
        {
            m_NormalTextureName = json["normal_texture_name"];
        }
        if (json.contains("roughness_texture_name"))
        {
            m_RoughnessTextureName = json["roughness_texture_name"];
        }
        if (json.contains("metallic_texture_name"))
        {
            m_MetallicTextureName = json["metallic_texture_name"];
        }
        if (json.contains("material_slot_sources"))
        {
            m_vMaterialSlotSources = json["material_slot_sources"].get<std::vector<std::string>>();
        }
        if (json.contains("texture_stretch"))
        {
            m_TextureStretch = json["texture_stretch"];
        }

        if (json.contains("auto_uv"))
        {
            m_AutoUv = json["auto_uv"];
        }
        if (json.contains("repeat_u"))
        {
            m_TextureRepeatU = json["repeat_u"];
        }
        if (json.contains("repeat_v"))
        {
            m_TextureRepeatV = json["repeat_v"];
        }
        if (json.contains("uv_scale"))
        {
            auto& scale = json["uv_scale"];
            m_UvScale = { scale[0], scale[1] };
        }
    }
};

class CLightComponent : public IComponent
{
public:
    bool m_Created = false;
    CLightState m_Light;
    CLightComponent();

    EComponentType GetType() const override
    {
        return COMPONENT_LIGHT;
    }
    std::string GetTypeName() const override
    {
        return "Light";
    }

    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;
    void OnEntityTransformChanged() override;
    void ResetRuntimeState();
};

class CCollisionComponent : public IComponent
{
public:
    EColliderType m_ColliderType = COLLIDER_BOX;

    bool m_IsTrigger = false;
    bool m_ProvidesContacts = true;
    bool m_Visualize = true;
    EPhysicMaterialPreset m_MaterialPreset = EPhysicMaterialPreset::NONE;

    Vec3 m_Size = { 1, 1, 1 };

    float m_Radius = 0.5f;
    float m_Height = 2.0f;
    ECapsuleDirection m_Direction = ECapsuleDirection::Y_AXIS;

    bool m_Convex = false;

    Vec3 m_Center = { 0, 0, 0 };

    BoundingBox m_WorldBounds = { { 0, 0, 0 }, { 0, 0, 0 } };
    bool m_Dirty = true;

    CCollisionComponent()
    {
        m_Name = "Collision";
        m_Type = COMPONENT_COLLISION;
    }

    EComponentType GetType() const override
    {
        return COMPONENT_COLLISION;
    }
    std::string GetTypeName() const override
    {
        return "Collision";
    }

    float GetEffectiveFriction(float fallback) const
    {
        switch (m_MaterialPreset)
        {
            case EPhysicMaterialPreset::DEFAULT:
                return 0.5f;
            case EPhysicMaterialPreset::BOUNCY:
                return 0.2f;
            case EPhysicMaterialPreset::ICE:
                return 0.04f;
            case EPhysicMaterialPreset::RUBBER:
                return 0.9f;
            case EPhysicMaterialPreset::METAL:
                return 0.35f;
            case EPhysicMaterialPreset::NONE:
            default:
                return fallback;
        }
    }

    float GetEffectiveRestitution(float fallback) const
    {
        switch (m_MaterialPreset)
        {
            case EPhysicMaterialPreset::DEFAULT:
                return 0.1f;
            case EPhysicMaterialPreset::BOUNCY:
                return 0.85f;
            case EPhysicMaterialPreset::ICE:
                return 0.05f;
            case EPhysicMaterialPreset::RUBBER:
                return 0.65f;
            case EPhysicMaterialPreset::METAL:
                return 0.25f;
            case EPhysicMaterialPreset::NONE:
            default:
                return fallback;
        }
    }

    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;
    void OnEntityTransformChanged() override;
};

enum class ERigidbodyInterpolate : int
{
    NONE = 0,
    INTERPOLATE = 1,
    EXTRAPOLATE = 2
};

enum class ECollisionDetectionMode : int
{
    DISCRETE = 0,
    CONTINUOUS = 1,
    CONTINUOUS_DYNAMIC = 2,
    CONTINUOUS_SPECULATIVE = 3
};

class CRigidbodyComponent : public IComponent
{
public:
    float m_Mass = 1.0f;
    float m_LinearDrag = 0.05f;
    float m_AngularDrag = 0.05f;
    float m_Friction = 0.5f;
    float m_Restitution = 0.2f;
    bool m_UseGravity = true;
    float m_GravityScale = 1.0f;
    bool m_IsKinematic = false;
    ERigidbodyInterpolate m_Interpolate = ERigidbodyInterpolate::NONE;
    ECollisionDetectionMode m_CollisionDetection = ECollisionDetectionMode::DISCRETE;
    bool m_FreezePositionX = false;
    bool m_FreezePositionY = false;
    bool m_FreezePositionZ = false;
    bool m_FreezeRotationX = false;
    bool m_FreezeRotationY = false;
    bool m_FreezeRotationZ = false;

    Vec3 m_Velocity = { 0.0f, 0.0f, 0.0f };
    Vec3 m_AngularVelocity = { 0.0f, 0.0f, 0.0f };
    Vec3 m_AccumulatedForce = { 0.0f, 0.0f, 0.0f };
    Vec3 m_AccumulatedTorque = { 0.0f, 0.0f, 0.0f };
    bool m_IsGrounded = false;
    bool m_IsSleeping = false;
    float m_SleepTimer = 0.0f;

    Vec3 m_PrevPosition = { 0.0f, 0.0f, 0.0f };
    Vec3 m_PrevRotation = { 0.0f, 0.0f, 0.0f };
    Vec3 m_PhysicsPosition = { 0.0f, 0.0f, 0.0f };
    Vec3 m_PhysicsRotation = { 0.0f, 0.0f, 0.0f };
    Vec3 m_LastRenderedPosition = { 0.0f, 0.0f, 0.0f };
    Vec3 m_LastRenderedRotation = { 0.0f, 0.0f, 0.0f };
    bool m_HasInterpolationState = false;

    CRigidbodyComponent()
    {
        m_Name = "Rigidbody";
        m_Type = COMPONENT_RIGIDBODY;
    }

    EComponentType GetType() const override
    {
        return COMPONENT_RIGIDBODY;
    }
    std::string GetTypeName() const override
    {
        return "Rigidbody";
    }

    float GetInverseMass() const
    {
        if (!m_Enabled || m_IsKinematic)
        {
            return 0.0f;
        }
        return 1.0f / (m_Mass > 0.001f ? m_Mass : 0.001f);
    }

    void WakeUp()
    {
        m_IsSleeping = false;
        m_SleepTimer = 0.0f;
    }

    void AddForce(const Vec3& force)
    {
        if (!m_Enabled || m_IsKinematic)
        {
            return;
        }
        WakeUp();
        m_AccumulatedForce = m_AccumulatedForce + force;
    }

    void AddImpulse(const Vec3& impulse)
    {
        if (!m_Enabled || m_IsKinematic)
        {
            return;
        }
        WakeUp();
        const float invMass = GetInverseMass();
        m_Velocity = m_Velocity + impulse * invMass;
    }

    void SetVelocity(const Vec3& velocity)
    {
        WakeUp();
        m_Velocity = velocity;
    }

    void AddTorque(const Vec3& torque)
    {
        if (!m_Enabled || m_IsKinematic)
        {
            return;
        }
        WakeUp();
        m_AccumulatedTorque = m_AccumulatedTorque + torque;
    }

    void SetAngularVelocity(const Vec3& angularVelocity)
    {
        WakeUp();
        m_AngularVelocity = angularVelocity;
    }

    void ResetRuntimeState()
    {
        m_Velocity = { 0.0f, 0.0f, 0.0f };
        m_AngularVelocity = { 0.0f, 0.0f, 0.0f };
        m_AccumulatedForce = { 0.0f, 0.0f, 0.0f };
        m_AccumulatedTorque = { 0.0f, 0.0f, 0.0f };
        m_IsGrounded = false;
        m_IsSleeping = false;
        m_SleepTimer = 0.0f;
        m_HasInterpolationState = false;
    }

    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;
};

enum class ECameraProjection : int
{
    PERSPECTIVE = 0,
    ORTHOGRAPHIC = 1
};

enum class ECameraClearFlags : int
{
    SKYBOX = 0,
    SOLID_COLOR = 1
};

struct SCameraBackground
{
    bool m_SolidColor = false;
    Color m_Color = { 49, 77, 121, 255 };
};

struct SCameraRenderState
{
    SCameraBackground m_Background;
    quark::SPostProcessSettings m_PostProcess;
};

class CCameraComponent : public IComponent
{
public:
    float m_FieldOfView = 60.0f;
    ECameraProjection m_Projection = ECameraProjection::PERSPECTIVE;
    float m_OrthographicSize = 5.0f;
    ECameraClearFlags m_ClearFlags = ECameraClearFlags::SKYBOX;
    int m_TargetDisplay = 0;
    Color m_BackgroundColor = { 49, 77, 121, 255 };
    quark::SPostProcessSettings m_PostProcess;

    CCameraComponent() : IComponent(COMPONENT_CAMERA, "Camera")
    {
    }

    EComponentType GetType() const override
    {
        return COMPONENT_CAMERA;
    }
    std::string GetTypeName() const override
    {
        return "Camera";
    }

    bool IsOrthographic() const
    {
        return m_Projection == ECameraProjection::ORTHOGRAPHIC;
    }

    void ApplyProjection(Camera3D& camera) const
    {
        camera.projection = IsOrthographic() ? CAMERA_ORTHOGRAPHIC : CAMERA_PERSPECTIVE;
        camera.fovy = IsOrthographic() ? std::max(m_OrthographicSize, 0.01f) * 2.0f : m_FieldOfView;
    }

    SCameraBackground GetBackground() const
    {
        return SCameraBackground{ m_ClearFlags == ECameraClearFlags::SOLID_COLOR, m_BackgroundColor };
    }

    SCameraRenderState GetRenderState() const
    {
        return SCameraRenderState{ GetBackground(), m_PostProcess };
    }

    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;
};

enum class EPixelPerfectCropFrame : int
{
    NONE = 0,
    PILLARBOX = 1,
    LETTERBOX = 2,
    WINDOWBOX = 3,
    STRETCH_FILL = 4
};

struct SPixelPerfectFrame
{
    int m_TargetWidth = 0;
    int m_TargetHeight = 0;
    float m_Zoom = 1.0f;
    Rectangle m_Destination = { 0.0f, 0.0f, 0.0f, 0.0f };
};

class CPixelPerfectCameraComponent : public IComponent
{
public:
    int m_ReferenceResolutionX = 320;
    int m_ReferenceResolutionY = 180;
    EPixelPerfectCropFrame m_CropFrame = EPixelPerfectCropFrame::NONE;

    CPixelPerfectCameraComponent() : IComponent(COMPONENT_PIXEL_PERFECT_CAMERA, "Pixel Perfect Camera")
    {
    }

    EComponentType GetType() const override
    {
        return COMPONENT_PIXEL_PERFECT_CAMERA;
    }

    std::string GetTypeName() const override
    {
        return "Pixel Perfect Camera";
    }

    SPixelPerfectFrame ComputeFrame(int screenWidth, int screenHeight) const;
    float GetSizeScale(const SPixelPerfectFrame& frame) const;
    Camera3D FitCamera(const Camera3D& camera, const SPixelPerfectFrame& frame) const;
    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;
};

enum class EAudioRolloffMode : int
{
    LOGARITHMIC = 0,
    LINEAR = 1
};

class CAudioSourceComponent : public IComponent
{
public:
    static constexpr float MIN_PITCH = 0.01f;
    static constexpr float MAX_PITCH = 3.0f;

    std::string m_Clip;
    float m_Volume = 1.0f;
    float m_Pitch = 1.0f;
    float m_StereoPan = 0.0f;
    float m_SpatialBlend = 0.0f;
    float m_MinDistance = 1.0f;
    float m_MaxDistance = 500.0f;
    EAudioRolloffMode m_RolloffMode = EAudioRolloffMode::LOGARITHMIC;
    bool m_Mute = false;
    bool m_Loop = false;
    bool m_PlayOnAwake = true;

    std::uint64_t m_VoiceId = 0;

    CAudioSourceComponent() : IComponent(COMPONENT_AUDIO_SOURCE, "Audio Source")
    {
    }

    CAudioSourceComponent(const CAudioSourceComponent& other);
    CAudioSourceComponent& operator=(const CAudioSourceComponent& other);
    ~CAudioSourceComponent() override;

    EComponentType GetType() const override
    {
        return COMPONENT_AUDIO_SOURCE;
    }

    std::string GetTypeName() const override
    {
        return "Audio Source";
    }

    void ReleaseVoice();
    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;
};

class CAudioListenerComponent : public IComponent
{
public:
    CAudioListenerComponent() : IComponent(COMPONENT_AUDIO_LISTENER, "Audio Listener")
    {
    }

    EComponentType GetType() const override
    {
        return COMPONENT_AUDIO_LISTENER;
    }

    std::string GetTypeName() const override
    {
        return "Audio Listener";
    }

    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;
};

class CParticleSystemComponent : public IComponent
{
public:
    quark::SParticleSettings m_Settings;

    CParticleSystemComponent();
    CParticleSystemComponent(const CParticleSystemComponent& other);
    CParticleSystemComponent& operator=(const CParticleSystemComponent& other);
    ~CParticleSystemComponent() override;

    EComponentType GetType() const override
    {
        return COMPONENT_PARTICLE_SYSTEM;
    }

    std::string GetTypeName() const override
    {
        return "Particle System";
    }

    quark::CParticleEmitter* GetEmitter()
    {
        return m_pEmitter.get();
    }
    const quark::CParticleEmitter* GetEmitter() const
    {
        return m_pEmitter.get();
    }
    quark::CParticleEmitter& EnsureEmitter();
    void ResetEmitter();
    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;

private:
    std::unique_ptr<quark::CParticleEmitter> m_pEmitter;
};

class CSpriteRendererComponent : public IComponent
{
public:
    std::string m_Sprite;
    int m_SpriteIndex = 0;
    Color m_Color = { 255, 255, 255, 255 };
    bool m_FlipX = false;
    bool m_FlipY = false;
    bool m_IsLit = true;
    int m_SortingLayerId = quark::DEFAULT_SORTING_LAYER_ID;
    int m_OrderInLayer = 0;

    CSpriteRendererComponent() : IComponent(COMPONENT_SPRITE_RENDERER, "Sprite Renderer")
    {
    }

    EComponentType GetType() const override
    {
        return COMPONENT_SPRITE_RENDERER;
    }

    std::string GetTypeName() const override
    {
        return "Sprite Renderer";
    }

    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;
};

enum class ERigidbody2DType : int
{
    DYNAMIC = 0,
    KINEMATIC = 1,
    STATIC = 2
};

enum class ECollisionDetectionMode2D : int
{
    DISCRETE = 0,
    CONTINUOUS = 1
};

class CRigidbody2DComponent : public IComponent
{
public:
    ERigidbody2DType m_BodyType = ERigidbody2DType::DYNAMIC;
    float m_Mass = 1.0f;
    float m_LinearDrag = 0.0f;
    float m_AngularDrag = 0.05f;
    float m_GravityScale = 1.0f;
    ECollisionDetectionMode2D m_CollisionDetection = ECollisionDetectionMode2D::DISCRETE;
    ERigidbodyInterpolate m_Interpolate = ERigidbodyInterpolate::NONE;
    bool m_FreezePositionX = false;
    bool m_FreezePositionY = false;
    bool m_FreezeRotation = false;

    Vec2 m_Velocity = { 0.0f, 0.0f };
    float m_AngularVelocity = 0.0f;
    Vec2 m_AccumulatedForce = { 0.0f, 0.0f };
    float m_AccumulatedTorque = 0.0f;
    float m_AngularImpulse = 0.0f;
    Vec2 m_MoveTarget = { 0.0f, 0.0f };
    float m_RotationTarget = 0.0f;
    bool m_HasMoveTarget = false;
    bool m_HasRotationTarget = false;
    bool m_IsGrounded = false;
    bool m_IsSleeping = false;
    float m_SleepTimer = 0.0f;

    Vec3 m_PrevPosition = { 0.0f, 0.0f, 0.0f };
    Vec3 m_PrevRotation = { 0.0f, 0.0f, 0.0f };
    Vec3 m_PhysicsPosition = { 0.0f, 0.0f, 0.0f };
    Vec3 m_PhysicsRotation = { 0.0f, 0.0f, 0.0f };
    Vec3 m_LastRenderedPosition = { 0.0f, 0.0f, 0.0f };
    Vec3 m_LastRenderedRotation = { 0.0f, 0.0f, 0.0f };
    bool m_HasInterpolationState = false;

    CRigidbody2DComponent() : IComponent(COMPONENT_RIGIDBODY_2D, "Rigidbody 2D")
    {
    }

    bool IsDynamic() const
    {
        return m_Enabled && m_BodyType == ERigidbody2DType::DYNAMIC;
    }

    float GetInverseMass() const
    {
        return IsDynamic() ? 1.0f / std::max(m_Mass, 0.0001f) : 0.0f;
    }

    void WakeUp();
    void AddForce(const Vec2& force);
    void AddImpulse(const Vec2& impulse);
    void AddTorque(float torque);
    void AddAngularImpulse(float impulse);
    void SetVelocity(const Vec2& velocity);
    void SetAngularVelocity(float angularVelocity);
    void MovePosition(const Vec2& position);
    void MoveRotation(float angle);
    void ResetRuntimeState();

    EComponentType GetType() const override
    {
        return COMPONENT_RIGIDBODY_2D;
    }

    std::string GetTypeName() const override
    {
        return "Rigidbody 2D";
    }

    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;
};

class CCollider2DComponent : public IComponent
{
public:
    bool m_IsTrigger = false;
    Vec2 m_Offset = { 0.0f, 0.0f };
    float m_Friction = 0.4f;
    float m_Bounciness = 0.0f;

    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;

protected:
    CCollider2DComponent(EComponentType type, const std::string& name) : IComponent(type, name)
    {
    }
};

class CBoxCollider2DComponent : public CCollider2DComponent
{
public:
    Vec2 m_Size = { 1.0f, 1.0f };

    CBoxCollider2DComponent() : CCollider2DComponent(COMPONENT_BOX_COLLIDER_2D, "Box Collider 2D")
    {
    }

    EComponentType GetType() const override
    {
        return COMPONENT_BOX_COLLIDER_2D;
    }

    std::string GetTypeName() const override
    {
        return "Box Collider 2D";
    }

    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;
};

class CCircleCollider2DComponent : public CCollider2DComponent
{
public:
    float m_Radius = 0.5f;

    CCircleCollider2DComponent() : CCollider2DComponent(COMPONENT_CIRCLE_COLLIDER_2D, "Circle Collider 2D")
    {
    }

    EComponentType GetType() const override
    {
        return COMPONENT_CIRCLE_COLLIDER_2D;
    }

    std::string GetTypeName() const override
    {
        return "Circle Collider 2D";
    }

    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;
};

class CTilemapCollider2DComponent : public CCollider2DComponent
{
public:
    CTilemapCollider2DComponent() : CCollider2DComponent(COMPONENT_TILEMAP_COLLIDER_2D, "Tilemap Collider 2D")
    {
    }

    EComponentType GetType() const override
    {
        return COMPONENT_TILEMAP_COLLIDER_2D;
    }

    std::string GetTypeName() const override
    {
        return "Tilemap Collider 2D";
    }
};

enum class ELight2DType : int
{
    GLOBAL = 0,
    POINT = 1,
    SPOT = 2,
    DIRECTIONAL = 3
};

class CLight2DComponent : public IComponent
{
public:
    ELight2DType m_Type = ELight2DType::POINT;
    Color m_Color = { 255, 255, 255, 255 };
    float m_Intensity = 1.0f;
    float m_InnerRadius = 0.0f;
    float m_OuterRadius = 3.0f;
    float m_InnerAngle = 30.0f;
    float m_OuterAngle = 60.0f;
    float m_Falloff = 0.5f;
    bool m_AffectsAllLayers = true;
    std::vector<int> m_vLayerIds;
    bool m_CastsShadows = true;
    float m_ShadowStrength = 0.75f;
    float m_ShadowSoftness = 0.3f;
    float m_ShadowLength = 5.0f;

    CLight2DComponent() : IComponent(COMPONENT_LIGHT_2D, "Light 2D")
    {
    }

    EComponentType GetType() const override
    {
        return COMPONENT_LIGHT_2D;
    }

    std::string GetTypeName() const override
    {
        return "Light 2D";
    }

    bool AffectsLayer(int layerId) const;
    void SetLayerAffected(int layerId, bool affected);
    void ClampSettings();
    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;
};

enum class EShadowCaster2DSource : int
{
    RENDERER = 0,
    COLLIDER = 1
};

class CShadowCaster2DComponent : public IComponent
{
public:
    EShadowCaster2DSource m_Source = EShadowCaster2DSource::RENDERER;
    bool m_SelfShadows = false;

    CShadowCaster2DComponent() : IComponent(COMPONENT_SHADOW_CASTER_2D, "Shadow Caster 2D")
    {
    }

    EComponentType GetType() const override
    {
        return COMPONENT_SHADOW_CASTER_2D;
    }

    std::string GetTypeName() const override
    {
        return "Shadow Caster 2D";
    }

    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;
};

class CTilemapComponent : public IComponent
{
public:
    std::vector<std::string> m_vTilesets;
    std::vector<quark::SRuleTile> m_vRuleTiles;
    std::vector<quark::STileAnimation> m_vAnimations;
    Vec2 m_CellSize = { 1.0f, 1.0f };
    Color m_Color = { 255, 255, 255, 255 };
    bool m_IsLit = true;
    int m_SortingLayerId = quark::DEFAULT_SORTING_LAYER_ID;
    int m_OrderInLayer = 0;
    quark::TTileCells m_Tiles;

    CTilemapComponent() : IComponent(COMPONENT_TILEMAP, "Tilemap")
    {
    }

    EComponentType GetType() const override
    {
        return COMPONENT_TILEMAP;
    }

    std::string GetTypeName() const override
    {
        return "Tilemap";
    }

    const quark::STile* FindTile(const quark::STileCoord& cell) const;
    bool IsValidTile(const quark::STile& tile) const;
    bool SetTile(const quark::STileCoord& cell, const quark::STile& tile);
    bool EraseTile(const quark::STileCoord& cell);
    void ClearTiles();
    void RefreshRuleTiles();
    void RemoveTileset(int tileset);
    void RemoveRuleTile(int ruleTile);
    void MarkChanged();
    std::uint64_t GetRevision() const
    {
        return m_Revision;
    }
    std::uint64_t GetLayoutRevision() const
    {
        return m_LayoutRevision;
    }
    const std::map<quark::STileCoord, std::uint64_t>& GetChunkRevisions() const
    {
        return m_ChunkRevisions;
    }
    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;

private:
    static std::uint64_t NextRevision();
    void RefreshAround(const quark::STileCoord& cell);
    void MarkAreaChanged(const quark::STileCoord& cell);

    static std::atomic<std::uint64_t> s_RevisionCounter;
    std::uint64_t m_Revision = NextRevision();
    std::uint64_t m_LayoutRevision = m_Revision;
    std::map<quark::STileCoord, std::uint64_t> m_ChunkRevisions;
};

enum class EAnimatorUpdateMode : int
{
    NORMAL = 0,
    ANIMATE_PHYSICS = 1,
    UNSCALED_TIME = 2
};

enum class EAnimatorCullingMode : int
{
    ALWAYS_ANIMATE = 0,
    CULL_COMPLETELY = 1
};

class CAnimatorComponent : public IComponent
{
public:
    std::string m_ControllerPath;
    quark::SAnimatorController m_EmbeddedController;
    bool m_HasEmbeddedController = false;
    EAnimatorUpdateMode m_UpdateMode = EAnimatorUpdateMode::NORMAL;
    EAnimatorCullingMode m_CullingMode = EAnimatorCullingMode::ALWAYS_ANIMATE;
    float m_Speed = 1.0f;
    bool m_ApplyRootMotion = false;
    quark::SAnimatorRuntime m_Runtime;
    bool m_Previewing = false;
    quark::SRootMotion m_WorldRootMotion;
    quark::SAnimatorIk m_Ik;
    bool m_IsIkPass = false;
    Vec3 m_AnimatedBodyPosition = { 0.0f, 0.0f, 0.0f };
    std::array<float, 2> m_aFootOffsets = {};
    float m_BodyDrop = 0.0f;
    float m_LastDeltaTime = 0.0f;

    CAnimatorComponent() : IComponent(COMPONENT_ANIMATOR, "Animator")
    {
    }

    EComponentType GetType() const override
    {
        return COMPONENT_ANIMATOR;
    }

    std::string GetTypeName() const override
    {
        return "Animator";
    }

    const quark::SAnimatorController* GetController() const;
    static const quark::FAnimationClipResolver& GetResolver();
    void Update(float deltaTime, std::vector<quark::SAnimatorFiredEvent>* pvEvents);
    void Apply(CScene& scene, int entityIndex);
    void Evaluate(CScene& scene, int entityIndex);
    void UploadPose(CScene& scene, int entityIndex);
    void ApplyRootMotion(CScene& scene, int entityIndex) const;
    bool BeginIk(CScene& scene, int entityIndex);
    void FinishIk(CScene& scene, int entityIndex);
    const quark::SAvatar* FindAvatar(CScene& scene, int entityIndex) const;
    void RestoreDefaults(CScene& scene, int entityIndex);
    void ResetRuntime();
    void SaveState(nlohmann::json& outState) const;
    void LoadState(const nlohmann::json& state);
    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;

private:
    void Bind(const CScene& scene, int entityIndex);
    void EvaluateSkeleton(CScene& scene, int entityIndex, const std::vector<quark::SAnimatorSkeletonLayer>& vLayers);

    const quark::SAnimatorController* m_pBoundController = nullptr;
    std::uint64_t m_BoundGeneration = 0;
    std::vector<quark::SAnimatorBinding> m_vBindings;
    std::vector<float> m_vDefaults;
    std::vector<bool> m_vHasDefaults;
    bool m_AnimatesSprite = false;
    bool m_AnimatesSkeleton = false;
    bool m_HasDefaultSprite = false;
    std::string m_DefaultSprite;
    int m_DefaultSpriteIndex = 0;
};

enum class EUiTextFontStyle : int
{
    NORMAL = 0,
    BOLD = 1,
    ITALIC = 2,
    BOLD_ITALIC = 3
};

enum class EUiTextAlignment : int
{
    LEFT = 0,
    CENTER = 1,
    RIGHT = 2
};

enum class EUiTextVerticalAlignment : int
{
    TOP = 0,
    MIDDLE = 1,
    BOTTOM = 2
};

enum class EUiTextOverflow : int
{
    WRAP = 0,
    TRUNCATE = 1
};

class CCanvasComponent : public IComponent
{
public:
    ECanvasRenderMode m_RenderMode = ECanvasRenderMode::SCREEN_SPACE_OVERLAY;
    int m_RenderCameraEntityId = -1;
    bool m_PixelPerfect = false;
    std::string m_SortingLayer = "Default";
    int m_SortingOrder = 0;
    int m_TargetDisplay = 0;
    int m_AdditionalShaderChannels = 0;
    float m_Width = 800.0f;
    float m_Height = 600.0f;
    float m_PlaneDistance = 100.0f;
    int m_EventCameraEntityId = -1;
    bool m_OverrideSorting = false;
    int m_FirstSelectedId = -1;

    float m_LayoutScale = 1.0f;
    bool m_FirstSelectionApplied = false;
    RenderTexture2D m_RuntimeTexture = {};
    std::array<RenderTexture2D, 3> m_aScreenSpaceTextures = {};
    Model m_RuntimeQuadModel = {};
    bool m_QuadModelInitialized = false;
    bool m_CanvasDirty = true;
    RendererType m_QuadBackend = RendererType::Auto;

    CCanvasComponent() : IComponent(COMPONENT_CANVAS, "Canvas")
    {
    }

    CCanvasComponent(const CCanvasComponent& other);
    CCanvasComponent& operator=(const CCanvasComponent& other);
    ~CCanvasComponent() override;

    EComponentType GetType() const override
    {
        return COMPONENT_CANVAS;
    }

    std::string GetTypeName() const override
    {
        return "Canvas";
    }

    void ReleaseOwnedResources();
    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;
    void ForEachEntityReference(const std::function<void(int&)>& fnVisit) override;
};

class CUiRectTransformComponent : public IComponent
{
public:
    Vec2 m_AnchoredPosition = { 0.0f, 0.0f };
    Vec2 m_Size = { 100.0f, 100.0f };
    Vec2 m_AnchorMin = { 0.5f, 0.5f };
    Vec2 m_AnchorMax = { 0.5f, 0.5f };
    Vec2 m_Pivot = { 0.5f, 0.5f };
    float m_PositionZ = 0.0f;
    float m_RotationX = 0.0f;
    float m_RotationY = 0.0f;
    float m_Rotation2D = 0.0f;
    Vec2 m_Scale2D = { 1.0f, 1.0f };
    float m_ScaleZ = 1.0f;

    CUiRectTransformComponent() : IComponent(COMPONENT_UI_RECT_TRANSFORM, "Rect Transform")
    {
    }

    EComponentType GetType() const override
    {
        return COMPONENT_UI_RECT_TRANSFORM;
    }

    std::string GetTypeName() const override
    {
        return "Rect Transform";
    }

    Rectangle CalculateLocalRect(const Vec2& parentSize) const;
    void SetAnchoredPosition(const Vec2& anchoredPosition);
    Vec2 GetOffsetMin() const;
    Vec2 GetOffsetMax() const;
    void SetOffsetMin(const Vec2& offsetMin);
    void SetOffsetMax(const Vec2& offsetMax);
    void SetSizeWithCurrentAnchors(int axis, float size, const Vec2& parentSize);
    void SetChildAlongAxis(int axis, float position, float size, float scaleFactor);
    void SetChildPositionAlongAxis(int axis, float position, float scaleFactor);

    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;
};

class CImageComponent : public IComponent
{
public:
    std::string m_SourceTexture;
    Color m_Color = { 255, 255, 255, 255 };
    std::string m_Material;
    bool m_RaycastTarget = true;
    std::array<float, 4> m_aRaycastPadding = {};
    bool m_Maskable = true;
    EUiImageType m_ImageType = EUiImageType::SIMPLE;
    bool m_UseSpriteMesh = false;
    bool m_PreserveAspect = false;
    bool m_FillCenter = true;
    float m_PixelsPerUnitMultiplier = 1.0f;
    EUiFillMethod m_FillMethod = EUiFillMethod::RADIAL_360;
    int m_FillOrigin = 0;
    bool m_FillClockwise = true;
    float m_FillAmount = 1.0f;
    std::array<float, 4> m_aBorder = {};
    SUiGraphicRuntime m_Runtime;

    Texture2D m_RuntimeTexture = {};
    bool m_TextureLoaded = false;
    std::string m_LoadedTexturePath;

    CImageComponent() : IComponent(COMPONENT_IMAGE, "Image")
    {
    }

    CImageComponent(const CImageComponent& other);
    CImageComponent& operator=(const CImageComponent& other);
    ~CImageComponent() override;

    EComponentType GetType() const override
    {
        return COMPONENT_IMAGE;
    }

    std::string GetTypeName() const override
    {
        return "Image";
    }

    void ReleaseOwnedResources();
    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;
};

class CPanelComponent : public IComponent
{
public:
    std::string m_BackgroundImage;
    Color m_BackgroundColor = { 255, 255, 255, 100 };
    bool m_RaycastTarget = true;
    SUiGraphicRuntime m_Runtime;

    Texture2D m_RuntimeTexture = {};
    bool m_TextureLoaded = false;
    std::string m_LoadedTexturePath;

    CPanelComponent() : IComponent(COMPONENT_PANEL, "Panel")
    {
    }

    CPanelComponent(const CPanelComponent& other);
    CPanelComponent& operator=(const CPanelComponent& other);
    ~CPanelComponent() override;

    EComponentType GetType() const override
    {
        return COMPONENT_PANEL;
    }

    std::string GetTypeName() const override
    {
        return "Panel";
    }

    void ReleaseOwnedResources();
    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;
};

class CButtonComponent : public IComponent
{
public:
    SUiSelectable m_Selectable;
    std::vector<SUiPersistentCall> m_vOnClick;
    std::function<void()> m_fnOnClick;

    CButtonComponent() : IComponent(COMPONENT_BUTTON, "Button")
    {
    }

    EComponentType GetType() const override
    {
        return COMPONENT_BUTTON;
    }

    std::string GetTypeName() const override
    {
        return "Button";
    }

    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;
    void ForEachEntityReference(const std::function<void(int&)>& fnVisit) override;
};

class CTextComponent : public IComponent
{
public:
    std::string m_Text = "New Text";
    std::string m_LocalizationKey;
    std::vector<std::string> m_vLocalizationArguments;
    std::string m_Font = "Arial";
    EUiTextFontStyle m_FontStyle = EUiTextFontStyle::NORMAL;
    float m_FontSize = 16.0f;
    float m_LineSpacing = 1.0f;
    float m_CharacterSpacing = 0.0f;
    bool m_RichText = false;
    EUiTextAlignment m_HorizontalAlignment = EUiTextAlignment::CENTER;
    EUiTextVerticalAlignment m_VerticalAlignment = EUiTextVerticalAlignment::MIDDLE;
    EUiTextOverflow m_HorizontalOverflow = EUiTextOverflow::WRAP;
    EUiTextOverflow m_VerticalOverflow = EUiTextOverflow::TRUNCATE;
    bool m_BestFit = false;
    int m_BestFitMinSize = 10;
    int m_BestFitMaxSize = 40;
    bool m_AlignByGeometry = false;
    Color m_Color = { 235, 235, 235, 255 };
    std::string m_Material = "None (Material)";
    bool m_RaycastTarget = true;
    bool m_Maskable = true;
    SUiGraphicRuntime m_Runtime;

    CTextComponent() : IComponent(COMPONENT_TEXT, "Text")
    {
    }

    EComponentType GetType() const override
    {
        return COMPONENT_TEXT;
    }

    std::string GetTypeName() const override
    {
        return "Text";
    }

    std::string GetDisplayText() const;
    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;
};

class CSliderComponent : public IComponent
{
public:
    SUiSelectable m_Selectable;
    int m_FillRectId = -1;
    int m_HandleRectId = -1;
    EUiSliderDirection m_Direction = EUiSliderDirection::LEFT_TO_RIGHT;
    float m_MinValue = 0.0f;
    float m_MaxValue = 1.0f;
    bool m_WholeNumbers = false;
    float m_Value = 0.0f;
    std::vector<SUiPersistentCall> m_vOnValueChanged;

    Vec2 m_DragOffset = { 0.0f, 0.0f };

    CSliderComponent() : IComponent(COMPONENT_SLIDER, "Slider")
    {
    }

    EComponentType GetType() const override
    {
        return COMPONENT_SLIDER;
    }

    std::string GetTypeName() const override
    {
        return "Slider";
    }

    float GetNormalizedValue() const;
    void SetNormalizedValue(float normalized);
    float ClampValue(float value) const;
    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;
    void ForEachEntityReference(const std::function<void(int&)>& fnVisit) override;
};

class CToggleComponent : public IComponent
{
public:
    SUiSelectable m_Selectable;
    bool m_IsOn = true;
    EUiToggleTransition m_ToggleTransition = EUiToggleTransition::FADE;
    int m_GraphicId = -1;
    int m_GroupId = -1;
    std::vector<SUiPersistentCall> m_vOnValueChanged;

    bool m_GraphicStateApplied = false;

    CToggleComponent() : IComponent(COMPONENT_TOGGLE, "Toggle")
    {
    }

    EComponentType GetType() const override
    {
        return COMPONENT_TOGGLE;
    }

    std::string GetTypeName() const override
    {
        return "Toggle";
    }

    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;
    void ForEachEntityReference(const std::function<void(int&)>& fnVisit) override;
};

enum class EUiInputContentType : int
{
    STANDARD = 0,
    INTEGER_NUMBER = 1,
    DECIMAL_NUMBER = 2,
    ALPHANUMERIC = 3,
    NAME = 4,
    EMAIL_ADDRESS = 5,
    PASSWORD = 6,
    PIN = 7
};

enum class EUiInputLineType : int
{
    SINGLE_LINE = 0,
    MULTI_LINE_SUBMIT = 1,
    MULTI_LINE_NEWLINE = 2
};

class CInputFieldComponent : public IComponent
{
public:
    SUiSelectable m_Selectable;
    int m_TextId = -1;
    int m_PlaceholderId = -1;
    std::string m_Text;
    int m_CharacterLimit = 0;
    EUiInputContentType m_ContentType = EUiInputContentType::STANDARD;
    EUiInputLineType m_LineType = EUiInputLineType::SINGLE_LINE;
    float m_CaretBlinkRate = 0.85f;
    int m_CaretWidth = 1;
    bool m_CustomCaretColor = false;
    Color m_CaretColor = { 235, 235, 235, 255 };
    Color m_SelectionColor = { 91, 137, 176, 160 };
    bool m_ReadOnly = false;
    std::vector<SUiPersistentCall> m_vOnValueChanged;
    std::vector<SUiPersistentCall> m_vOnSubmit;
    std::vector<SUiPersistentCall> m_vOnEndEdit;

    bool m_IsFocused = false;
    int m_CaretPosition = 0;
    int m_SelectionAnchor = 0;
    Vec2 m_Scroll = { 0.0f, 0.0f };
    double m_CaretChangeTime = 0.0;
    std::string m_OriginalText;

    CInputFieldComponent() : IComponent(COMPONENT_INPUT_FIELD, "Input Field")
    {
    }

    EComponentType GetType() const override
    {
        return COMPONENT_INPUT_FIELD;
    }

    std::string GetTypeName() const override
    {
        return "Input Field";
    }

    bool IsMultiLine() const
    {
        return m_LineType != EUiInputLineType::SINGLE_LINE;
    }
    bool IsMasked() const
    {
        return m_ContentType == EUiInputContentType::PASSWORD || m_ContentType == EUiInputContentType::PIN;
    }

    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;
    void ForEachEntityReference(const std::function<void(int&)>& fnVisit) override;
};

struct SUiDropdownOption
{
    std::string m_Text;
    std::string m_Sprite;
};

class CDropdownComponent : public IComponent
{
public:
    SUiSelectable m_Selectable;
    int m_TemplateId = -1;
    int m_CaptionTextId = -1;
    int m_CaptionImageId = -1;
    int m_ItemTextId = -1;
    int m_ItemImageId = -1;
    int m_Value = 0;
    std::vector<SUiDropdownOption> m_vOptions;
    std::vector<SUiPersistentCall> m_vOnValueChanged;

    bool m_IsOpen = false;

    CDropdownComponent() : IComponent(COMPONENT_DROPDOWN, "Dropdown")
    {
    }

    EComponentType GetType() const override
    {
        return COMPONENT_DROPDOWN;
    }

    std::string GetTypeName() const override
    {
        return "Dropdown";
    }

    int ClampValue(int value) const;
    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;
    void ForEachEntityReference(const std::function<void(int&)>& fnVisit) override;
};

class CProgressBarComponent : public IComponent
{
public:
    float m_MinValue = 0.0f;
    float m_MaxValue = 1.0f;
    float m_Value = 0.65f;
    EUiSliderDirection m_Direction = EUiSliderDirection::LEFT_TO_RIGHT;
    Color m_BackgroundColor = { 39, 42, 46, 255 };
    Color m_FillColor = { 91, 137, 176, 255 };
    Color m_BorderColor = { 76, 82, 88, 255 };
    Color m_TextColor = { 240, 242, 248, 255 };
    bool m_ShowPercentageText = true;
    bool m_RaycastTarget = false;

    CProgressBarComponent() : IComponent(COMPONENT_PROGRESS_BAR, "Progress Bar")
    {
    }

    EComponentType GetType() const override
    {
        return COMPONENT_PROGRESS_BAR;
    }

    std::string GetTypeName() const override
    {
        return "Progress Bar";
    }

    float GetNormalizedValue() const;
    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;
};

class CScrollViewComponent : public IComponent
{
public:
    int m_ContentEntityId = -1;
    bool m_Horizontal = false;
    bool m_Vertical = true;
    int m_MovementType = 1;
    float m_Elasticity = 0.1f;
    bool m_Inertia = true;
    float m_DecelerationRate = 0.135f;
    float m_ScrollSensitivity = 24.0f;
    Vec2 m_NormalizedPosition = { 0.0f, 1.0f };
    Vec2 m_ScrollOffset = { 0.0f, 0.0f };
    Vec2 m_ContentSize = { 300.0f, 600.0f };
    bool m_ShowHorizontalScrollbar = false;
    bool m_ShowVerticalScrollbar = true;
    Color m_BackgroundColor = { 28, 30, 38, 210 };
    Color m_ScrollbarTrackColor = { 22, 24, 30, 220 };
    Color m_ScrollbarThumbColor = { 95, 105, 125, 240 };
    bool m_RaycastTarget = true;

    CScrollViewComponent() : IComponent(COMPONENT_SCROLL_VIEW, "Scroll View")
    {
    }

    EComponentType GetType() const override
    {
        return COMPONENT_SCROLL_VIEW;
    }

    std::string GetTypeName() const override
    {
        return "Scroll View";
    }

    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;
    void ForEachEntityReference(const std::function<void(int&)>& fnVisit) override;
};

class CHorizontalLayoutComponent : public IComponent
{
public:
    SUiLayoutPadding m_Padding;
    float m_Spacing = 0.0f;
    EUiLayoutChildAlignment m_ChildAlignment = EUiLayoutChildAlignment::UPPER_LEFT;
    bool m_ReverseArrangement = false;
    bool m_ChildControlWidth = false;
    bool m_ChildControlHeight = false;
    bool m_ChildScaleWidth = false;
    bool m_ChildScaleHeight = false;
    bool m_ChildForceExpandWidth = true;
    bool m_ChildForceExpandHeight = true;

    CHorizontalLayoutComponent() : IComponent(COMPONENT_HORIZONTAL_LAYOUT, "Horizontal Layout Group")
    {
    }

    EComponentType GetType() const override
    {
        return COMPONENT_HORIZONTAL_LAYOUT;
    }

    std::string GetTypeName() const override
    {
        return "Horizontal Layout Group";
    }

    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;
};

class CVerticalLayoutComponent : public IComponent
{
public:
    SUiLayoutPadding m_Padding;
    float m_Spacing = 0.0f;
    EUiLayoutChildAlignment m_ChildAlignment = EUiLayoutChildAlignment::UPPER_LEFT;
    bool m_ReverseArrangement = false;
    bool m_ChildControlWidth = false;
    bool m_ChildControlHeight = false;
    bool m_ChildScaleWidth = false;
    bool m_ChildScaleHeight = false;
    bool m_ChildForceExpandWidth = true;
    bool m_ChildForceExpandHeight = true;

    CVerticalLayoutComponent() : IComponent(COMPONENT_VERTICAL_LAYOUT, "Vertical Layout Group")
    {
    }

    EComponentType GetType() const override
    {
        return COMPONENT_VERTICAL_LAYOUT;
    }

    std::string GetTypeName() const override
    {
        return "Vertical Layout Group";
    }

    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;
};

class CGridLayoutComponent : public IComponent
{
public:
    SUiLayoutPadding m_Padding;
    Vec2 m_CellSize = { 100.0f, 100.0f };
    Vec2 m_Spacing = { 0.0f, 0.0f };
    EUiGridStartCorner m_StartCorner = EUiGridStartCorner::UPPER_LEFT;
    EUiGridStartAxis m_StartAxis = EUiGridStartAxis::HORIZONTAL;
    EUiLayoutChildAlignment m_ChildAlignment = EUiLayoutChildAlignment::UPPER_LEFT;
    EUiGridConstraint m_Constraint = EUiGridConstraint::FLEXIBLE;
    int m_ConstraintCount = 2;

    CGridLayoutComponent() : IComponent(COMPONENT_GRID_LAYOUT, "Grid Layout Group")
    {
    }

    EComponentType GetType() const override
    {
        return COMPONENT_GRID_LAYOUT;
    }

    std::string GetTypeName() const override
    {
        return "Grid Layout Group";
    }

    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;
};

class CCanvasGroupComponent : public IComponent
{
public:
    float m_Alpha = 1.0f;
    bool m_Interactable = true;
    bool m_BlocksRaycasts = true;
    bool m_IgnoreParentGroups = false;

    CCanvasGroupComponent() : IComponent(COMPONENT_CANVAS_GROUP, "Canvas Group")
    {
    }

    EComponentType GetType() const override
    {
        return COMPONENT_CANVAS_GROUP;
    }

    std::string GetTypeName() const override
    {
        return "Canvas Group";
    }

    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;
};

class CCanvasScalerComponent : public IComponent
{
public:
    ECanvasScaleMode m_ScaleMode = ECanvasScaleMode::CONSTANT_PIXEL_SIZE;
    float m_ScaleFactor = 1.0f;
    Vec2 m_ReferenceResolution = { 800.0f, 600.0f };
    ECanvasScreenMatchMode m_ScreenMatchMode = ECanvasScreenMatchMode::MATCH_WIDTH_OR_HEIGHT;
    float m_MatchWidthOrHeight = 0.0f;
    float m_ReferencePixelsPerUnit = 100.0f;
    ECanvasPhysicalUnit m_PhysicalUnit = ECanvasPhysicalUnit::POINTS;
    float m_FallbackScreenDpi = 96.0f;
    float m_DefaultSpriteDpi = 96.0f;
    float m_DynamicPixelsPerUnit = 1.0f;

    CCanvasScalerComponent() : IComponent(COMPONENT_CANVAS_SCALER, "Canvas Scaler")
    {
    }

    EComponentType GetType() const override
    {
        return COMPONENT_CANVAS_SCALER;
    }

    std::string GetTypeName() const override
    {
        return "Canvas Scaler";
    }

    float ComputeScale(const Vec2& screenSize) const;
    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;
};

class CGraphicRaycasterComponent : public IComponent
{
public:
    bool m_IgnoreReversedGraphics = true;
    EUiBlockingObjects m_BlockingObjects = EUiBlockingObjects::NONE;
    int m_BlockingMask = -1;

    CGraphicRaycasterComponent() : IComponent(COMPONENT_GRAPHIC_RAYCASTER, "Graphic Raycaster")
    {
    }

    EComponentType GetType() const override
    {
        return COMPONENT_GRAPHIC_RAYCASTER;
    }

    std::string GetTypeName() const override
    {
        return "Graphic Raycaster";
    }

    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;
};

class CMaskComponent : public IComponent
{
public:
    bool m_ShowMaskGraphic = true;

    CMaskComponent() : IComponent(COMPONENT_MASK, "Mask")
    {
    }

    EComponentType GetType() const override
    {
        return COMPONENT_MASK;
    }

    std::string GetTypeName() const override
    {
        return "Mask";
    }

    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;
};

class CRectMask2DComponent : public IComponent
{
public:
    std::array<float, 4> m_aPadding = { 0.0f, 0.0f, 0.0f, 0.0f };
    std::array<int, 2> m_aSoftness = { 0, 0 };

    CRectMask2DComponent() : IComponent(COMPONENT_RECT_MASK_2D, "Rect Mask 2D")
    {
    }

    EComponentType GetType() const override
    {
        return COMPONENT_RECT_MASK_2D;
    }

    std::string GetTypeName() const override
    {
        return "Rect Mask 2D";
    }

    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;
};

class CAspectRatioFitterComponent : public IComponent
{
public:
    EUiAspectMode m_AspectMode = EUiAspectMode::NONE;
    float m_AspectRatio = 1.0f;

    CAspectRatioFitterComponent() : IComponent(COMPONENT_ASPECT_RATIO_FITTER, "Aspect Ratio Fitter")
    {
    }

    EComponentType GetType() const override
    {
        return COMPONENT_ASPECT_RATIO_FITTER;
    }

    std::string GetTypeName() const override
    {
        return "Aspect Ratio Fitter";
    }

    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;
};

class CContentSizeFitterComponent : public IComponent
{
public:
    EUiFitMode m_HorizontalFit = EUiFitMode::UNCONSTRAINED;
    EUiFitMode m_VerticalFit = EUiFitMode::UNCONSTRAINED;

    CContentSizeFitterComponent() : IComponent(COMPONENT_CONTENT_SIZE_FITTER, "Content Size Fitter")
    {
    }

    EComponentType GetType() const override
    {
        return COMPONENT_CONTENT_SIZE_FITTER;
    }

    std::string GetTypeName() const override
    {
        return "Content Size Fitter";
    }

    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;
};

class CLayoutElementComponent : public IComponent
{
public:
    bool m_IgnoreLayout = false;
    float m_MinWidth = -1.0f;
    float m_MinHeight = -1.0f;
    float m_PreferredWidth = -1.0f;
    float m_PreferredHeight = -1.0f;
    float m_FlexibleWidth = -1.0f;
    float m_FlexibleHeight = -1.0f;
    int m_LayoutPriority = 1;

    CLayoutElementComponent() : IComponent(COMPONENT_LAYOUT_ELEMENT, "Layout Element")
    {
    }

    EComponentType GetType() const override
    {
        return COMPONENT_LAYOUT_ELEMENT;
    }

    std::string GetTypeName() const override
    {
        return "Layout Element";
    }

    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;
};

class CShadowComponent : public IComponent
{
public:
    Color m_EffectColor = { 0, 0, 0, 128 };
    Vec2 m_EffectDistance = { 1.0f, -1.0f };
    bool m_UseGraphicAlpha = true;

    CShadowComponent() : IComponent(COMPONENT_SHADOW, "Shadow")
    {
    }

    EComponentType GetType() const override
    {
        return COMPONENT_SHADOW;
    }

    std::string GetTypeName() const override
    {
        return "Shadow";
    }

    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;
};

class COutlineComponent : public IComponent
{
public:
    Color m_EffectColor = { 0, 0, 0, 128 };
    Vec2 m_EffectDistance = { 1.0f, -1.0f };
    bool m_UseGraphicAlpha = true;

    COutlineComponent() : IComponent(COMPONENT_OUTLINE, "Outline")
    {
    }

    EComponentType GetType() const override
    {
        return COMPONENT_OUTLINE;
    }

    std::string GetTypeName() const override
    {
        return "Outline";
    }

    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;
};

class CToggleGroupComponent : public IComponent
{
public:
    bool m_AllowSwitchOff = false;

    CToggleGroupComponent() : IComponent(COMPONENT_TOGGLE_GROUP, "Toggle Group")
    {
    }

    EComponentType GetType() const override
    {
        return COMPONENT_TOGGLE_GROUP;
    }

    std::string GetTypeName() const override
    {
        return "Toggle Group";
    }

    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;
};

class CEventTriggerComponent : public IComponent
{
public:
    std::vector<SUiEventTriggerEntry> m_vEntries;

    CEventTriggerComponent() : IComponent(COMPONENT_EVENT_TRIGGER, "Event Trigger")
    {
    }

    EComponentType GetType() const override
    {
        return COMPONENT_EVENT_TRIGGER;
    }

    std::string GetTypeName() const override
    {
        return "Event Trigger";
    }

    void Serialize(nlohmann::json& json) const override;
    void Deserialize(const nlohmann::json& json) override;
    void ForEachEntityReference(const std::function<void(int&)>& fnVisit) override;
};

class CComponentManager
{
private:
    std::vector<std::shared_ptr<IComponent>> m_vComponents;
    std::array<IComponent*, COMPONENT_COUNT> m_apFastLookup = {};

    template <typename T> static constexpr EComponentType StaticComponentType()
    {
        if constexpr (std::is_same_v<T, CTransformComponent>)
        {
            return COMPONENT_TRANSFORM;
        }
        else if constexpr (std::is_same_v<T, CMeshComponent>)
        {
            return COMPONENT_MESH;
        }
        else if constexpr (std::is_same_v<T, CMaterialComponent>)
        {
            return COMPONENT_MATERIAL;
        }
        else if constexpr (std::is_same_v<T, CLightComponent>)
        {
            return COMPONENT_LIGHT;
        }
        else if constexpr (std::is_same_v<T, CCollisionComponent>)
        {
            return COMPONENT_COLLISION;
        }
        else if constexpr (std::is_same_v<T, CCameraComponent>)
        {
            return COMPONENT_CAMERA;
        }
        else if constexpr (std::is_same_v<T, CScriptComponent>)
        {
            return COMPONENT_SCRIPT;
        }
        else if constexpr (std::is_same_v<T, CTextComponent>)
        {
            return COMPONENT_TEXT;
        }
        else if constexpr (std::is_same_v<T, CUiRectTransformComponent>)
        {
            return COMPONENT_UI_RECT_TRANSFORM;
        }
        else if constexpr (std::is_same_v<T, CCanvasComponent>)
        {
            return COMPONENT_CANVAS;
        }
        else if constexpr (std::is_same_v<T, CImageComponent>)
        {
            return COMPONENT_IMAGE;
        }
        else if constexpr (std::is_same_v<T, CPanelComponent>)
        {
            return COMPONENT_PANEL;
        }
        else if constexpr (std::is_same_v<T, CButtonComponent>)
        {
            return COMPONENT_BUTTON;
        }
        else if constexpr (std::is_same_v<T, CInputFieldComponent>)
        {
            return COMPONENT_INPUT_FIELD;
        }
        else if constexpr (std::is_same_v<T, CDropdownComponent>)
        {
            return COMPONENT_DROPDOWN;
        }
        else if constexpr (std::is_same_v<T, CSliderComponent>)
        {
            return COMPONENT_SLIDER;
        }
        else if constexpr (std::is_same_v<T, CToggleComponent>)
        {
            return COMPONENT_TOGGLE;
        }
        else if constexpr (std::is_same_v<T, CProgressBarComponent>)
        {
            return COMPONENT_PROGRESS_BAR;
        }
        else if constexpr (std::is_same_v<T, CScrollViewComponent>)
        {
            return COMPONENT_SCROLL_VIEW;
        }
        else if constexpr (std::is_same_v<T, CHorizontalLayoutComponent>)
        {
            return COMPONENT_HORIZONTAL_LAYOUT;
        }
        else if constexpr (std::is_same_v<T, CVerticalLayoutComponent>)
        {
            return COMPONENT_VERTICAL_LAYOUT;
        }
        else if constexpr (std::is_same_v<T, CGridLayoutComponent>)
        {
            return COMPONENT_GRID_LAYOUT;
        }
        else if constexpr (std::is_same_v<T, CCanvasGroupComponent>)
        {
            return COMPONENT_CANVAS_GROUP;
        }
        else if constexpr (std::is_same_v<T, CCanvasScalerComponent>)
        {
            return COMPONENT_CANVAS_SCALER;
        }
        else if constexpr (std::is_same_v<T, CGraphicRaycasterComponent>)
        {
            return COMPONENT_GRAPHIC_RAYCASTER;
        }
        else if constexpr (std::is_same_v<T, CMaskComponent>)
        {
            return COMPONENT_MASK;
        }
        else if constexpr (std::is_same_v<T, CAspectRatioFitterComponent>)
        {
            return COMPONENT_ASPECT_RATIO_FITTER;
        }
        else if constexpr (std::is_same_v<T, CContentSizeFitterComponent>)
        {
            return COMPONENT_CONTENT_SIZE_FITTER;
        }
        else if constexpr (std::is_same_v<T, CLayoutElementComponent>)
        {
            return COMPONENT_LAYOUT_ELEMENT;
        }
        else if constexpr (std::is_same_v<T, COutlineComponent>)
        {
            return COMPONENT_OUTLINE;
        }
        else if constexpr (std::is_same_v<T, CShadowComponent>)
        {
            return COMPONENT_SHADOW;
        }
        else if constexpr (std::is_same_v<T, CToggleGroupComponent>)
        {
            return COMPONENT_TOGGLE_GROUP;
        }
        else if constexpr (std::is_same_v<T, CEventTriggerComponent>)
        {
            return COMPONENT_EVENT_TRIGGER;
        }
        else if constexpr (std::is_same_v<T, CRectMask2DComponent>)
        {
            return COMPONENT_RECT_MASK_2D;
        }
        else if constexpr (std::is_same_v<T, CPixelPerfectCameraComponent>)
        {
            return COMPONENT_PIXEL_PERFECT_CAMERA;
        }
        else if constexpr (std::is_same_v<T, CAudioSourceComponent>)
        {
            return COMPONENT_AUDIO_SOURCE;
        }
        else if constexpr (std::is_same_v<T, CAudioListenerComponent>)
        {
            return COMPONENT_AUDIO_LISTENER;
        }
        else if constexpr (std::is_same_v<T, CParticleSystemComponent>)
        {
            return COMPONENT_PARTICLE_SYSTEM;
        }
        else if constexpr (std::is_same_v<T, CSpriteRendererComponent>)
        {
            return COMPONENT_SPRITE_RENDERER;
        }
        else if constexpr (std::is_same_v<T, CRigidbody2DComponent>)
        {
            return COMPONENT_RIGIDBODY_2D;
        }
        else if constexpr (std::is_same_v<T, CBoxCollider2DComponent>)
        {
            return COMPONENT_BOX_COLLIDER_2D;
        }
        else if constexpr (std::is_same_v<T, CCircleCollider2DComponent>)
        {
            return COMPONENT_CIRCLE_COLLIDER_2D;
        }
        else if constexpr (std::is_same_v<T, CTilemapComponent>)
        {
            return COMPONENT_TILEMAP;
        }
        else if constexpr (std::is_same_v<T, CTilemapCollider2DComponent>)
        {
            return COMPONENT_TILEMAP_COLLIDER_2D;
        }
        else if constexpr (std::is_same_v<T, CAnimatorComponent>)
        {
            return COMPONENT_ANIMATOR;
        }
        else if constexpr (std::is_same_v<T, CLight2DComponent>)
        {
            return COMPONENT_LIGHT_2D;
        }
        else if constexpr (std::is_same_v<T, CShadowCaster2DComponent>)
        {
            return COMPONENT_SHADOW_CASTER_2D;
        }
        else
        {
            return COMPONENT_CUSTOM;
        }
    }

public:
    void RebuildFastLookup()
    {
        m_apFastLookup.fill(nullptr);
        for (const auto& pComp : m_vComponents)
        {
            if (!pComp)
            {
                continue;
            }
            const int typeIdx = static_cast<int>(pComp->GetType());
            if (typeIdx >= 0 && typeIdx < static_cast<int>(COMPONENT_COUNT) &&
                m_apFastLookup[static_cast<size_t>(typeIdx)] == nullptr)
            {
                m_apFastLookup[static_cast<size_t>(typeIdx)] = pComp.get();
            }
        }
    }

    template <typename T> T* GetFastComponent(EComponentType type) const
    {
        const int typeIdx = static_cast<int>(type);
        if (typeIdx >= 0 && typeIdx < static_cast<int>(COMPONENT_COUNT))
        {
            return static_cast<T*>(m_apFastLookup[static_cast<size_t>(typeIdx)]);
        }
        return nullptr;
    }

    void AddComponent(std::shared_ptr<IComponent> pComponent)
    {
        if (pComponent)
        {
            const int typeIdx = static_cast<int>(pComponent->GetType());
            if (typeIdx >= 0 && typeIdx < static_cast<int>(COMPONENT_COUNT) &&
                m_apFastLookup[static_cast<size_t>(typeIdx)] == nullptr)
            {
                m_apFastLookup[static_cast<size_t>(typeIdx)] = pComponent.get();
            }
        }
        m_vComponents.push_back(std::move(pComponent));
    }

    void RemoveComponent(size_t index)
    {
        if (index < m_vComponents.size())
        {
            m_vComponents.erase(m_vComponents.begin() + index);
            RebuildFastLookup();
        }
    }

    void SwapComponents(size_t firstIndex, size_t secondIndex)
    {
        if (firstIndex < m_vComponents.size() && secondIndex < m_vComponents.size())
        {
            std::swap(m_vComponents[firstIndex], m_vComponents[secondIndex]);
            RebuildFastLookup();
        }
    }

    void ReplaceComponent(size_t index, std::shared_ptr<IComponent> pComponent)
    {
        if (index < m_vComponents.size() && pComponent)
        {
            m_vComponents[index] = std::move(pComponent);
            RebuildFastLookup();
        }
    }

    void RemoveMeshAndMaterialForUi(bool keepTransform = false)
    {
        for (size_t i = m_vComponents.size(); i > 0; --i)
        {
            const auto& pComponent = m_vComponents[i - 1];
            if (pComponent)
            {
                const EComponentType compType = pComponent->GetType();
                if (compType == COMPONENT_MESH || compType == COMPONENT_MATERIAL)
                {
                    if (compType == COMPONENT_MESH)
                    {
                        static_cast<CMeshComponent*>(pComponent.get())->ReleaseOwnedResources();
                    }
                    m_vComponents.erase(m_vComponents.begin() + static_cast<std::ptrdiff_t>(i - 1));
                }
                else if (!keepTransform && compType == COMPONENT_TRANSFORM)
                {
                    m_vComponents.erase(m_vComponents.begin() + static_cast<std::ptrdiff_t>(i - 1));
                }
            }
        }
        if (!HasComponentOfType(COMPONENT_UI_RECT_TRANSFORM))
        {
            if (const auto pCanvas = GetComponentOfType<CCanvasComponent>())
            {
                auto pRectTransform = std::make_shared<CUiRectTransformComponent>();
                pRectTransform->m_Size = { pCanvas->m_Width, pCanvas->m_Height };
                m_vComponents.push_back(pRectTransform);
            }
        }
        for (size_t i = 0; i < m_vComponents.size(); ++i)
        {
            if (m_vComponents[i] && m_vComponents[i]->GetType() == COMPONENT_UI_RECT_TRANSFORM)
            {
                if (i > 0)
                {
                    auto pRectTransform = m_vComponents[i];
                    m_vComponents.erase(m_vComponents.begin() + static_cast<std::ptrdiff_t>(i));
                    m_vComponents.insert(m_vComponents.begin(), pRectTransform);
                }
                break;
            }
        }
        RebuildFastLookup();
    }

    std::shared_ptr<IComponent> GetComponent(size_t index)
    {
        if (index < m_vComponents.size())
        {
            return m_vComponents[index];
        }
        return nullptr;
    }

    size_t GetComponentCount() const
    {
        return m_vComponents.size();
    }

    bool HasComponentOfType(EComponentType type) const
    {
        return std::any_of(m_vComponents.begin(), m_vComponents.end(),
                           [type](const std::shared_ptr<IComponent>& pComponent)
                           {
                               return pComponent && pComponent->GetType() == type;
                           });
    }

    template <typename T> std::shared_ptr<T> GetComponentOfType()
    {
        constexpr EComponentType targetType = StaticComponentType<T>();
        if constexpr (targetType != COMPONENT_CUSTOM)
        {
            for (auto& pComp : m_vComponents)
            {
                if (pComp && pComp->GetType() == targetType)
                {
                    return std::static_pointer_cast<T>(pComp);
                }
            }
            return nullptr;
        }
        else
        {
            for (auto& pComp : m_vComponents)
            {
                auto casted = std::dynamic_pointer_cast<T>(pComp);
                if (casted)
                {
                    return casted;
                }
            }
            return nullptr;
        }
    }

    CTransformComponent* GetTransform() const
    {
        return GetFastComponent<CTransformComponent>(COMPONENT_TRANSFORM);
    }

    CMeshComponent* GetMesh() const
    {
        return GetFastComponent<CMeshComponent>(COMPONENT_MESH);
    }

    CLightComponent* GetLight() const
    {
        return GetFastComponent<CLightComponent>(COMPONENT_LIGHT);
    }

    CMaterialComponent* GetMaterial() const
    {
        return GetFastComponent<CMaterialComponent>(COMPONENT_MATERIAL);
    }

    CCollisionComponent* GetCollision() const
    {
        return GetFastComponent<CCollisionComponent>(COMPONENT_COLLISION);
    }

    CRigidbodyComponent* GetRigidbody() const
    {
        return GetFastComponent<CRigidbodyComponent>(COMPONENT_RIGIDBODY);
    }

    CCameraComponent* GetCamera() const
    {
        return GetFastComponent<CCameraComponent>(COMPONENT_CAMERA);
    }

    CCanvasComponent* GetCanvas() const
    {
        return GetFastComponent<CCanvasComponent>(COMPONENT_CANVAS);
    }

    CUiRectTransformComponent* GetRectTransform() const
    {
        return GetFastComponent<CUiRectTransformComponent>(COMPONENT_UI_RECT_TRANSFORM);
    }

    CImageComponent* GetImage() const
    {
        return GetFastComponent<CImageComponent>(COMPONENT_IMAGE);
    }

    CPanelComponent* GetPanel() const
    {
        return GetFastComponent<CPanelComponent>(COMPONENT_PANEL);
    }

    CButtonComponent* GetButton() const
    {
        return GetFastComponent<CButtonComponent>(COMPONENT_BUTTON);
    }

    CTextComponent* GetText() const
    {
        return GetFastComponent<CTextComponent>(COMPONENT_TEXT);
    }

    CSliderComponent* GetSlider() const
    {
        return GetFastComponent<CSliderComponent>(COMPONENT_SLIDER);
    }

    CToggleComponent* GetToggle() const
    {
        return GetFastComponent<CToggleComponent>(COMPONENT_TOGGLE);
    }

    CProgressBarComponent* GetProgressBar() const
    {
        return GetFastComponent<CProgressBarComponent>(COMPONENT_PROGRESS_BAR);
    }

    CScrollViewComponent* GetScrollView() const
    {
        return GetFastComponent<CScrollViewComponent>(COMPONENT_SCROLL_VIEW);
    }

    CHorizontalLayoutComponent* GetHorizontalLayout() const
    {
        return GetFastComponent<CHorizontalLayoutComponent>(COMPONENT_HORIZONTAL_LAYOUT);
    }

    CVerticalLayoutComponent* GetVerticalLayout() const
    {
        return GetFastComponent<CVerticalLayoutComponent>(COMPONENT_VERTICAL_LAYOUT);
    }

    CGridLayoutComponent* GetGridLayout() const
    {
        return GetFastComponent<CGridLayoutComponent>(COMPONENT_GRID_LAYOUT);
    }

    CCanvasGroupComponent* GetCanvasGroup() const
    {
        return GetFastComponent<CCanvasGroupComponent>(COMPONENT_CANVAS_GROUP);
    }

    template <typename T> T* Get() const
    {
        constexpr EComponentType targetType = StaticComponentType<T>();
        static_assert(targetType != COMPONENT_CUSTOM, "Get<T> needs a built-in component type");
        return GetFastComponent<T>(targetType);
    }

    CScriptComponent* GetScript();

    const std::vector<std::shared_ptr<IComponent>>& GetAllComponents() const
    {
        return m_vComponents;
    }

    std::vector<std::shared_ptr<IComponent>>& GetAllComponents()
    {
        return m_vComponents;
    }

    void Serialize(nlohmann::json& json, const std::function<int(int)>& fnRemapReference = {}) const
    {
        json["components"] = nlohmann::json::array();
        for (const auto& pComp : m_vComponents)
        {
            nlohmann::json compJson;
            compJson["type"] = pComp->GetTypeName();
            compJson["enabled"] = pComp->m_Enabled;
            nlohmann::json data = nlohmann::json::object();
            std::shared_ptr<IComponent> pRemapped =
                fnRemapReference && CanReferenceEntities(pComp->GetType()) ? CloneComponent(*pComp) : nullptr;
            if (pRemapped)
            {
                pRemapped->ForEachEntityReference(
                    [&fnRemapReference](int& entityId)
                    {
                        entityId = fnRemapReference(entityId);
                    });
                pRemapped->Serialize(data);
            }
            else
            {
                pComp->Serialize(data);
            }
            compJson["data"] = data;
            json["components"].push_back(compJson);
        }
    }

    void Deserialize(const nlohmann::json& json, const CComponentFactoryRegistry& factories);

    void CloneInto(const CComponentManager& source);
    void CloneCustomComponents(const CComponentManager& source, const CComponentFactoryRegistry& factories);
    static std::shared_ptr<IComponent> CloneComponent(const IComponent& component);

    static bool CanReferenceEntities(EComponentType type)
    {
        switch (type)
        {
            case COMPONENT_CANVAS:
            case COMPONENT_BUTTON:
            case COMPONENT_SLIDER:
            case COMPONENT_TOGGLE:
            case COMPONENT_INPUT_FIELD:
            case COMPONENT_DROPDOWN:
            case COMPONENT_SCROLL_VIEW:
            case COMPONENT_EVENT_TRIGGER:
            case COMPONENT_SCRIPT:
                return true;
            default:
                return false;
        }
    }

    void ForEachEntityReference(const std::function<void(int&)>& fnVisit)
    {
        for (const auto& pComponent : m_vComponents)
        {
            if (pComponent)
            {
                pComponent->ForEachEntityReference(fnVisit);
            }
        }
    }
};

class CText3DComponent : public IComponent
{
public:
    std::string m_Text = "3D Text";
    float m_Size = 1.0f;
    float m_Thickness = 0.2f;
    float m_LetterSpacing = 0.1f;
    std::string m_FontPath;

    CText3DComponent()
    {
        m_Name = "3D Text";
        m_Type = COMPONENT_CUSTOM;
    }

    std::string GetTypeName() const override
    {
        return "3D Text";
    }
    EComponentType GetType() const override
    {
        return COMPONENT_CUSTOM;
    }

    void Serialize(nlohmann::json& j) const override
    {
        j["text"] = m_Text;
        j["size"] = m_Size;
        j["thickness"] = m_Thickness;
        j["letter_spacing"] = m_LetterSpacing;
        j["font_path"] = m_FontPath;
    }

    void Deserialize(const nlohmann::json& j) override
    {
        if (j.contains("text"))
        {
            m_Text = j["text"];
        }
        if (j.contains("size"))
        {
            m_Size = j["size"];
        }
        if (j.contains("thickness"))
        {
            m_Thickness = j["thickness"];
        }
        if (j.contains("letter_spacing"))
        {
            m_LetterSpacing = j["letter_spacing"];
        }
        if (j.contains("font_path"))
        {
            m_FontPath = j["font_path"];
        }
    }
};

#endif // __COMPONENT_H__
