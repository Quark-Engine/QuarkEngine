#include "component.h"
#include "scripting/script_component.h"
#define _CRT_SECURE_NO_WARNINGS

#include "engine/audio_system.h"
#include "engine/component_factory_registry.h"
#include "engine/localization.h"
#include "engine/scene_camera.h"
#include "entity.h"
#include "nlohmann/json.hpp"

#include <algorithm>
#include <cmath>

void CMeshComponent::Serialize(nlohmann::json& json) const
{
    json["segments"] = m_Segments;
    json["type"] = static_cast<int>(m_Type);

    json["asset_name"] = m_AssetName;
    json["is_editable_mesh"] = m_IsEditableMesh;
    json["editable_vertices"] = nlohmann::json::array();

    for (auto& v : m_EditableMesh.m_vVertices)
    {
        json["editable_vertices"].push_back({ v.m_Position.x, v.m_Position.y, v.m_Position.z, v.m_U, v.m_V });
    }

    json["editable_triangles"] = nlohmann::json::array();

    for (auto& t : m_EditableMesh.m_vTriangles)
    {
        json["editable_triangles"].push_back({ t.m_A, t.m_B, t.m_C });
    }
}

void CMeshComponent::Deserialize(const nlohmann::json& json)
{
    if (json.contains("segments"))
    {
        m_Segments = json["segments"];
    }
    if (json.contains("type"))
    {
        m_Type = static_cast<EObjectType>(json["type"].get<int>());
    }

    if (json.contains("asset_name"))
    {
        m_AssetName = json["asset_name"];
    }

    if (json.contains("is_editable_mesh"))
    {
        m_IsEditableMesh = json["is_editable_mesh"];
    }

    if (json.contains("editable_vertices"))
    {
        m_EditableMesh.m_vVertices.clear();
        for (auto& v : json["editable_vertices"])
        {
            SEditableVertex vert;
            vert.m_Position = Vec3(v[0], v[1], v[2]);
            if (v.size() >= 5)
            {
                vert.m_U = v[3];
                vert.m_V = v[4];
            }

            m_EditableMesh.m_vVertices.push_back(vert);
        }
    }

    if (json.contains("editable_triangles"))
    {
        m_EditableMesh.m_vTriangles.clear();
        for (auto& t : json["editable_triangles"])
        {
            SEditableTriangle tri;

            tri.m_A = t[0];
            tri.m_B = t[1];
            tri.m_C = t[2];

            m_EditableMesh.m_vTriangles.push_back(tri);
        }
    }
}

void CLightComponent::Serialize(nlohmann::json& json) const
{
    json["light_enabled"] = m_Light.m_Enabled;
    json["light_position"] = { m_Light.m_Position.x, m_Light.m_Position.y, m_Light.m_Position.z };
    json["light_target"] = { m_Light.m_Target.x, m_Light.m_Target.y, m_Light.m_Target.z };
    json["light_rotation"] = { m_Light.m_Rotation.x, m_Light.m_Rotation.y, m_Light.m_Rotation.z };

    char aColorBuf[16];
    snprintf(aColorBuf, sizeof(aColorBuf), "%02X%02X%02X%02X", m_Light.m_Color.r, m_Light.m_Color.g, m_Light.m_Color.b,
             m_Light.m_Color.a);
    json["light_color"] = std::string(aColorBuf);

    json["light_intensity"] = m_Light.m_Intensity;
    json["light_range"] = m_Light.m_Range;
    json["light_spot_angle"] = m_Light.m_SpotAngle;
    json["light_type"] = m_Light.m_Light.type;
}

CLightComponent::CLightComponent() : IComponent(COMPONENT_LIGHT, "Light"), m_Created(false)
{
    m_Light = CreateLighting({ 0, 0, 0 }, WHITE);
}

void CLightComponent::Deserialize(const nlohmann::json& json)
{
    if (json.contains("light_enabled"))
    {
        m_Light.m_Enabled = json["light_enabled"];
    }
    if (json.contains("light_position"))
    {
        auto& p = json["light_position"];
        m_Light.m_Position = Vec3(p[0], p[1], p[2]);
    }
    if (json.contains("light_target"))
    {
        auto& t = json["light_target"];
        m_Light.m_Target = Vec3(t[0], t[1], t[2]);
    }
    if (json.contains("light_rotation"))
    {
        auto& r = json["light_rotation"];
        m_Light.m_Rotation = Vec3(r[0], r[1], r[2]);
    }
    if (json.contains("light_color"))
    {
        std::string hex = json["light_color"];
        unsigned int rgba = std::stoul(hex, nullptr, 16);
        m_Light.m_Color = { static_cast<unsigned char>((rgba >> 24) & 0xFF),
                            static_cast<unsigned char>((rgba >> 16) & 0xFF),
                            static_cast<unsigned char>((rgba >> 8) & 0xFF), static_cast<unsigned char>(rgba & 0xFF) };
    }
    if (json.contains("light_intensity"))
    {
        m_Light.m_Intensity = json["light_intensity"];
    }
    if (json.contains("light_range"))
    {
        m_Light.m_Range = json["light_range"];
    }
    if (json.contains("light_spot_angle"))
    {
        m_Light.m_SpotAngle = json["light_spot_angle"];
    }
    if (json.contains("light_type"))
    {
        m_Light.m_Light.type = json["light_type"];
    }
}

void CLightComponent::ResetRuntimeState()
{
    m_Created = false;
    m_Light.m_Id = -1;
    m_Light.m_Light.enabledLoc = -1;
    m_Light.m_Light.typeLoc = -1;
    m_Light.m_Light.positionLoc = -1;
    m_Light.m_Light.targetLoc = -1;
    m_Light.m_Light.colorLoc = -1;
    m_Light.m_Light.attenuationLoc = -1;
    m_Light.m_SpotAngleLoc = -1;
    m_Light.m_IntensityLoc = -1;
    m_Light.m_RangeLoc = -1;
}

void CLightComponent::OnEntityTransformChanged()
{
}

void CCollisionComponent::Serialize(nlohmann::json& json) const
{
    json["collider_type"] = static_cast<int>(m_ColliderType);
    json["is_trigger"] = m_IsTrigger;
    json["provides_contacts"] = m_ProvidesContacts;
    json["visualize"] = m_Visualize;
    json["material_preset"] = static_cast<int>(m_MaterialPreset);

    json["size"] = { m_Size.x, m_Size.y, m_Size.z };
    json["radius"] = m_Radius;
    json["height"] = m_Height;
    json["direction"] = static_cast<int>(m_Direction);
    json["convex"] = m_Convex;

    json["center"] = { m_Center.x, m_Center.y, m_Center.z };
}

void CCollisionComponent::Deserialize(const nlohmann::json& json)
{
    if (json.contains("collider_type"))
    {
        const int typeVal = std::clamp(json["collider_type"].get<int>(), 0, static_cast<int>(COLLIDER_MESH));
        m_ColliderType = static_cast<EColliderType>(typeVal);
    }
    if (json.contains("is_trigger"))
    {
        m_IsTrigger = json["is_trigger"];
    }
    if (json.contains("provides_contacts"))
    {
        m_ProvidesContacts = json["provides_contacts"].get<bool>();
    }
    if (json.contains("visualize"))
    {
        m_Visualize = json["visualize"].get<bool>();
    }
    if (json.contains("material_preset"))
    {
        const int presetVal =
            std::clamp(json["material_preset"].get<int>(), 0, static_cast<int>(EPhysicMaterialPreset::METAL));
        m_MaterialPreset = static_cast<EPhysicMaterialPreset>(presetVal);
    }

    if (json.contains("size"))
    {
        auto& s = json["size"];
        m_Size = Vec3(s[0], s[1], s[2]);
    }

    if (json.contains("radius"))
    {
        m_Radius = json["radius"];
    }
    if (json.contains("height"))
    {
        m_Height = json["height"];
    }
    if (json.contains("direction"))
    {
        const int dirVal = std::clamp(json["direction"].get<int>(), 0, 2);
        m_Direction = static_cast<ECapsuleDirection>(dirVal);
    }
    if (json.contains("convex"))
    {
        m_Convex = json["convex"].get<bool>();
    }

    if (json.contains("center"))
    {
        auto& c = json["center"];
        m_Center = Vec3(c[0], c[1], c[2]);
    }

    m_Dirty = true;
}

void CCollisionComponent::OnEntityTransformChanged()
{
    m_Dirty = true;
}

void CRigidbodyComponent::Serialize(nlohmann::json& json) const
{
    json["mass"] = m_Mass;
    json["linear_drag"] = m_LinearDrag;
    json["angular_drag"] = m_AngularDrag;
    json["friction"] = m_Friction;
    json["restitution"] = m_Restitution;
    json["use_gravity"] = m_UseGravity;
    json["gravity_scale"] = m_GravityScale;
    json["is_kinematic"] = m_IsKinematic;
    json["interpolate"] = static_cast<int>(m_Interpolate);
    json["collision_detection"] = static_cast<int>(m_CollisionDetection);
    json["freeze_position_x"] = m_FreezePositionX;
    json["freeze_position_y"] = m_FreezePositionY;
    json["freeze_position_z"] = m_FreezePositionZ;
    json["freeze_rotation_x"] = m_FreezeRotationX;
    json["freeze_rotation_y"] = m_FreezeRotationY;
    json["freeze_rotation_z"] = m_FreezeRotationZ;
}

void CRigidbodyComponent::Deserialize(const nlohmann::json& json)
{
    if (json.contains("mass"))
    {
        m_Mass = std::max(0.001f, json["mass"].get<float>());
    }
    if (json.contains("linear_drag"))
    {
        m_LinearDrag = std::max(0.0f, json["linear_drag"].get<float>());
    }
    if (json.contains("angular_drag"))
    {
        m_AngularDrag = std::max(0.0f, json["angular_drag"].get<float>());
    }
    if (json.contains("friction"))
    {
        m_Friction = std::clamp(json["friction"].get<float>(), 0.0f, 1.0f);
    }
    if (json.contains("restitution"))
    {
        m_Restitution = std::clamp(json["restitution"].get<float>(), 0.0f, 1.0f);
    }
    if (json.contains("use_gravity"))
    {
        m_UseGravity = json["use_gravity"].get<bool>();
    }
    if (json.contains("gravity_scale"))
    {
        m_GravityScale = json["gravity_scale"].get<float>();
    }
    if (json.contains("is_kinematic"))
    {
        m_IsKinematic = json["is_kinematic"].get<bool>();
    }
    if (json.contains("interpolate"))
    {
        const int mode = std::clamp(json["interpolate"].get<int>(), 0, 2);
        m_Interpolate = static_cast<ERigidbodyInterpolate>(mode);
    }
    if (json.contains("collision_detection"))
    {
        const int mode = std::clamp(json["collision_detection"].get<int>(), 0, 3);
        m_CollisionDetection = static_cast<ECollisionDetectionMode>(mode);
    }
    if (json.contains("freeze_position_x"))
    {
        m_FreezePositionX = json["freeze_position_x"].get<bool>();
    }
    if (json.contains("freeze_position_y"))
    {
        m_FreezePositionY = json["freeze_position_y"].get<bool>();
    }
    if (json.contains("freeze_position_z"))
    {
        m_FreezePositionZ = json["freeze_position_z"].get<bool>();
    }
    if (json.contains("freeze_rotation_x"))
    {
        m_FreezeRotationX = json["freeze_rotation_x"].get<bool>();
    }
    if (json.contains("freeze_rotation_y"))
    {
        m_FreezeRotationY = json["freeze_rotation_y"].get<bool>();
    }
    if (json.contains("freeze_rotation_z"))
    {
        m_FreezeRotationZ = json["freeze_rotation_z"].get<bool>();
    }
    ResetRuntimeState();
}

namespace
{
    nlohmann::json SerializeGuiColor(Color c)
    {
        return nlohmann::json::array({ c.r, c.g, c.b, c.a });
    }

    void DeserializeGuiColor(const nlohmann::json& j, const char* pKey, Color& outColor)
    {
        if (j.contains(pKey) && j[pKey].is_array() && j[pKey].size() >= 4)
        {
            outColor.r = static_cast<unsigned char>(j[pKey][0].get<int>());
            outColor.g = static_cast<unsigned char>(j[pKey][1].get<int>());
            outColor.b = static_cast<unsigned char>(j[pKey][2].get<int>());
            outColor.a = static_cast<unsigned char>(j[pKey][3].get<int>());
        }
    }

    void DeserializeVec2(const nlohmann::json& j, const char* pKey, Vec2& outValue)
    {
        if (j.contains(pKey) && j[pKey].is_array() && j[pKey].size() >= 2 && j[pKey][0].is_number() &&
            j[pKey][1].is_number())
        {
            outValue = { j[pKey][0].get<float>(), j[pKey][1].get<float>() };
        }
    }

    template <typename TEnum>
    void DeserializeEnum(const nlohmann::json& j, const char* pKey, TEnum minValue, TEnum maxValue, TEnum& outValue)
    {
        if (j.contains(pKey) && j[pKey].is_number_integer())
        {
            const int value = j[pKey].get<int>();
            if (value >= static_cast<int>(minValue) && value <= static_cast<int>(maxValue))
            {
                outValue = static_cast<TEnum>(value);
            }
        }
    }

    nlohmann::json SerializeCalls(const std::vector<SUiPersistentCall>& vCalls)
    {
        nlohmann::json array = nlohmann::json::array();
        for (const SUiPersistentCall& call : vCalls)
        {
            array.push_back({ { "target", call.m_TargetEntityId }, { "action", call.m_Action } });
        }
        return array;
    }

    void DeserializeCalls(const nlohmann::json& j, const char* pKey, std::vector<SUiPersistentCall>& vOutCalls)
    {
        vOutCalls.clear();
        if (!j.contains(pKey) || !j[pKey].is_array())
        {
            return;
        }
        for (const nlohmann::json& callJson : j[pKey])
        {
            if (!callJson.is_object())
            {
                continue;
            }
            SUiPersistentCall call;
            call.m_TargetEntityId = callJson.value("target", -1);
            call.m_Action = callJson.value("action", std::string());
            vOutCalls.push_back(call);
        }
    }

    void VisitCalls(std::vector<SUiPersistentCall>& vCalls, const std::function<void(int&)>& fnVisit)
    {
        for (SUiPersistentCall& call : vCalls)
        {
            fnVisit(call.m_TargetEntityId);
        }
    }

    unsigned char LerpChannel(unsigned char from, unsigned char to, float t)
    {
        const float value = static_cast<float>(from) + (static_cast<float>(to) - static_cast<float>(from)) * t;
        return static_cast<unsigned char>(std::clamp(std::lround(value), 0l, 255l));
    }
} // anonymous

void CCameraComponent::Serialize(nlohmann::json& json) const
{
    json["field_of_view"] = m_FieldOfView;
    json["projection"] = static_cast<int>(m_Projection);
    json["orthographic_size"] = m_OrthographicSize;
    json["clear_flags"] = static_cast<int>(m_ClearFlags);
    json["target_display"] = m_TargetDisplay;
    json["background_color"] = SerializeGuiColor(m_BackgroundColor);
    m_PostProcess.Serialize(json);
}

void CCameraComponent::Deserialize(const nlohmann::json& json)
{
    if (json.contains("field_of_view") && json["field_of_view"].is_number())
    {
        m_FieldOfView = json["field_of_view"].get<float>();
    }
    DeserializeEnum(json, "projection", ECameraProjection::PERSPECTIVE, ECameraProjection::ORTHOGRAPHIC, m_Projection);
    if (json.contains("orthographic_size") && json["orthographic_size"].is_number())
    {
        m_OrthographicSize = std::max(json["orthographic_size"].get<float>(), 0.01f);
    }
    DeserializeEnum(json, "clear_flags", ECameraClearFlags::SKYBOX, ECameraClearFlags::SOLID_COLOR, m_ClearFlags);
    if (json.contains("target_display") && json["target_display"].is_number_integer())
    {
        m_TargetDisplay = std::clamp(json["target_display"].get<int>(), 0, quark::DISPLAY_COUNT - 1);
    }
    DeserializeGuiColor(json, "background_color", m_BackgroundColor);
    m_PostProcess.Deserialize(json);
}

SPixelPerfectFrame CPixelPerfectCameraComponent::ComputeFrame(int screenWidth, int screenHeight) const
{
    const int referenceWidth = std::max(1, m_ReferenceResolutionX);
    const int referenceHeight = std::max(1, m_ReferenceResolutionY);
    screenWidth = std::max(1, screenWidth);
    screenHeight = std::max(1, screenHeight);

    SPixelPerfectFrame frame;
    if (m_CropFrame == EPixelPerfectCropFrame::STRETCH_FILL)
    {
        const float scaleX = screenWidth / static_cast<float>(referenceWidth);
        const float scaleY = screenHeight / static_cast<float>(referenceHeight);
        frame.m_Zoom = std::min(scaleX, scaleY);
        frame.m_TargetWidth = referenceWidth;
        frame.m_TargetHeight = referenceHeight;
    }
    else
    {
        const int zoom = std::max(1, std::min(screenWidth / referenceWidth, screenHeight / referenceHeight));
        const auto fnFill = [zoom](int length)
        {
            const int pixels = (length + zoom - 1) / zoom;
            return pixels + pixels % 2;
        };
        const bool cropX =
            m_CropFrame == EPixelPerfectCropFrame::PILLARBOX || m_CropFrame == EPixelPerfectCropFrame::WINDOWBOX;
        const bool cropY =
            m_CropFrame == EPixelPerfectCropFrame::LETTERBOX || m_CropFrame == EPixelPerfectCropFrame::WINDOWBOX;
        frame.m_Zoom = static_cast<float>(zoom);
        frame.m_TargetWidth = cropX ? referenceWidth : fnFill(screenWidth);
        frame.m_TargetHeight = cropY ? referenceHeight : fnFill(screenHeight);
    }

    frame.m_Destination.width = frame.m_TargetWidth * frame.m_Zoom;
    frame.m_Destination.height = frame.m_TargetHeight * frame.m_Zoom;
    frame.m_Destination.x = std::floor((screenWidth - frame.m_Destination.width) / 2.0f);
    frame.m_Destination.y = std::floor((screenHeight - frame.m_Destination.height) / 2.0f);
    return frame;
}

float CPixelPerfectCameraComponent::GetSizeScale(const SPixelPerfectFrame& frame) const
{
    return static_cast<float>(frame.m_TargetHeight) / static_cast<float>(std::max(1, m_ReferenceResolutionY));
}

Camera3D CPixelPerfectCameraComponent::FitCamera(const Camera3D& camera, const SPixelPerfectFrame& frame) const
{
    if (camera.projection != CAMERA_ORTHOGRAPHIC || frame.m_TargetHeight <= 0)
    {
        return camera;
    }
    Camera3D fitted = camera;
    fitted.fovy *= GetSizeScale(frame);

    const float unitsPerPixel = fitted.fovy / static_cast<float>(frame.m_TargetHeight);
    const Vec3 forward = (camera.target - camera.position).normalized();
    const Vec3 right = forward.cross(camera.up).normalized();
    Vec3 offset = { 0.0f, 0.0f, 0.0f };
    for (const Vec3& axis : { right, right.cross(forward) })
    {
        const float distance = camera.position.dot(axis);
        offset = offset + axis * (std::round(distance / unitsPerPixel) * unitsPerPixel - distance);
    }
    fitted.position = camera.position + offset;
    fitted.target = camera.target + offset;
    return fitted;
}

void CPixelPerfectCameraComponent::Serialize(nlohmann::json& json) const
{
    json["reference_resolution"] = { m_ReferenceResolutionX, m_ReferenceResolutionY };
    json["crop_frame"] = static_cast<int>(m_CropFrame);
}

void CPixelPerfectCameraComponent::Deserialize(const nlohmann::json& json)
{
    if (json.contains("reference_resolution") && json["reference_resolution"].is_array() &&
        json["reference_resolution"].size() >= 2)
    {
        m_ReferenceResolutionX = std::max(1, json["reference_resolution"][0].get<int>());
        m_ReferenceResolutionY = std::max(1, json["reference_resolution"][1].get<int>());
    }
    DeserializeEnum(json, "crop_frame", EPixelPerfectCropFrame::NONE, EPixelPerfectCropFrame::STRETCH_FILL,
                    m_CropFrame);
}

CAudioSourceComponent::CAudioSourceComponent(const CAudioSourceComponent& other)
    : IComponent(other), m_Clip(other.m_Clip), m_Volume(other.m_Volume), m_Pitch(other.m_Pitch),
      m_StereoPan(other.m_StereoPan), m_SpatialBlend(other.m_SpatialBlend), m_MinDistance(other.m_MinDistance),
      m_MaxDistance(other.m_MaxDistance), m_RolloffMode(other.m_RolloffMode), m_Mute(other.m_Mute),
      m_Loop(other.m_Loop), m_PlayOnAwake(other.m_PlayOnAwake)
{
}

CAudioSourceComponent& CAudioSourceComponent::operator=(const CAudioSourceComponent& other)
{
    if (this == &other)
    {
        return *this;
    }

    ReleaseVoice();
    IComponent::operator=(other);
    m_Clip = other.m_Clip;
    m_Volume = other.m_Volume;
    m_Pitch = other.m_Pitch;
    m_StereoPan = other.m_StereoPan;
    m_SpatialBlend = other.m_SpatialBlend;
    m_MinDistance = other.m_MinDistance;
    m_MaxDistance = other.m_MaxDistance;
    m_RolloffMode = other.m_RolloffMode;
    m_Mute = other.m_Mute;
    m_Loop = other.m_Loop;
    m_PlayOnAwake = other.m_PlayOnAwake;
    return *this;
}

CAudioSourceComponent::~CAudioSourceComponent()
{
    ReleaseVoice();
}

void CAudioSourceComponent::ReleaseVoice()
{
    if (m_VoiceId != 0)
    {
        quark::CAudioSystem::Get().ReleaseVoice(m_VoiceId);
        m_VoiceId = 0;
    }
}

void CAudioSourceComponent::Serialize(nlohmann::json& json) const
{
    json["clip"] = m_Clip;
    json["volume"] = m_Volume;
    json["pitch"] = m_Pitch;
    json["stereo_pan"] = m_StereoPan;
    json["spatial_blend"] = m_SpatialBlend;
    json["min_distance"] = m_MinDistance;
    json["max_distance"] = m_MaxDistance;
    json["rolloff_mode"] = static_cast<int>(m_RolloffMode);
    json["mute"] = m_Mute;
    json["loop"] = m_Loop;
    json["play_on_awake"] = m_PlayOnAwake;
}

void CAudioSourceComponent::Deserialize(const nlohmann::json& json)
{
    m_Clip = json.value("clip", m_Clip);
    const auto readFloat = [&json](const char* pKey, float minValue, float maxValue, float& outValue)
    {
        if (json.contains(pKey) && json[pKey].is_number())
        {
            outValue = std::clamp(json[pKey].get<float>(), minValue, maxValue);
        }
    };
    readFloat("volume", 0.0f, 1.0f, m_Volume);
    readFloat("pitch", MIN_PITCH, MAX_PITCH, m_Pitch);
    readFloat("stereo_pan", -1.0f, 1.0f, m_StereoPan);
    readFloat("spatial_blend", 0.0f, 1.0f, m_SpatialBlend);
    readFloat("min_distance", 0.0f, 1000000.0f, m_MinDistance);
    readFloat("max_distance", 0.0f, 1000000.0f, m_MaxDistance);
    m_MaxDistance = std::max(m_MaxDistance, m_MinDistance);
    DeserializeEnum(json, "rolloff_mode", EAudioRolloffMode::LOGARITHMIC, EAudioRolloffMode::LINEAR, m_RolloffMode);
    m_Mute = json.value("mute", m_Mute);
    m_Loop = json.value("loop", m_Loop);
    m_PlayOnAwake = json.value("play_on_awake", m_PlayOnAwake);
}

void CAudioListenerComponent::Serialize(nlohmann::json&) const
{
}

void CAudioListenerComponent::Deserialize(const nlohmann::json&)
{
}

Color SUiColorTween::Evaluate(double now) const
{
    if (m_Duration <= 0.0f)
    {
        return m_To;
    }
    const float t = std::clamp(static_cast<float>((now - m_StartTime) / static_cast<double>(m_Duration)), 0.0f, 1.0f);
    return { LerpChannel(m_From.r, m_To.r, t), LerpChannel(m_From.g, m_To.g, t), LerpChannel(m_From.b, m_To.b, t),
             LerpChannel(m_From.a, m_To.a, t) };
}

void SUiColorTween::Start(const Color& target, float duration, double now)
{
    m_From = Evaluate(now);
    m_To = target;
    m_StartTime = now;
    m_Duration = std::max(0.0f, duration);
}

Color SUiGraphicRuntime::RendererColor(double now) const
{
    const Color tint = m_ColorTween.Evaluate(now);
    const Color alpha = m_AlphaTween.Evaluate(now);
    return { tint.r, tint.g, tint.b,
             static_cast<unsigned char>((static_cast<int>(tint.a) * static_cast<int>(alpha.a)) / 255) };
}

void SUiSelectable::Serialize(nlohmann::json& json) const
{
    json["interactable"] = m_Interactable;
    json["transition"] = static_cast<int>(m_Transition);
    json["target_graphic"] = m_TargetGraphicId;
    json["normal_color"] = SerializeGuiColor(m_Colors.m_NormalColor);
    json["highlighted_color"] = SerializeGuiColor(m_Colors.m_HighlightedColor);
    json["pressed_color"] = SerializeGuiColor(m_Colors.m_PressedColor);
    json["selected_color"] = SerializeGuiColor(m_Colors.m_SelectedColor);
    json["disabled_color"] = SerializeGuiColor(m_Colors.m_DisabledColor);
    json["color_multiplier"] = m_Colors.m_ColorMultiplier;
    json["fade_duration"] = m_Colors.m_FadeDuration;
    json["highlighted_sprite"] = m_SpriteState.m_HighlightedSprite;
    json["pressed_sprite"] = m_SpriteState.m_PressedSprite;
    json["selected_sprite"] = m_SpriteState.m_SelectedSprite;
    json["disabled_sprite"] = m_SpriteState.m_DisabledSprite;
    json["normal_trigger"] = m_AnimationTriggers.m_NormalTrigger;
    json["highlighted_trigger"] = m_AnimationTriggers.m_HighlightedTrigger;
    json["pressed_trigger"] = m_AnimationTriggers.m_PressedTrigger;
    json["selected_trigger"] = m_AnimationTriggers.m_SelectedTrigger;
    json["disabled_trigger"] = m_AnimationTriggers.m_DisabledTrigger;
    json["navigation"] = static_cast<int>(m_Navigation.m_Mode);
    json["wrap_around"] = m_Navigation.m_WrapAround;
    json["select_on"] = m_Navigation.m_aSelectOnIds;
}

void SUiSelectable::Deserialize(const nlohmann::json& json)
{
    m_Interactable = json.value("interactable", m_Interactable);
    DeserializeEnum(json, "transition", EUiTransition::NONE, EUiTransition::ANIMATION, m_Transition);
    m_TargetGraphicId = json.value("target_graphic", m_TargetGraphicId);
    DeserializeGuiColor(json, "normal_color", m_Colors.m_NormalColor);
    DeserializeGuiColor(json, "highlighted_color", m_Colors.m_HighlightedColor);
    DeserializeGuiColor(json, "pressed_color", m_Colors.m_PressedColor);
    DeserializeGuiColor(json, "selected_color", m_Colors.m_SelectedColor);
    DeserializeGuiColor(json, "disabled_color", m_Colors.m_DisabledColor);
    m_Colors.m_ColorMultiplier = std::clamp(json.value("color_multiplier", m_Colors.m_ColorMultiplier), 1.0f, 5.0f);
    m_Colors.m_FadeDuration = std::max(0.0f, json.value("fade_duration", m_Colors.m_FadeDuration));
    m_SpriteState.m_HighlightedSprite = json.value("highlighted_sprite", m_SpriteState.m_HighlightedSprite);
    m_SpriteState.m_PressedSprite = json.value("pressed_sprite", m_SpriteState.m_PressedSprite);
    m_SpriteState.m_SelectedSprite = json.value("selected_sprite", m_SpriteState.m_SelectedSprite);
    m_SpriteState.m_DisabledSprite = json.value("disabled_sprite", m_SpriteState.m_DisabledSprite);
    m_AnimationTriggers.m_NormalTrigger = json.value("normal_trigger", m_AnimationTriggers.m_NormalTrigger);
    m_AnimationTriggers.m_HighlightedTrigger =
        json.value("highlighted_trigger", m_AnimationTriggers.m_HighlightedTrigger);
    m_AnimationTriggers.m_PressedTrigger = json.value("pressed_trigger", m_AnimationTriggers.m_PressedTrigger);
    m_AnimationTriggers.m_SelectedTrigger = json.value("selected_trigger", m_AnimationTriggers.m_SelectedTrigger);
    m_AnimationTriggers.m_DisabledTrigger = json.value("disabled_trigger", m_AnimationTriggers.m_DisabledTrigger);
    DeserializeEnum(json, "navigation", EUiNavigation::NONE, EUiNavigation::EXPLICIT, m_Navigation.m_Mode);
    m_Navigation.m_WrapAround = json.value("wrap_around", m_Navigation.m_WrapAround);
    if (json.contains("select_on") && json["select_on"].is_array() && json["select_on"].size() >= 4)
    {
        for (std::size_t direction = 0; direction < m_Navigation.m_aSelectOnIds.size(); ++direction)
        {
            if (json["select_on"][direction].is_number_integer())
            {
                m_Navigation.m_aSelectOnIds[direction] = json["select_on"][direction].get<int>();
            }
        }
    }
}

void SUiSelectable::ForEachEntityReference(const std::function<void(int&)>& fnVisit)
{
    fnVisit(m_TargetGraphicId);
    for (int& targetId : m_Navigation.m_aSelectOnIds)
    {
        fnVisit(targetId);
    }
}

std::string CTextComponent::GetDisplayText() const
{
    if (m_LocalizationKey.empty())
    {
        return m_Text;
    }
    const std::string* pText = quark::CLocalization::Get().Find(m_LocalizationKey);
    return quark::CLocalization::Format(pText ? *pText : m_Text, m_vLocalizationArguments);
}

void CTextComponent::Serialize(nlohmann::json& json) const
{
    json["text"] = m_Text;
    json["localization_key"] = m_LocalizationKey;
    json["font"] = m_Font;
    json["font_style"] = static_cast<int>(m_FontStyle);
    json["font_size"] = m_FontSize;
    json["line_spacing"] = m_LineSpacing;
    json["character_spacing"] = m_CharacterSpacing;
    json["rich_text"] = m_RichText;
    json["horizontal_alignment"] = static_cast<int>(m_HorizontalAlignment);
    json["vertical_alignment"] = static_cast<int>(m_VerticalAlignment);
    json["align_by_geometry"] = m_AlignByGeometry;
    json["horizontal_overflow"] = static_cast<int>(m_HorizontalOverflow);
    json["vertical_overflow"] = static_cast<int>(m_VerticalOverflow);
    json["best_fit"] = m_BestFit;
    json["best_fit_min_size"] = m_BestFitMinSize;
    json["best_fit_max_size"] = m_BestFitMaxSize;
    json["color"] = SerializeGuiColor(m_Color);
    json["material"] = m_Material;
    json["raycast_target"] = m_RaycastTarget;
    json["maskable"] = m_Maskable;
}

void CTextComponent::Deserialize(const nlohmann::json& json)
{
    if (json.contains("text") && json["text"].is_string())
    {
        m_Text = json["text"].get<std::string>();
    }
    m_LocalizationKey = json.value("localization_key", std::string());
    if (json.contains("font") && json["font"].is_string())
    {
        m_Font = json["font"].get<std::string>();
    }
    if (json.contains("font_style") && json["font_style"].is_number_integer())
    {
        const int fontStyle = json["font_style"].get<int>();
        if (fontStyle >= static_cast<int>(EUiTextFontStyle::NORMAL) &&
            fontStyle <= static_cast<int>(EUiTextFontStyle::BOLD_ITALIC))
        {
            m_FontStyle = static_cast<EUiTextFontStyle>(fontStyle);
        }
    }
    if (json.contains("font_size") && json["font_size"].is_number())
    {
        m_FontSize = std::clamp(json["font_size"].get<float>(), 1.0f, 256.0f);
    }
    if (json.contains("line_spacing") && json["line_spacing"].is_number())
    {
        m_LineSpacing = std::clamp(json["line_spacing"].get<float>(), 0.1f, 10.0f);
    }
    if (json.contains("character_spacing") && json["character_spacing"].is_number())
    {
        m_CharacterSpacing = json["character_spacing"].get<float>();
    }
    if (json.contains("rich_text") && json["rich_text"].is_boolean())
    {
        m_RichText = json["rich_text"].get<bool>();
    }
    if (json.contains("horizontal_alignment") && json["horizontal_alignment"].is_number_integer())
    {
        const int alignment = json["horizontal_alignment"].get<int>();
        if (alignment >= static_cast<int>(EUiTextAlignment::LEFT) &&
            alignment <= static_cast<int>(EUiTextAlignment::RIGHT))
        {
            m_HorizontalAlignment = static_cast<EUiTextAlignment>(alignment);
        }
    }
    if (json.contains("vertical_alignment") && json["vertical_alignment"].is_number_integer())
    {
        const int alignment = json["vertical_alignment"].get<int>();
        if (alignment >= static_cast<int>(EUiTextVerticalAlignment::TOP) &&
            alignment <= static_cast<int>(EUiTextVerticalAlignment::BOTTOM))
        {
            m_VerticalAlignment = static_cast<EUiTextVerticalAlignment>(alignment);
        }
    }
    if (json.contains("horizontal_overflow") && json["horizontal_overflow"].is_number_integer())
    {
        const int overflow = json["horizontal_overflow"].get<int>();
        if (overflow >= static_cast<int>(EUiTextOverflow::WRAP) &&
            overflow <= static_cast<int>(EUiTextOverflow::TRUNCATE))
        {
            m_HorizontalOverflow = static_cast<EUiTextOverflow>(overflow);
        }
    }
    if (json.contains("vertical_overflow") && json["vertical_overflow"].is_number_integer())
    {
        const int overflow = json["vertical_overflow"].get<int>();
        if (overflow >= static_cast<int>(EUiTextOverflow::WRAP) &&
            overflow <= static_cast<int>(EUiTextOverflow::TRUNCATE))
        {
            m_VerticalOverflow = static_cast<EUiTextOverflow>(overflow);
        }
    }
    if (json.contains("best_fit") && json["best_fit"].is_boolean())
    {
        m_BestFit = json["best_fit"].get<bool>();
    }
    m_BestFitMinSize = std::max(1, json.value("best_fit_min_size", m_BestFitMinSize));
    m_BestFitMaxSize = std::max(m_BestFitMinSize, json.value("best_fit_max_size", m_BestFitMaxSize));
    m_AlignByGeometry = json.value("align_by_geometry", m_AlignByGeometry);
    m_Maskable = json.value("maskable", m_Maskable);
    DeserializeGuiColor(json, "color", m_Color);
    if (json.contains("material") && json["material"].is_string())
    {
        m_Material = json["material"].get<std::string>();
    }
    if (json.contains("raycast_target") && json["raycast_target"].is_boolean())
    {
        m_RaycastTarget = json["raycast_target"].get<bool>();
    }
}

CCanvasComponent::CCanvasComponent(const CCanvasComponent& other)
    : IComponent(other), m_RenderMode(other.m_RenderMode), m_RenderCameraEntityId(other.m_RenderCameraEntityId),
      m_PixelPerfect(other.m_PixelPerfect), m_SortingLayer(other.m_SortingLayer), m_SortingOrder(other.m_SortingOrder),
      m_TargetDisplay(other.m_TargetDisplay), m_AdditionalShaderChannels(other.m_AdditionalShaderChannels),
      m_Width(other.m_Width), m_Height(other.m_Height), m_PlaneDistance(other.m_PlaneDistance),
      m_EventCameraEntityId(other.m_EventCameraEntityId), m_OverrideSorting(other.m_OverrideSorting),
      m_FirstSelectedId(other.m_FirstSelectedId)
{
}

CCanvasComponent& CCanvasComponent::operator=(const CCanvasComponent& other)
{
    if (this == &other)
    {
        return *this;
    }

    ReleaseOwnedResources();
    IComponent::operator=(other);
    m_RenderMode = other.m_RenderMode;
    m_RenderCameraEntityId = other.m_RenderCameraEntityId;
    m_PixelPerfect = other.m_PixelPerfect;
    m_SortingLayer = other.m_SortingLayer;
    m_SortingOrder = other.m_SortingOrder;
    m_TargetDisplay = other.m_TargetDisplay;
    m_AdditionalShaderChannels = other.m_AdditionalShaderChannels;
    m_Width = other.m_Width;
    m_Height = other.m_Height;
    m_PlaneDistance = other.m_PlaneDistance;
    m_EventCameraEntityId = other.m_EventCameraEntityId;
    m_OverrideSorting = other.m_OverrideSorting;
    m_FirstSelectedId = other.m_FirstSelectedId;
    m_CanvasDirty = true;
    m_QuadBackend = RendererType::Auto;
    return *this;
}

CCanvasComponent::~CCanvasComponent()
{
    ReleaseOwnedResources();
}

void CCanvasComponent::ReleaseOwnedResources()
{
    if (m_RuntimeTexture.id != 0)
    {
        UnloadRenderTexture(m_RuntimeTexture);
        m_RuntimeTexture = {};
    }
    for (RenderTexture2D& screenSpaceTexture : m_aScreenSpaceTextures)
    {
        if (screenSpaceTexture.id != 0)
        {
            UnloadRenderTexture(screenSpaceTexture);
            screenSpaceTexture = {};
        }
    }
    if (m_QuadModelInitialized)
    {
        UnloadModel(m_RuntimeQuadModel);
        m_RuntimeQuadModel = {};
        m_QuadModelInitialized = false;
    }
}

void CCanvasComponent::Serialize(nlohmann::json& json) const
{
    json["render_mode"] = static_cast<int>(m_RenderMode);
    json["render_camera_id"] = m_RenderCameraEntityId;
    json["pixel_perfect"] = m_PixelPerfect;
    json["sorting_layer"] = m_SortingLayer;
    json["sorting_order"] = m_SortingOrder;
    json["target_display"] = m_TargetDisplay;
    json["additional_shader_channels"] = m_AdditionalShaderChannels;
    json["width"] = m_Width;
    json["height"] = m_Height;
    json["plane_distance"] = m_PlaneDistance;
    json["event_camera_id"] = m_EventCameraEntityId;
    json["override_sorting"] = m_OverrideSorting;
    json["first_selected_id"] = m_FirstSelectedId;
}

void CCanvasComponent::Deserialize(const nlohmann::json& json)
{
    DeserializeEnum(json, "render_mode", ECanvasRenderMode::SCREEN_SPACE_OVERLAY, ECanvasRenderMode::WORLD_SPACE,
                    m_RenderMode);
    m_RenderCameraEntityId = json.value("render_camera_id", m_RenderCameraEntityId);
    m_PixelPerfect = json.value("pixel_perfect", m_PixelPerfect);
    m_SortingLayer = json.value("sorting_layer", m_SortingLayer);
    m_SortingOrder = json.value("sorting_order", m_SortingOrder);
    m_TargetDisplay = std::clamp(json.value("target_display", m_TargetDisplay), 0, quark::DISPLAY_COUNT - 1);
    m_AdditionalShaderChannels = json.value("additional_shader_channels", m_AdditionalShaderChannels);
    m_Width = std::max(1.0f, json.value("width", m_Width));
    m_Height = std::max(1.0f, json.value("height", m_Height));
    m_PlaneDistance = json.value("plane_distance", m_PlaneDistance);
    m_EventCameraEntityId = json.value("event_camera_id", m_EventCameraEntityId);
    m_OverrideSorting = json.value("override_sorting", m_OverrideSorting);
    m_FirstSelectedId = json.value("first_selected_id", m_FirstSelectedId);
}

void CCanvasComponent::ForEachEntityReference(const std::function<void(int&)>& fnVisit)
{
    fnVisit(m_RenderCameraEntityId);
    fnVisit(m_EventCameraEntityId);
    fnVisit(m_FirstSelectedId);
}

Rectangle CUiRectTransformComponent::CalculateLocalRect(const Vec2& parentSize) const
{
    const float minX = parentSize.x * m_AnchorMin.x;
    const float minY = parentSize.y * m_AnchorMin.y;
    const float width = parentSize.x * (m_AnchorMax.x - m_AnchorMin.x) + m_Size.x;
    const float height = parentSize.y * (m_AnchorMax.y - m_AnchorMin.y) + m_Size.y;
    const float pivotX = minX + parentSize.x * (m_AnchorMax.x - m_AnchorMin.x) * m_Pivot.x + m_AnchoredPosition.x;
    const float pivotY = minY + parentSize.y * (m_AnchorMax.y - m_AnchorMin.y) * m_Pivot.y + m_AnchoredPosition.y;
    return { pivotX - width * m_Pivot.x, pivotY - height * m_Pivot.y, std::max(0.0f, width), std::max(0.0f, height) };
}

void CUiRectTransformComponent::SetAnchoredPosition(const Vec2& anchoredPosition)
{
    m_AnchoredPosition = anchoredPosition;
}

Vec2 CUiRectTransformComponent::GetOffsetMin() const
{
    return { m_AnchoredPosition.x - m_Size.x * m_Pivot.x, m_AnchoredPosition.y - m_Size.y * m_Pivot.y };
}

Vec2 CUiRectTransformComponent::GetOffsetMax() const
{
    return { m_AnchoredPosition.x + m_Size.x * (1.0f - m_Pivot.x),
             m_AnchoredPosition.y + m_Size.y * (1.0f - m_Pivot.y) };
}

void CUiRectTransformComponent::SetOffsetMin(const Vec2& offsetMin)
{
    const Vec2 offset = offsetMin - GetOffsetMin();
    m_Size = { m_Size.x - offset.x, m_Size.y - offset.y };
    m_AnchoredPosition = { m_AnchoredPosition.x + offset.x * (1.0f - m_Pivot.x),
                           m_AnchoredPosition.y + offset.y * (1.0f - m_Pivot.y) };
}

void CUiRectTransformComponent::SetOffsetMax(const Vec2& offsetMax)
{
    const Vec2 offset = offsetMax - GetOffsetMax();
    m_Size = { m_Size.x + offset.x, m_Size.y + offset.y };
    m_AnchoredPosition = { m_AnchoredPosition.x + offset.x * m_Pivot.x, m_AnchoredPosition.y + offset.y * m_Pivot.y };
}

void CUiRectTransformComponent::SetSizeWithCurrentAnchors(int axis, float size, const Vec2& parentSize)
{
    if (axis == 0)
    {
        m_Size.x = size - parentSize.x * (m_AnchorMax.x - m_AnchorMin.x);
    }
    else
    {
        m_Size.y = size - parentSize.y * (m_AnchorMax.y - m_AnchorMin.y);
    }
}

void CUiRectTransformComponent::SetChildAlongAxis(int axis, float position, float size, float scaleFactor)
{
    if (axis == 0)
    {
        m_AnchorMin.x = 0.0f;
        m_AnchorMax.x = 0.0f;
        m_Size.x = size;
        m_AnchoredPosition.x = position + size * m_Pivot.x * scaleFactor;
    }
    else
    {
        m_AnchorMin.y = 1.0f;
        m_AnchorMax.y = 1.0f;
        m_Size.y = size;
        m_AnchoredPosition.y = -position - size * (1.0f - m_Pivot.y) * scaleFactor;
    }
}

void CUiRectTransformComponent::SetChildPositionAlongAxis(int axis, float position, float scaleFactor)
{
    if (axis == 0)
    {
        m_AnchorMin.x = 0.0f;
        m_AnchorMax.x = 0.0f;
        m_AnchoredPosition.x = position + m_Size.x * m_Pivot.x * scaleFactor;
    }
    else
    {
        m_AnchorMin.y = 1.0f;
        m_AnchorMax.y = 1.0f;
        m_AnchoredPosition.y = -position - m_Size.y * (1.0f - m_Pivot.y) * scaleFactor;
    }
}

void CUiRectTransformComponent::Serialize(nlohmann::json& json) const
{
    json["anchored_position"] = { m_AnchoredPosition.x, m_AnchoredPosition.y };
    json["size_delta"] = { m_Size.x, m_Size.y };
    json["anchor_min"] = { m_AnchorMin.x, m_AnchorMin.y };
    json["anchor_max"] = { m_AnchorMax.x, m_AnchorMax.y };
    json["pivot"] = { m_Pivot.x, m_Pivot.y };
    json["position_z"] = m_PositionZ;
    json["rotation_x"] = m_RotationX;
    json["rotation_y"] = m_RotationY;
    json["rotation_2d"] = m_Rotation2D;
    json["scale_2d"] = { m_Scale2D.x, m_Scale2D.y };
    json["scale_z"] = m_ScaleZ;
}

void CUiRectTransformComponent::Deserialize(const nlohmann::json& json)
{
    DeserializeVec2(json, "anchored_position", m_AnchoredPosition);
    DeserializeVec2(json, "size_delta", m_Size);
    DeserializeVec2(json, "anchor_min", m_AnchorMin);
    DeserializeVec2(json, "anchor_max", m_AnchorMax);
    DeserializeVec2(json, "pivot", m_Pivot);
    m_PositionZ = json.value("position_z", m_PositionZ);
    m_RotationX = json.value("rotation_x", m_RotationX);
    m_RotationY = json.value("rotation_y", m_RotationY);
    m_Rotation2D = json.value("rotation_2d", m_Rotation2D);
    DeserializeVec2(json, "scale_2d", m_Scale2D);
    m_ScaleZ = json.value("scale_z", m_ScaleZ);
}

CImageComponent::CImageComponent(const CImageComponent& other)
    : IComponent(other), m_SourceTexture(other.m_SourceTexture), m_Color(other.m_Color), m_Material(other.m_Material),
      m_RaycastTarget(other.m_RaycastTarget), m_aRaycastPadding(other.m_aRaycastPadding), m_Maskable(other.m_Maskable),
      m_ImageType(other.m_ImageType), m_UseSpriteMesh(other.m_UseSpriteMesh), m_PreserveAspect(other.m_PreserveAspect),
      m_FillCenter(other.m_FillCenter), m_PixelsPerUnitMultiplier(other.m_PixelsPerUnitMultiplier),
      m_FillMethod(other.m_FillMethod), m_FillOrigin(other.m_FillOrigin), m_FillClockwise(other.m_FillClockwise),
      m_FillAmount(other.m_FillAmount), m_aBorder(other.m_aBorder), m_Runtime(other.m_Runtime)
{
}

CImageComponent& CImageComponent::operator=(const CImageComponent& other)
{
    if (this == &other)
    {
        return *this;
    }

    ReleaseOwnedResources();
    IComponent::operator=(other);
    m_SourceTexture = other.m_SourceTexture;
    m_Color = other.m_Color;
    m_Material = other.m_Material;
    m_RaycastTarget = other.m_RaycastTarget;
    m_aRaycastPadding = other.m_aRaycastPadding;
    m_Maskable = other.m_Maskable;
    m_ImageType = other.m_ImageType;
    m_UseSpriteMesh = other.m_UseSpriteMesh;
    m_PreserveAspect = other.m_PreserveAspect;
    m_FillCenter = other.m_FillCenter;
    m_PixelsPerUnitMultiplier = other.m_PixelsPerUnitMultiplier;
    m_FillMethod = other.m_FillMethod;
    m_FillOrigin = other.m_FillOrigin;
    m_FillClockwise = other.m_FillClockwise;
    m_FillAmount = other.m_FillAmount;
    m_aBorder = other.m_aBorder;
    m_Runtime = other.m_Runtime;
    return *this;
}

CImageComponent::~CImageComponent()
{
    ReleaseOwnedResources();
}

void CImageComponent::ReleaseOwnedResources()
{
    if (m_TextureLoaded && m_RuntimeTexture.id != 0)
    {
        UnloadTexture(m_RuntimeTexture);
        m_RuntimeTexture = {};
        m_TextureLoaded = false;
    }
    m_LoadedTexturePath.clear();
}

void CImageComponent::Serialize(nlohmann::json& json) const
{
    json["source_texture"] = m_SourceTexture;
    json["color"] = SerializeGuiColor(m_Color);
    json["material"] = m_Material;
    json["raycast_target"] = m_RaycastTarget;
    json["raycast_padding"] = m_aRaycastPadding;
    json["maskable"] = m_Maskable;
    json["image_type"] = static_cast<int>(m_ImageType);
    json["use_sprite_mesh"] = m_UseSpriteMesh;
    json["preserve_aspect"] = m_PreserveAspect;
    json["fill_center"] = m_FillCenter;
    json["pixels_per_unit_multiplier"] = m_PixelsPerUnitMultiplier;
    json["fill_method"] = static_cast<int>(m_FillMethod);
    json["fill_origin"] = m_FillOrigin;
    json["fill_clockwise"] = m_FillClockwise;
    json["fill_amount"] = m_FillAmount;
    json["border"] = m_aBorder;
}

void CImageComponent::Deserialize(const nlohmann::json& json)
{
    m_SourceTexture = json.value("source_texture", m_SourceTexture);
    DeserializeGuiColor(json, "color", m_Color);
    m_Material = json.value("material", m_Material);
    m_RaycastTarget = json.value("raycast_target", m_RaycastTarget);
    if (json.contains("raycast_padding") && json["raycast_padding"].is_array() && json["raycast_padding"].size() >= 4)
    {
        for (std::size_t paddingIndex = 0; paddingIndex < m_aRaycastPadding.size(); ++paddingIndex)
        {
            m_aRaycastPadding[paddingIndex] = json["raycast_padding"][paddingIndex].get<float>();
        }
    }
    m_Maskable = json.value("maskable", m_Maskable);
    DeserializeEnum(json, "image_type", EUiImageType::SIMPLE, EUiImageType::FILLED, m_ImageType);
    m_UseSpriteMesh = json.value("use_sprite_mesh", m_UseSpriteMesh);
    m_PreserveAspect = json.value("preserve_aspect", m_PreserveAspect);
    m_FillCenter = json.value("fill_center", m_FillCenter);
    m_PixelsPerUnitMultiplier = std::max(0.01f, json.value("pixels_per_unit_multiplier", m_PixelsPerUnitMultiplier));
    DeserializeEnum(json, "fill_method", EUiFillMethod::HORIZONTAL, EUiFillMethod::RADIAL_360, m_FillMethod);
    m_FillOrigin = std::clamp(json.value("fill_origin", m_FillOrigin), 0, 3);
    m_FillClockwise = json.value("fill_clockwise", m_FillClockwise);
    m_FillAmount = std::clamp(json.value("fill_amount", m_FillAmount), 0.0f, 1.0f);
    if (json.contains("border") && json["border"].is_array() && json["border"].size() >= 4)
    {
        for (std::size_t borderIndex = 0; borderIndex < m_aBorder.size(); ++borderIndex)
        {
            m_aBorder[borderIndex] = std::max(0.0f, json["border"][borderIndex].get<float>());
        }
    }
}

CPanelComponent::CPanelComponent(const CPanelComponent& other)
    : IComponent(other), m_BackgroundImage(other.m_BackgroundImage), m_BackgroundColor(other.m_BackgroundColor),
      m_RaycastTarget(other.m_RaycastTarget)
{
}

CPanelComponent& CPanelComponent::operator=(const CPanelComponent& other)
{
    if (this == &other)
    {
        return *this;
    }

    ReleaseOwnedResources();
    IComponent::operator=(other);
    m_BackgroundImage = other.m_BackgroundImage;
    m_BackgroundColor = other.m_BackgroundColor;
    m_RaycastTarget = other.m_RaycastTarget;
    return *this;
}

CPanelComponent::~CPanelComponent()
{
    ReleaseOwnedResources();
}

void CPanelComponent::ReleaseOwnedResources()
{
    if (m_TextureLoaded && m_RuntimeTexture.id != 0)
    {
        UnloadTexture(m_RuntimeTexture);
        m_RuntimeTexture = {};
        m_TextureLoaded = false;
    }
    m_LoadedTexturePath.clear();
}

void CPanelComponent::Serialize(nlohmann::json& json) const
{
    json["background_image"] = m_BackgroundImage;
    json["background_color"] = SerializeGuiColor(m_BackgroundColor);
    json["raycast_target"] = m_RaycastTarget;
}

void CPanelComponent::Deserialize(const nlohmann::json& json)
{
    if (json.contains("background_image") && json["background_image"].is_string())
    {
        m_BackgroundImage = json["background_image"].get<std::string>();
    }
    DeserializeGuiColor(json, "background_color", m_BackgroundColor);
    if (json.contains("raycast_target") && json["raycast_target"].is_boolean())
    {
        m_RaycastTarget = json["raycast_target"].get<bool>();
    }
}

void CButtonComponent::Serialize(nlohmann::json& json) const
{
    m_Selectable.Serialize(json);
    json["on_click"] = SerializeCalls(m_vOnClick);
}

void CButtonComponent::Deserialize(const nlohmann::json& json)
{
    m_Selectable.Deserialize(json);
    DeserializeCalls(json, "on_click", m_vOnClick);
}

void CButtonComponent::ForEachEntityReference(const std::function<void(int&)>& fnVisit)
{
    m_Selectable.ForEachEntityReference(fnVisit);
    VisitCalls(m_vOnClick, fnVisit);
}

namespace
{
    nlohmann::json SerializeLayoutPadding(const SUiLayoutPadding& padding)
    {
        return { { "left", padding.m_Left },
                 { "right", padding.m_Right },
                 { "top", padding.m_Top },
                 { "bottom", padding.m_Bottom } };
    }

    void DeserializeLayoutPadding(const nlohmann::json& json, const char* pKey, SUiLayoutPadding& outPadding)
    {
        if (!json.contains(pKey) || !json[pKey].is_object())
        {
            return;
        }
        const auto& padJson = json[pKey];
        outPadding.m_Left = padJson.value("left", outPadding.m_Left);
        outPadding.m_Right = padJson.value("right", outPadding.m_Right);
        outPadding.m_Top = padJson.value("top", outPadding.m_Top);
        outPadding.m_Bottom = padJson.value("bottom", outPadding.m_Bottom);
    }
} // anonymous

float CSliderComponent::GetNormalizedValue() const
{
    const float span = m_MaxValue - m_MinValue;
    if (std::abs(span) <= 1e-6f)
    {
        return 0.0f;
    }
    return std::clamp((m_Value - m_MinValue) / span, 0.0f, 1.0f);
}

void CSliderComponent::SetNormalizedValue(float normalized)
{
    m_Value = ClampValue(m_MinValue + std::clamp(normalized, 0.0f, 1.0f) * (m_MaxValue - m_MinValue));
}

float CSliderComponent::ClampValue(float value) const
{
    float clamped = std::clamp(value, std::min(m_MinValue, m_MaxValue), std::max(m_MinValue, m_MaxValue));
    if (m_WholeNumbers)
    {
        clamped = std::round(clamped);
    }
    return clamped;
}

void CSliderComponent::Serialize(nlohmann::json& json) const
{
    m_Selectable.Serialize(json);
    json["fill_rect"] = m_FillRectId;
    json["handle_rect"] = m_HandleRectId;
    json["direction"] = static_cast<int>(m_Direction);
    json["min_value"] = m_MinValue;
    json["max_value"] = m_MaxValue;
    json["whole_numbers"] = m_WholeNumbers;
    json["value"] = m_Value;
    json["on_value_changed"] = SerializeCalls(m_vOnValueChanged);
}

void CSliderComponent::Deserialize(const nlohmann::json& json)
{
    m_Selectable.Deserialize(json);
    m_FillRectId = json.value("fill_rect", m_FillRectId);
    m_HandleRectId = json.value("handle_rect", m_HandleRectId);
    DeserializeEnum(json, "direction", EUiSliderDirection::LEFT_TO_RIGHT, EUiSliderDirection::TOP_TO_BOTTOM,
                    m_Direction);
    m_MinValue = json.value("min_value", m_MinValue);
    m_MaxValue = json.value("max_value", m_MaxValue);
    m_WholeNumbers = json.value("whole_numbers", m_WholeNumbers);
    m_Value = ClampValue(json.value("value", m_Value));
    DeserializeCalls(json, "on_value_changed", m_vOnValueChanged);
}

void CSliderComponent::ForEachEntityReference(const std::function<void(int&)>& fnVisit)
{
    m_Selectable.ForEachEntityReference(fnVisit);
    fnVisit(m_FillRectId);
    fnVisit(m_HandleRectId);
    VisitCalls(m_vOnValueChanged, fnVisit);
}

void CInputFieldComponent::Serialize(nlohmann::json& json) const
{
    m_Selectable.Serialize(json);
    json["text_component"] = m_TextId;
    json["placeholder"] = m_PlaceholderId;
    json["text"] = m_Text;
    json["character_limit"] = m_CharacterLimit;
    json["content_type"] = static_cast<int>(m_ContentType);
    json["line_type"] = static_cast<int>(m_LineType);
    json["caret_blink_rate"] = m_CaretBlinkRate;
    json["caret_width"] = m_CaretWidth;
    json["custom_caret_color"] = m_CustomCaretColor;
    json["caret_color"] = SerializeGuiColor(m_CaretColor);
    json["selection_color"] = SerializeGuiColor(m_SelectionColor);
    json["read_only"] = m_ReadOnly;
    json["on_value_changed"] = SerializeCalls(m_vOnValueChanged);
    json["on_submit"] = SerializeCalls(m_vOnSubmit);
    json["on_end_edit"] = SerializeCalls(m_vOnEndEdit);
}

void CInputFieldComponent::Deserialize(const nlohmann::json& json)
{
    m_Selectable.Deserialize(json);
    m_TextId = json.value("text_component", m_TextId);
    m_PlaceholderId = json.value("placeholder", m_PlaceholderId);
    m_Text = json.value("text", m_Text);
    m_CharacterLimit = std::max(0, json.value("character_limit", m_CharacterLimit));
    DeserializeEnum(json, "content_type", EUiInputContentType::STANDARD, EUiInputContentType::PIN, m_ContentType);
    DeserializeEnum(json, "line_type", EUiInputLineType::SINGLE_LINE, EUiInputLineType::MULTI_LINE_NEWLINE, m_LineType);
    m_CaretBlinkRate = std::max(0.0f, json.value("caret_blink_rate", m_CaretBlinkRate));
    m_CaretWidth = std::max(1, json.value("caret_width", m_CaretWidth));
    m_CustomCaretColor = json.value("custom_caret_color", m_CustomCaretColor);
    DeserializeGuiColor(json, "caret_color", m_CaretColor);
    DeserializeGuiColor(json, "selection_color", m_SelectionColor);
    m_ReadOnly = json.value("read_only", m_ReadOnly);
    DeserializeCalls(json, "on_value_changed", m_vOnValueChanged);
    DeserializeCalls(json, "on_submit", m_vOnSubmit);
    DeserializeCalls(json, "on_end_edit", m_vOnEndEdit);
}

void CInputFieldComponent::ForEachEntityReference(const std::function<void(int&)>& fnVisit)
{
    m_Selectable.ForEachEntityReference(fnVisit);
    fnVisit(m_TextId);
    fnVisit(m_PlaceholderId);
    VisitCalls(m_vOnValueChanged, fnVisit);
    VisitCalls(m_vOnSubmit, fnVisit);
    VisitCalls(m_vOnEndEdit, fnVisit);
}

int CDropdownComponent::ClampValue(int value) const
{
    return std::clamp(value, 0, std::max(0, static_cast<int>(m_vOptions.size()) - 1));
}

void CDropdownComponent::Serialize(nlohmann::json& json) const
{
    m_Selectable.Serialize(json);
    json["template"] = m_TemplateId;
    json["caption_text"] = m_CaptionTextId;
    json["caption_image"] = m_CaptionImageId;
    json["item_text"] = m_ItemTextId;
    json["item_image"] = m_ItemImageId;
    json["value"] = m_Value;
    json["options"] = nlohmann::json::array();
    for (const SUiDropdownOption& option : m_vOptions)
    {
        json["options"].push_back({ { "text", option.m_Text }, { "sprite", option.m_Sprite } });
    }
    json["on_value_changed"] = SerializeCalls(m_vOnValueChanged);
}

void CDropdownComponent::Deserialize(const nlohmann::json& json)
{
    m_Selectable.Deserialize(json);
    m_TemplateId = json.value("template", m_TemplateId);
    m_CaptionTextId = json.value("caption_text", m_CaptionTextId);
    m_CaptionImageId = json.value("caption_image", m_CaptionImageId);
    m_ItemTextId = json.value("item_text", m_ItemTextId);
    m_ItemImageId = json.value("item_image", m_ItemImageId);
    if (const auto options = json.find("options"); options != json.end() && options->is_array())
    {
        m_vOptions.clear();
        for (const nlohmann::json& option : *options)
        {
            if (option.is_object())
            {
                m_vOptions.push_back({ option.value("text", ""), option.value("sprite", "") });
            }
        }
    }
    m_Value = ClampValue(json.value("value", m_Value));
    DeserializeCalls(json, "on_value_changed", m_vOnValueChanged);
}

void CDropdownComponent::ForEachEntityReference(const std::function<void(int&)>& fnVisit)
{
    m_Selectable.ForEachEntityReference(fnVisit);
    fnVisit(m_TemplateId);
    fnVisit(m_CaptionTextId);
    fnVisit(m_CaptionImageId);
    fnVisit(m_ItemTextId);
    fnVisit(m_ItemImageId);
    VisitCalls(m_vOnValueChanged, fnVisit);
}

void CToggleComponent::Serialize(nlohmann::json& json) const
{
    m_Selectable.Serialize(json);
    json["is_on"] = m_IsOn;
    json["toggle_transition"] = static_cast<int>(m_ToggleTransition);
    json["graphic"] = m_GraphicId;
    json["group"] = m_GroupId;
    json["on_value_changed"] = SerializeCalls(m_vOnValueChanged);
}

void CToggleComponent::Deserialize(const nlohmann::json& json)
{
    m_Selectable.Deserialize(json);
    m_IsOn = json.value("is_on", m_IsOn);
    DeserializeEnum(json, "toggle_transition", EUiToggleTransition::NONE, EUiToggleTransition::FADE,
                    m_ToggleTransition);
    m_GraphicId = json.value("graphic", m_GraphicId);
    m_GroupId = json.value("group", m_GroupId);
    DeserializeCalls(json, "on_value_changed", m_vOnValueChanged);
}

void CToggleComponent::ForEachEntityReference(const std::function<void(int&)>& fnVisit)
{
    m_Selectable.ForEachEntityReference(fnVisit);
    fnVisit(m_GraphicId);
    fnVisit(m_GroupId);
    VisitCalls(m_vOnValueChanged, fnVisit);
}

float CProgressBarComponent::GetNormalizedValue() const
{
    const float span = m_MaxValue - m_MinValue;
    if (std::abs(span) <= 1e-6f)
    {
        return 0.0f;
    }
    return std::clamp((m_Value - m_MinValue) / span, 0.0f, 1.0f);
}

void CProgressBarComponent::Serialize(nlohmann::json& json) const
{
    json["raycast_target"] = m_RaycastTarget;
    json["direction"] = static_cast<int>(m_Direction);
    json["min_value"] = m_MinValue;
    json["max_value"] = m_MaxValue;
    json["value"] = m_Value;
    json["show_percentage_text"] = m_ShowPercentageText;
    json["background_color"] = SerializeGuiColor(m_BackgroundColor);
    json["fill_color"] = SerializeGuiColor(m_FillColor);
    json["border_color"] = SerializeGuiColor(m_BorderColor);
    json["text_color"] = SerializeGuiColor(m_TextColor);
}

void CProgressBarComponent::Deserialize(const nlohmann::json& json)
{
    m_RaycastTarget = json.value("raycast_target", m_RaycastTarget);
    if (json.contains("direction") && json["direction"].is_number_integer())
    {
        const int dir = json["direction"].get<int>();
        if (dir >= static_cast<int>(EUiSliderDirection::LEFT_TO_RIGHT) &&
            dir <= static_cast<int>(EUiSliderDirection::TOP_TO_BOTTOM))
        {
            m_Direction = static_cast<EUiSliderDirection>(dir);
        }
    }
    m_MinValue = json.value("min_value", m_MinValue);
    m_MaxValue = json.value("max_value", m_MaxValue);
    m_Value = json.value("value", m_Value);
    m_ShowPercentageText = json.value("show_percentage_text", m_ShowPercentageText);
    DeserializeGuiColor(json, "background_color", m_BackgroundColor);
    DeserializeGuiColor(json, "fill_color", m_FillColor);
    DeserializeGuiColor(json, "border_color", m_BorderColor);
    DeserializeGuiColor(json, "text_color", m_TextColor);
}

void CScrollViewComponent::Serialize(nlohmann::json& json) const
{
    json["raycast_target"] = m_RaycastTarget;
    json["horizontal"] = m_Horizontal;
    json["vertical"] = m_Vertical;
    json["scroll_sensitivity"] = m_ScrollSensitivity;
    json["content_size"] = { m_ContentSize.x, m_ContentSize.y };
    json["normalized_position"] = { m_NormalizedPosition.x, m_NormalizedPosition.y };
    json["scroll_offset"] = { m_ScrollOffset.x, m_ScrollOffset.y };
    json["show_horizontal_scrollbar"] = m_ShowHorizontalScrollbar;
    json["show_vertical_scrollbar"] = m_ShowVerticalScrollbar;
    json["background_color"] = SerializeGuiColor(m_BackgroundColor);
    json["scrollbar_track_color"] = SerializeGuiColor(m_ScrollbarTrackColor);
    json["scrollbar_thumb_color"] = SerializeGuiColor(m_ScrollbarThumbColor);
    json["content"] = m_ContentEntityId;
}

void CScrollViewComponent::Deserialize(const nlohmann::json& json)
{
    m_RaycastTarget = json.value("raycast_target", m_RaycastTarget);
    m_Horizontal = json.value("horizontal", m_Horizontal);
    m_Vertical = json.value("vertical", m_Vertical);
    m_ScrollSensitivity = json.value("scroll_sensitivity", m_ScrollSensitivity);
    if (json.contains("content_size") && json["content_size"].is_array() && json["content_size"].size() >= 2)
    {
        m_ContentSize = { json["content_size"][0].get<float>(), json["content_size"][1].get<float>() };
    }
    if (json.contains("normalized_position") && json["normalized_position"].is_array() &&
        json["normalized_position"].size() >= 2)
    {
        m_NormalizedPosition = { std::clamp(json["normalized_position"][0].get<float>(), 0.0f, 1.0f),
                                 std::clamp(json["normalized_position"][1].get<float>(), 0.0f, 1.0f) };
    }
    if (json.contains("scroll_offset") && json["scroll_offset"].is_array() && json["scroll_offset"].size() >= 2)
    {
        m_ScrollOffset = { json["scroll_offset"][0].get<float>(), json["scroll_offset"][1].get<float>() };
    }
    m_ShowHorizontalScrollbar = json.value("show_horizontal_scrollbar", m_ShowHorizontalScrollbar);
    m_ShowVerticalScrollbar = json.value("show_vertical_scrollbar", m_ShowVerticalScrollbar);
    DeserializeGuiColor(json, "background_color", m_BackgroundColor);
    DeserializeGuiColor(json, "scrollbar_track_color", m_ScrollbarTrackColor);
    DeserializeGuiColor(json, "scrollbar_thumb_color", m_ScrollbarThumbColor);
    m_ContentEntityId = json.value("content", m_ContentEntityId);
}

void CScrollViewComponent::ForEachEntityReference(const std::function<void(int&)>& fnVisit)
{
    fnVisit(m_ContentEntityId);
}

void CHorizontalLayoutComponent::Serialize(nlohmann::json& json) const
{
    json["padding"] = SerializeLayoutPadding(m_Padding);
    json["spacing"] = m_Spacing;
    json["child_alignment"] = static_cast<int>(m_ChildAlignment);
    json["reverse_arrangement"] = m_ReverseArrangement;
    json["child_control_width"] = m_ChildControlWidth;
    json["child_control_height"] = m_ChildControlHeight;
    json["child_scale_width"] = m_ChildScaleWidth;
    json["child_scale_height"] = m_ChildScaleHeight;
    json["child_force_expand_width"] = m_ChildForceExpandWidth;
    json["child_force_expand_height"] = m_ChildForceExpandHeight;
}

void CHorizontalLayoutComponent::Deserialize(const nlohmann::json& json)
{
    DeserializeLayoutPadding(json, "padding", m_Padding);
    m_Spacing = json.value("spacing", m_Spacing);
    if (json.contains("child_alignment") && json["child_alignment"].is_number_integer())
    {
        const int align = json["child_alignment"].get<int>();
        if (align >= static_cast<int>(EUiLayoutChildAlignment::UPPER_LEFT) &&
            align <= static_cast<int>(EUiLayoutChildAlignment::LOWER_RIGHT))
        {
            m_ChildAlignment = static_cast<EUiLayoutChildAlignment>(align);
        }
    }
    m_ReverseArrangement = json.value("reverse_arrangement", m_ReverseArrangement);
    m_ChildControlWidth = json.value("child_control_width", m_ChildControlWidth);
    m_ChildControlHeight = json.value("child_control_height", m_ChildControlHeight);
    m_ChildScaleWidth = json.value("child_scale_width", m_ChildScaleWidth);
    m_ChildScaleHeight = json.value("child_scale_height", m_ChildScaleHeight);
    m_ChildForceExpandWidth = json.value("child_force_expand_width", m_ChildForceExpandWidth);
    m_ChildForceExpandHeight = json.value("child_force_expand_height", m_ChildForceExpandHeight);
}

void CVerticalLayoutComponent::Serialize(nlohmann::json& json) const
{
    json["padding"] = SerializeLayoutPadding(m_Padding);
    json["spacing"] = m_Spacing;
    json["child_alignment"] = static_cast<int>(m_ChildAlignment);
    json["reverse_arrangement"] = m_ReverseArrangement;
    json["child_control_width"] = m_ChildControlWidth;
    json["child_control_height"] = m_ChildControlHeight;
    json["child_scale_width"] = m_ChildScaleWidth;
    json["child_scale_height"] = m_ChildScaleHeight;
    json["child_force_expand_width"] = m_ChildForceExpandWidth;
    json["child_force_expand_height"] = m_ChildForceExpandHeight;
}

void CVerticalLayoutComponent::Deserialize(const nlohmann::json& json)
{
    DeserializeLayoutPadding(json, "padding", m_Padding);
    m_Spacing = json.value("spacing", m_Spacing);
    if (json.contains("child_alignment") && json["child_alignment"].is_number_integer())
    {
        const int align = json["child_alignment"].get<int>();
        if (align >= static_cast<int>(EUiLayoutChildAlignment::UPPER_LEFT) &&
            align <= static_cast<int>(EUiLayoutChildAlignment::LOWER_RIGHT))
        {
            m_ChildAlignment = static_cast<EUiLayoutChildAlignment>(align);
        }
    }
    m_ReverseArrangement = json.value("reverse_arrangement", m_ReverseArrangement);
    m_ChildControlWidth = json.value("child_control_width", m_ChildControlWidth);
    m_ChildControlHeight = json.value("child_control_height", m_ChildControlHeight);
    m_ChildScaleWidth = json.value("child_scale_width", m_ChildScaleWidth);
    m_ChildScaleHeight = json.value("child_scale_height", m_ChildScaleHeight);
    m_ChildForceExpandWidth = json.value("child_force_expand_width", m_ChildForceExpandWidth);
    m_ChildForceExpandHeight = json.value("child_force_expand_height", m_ChildForceExpandHeight);
}

void CCanvasGroupComponent::Serialize(nlohmann::json& json) const
{
    json["alpha"] = m_Alpha;
    json["interactable"] = m_Interactable;
    json["blocks_raycasts"] = m_BlocksRaycasts;
    json["ignore_parent_groups"] = m_IgnoreParentGroups;
}

void CCanvasGroupComponent::Deserialize(const nlohmann::json& json)
{
    if (json.contains("alpha") && json["alpha"].is_number())
    {
        m_Alpha = std::clamp(json["alpha"].get<float>(), 0.0f, 1.0f);
    }
    m_Interactable = json.value("interactable", m_Interactable);
    m_BlocksRaycasts = json.value("blocks_raycasts", m_BlocksRaycasts);
    m_IgnoreParentGroups = json.value("ignore_parent_groups", m_IgnoreParentGroups);
}

void CGridLayoutComponent::Serialize(nlohmann::json& json) const
{
    json["padding"] = SerializeLayoutPadding(m_Padding);
    json["cell_size"] = { m_CellSize.x, m_CellSize.y };
    json["spacing"] = { m_Spacing.x, m_Spacing.y };
    json["start_corner"] = static_cast<int>(m_StartCorner);
    json["start_axis"] = static_cast<int>(m_StartAxis);
    json["child_alignment"] = static_cast<int>(m_ChildAlignment);
    json["constraint"] = static_cast<int>(m_Constraint);
    json["constraint_count"] = m_ConstraintCount;
}

void CGridLayoutComponent::Deserialize(const nlohmann::json& json)
{
    DeserializeLayoutPadding(json, "padding", m_Padding);
    if (json.contains("cell_size") && json["cell_size"].is_array() && json["cell_size"].size() >= 2)
    {
        m_CellSize = { std::max(1.0f, json["cell_size"][0].get<float>()),
                       std::max(1.0f, json["cell_size"][1].get<float>()) };
    }
    if (json.contains("spacing") && json["spacing"].is_array() && json["spacing"].size() >= 2)
    {
        m_Spacing = { json["spacing"][0].get<float>(), json["spacing"][1].get<float>() };
    }
    if (json.contains("start_corner") && json["start_corner"].is_number_integer())
    {
        const int corner = json["start_corner"].get<int>();
        if (corner >= static_cast<int>(EUiGridStartCorner::UPPER_LEFT) &&
            corner <= static_cast<int>(EUiGridStartCorner::LOWER_RIGHT))
        {
            m_StartCorner = static_cast<EUiGridStartCorner>(corner);
        }
    }
    if (json.contains("start_axis") && json["start_axis"].is_number_integer())
    {
        const int axis = json["start_axis"].get<int>();
        if (axis >= static_cast<int>(EUiGridStartAxis::HORIZONTAL) &&
            axis <= static_cast<int>(EUiGridStartAxis::VERTICAL))
        {
            m_StartAxis = static_cast<EUiGridStartAxis>(axis);
        }
    }
    if (json.contains("child_alignment") && json["child_alignment"].is_number_integer())
    {
        const int align = json["child_alignment"].get<int>();
        if (align >= static_cast<int>(EUiLayoutChildAlignment::UPPER_LEFT) &&
            align <= static_cast<int>(EUiLayoutChildAlignment::LOWER_RIGHT))
        {
            m_ChildAlignment = static_cast<EUiLayoutChildAlignment>(align);
        }
    }
    if (json.contains("constraint") && json["constraint"].is_number_integer())
    {
        const int constraint = json["constraint"].get<int>();
        if (constraint >= static_cast<int>(EUiGridConstraint::FLEXIBLE) &&
            constraint <= static_cast<int>(EUiGridConstraint::FIXED_ROW_COUNT))
        {
            m_Constraint = static_cast<EUiGridConstraint>(constraint);
        }
    }
    m_ConstraintCount = std::max(1, json.value("constraint_count", m_ConstraintCount));
}

float CCanvasScalerComponent::ComputeScale(const Vec2& screenSize) const
{
    switch (m_ScaleMode)
    {
        case ECanvasScaleMode::CONSTANT_PIXEL_SIZE:
            return std::max(0.001f, m_ScaleFactor);
        case ECanvasScaleMode::SCALE_WITH_SCREEN_SIZE:
        {
            const float scaleWidth = std::max(0.001f, screenSize.x / std::max(1.0f, m_ReferenceResolution.x));
            const float scaleHeight = std::max(0.001f, screenSize.y / std::max(1.0f, m_ReferenceResolution.y));
            switch (m_ScreenMatchMode)
            {
                case ECanvasScreenMatchMode::MATCH_WIDTH_OR_HEIGHT:
                {
                    const float match = std::clamp(m_MatchWidthOrHeight, 0.0f, 1.0f);
                    return std::exp2(std::log2(scaleWidth) * (1.0f - match) + std::log2(scaleHeight) * match);
                }
                case ECanvasScreenMatchMode::EXPAND:
                    return std::min(scaleWidth, scaleHeight);
                case ECanvasScreenMatchMode::SHRINK:
                    return std::max(scaleWidth, scaleHeight);
            }
            return 1.0f;
        }
        case ECanvasScaleMode::CONSTANT_PHYSICAL_SIZE:
        {
            static constexpr float A_UNITS_PER_INCH[5] = { 2.54f, 25.4f, 1.0f, 72.0f, 6.0f };
            const float targetDpi = A_UNITS_PER_INCH[static_cast<int>(m_PhysicalUnit)];
            return std::max(0.001f, std::max(1.0f, m_FallbackScreenDpi) / targetDpi);
        }
    }
    return 1.0f;
}

void CCanvasScalerComponent::Serialize(nlohmann::json& json) const
{
    json["ui_scale_mode"] = static_cast<int>(m_ScaleMode);
    json["scale_factor"] = m_ScaleFactor;
    json["reference_resolution"] = { m_ReferenceResolution.x, m_ReferenceResolution.y };
    json["screen_match_mode"] = static_cast<int>(m_ScreenMatchMode);
    json["match_width_or_height"] = m_MatchWidthOrHeight;
    json["reference_pixels_per_unit"] = m_ReferencePixelsPerUnit;
    json["physical_unit"] = static_cast<int>(m_PhysicalUnit);
    json["fallback_screen_dpi"] = m_FallbackScreenDpi;
    json["default_sprite_dpi"] = m_DefaultSpriteDpi;
    json["dynamic_pixels_per_unit"] = m_DynamicPixelsPerUnit;
}

void CCanvasScalerComponent::Deserialize(const nlohmann::json& json)
{
    DeserializeEnum(json, "ui_scale_mode", ECanvasScaleMode::CONSTANT_PIXEL_SIZE,
                    ECanvasScaleMode::CONSTANT_PHYSICAL_SIZE, m_ScaleMode);
    m_ScaleFactor = std::max(0.01f, json.value("scale_factor", m_ScaleFactor));
    DeserializeVec2(json, "reference_resolution", m_ReferenceResolution);
    DeserializeEnum(json, "screen_match_mode", ECanvasScreenMatchMode::MATCH_WIDTH_OR_HEIGHT,
                    ECanvasScreenMatchMode::SHRINK, m_ScreenMatchMode);
    m_MatchWidthOrHeight = std::clamp(json.value("match_width_or_height", m_MatchWidthOrHeight), 0.0f, 1.0f);
    m_ReferencePixelsPerUnit = json.value("reference_pixels_per_unit", m_ReferencePixelsPerUnit);
    DeserializeEnum(json, "physical_unit", ECanvasPhysicalUnit::CENTIMETERS, ECanvasPhysicalUnit::PICAS,
                    m_PhysicalUnit);
    m_FallbackScreenDpi = json.value("fallback_screen_dpi", m_FallbackScreenDpi);
    m_DefaultSpriteDpi = json.value("default_sprite_dpi", m_DefaultSpriteDpi);
    m_DynamicPixelsPerUnit = json.value("dynamic_pixels_per_unit", m_DynamicPixelsPerUnit);
}

void CGraphicRaycasterComponent::Serialize(nlohmann::json& json) const
{
    json["ignore_reversed_graphics"] = m_IgnoreReversedGraphics;
    json["blocking_objects"] = static_cast<int>(m_BlockingObjects);
    json["blocking_mask"] = m_BlockingMask;
}

void CGraphicRaycasterComponent::Deserialize(const nlohmann::json& json)
{
    m_IgnoreReversedGraphics = json.value("ignore_reversed_graphics", m_IgnoreReversedGraphics);
    DeserializeEnum(json, "blocking_objects", EUiBlockingObjects::NONE, EUiBlockingObjects::ALL, m_BlockingObjects);
    m_BlockingMask = json.value("blocking_mask", m_BlockingMask);
}

void CMaskComponent::Serialize(nlohmann::json& json) const
{
    json["show_mask_graphic"] = m_ShowMaskGraphic;
}

void CMaskComponent::Deserialize(const nlohmann::json& json)
{
    m_ShowMaskGraphic = json.value("show_mask_graphic", m_ShowMaskGraphic);
}

void CRectMask2DComponent::Serialize(nlohmann::json& json) const
{
    json["padding"] = m_aPadding;
    json["softness"] = m_aSoftness;
}

void CRectMask2DComponent::Deserialize(const nlohmann::json& json)
{
    if (json.contains("padding") && json["padding"].is_array() && json["padding"].size() >= m_aPadding.size())
    {
        for (std::size_t paddingIndex = 0; paddingIndex < m_aPadding.size(); ++paddingIndex)
        {
            m_aPadding[paddingIndex] = json["padding"][paddingIndex].get<float>();
        }
    }
    if (json.contains("softness") && json["softness"].is_array() && json["softness"].size() >= m_aSoftness.size())
    {
        for (std::size_t softnessIndex = 0; softnessIndex < m_aSoftness.size(); ++softnessIndex)
        {
            m_aSoftness[softnessIndex] = std::max(0, json["softness"][softnessIndex].get<int>());
        }
    }
}

void CAspectRatioFitterComponent::Serialize(nlohmann::json& json) const
{
    json["aspect_mode"] = static_cast<int>(m_AspectMode);
    json["aspect_ratio"] = m_AspectRatio;
}

void CAspectRatioFitterComponent::Deserialize(const nlohmann::json& json)
{
    DeserializeEnum(json, "aspect_mode", EUiAspectMode::NONE, EUiAspectMode::ENVELOPE_PARENT, m_AspectMode);
    m_AspectRatio = std::clamp(json.value("aspect_ratio", m_AspectRatio), 0.001f, 1000.0f);
}

void CContentSizeFitterComponent::Serialize(nlohmann::json& json) const
{
    json["horizontal_fit"] = static_cast<int>(m_HorizontalFit);
    json["vertical_fit"] = static_cast<int>(m_VerticalFit);
}

void CContentSizeFitterComponent::Deserialize(const nlohmann::json& json)
{
    DeserializeEnum(json, "horizontal_fit", EUiFitMode::UNCONSTRAINED, EUiFitMode::PREFERRED_SIZE, m_HorizontalFit);
    DeserializeEnum(json, "vertical_fit", EUiFitMode::UNCONSTRAINED, EUiFitMode::PREFERRED_SIZE, m_VerticalFit);
}

void CLayoutElementComponent::Serialize(nlohmann::json& json) const
{
    json["ignore_layout"] = m_IgnoreLayout;
    json["min_width"] = m_MinWidth;
    json["min_height"] = m_MinHeight;
    json["preferred_width"] = m_PreferredWidth;
    json["preferred_height"] = m_PreferredHeight;
    json["flexible_width"] = m_FlexibleWidth;
    json["flexible_height"] = m_FlexibleHeight;
    json["layout_priority"] = m_LayoutPriority;
}

void CLayoutElementComponent::Deserialize(const nlohmann::json& json)
{
    m_IgnoreLayout = json.value("ignore_layout", m_IgnoreLayout);
    m_MinWidth = json.value("min_width", m_MinWidth);
    m_MinHeight = json.value("min_height", m_MinHeight);
    m_PreferredWidth = json.value("preferred_width", m_PreferredWidth);
    m_PreferredHeight = json.value("preferred_height", m_PreferredHeight);
    m_FlexibleWidth = json.value("flexible_width", m_FlexibleWidth);
    m_FlexibleHeight = json.value("flexible_height", m_FlexibleHeight);
    m_LayoutPriority = json.value("layout_priority", m_LayoutPriority);
}

void CShadowComponent::Serialize(nlohmann::json& json) const
{
    json["effect_color"] = SerializeGuiColor(m_EffectColor);
    json["effect_distance"] = { m_EffectDistance.x, m_EffectDistance.y };
    json["use_graphic_alpha"] = m_UseGraphicAlpha;
}

void CShadowComponent::Deserialize(const nlohmann::json& json)
{
    DeserializeGuiColor(json, "effect_color", m_EffectColor);
    DeserializeVec2(json, "effect_distance", m_EffectDistance);
    m_UseGraphicAlpha = json.value("use_graphic_alpha", m_UseGraphicAlpha);
}

void COutlineComponent::Serialize(nlohmann::json& json) const
{
    json["effect_color"] = SerializeGuiColor(m_EffectColor);
    json["effect_distance"] = { m_EffectDistance.x, m_EffectDistance.y };
    json["use_graphic_alpha"] = m_UseGraphicAlpha;
}

void COutlineComponent::Deserialize(const nlohmann::json& json)
{
    DeserializeGuiColor(json, "effect_color", m_EffectColor);
    DeserializeVec2(json, "effect_distance", m_EffectDistance);
    m_UseGraphicAlpha = json.value("use_graphic_alpha", m_UseGraphicAlpha);
}

void CToggleGroupComponent::Serialize(nlohmann::json& json) const
{
    json["allow_switch_off"] = m_AllowSwitchOff;
}

void CToggleGroupComponent::Deserialize(const nlohmann::json& json)
{
    m_AllowSwitchOff = json.value("allow_switch_off", m_AllowSwitchOff);
}

void CEventTriggerComponent::Serialize(nlohmann::json& json) const
{
    nlohmann::json entries = nlohmann::json::array();
    for (const SUiEventTriggerEntry& entry : m_vEntries)
    {
        entries.push_back(
            { { "event", static_cast<int>(entry.m_Event) }, { "calls", SerializeCalls(entry.m_vCalls) } });
    }
    json["entries"] = entries;
}

void CEventTriggerComponent::Deserialize(const nlohmann::json& json)
{
    m_vEntries.clear();
    if (!json.contains("entries") || !json["entries"].is_array())
    {
        return;
    }
    for (const nlohmann::json& entryJson : json["entries"])
    {
        if (!entryJson.is_object())
        {
            continue;
        }
        SUiEventTriggerEntry entry;
        DeserializeEnum(entryJson, "event", EUiEventType::POINTER_ENTER, EUiEventType::CANCEL, entry.m_Event);
        DeserializeCalls(entryJson, "calls", entry.m_vCalls);
        m_vEntries.push_back(entry);
    }
}

void CEventTriggerComponent::ForEachEntityReference(const std::function<void(int&)>& fnVisit)
{
    for (SUiEventTriggerEntry& entry : m_vEntries)
    {
        VisitCalls(entry.m_vCalls, fnVisit);
    }
}

void CComponentManager::Deserialize(const nlohmann::json& json, const CComponentFactoryRegistry& factories)
{
    if (!json.contains("components"))
    {
        return;
    }

    m_vComponents.clear();
    m_apFastLookup.fill(nullptr);
    for (const auto& compJson : json["components"])
    {
        const std::string typeName = compJson["type"];
        const bool compEnabled = compJson.value("enabled", true);

        std::shared_ptr<IComponent> pComp = factories.Create(typeName);
        if (typeName == "Text" && compJson.contains("data") && compJson["data"].contains("thickness"))
        {
            pComp = std::make_shared<CText3DComponent>();
        }
        if (!pComp)
        {
            TraceLog(
                LogLevel::Warn, "COMPONENT",
                TextFormat("Dropping component '%s': no factory is registered for this type name.", typeName.c_str()));
            continue;
        }

        if (compJson.contains("data"))
        {
            pComp->Deserialize(compJson["data"]);
        }
        pComp->m_Enabled = compEnabled;
        m_vComponents.push_back(pComp);
    }

    RebuildFastLookup();
}

CScriptComponent* CComponentManager::GetScript()
{
    return GetFastComponent<CScriptComponent>(COMPONENT_SCRIPT);
}

std::shared_ptr<IComponent> CComponentManager::CloneComponent(const IComponent& component)
{
    std::shared_ptr<IComponent> pCloned;
    switch (component.GetType())
    {
        case COMPONENT_TRANSFORM:
            pCloned = std::make_shared<CTransformComponent>(*static_cast<const CTransformComponent*>(&component));
            break;

        case COMPONENT_MESH:
            pCloned = std::make_shared<CMeshComponent>(*static_cast<const CMeshComponent*>(&component));
            break;

        case COMPONENT_LIGHT:
            pCloned = std::make_shared<CLightComponent>(*static_cast<const CLightComponent*>(&component));
            break;

        case COMPONENT_MATERIAL:
            pCloned = std::make_shared<CMaterialComponent>(*static_cast<const CMaterialComponent*>(&component));
            break;

        case COMPONENT_COLLISION:
            pCloned = std::make_shared<CCollisionComponent>(*static_cast<const CCollisionComponent*>(&component));
            break;

        case COMPONENT_RIGIDBODY:
            pCloned = std::make_shared<CRigidbodyComponent>(*static_cast<const CRigidbodyComponent*>(&component));
            break;

        case COMPONENT_CAMERA:
            pCloned = std::make_shared<CCameraComponent>(*static_cast<const CCameraComponent*>(&component));
            break;

        case COMPONENT_SCRIPT:
            pCloned = std::make_shared<CScriptComponent>(*static_cast<const CScriptComponent*>(&component));
            break;

        case COMPONENT_TEXT:
            pCloned = std::make_shared<CTextComponent>(*static_cast<const CTextComponent*>(&component));
            break;

        case COMPONENT_UI_RECT_TRANSFORM:
            pCloned =
                std::make_shared<CUiRectTransformComponent>(*static_cast<const CUiRectTransformComponent*>(&component));
            break;

        case COMPONENT_CANVAS:
            pCloned = std::make_shared<CCanvasComponent>(*static_cast<const CCanvasComponent*>(&component));
            break;

        case COMPONENT_IMAGE:
            pCloned = std::make_shared<CImageComponent>(*static_cast<const CImageComponent*>(&component));
            break;

        case COMPONENT_PANEL:
            pCloned = std::make_shared<CPanelComponent>(*static_cast<const CPanelComponent*>(&component));
            break;

        case COMPONENT_BUTTON:
            pCloned = std::make_shared<CButtonComponent>(*static_cast<const CButtonComponent*>(&component));
            break;

        case COMPONENT_SLIDER:
            pCloned = std::make_shared<CSliderComponent>(*static_cast<const CSliderComponent*>(&component));
            break;

        case COMPONENT_TOGGLE:
            pCloned = std::make_shared<CToggleComponent>(*static_cast<const CToggleComponent*>(&component));
            break;

        case COMPONENT_INPUT_FIELD:
            pCloned = std::make_shared<CInputFieldComponent>(*static_cast<const CInputFieldComponent*>(&component));
            break;

        case COMPONENT_DROPDOWN:
            pCloned = std::make_shared<CDropdownComponent>(*static_cast<const CDropdownComponent*>(&component));
            break;

        case COMPONENT_PROGRESS_BAR:
            pCloned = std::make_shared<CProgressBarComponent>(*static_cast<const CProgressBarComponent*>(&component));
            break;

        case COMPONENT_SCROLL_VIEW:
            pCloned = std::make_shared<CScrollViewComponent>(*static_cast<const CScrollViewComponent*>(&component));
            break;

        case COMPONENT_HORIZONTAL_LAYOUT:
            pCloned = std::make_shared<CHorizontalLayoutComponent>(
                *static_cast<const CHorizontalLayoutComponent*>(&component));
            break;

        case COMPONENT_VERTICAL_LAYOUT:
            pCloned =
                std::make_shared<CVerticalLayoutComponent>(*static_cast<const CVerticalLayoutComponent*>(&component));
            break;

        case COMPONENT_GRID_LAYOUT:
            pCloned = std::make_shared<CGridLayoutComponent>(*static_cast<const CGridLayoutComponent*>(&component));
            break;

        case COMPONENT_CANVAS_GROUP:
            pCloned = std::make_shared<CCanvasGroupComponent>(*static_cast<const CCanvasGroupComponent*>(&component));
            break;

        case COMPONENT_CANVAS_SCALER:
            pCloned = std::make_shared<CCanvasScalerComponent>(*static_cast<const CCanvasScalerComponent*>(&component));
            break;

        case COMPONENT_GRAPHIC_RAYCASTER:
            pCloned = std::make_shared<CGraphicRaycasterComponent>(
                *static_cast<const CGraphicRaycasterComponent*>(&component));
            break;

        case COMPONENT_MASK:
            pCloned = std::make_shared<CMaskComponent>(*static_cast<const CMaskComponent*>(&component));
            break;

        case COMPONENT_ASPECT_RATIO_FITTER:
            pCloned = std::make_shared<CAspectRatioFitterComponent>(
                *static_cast<const CAspectRatioFitterComponent*>(&component));
            break;

        case COMPONENT_CONTENT_SIZE_FITTER:
            pCloned = std::make_shared<CContentSizeFitterComponent>(
                *static_cast<const CContentSizeFitterComponent*>(&component));
            break;

        case COMPONENT_LAYOUT_ELEMENT:
            pCloned =
                std::make_shared<CLayoutElementComponent>(*static_cast<const CLayoutElementComponent*>(&component));
            break;

        case COMPONENT_OUTLINE:
            pCloned = std::make_shared<COutlineComponent>(*static_cast<const COutlineComponent*>(&component));
            break;

        case COMPONENT_SHADOW:
            pCloned = std::make_shared<CShadowComponent>(*static_cast<const CShadowComponent*>(&component));
            break;

        case COMPONENT_TOGGLE_GROUP:
            pCloned = std::make_shared<CToggleGroupComponent>(*static_cast<const CToggleGroupComponent*>(&component));
            break;

        case COMPONENT_EVENT_TRIGGER:
            pCloned = std::make_shared<CEventTriggerComponent>(*static_cast<const CEventTriggerComponent*>(&component));
            break;

        case COMPONENT_RECT_MASK_2D:
            pCloned = std::make_shared<CRectMask2DComponent>(*static_cast<const CRectMask2DComponent*>(&component));
            break;

        case COMPONENT_PIXEL_PERFECT_CAMERA:
            pCloned = std::make_shared<CPixelPerfectCameraComponent>(
                *static_cast<const CPixelPerfectCameraComponent*>(&component));
            break;

        case COMPONENT_AUDIO_SOURCE:
            pCloned = std::make_shared<CAudioSourceComponent>(*static_cast<const CAudioSourceComponent*>(&component));
            break;

        case COMPONENT_AUDIO_LISTENER:
            pCloned =
                std::make_shared<CAudioListenerComponent>(*static_cast<const CAudioListenerComponent*>(&component));
            break;

        case COMPONENT_PARTICLE_SYSTEM:
            pCloned =
                std::make_shared<CParticleSystemComponent>(*static_cast<const CParticleSystemComponent*>(&component));
            break;

        case COMPONENT_SPRITE_RENDERER:
            pCloned =
                std::make_shared<CSpriteRendererComponent>(*static_cast<const CSpriteRendererComponent*>(&component));
            break;

        case COMPONENT_RIGIDBODY_2D:
            pCloned = std::make_shared<CRigidbody2DComponent>(*static_cast<const CRigidbody2DComponent*>(&component));
            break;

        case COMPONENT_BOX_COLLIDER_2D:
            pCloned =
                std::make_shared<CBoxCollider2DComponent>(*static_cast<const CBoxCollider2DComponent*>(&component));
            break;

        case COMPONENT_CIRCLE_COLLIDER_2D:
            pCloned = std::make_shared<CCircleCollider2DComponent>(
                *static_cast<const CCircleCollider2DComponent*>(&component));
            break;

        case COMPONENT_TILEMAP:
            pCloned = std::make_shared<CTilemapComponent>(*static_cast<const CTilemapComponent*>(&component));
            break;

        case COMPONENT_TILEMAP_COLLIDER_2D:
            pCloned = std::make_shared<CTilemapCollider2DComponent>(
                *static_cast<const CTilemapCollider2DComponent*>(&component));
            break;

        case COMPONENT_ANIMATOR:
            pCloned = std::make_shared<CAnimatorComponent>(*static_cast<const CAnimatorComponent*>(&component));
            break;

        case COMPONENT_LIGHT_2D:
            pCloned = std::make_shared<CLight2DComponent>(*static_cast<const CLight2DComponent*>(&component));
            break;

        case COMPONENT_SHADOW_CASTER_2D:
            pCloned =
                std::make_shared<CShadowCaster2DComponent>(*static_cast<const CShadowCaster2DComponent*>(&component));
            break;

        default:
            if (const auto* pText = dynamic_cast<const CText3DComponent*>(&component))
            {
                pCloned = std::make_shared<CText3DComponent>(*pText);
            }
            break;
    }
    return pCloned;
}

void CComponentManager::CloneCustomComponents(const CComponentManager& source,
                                              const CComponentFactoryRegistry& factories)
{
    for (const auto& pComponent : source.m_vComponents)
    {
        if (!pComponent || pComponent->GetType() != COMPONENT_CUSTOM || factories.IsBuiltIn(pComponent->GetTypeName()))
        {
            continue;
        }
        if (std::shared_ptr<IComponent> pCloned = factories.Create(pComponent->GetTypeName()))
        {
            nlohmann::json data = nlohmann::json::object();
            pComponent->Serialize(data);
            pCloned->Deserialize(data);
            pCloned->m_Enabled = pComponent->m_Enabled;
            AddComponent(std::move(pCloned));
        }
    }
}

void CComponentManager::CloneInto(const CComponentManager& source)
{
    m_vComponents.clear();
    m_apFastLookup.fill(nullptr);
    m_vComponents.reserve(source.m_vComponents.size());

    for (const auto& pComponent : source.m_vComponents)
    {
        if (!pComponent)
        {
            continue;
        }
        if (std::shared_ptr<IComponent> pCloned = CloneComponent(*pComponent))
        {
            AddComponent(std::move(pCloned));
        }
    }
}
