#include "component.h"

#include "engine/animation_assets.h"
#include "engine/animation_bindings.h"
#include "engine/animator.h"
#include "engine/animator_ik.h"
#include "engine/humanoid.h"
#include "engine/json_fields.h"
#include "engine/root_motion.h"
#include "engine/skeletal_animation.h"
#include "engine/skeleton_pose.h"
#include "engine/transform.h"
#include "entity.h"
#include "scene.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace
{
    void WriteSprite(CScene& scene, int entityIndex, const std::string& sprite, int index)
    {
        if (entityIndex < 0 || entityIndex >= static_cast<int>(scene.m_vEntities.size()))
        {
            return;
        }
        CSpriteRendererComponent* pRenderer =
            scene.m_vEntities[static_cast<size_t>(entityIndex)].Get<CSpriteRendererComponent>();
        if (!pRenderer)
        {
            return;
        }
        if (!sprite.empty() && pRenderer->m_Sprite != sprite)
        {
            pRenderer->m_Sprite = sprite;
        }
        pRenderer->m_SpriteIndex = std::max(0, index);
    }

    CMeshComponent* FindSkeletonMesh(CScene& scene, int entityIndex)
    {
        const int target = quark::skeletal_animation::FindTarget(scene, entityIndex);
        return target >= 0 ? scene.m_vEntities[static_cast<size_t>(target)].Get<CMeshComponent>() : nullptr;
    }
} // anonymous

const quark::SAnimatorController* CAnimatorComponent::GetController() const
{
    if (!m_ControllerPath.empty())
    {
        return quark::CAnimationAssets::Get().GetController(m_ControllerPath);
    }
    return m_HasEmbeddedController ? &m_EmbeddedController : nullptr;
}

const quark::FAnimationClipResolver& CAnimatorComponent::GetResolver()
{
    static const quark::FAnimationClipResolver s_fnResolve = [](const std::string& motion)
    {
        return quark::CAnimationAssets::Get().GetClip(motion);
    };
    return s_fnResolve;
}

void CAnimatorComponent::Update(float deltaTime, std::vector<quark::SAnimatorFiredEvent>* pvEvents)
{
    const quark::SAnimatorController* pController = GetController();
    if (!pController)
    {
        return;
    }
    m_LastDeltaTime = deltaTime;
    const float speed = std::isfinite(m_Speed) ? std::clamp(m_Speed, 0.0f, quark::animator::MAX_SPEED) : 1.0f;
    quark::animator::Advance(*pController, m_Runtime, deltaTime * speed, GetResolver(), pvEvents);
}

void CAnimatorComponent::Bind(const CScene& scene, int entityIndex)
{
    const quark::SAnimatorController* pController = GetController();
    const std::uint64_t generation = quark::CAnimationAssets::Get().GetGeneration();
    if (pController == m_pBoundController && generation == m_BoundGeneration)
    {
        return;
    }
    if (m_pBoundController && pController != m_pBoundController)
    {
        m_Runtime = {};
    }
    m_pBoundController = pController;
    m_BoundGeneration = generation;
    std::vector<quark::SAnimatorBinding> vBindings;
    bool animatesSprite = false;
    if (pController)
    {
        quark::animator::CollectBindings(*pController, GetResolver(), vBindings, animatesSprite);
    }
    std::vector<float> vDefaults(vBindings.size(), 0.0f);
    std::vector<bool> vHasDefaults(vBindings.size(), false);
    for (size_t i = 0; i < vBindings.size(); ++i)
    {
        const auto it = std::find(m_vBindings.begin(), m_vBindings.end(), vBindings[i]);
        if (it != m_vBindings.end() && m_vHasDefaults[static_cast<size_t>(it - m_vBindings.begin())])
        {
            vDefaults[i] = m_vDefaults[static_cast<size_t>(it - m_vBindings.begin())];
            vHasDefaults[i] = true;
            continue;
        }
        const int target = quark::animation_bindings::ResolvePath(scene, entityIndex, vBindings[i].m_Path);
        float value = 0.0f;
        if (quark::animation_bindings::Read(scene, target, vBindings[i].m_Property, value))
        {
            vDefaults[i] = value;
            vHasDefaults[i] = true;
        }
    }
    m_vBindings = std::move(vBindings);
    m_vDefaults = std::move(vDefaults);
    m_vHasDefaults = std::move(vHasDefaults);
    m_AnimatesSprite = animatesSprite;
    m_AnimatesSkeleton = pController && quark::animator::AnimatesSkeleton(*pController, GetResolver());
    if (m_AnimatesSprite && !m_HasDefaultSprite && entityIndex >= 0 &&
        entityIndex < static_cast<int>(scene.m_vEntities.size()))
    {
        if (const CSpriteRendererComponent* pRenderer =
                scene.m_vEntities[static_cast<size_t>(entityIndex)].Get<CSpriteRendererComponent>())
        {
            m_DefaultSprite = pRenderer->m_Sprite;
            m_DefaultSpriteIndex = pRenderer->m_SpriteIndex;
            m_HasDefaultSprite = true;
        }
    }
}

void CAnimatorComponent::Apply(CScene& scene, int entityIndex)
{
    Evaluate(scene, entityIndex);
    UploadPose(scene, entityIndex);
}

void CAnimatorComponent::UploadPose(CScene& scene, int entityIndex)
{
    if (CMeshComponent* pMesh = m_AnimatesSkeleton ? FindSkeletonMesh(scene, entityIndex) : nullptr)
    {
        quark::skeletal_animation::UploadPose(*pMesh);
    }
}

const quark::SAvatar* CAnimatorComponent::FindAvatar(CScene& scene, int entityIndex) const
{
    const CMeshComponent* pMesh = FindSkeletonMesh(scene, entityIndex);
    if (!pMesh)
    {
        return nullptr;
    }
    const quark::SAvatar& avatar =
        quark::CAvatars::Get().GetAvatar(quark::skeletal_animation::GetModelFile(*pMesh), pMesh->m_Model.skeleton);
    return avatar.m_IsValid ? &avatar : nullptr;
}

void CAnimatorComponent::EvaluateSkeleton(CScene& scene, int entityIndex,
                                          const std::vector<quark::SAnimatorSkeletonLayer>& vLayers)
{
    m_WorldRootMotion = {};
    const int target = quark::skeletal_animation::FindTarget(scene, entityIndex);
    if (target < 0)
    {
        return;
    }
    const CEntity& entity = scene.m_vEntities[static_cast<size_t>(target)];
    quark::SRootMotion motion;
    const bool isEvaluated =
        quark::skeletal_animation::Evaluate(*scene.m_vEntities[static_cast<size_t>(target)].Get<CMeshComponent>(),
                                            vLayers, m_ApplyRootMotion ? &motion : nullptr);
    const Mat4 meshWorld = quark::ComposeMeshWorld(scene, entity);
    Mat4 inverse;
    if (!isEvaluated || !m_ApplyRootMotion || !quark::TryInvertAffine(meshWorld, inverse))
    {
        return;
    }
    const Mat4 delta = meshWorld * MatrixTranslate(motion.m_Position.x, motion.m_Position.y, motion.m_Position.z) *
        QuaternionToMatrix(motion.m_Rotation) * inverse;
    const Mat4 world = quark::ComposeWorld(scene, entityIndex);
    const Vec3 position = { world.m[12], world.m[13], world.m[14] };
    m_WorldRootMotion.m_Position = quark::skeleton_pose::TransformPoint(delta, position) - position;
    m_WorldRootMotion.m_Rotation = quark::skeleton_pose::GetRotation(delta);
}

void CAnimatorComponent::ApplyRootMotion(CScene& scene, int entityIndex) const
{
    constexpr float MIN_ROTATION = 1e-6f;
    CEntity& entity = scene.m_vEntities[static_cast<size_t>(entityIndex)];
    CTransformComponent* pTransform = entity.GetTransformComponent();
    const Mat4 parent = quark::ParentWorld(scene, entity);
    Mat4 inverse;
    if (!m_ApplyRootMotion || !pTransform || !quark::TryInvertAffine(parent, inverse))
    {
        return;
    }
    const Vec3 delta = m_WorldRootMotion.m_Position;
    const Quaternion rotation = m_WorldRootMotion.m_Rotation;
    const Mat4 world = quark::ComposeWorld(scene, entityIndex);
    const Vec3 localDelta = quark::skeleton_pose::TransformPoint(inverse, delta) -
        quark::skeleton_pose::TransformPoint(inverse, Vec3{ 0.0f, 0.0f, 0.0f });
    if (rotation.x * rotation.x + rotation.y * rotation.y + rotation.z * rotation.z > MIN_ROTATION * MIN_ROTATION)
    {
        const Vec3 position = { world.m[12], world.m[13], world.m[14] };
        CTransformComponent rotated;
        quark::DecomposeLocal(parent,
                              MatrixTranslate(position.x, position.y, position.z) * QuaternionToMatrix(rotation) *
                                  MatrixTranslate(-position.x, -position.y, -position.z) * world,
                              rotated);
        pTransform->m_Rotation = rotated.m_Rotation;
        pTransform->ClearLocalMatrixOverride();
    }
    if (localDelta.dot(localDelta) > 0.0f)
    {
        pTransform->m_Position = pTransform->m_Position + localDelta;
        pTransform->ClearLocalMatrixOverride();
        CRigidbodyComponent* pBody = entity.GetRigidbodyComponent();
        if (pBody && pBody->m_HasInterpolationState)
        {
            pBody->m_PhysicsPosition = pBody->m_PhysicsPosition + localDelta;
            pBody->m_PrevPosition = pBody->m_PrevPosition + localDelta;
            pBody->m_LastRenderedPosition = pBody->m_LastRenderedPosition + localDelta;
        }
    }
    scene.BumpTransformRevision();
}

bool CAnimatorComponent::BeginIk(CScene& scene, int entityIndex)
{
    const quark::SAvatar* pAvatar = FindAvatar(scene, entityIndex);
    const int target = quark::skeletal_animation::FindTarget(scene, entityIndex);
    if (!pAvatar || !m_AnimatesSkeleton)
    {
        return false;
    }
    const CEntity& entity = scene.m_vEntities[static_cast<size_t>(target)];
    const std::vector<Transform>& vPose = entity.Get<CMeshComponent>()->m_vSkeletonPose;
    if (vPose.size() != pAvatar->m_Rig.m_vBones.size())
    {
        return false;
    }
    const Mat4 world = quark::ComposeMeshWorld(scene, entity);
    m_Ik = {};
    for (size_t i = 0; i < quark::IK_GOAL_COUNT; ++i)
    {
        const quark::EIkGoal goal = static_cast<quark::EIkGoal>(i);
        m_Ik.m_aGoals[i] = quark::animator_ik::GetGoal(*pAvatar, vPose, world, goal);
        m_Ik.m_aHints[i].m_Position = quark::animator_ik::GetHint(*pAvatar, vPose, world, goal);
    }
    m_AnimatedBodyPosition = quark::animator_ik::GetBodyPosition(*pAvatar, vPose, world);
    m_IsIkPass = true;
    return true;
}

void CAnimatorComponent::FinishIk(CScene& scene, int entityIndex)
{
    m_IsIkPass = false;
    const quark::SAvatar* pAvatar = FindAvatar(scene, entityIndex);
    const int target = quark::skeletal_animation::FindTarget(scene, entityIndex);
    if (!pAvatar)
    {
        return;
    }
    CEntity& entity = scene.m_vEntities[static_cast<size_t>(target)];
    CMeshComponent& mesh = *entity.Get<CMeshComponent>();
    quark::animator_ik::Solve(*pAvatar, m_Ik, quark::ComposeMeshWorld(scene, entity), mesh.m_vSkeletonPose);
    mesh.m_SkeletonPosePending = true;
}

void CAnimatorComponent::Evaluate(CScene& scene, int entityIndex)
{
    Bind(scene, entityIndex);
    const quark::SAnimatorController* pController = GetController();
    if (!pController || !m_Runtime.m_Started)
    {
        return;
    }
    quark::SAnimatorPose pose;
    quark::animator::EvaluatePose(*pController, m_Runtime, GetResolver(), pose);
    if (pose.m_HasSprite)
    {
        const int target = quark::animation_bindings::ResolvePath(scene, entityIndex, pose.m_SpritePath);
        const bool useDefaultSheet = pose.m_Sprite.empty() && target == entityIndex && m_HasDefaultSprite;
        WriteSprite(scene, target, useDefaultSheet ? m_DefaultSprite : pose.m_Sprite, pose.m_SpriteIndex);
    }
    else if (m_AnimatesSprite && pose.m_WriteDefaults && m_HasDefaultSprite)
    {
        WriteSprite(scene, entityIndex, m_DefaultSprite, m_DefaultSpriteIndex);
    }
    if (m_AnimatesSkeleton)
    {
        EvaluateSkeleton(scene, entityIndex, pose.m_vSkeletonLayers);
    }
    std::vector<bool> vWritten(m_vBindings.size(), false);
    for (const quark::SAnimatorPoseValue& value : pose.m_vValues)
    {
        const int target = quark::animation_bindings::ResolvePath(scene, entityIndex, value.m_Path);
        quark::animation_bindings::Write(scene, target, value.m_Property, value.m_Value);
        const auto it = std::find(m_vBindings.begin(), m_vBindings.end(),
                                  quark::SAnimatorBinding{ value.m_Path, value.m_Property });
        if (it != m_vBindings.end())
        {
            vWritten[static_cast<size_t>(it - m_vBindings.begin())] = true;
        }
    }
    if (!pose.m_WriteDefaults)
    {
        return;
    }
    for (size_t i = 0; i < m_vBindings.size(); ++i)
    {
        if (!vWritten[i] && m_vHasDefaults[i])
        {
            const int target = quark::animation_bindings::ResolvePath(scene, entityIndex, m_vBindings[i].m_Path);
            quark::animation_bindings::Write(scene, target, m_vBindings[i].m_Property, m_vDefaults[i]);
        }
    }
}

void CAnimatorComponent::RestoreDefaults(CScene& scene, int entityIndex)
{
    for (size_t i = 0; i < m_vBindings.size(); ++i)
    {
        if (m_vHasDefaults[i])
        {
            const int target = quark::animation_bindings::ResolvePath(scene, entityIndex, m_vBindings[i].m_Path);
            quark::animation_bindings::Write(scene, target, m_vBindings[i].m_Property, m_vDefaults[i]);
        }
    }
    if (m_HasDefaultSprite)
    {
        WriteSprite(scene, entityIndex, m_DefaultSprite, m_DefaultSpriteIndex);
    }
    if (CMeshComponent* pMesh = m_AnimatesSkeleton ? FindSkeletonMesh(scene, entityIndex) : nullptr)
    {
        quark::skeletal_animation::ResetPose(*pMesh);
    }
    ResetRuntime();
}

void CAnimatorComponent::ResetRuntime()
{
    m_Runtime = {};
    m_pBoundController = nullptr;
    m_BoundGeneration = 0;
    m_vBindings.clear();
    m_vDefaults.clear();
    m_vHasDefaults.clear();
    m_AnimatesSprite = false;
    m_AnimatesSkeleton = false;
    m_HasDefaultSprite = false;
    m_DefaultSprite.clear();
    m_DefaultSpriteIndex = 0;
    m_WorldRootMotion = {};
    m_Ik = {};
    m_IsIkPass = false;
    m_aFootOffsets = {};
    m_BodyDrop = 0.0f;
}

void CAnimatorComponent::SaveState(nlohmann::json& outState) const
{
    nlohmann::json layers = nlohmann::json::array();
    for (const quark::SAnimatorLayerRuntime& layer : m_Runtime.m_vLayers)
    {
        layers.push_back({ { "state", layer.m_State },
                           { "time", layer.m_Time },
                           { "previous_time", layer.m_PreviousTime },
                           { "length", layer.m_Length },
                           { "next_state", layer.m_NextState },
                           { "next_time", layer.m_NextTime },
                           { "previous_next_time", layer.m_PreviousNextTime },
                           { "next_length", layer.m_NextLength },
                           { "transition", layer.m_Transition },
                           { "transition_time", layer.m_TransitionTime },
                           { "transition_duration", layer.m_TransitionDuration },
                           { "weight", layer.m_Weight } });
    }
    nlohmann::json defaults = nlohmann::json::array();
    for (size_t i = 0; i < m_vBindings.size(); ++i)
    {
        if (m_vHasDefaults[i])
        {
            defaults.push_back({ { "path", m_vBindings[i].m_Path },
                                 { "property", static_cast<int>(m_vBindings[i].m_Property) },
                                 { "value", m_vDefaults[i] } });
        }
    }
    outState = { { "started", m_Runtime.m_Started },
                 { "parameters", m_Runtime.m_vParameters },
                 { "layers", std::move(layers) },
                 { "defaults", std::move(defaults) } };
    if (m_HasDefaultSprite)
    {
        outState["default_sprite"] = m_DefaultSprite;
        outState["default_sprite_index"] = m_DefaultSpriteIndex;
    }
}

void CAnimatorComponent::LoadState(const nlohmann::json& state)
{
    using namespace quark::json_fields;
    ResetRuntime();
    Read(state, "started", m_Runtime.m_Started);
    if (const auto it = state.find("parameters"); it != state.end() && it->is_array())
    {
        for (const nlohmann::json& parameter : *it)
        {
            m_Runtime.m_vParameters.push_back(parameter.is_number() ? parameter.get<float>() : 0.0f);
        }
    }
    if (const auto it = state.find("layers"); it != state.end() && it->is_array())
    {
        for (const nlohmann::json& json : *it)
        {
            quark::SAnimatorLayerRuntime layer;
            Read(json, "state", layer.m_State);
            Read(json, "time", layer.m_Time);
            Read(json, "previous_time", layer.m_PreviousTime);
            Read(json, "length", layer.m_Length);
            Read(json, "next_state", layer.m_NextState);
            Read(json, "next_time", layer.m_NextTime);
            Read(json, "previous_next_time", layer.m_PreviousNextTime);
            Read(json, "next_length", layer.m_NextLength);
            Read(json, "transition", layer.m_Transition);
            Read(json, "transition_time", layer.m_TransitionTime);
            Read(json, "transition_duration", layer.m_TransitionDuration);
            Read(json, "weight", layer.m_Weight);
            m_Runtime.m_vLayers.push_back(layer);
        }
    }
    if (const auto it = state.find("defaults"); it != state.end() && it->is_array())
    {
        for (const nlohmann::json& json : *it)
        {
            quark::SAnimatorBinding binding;
            float value = 0.0f;
            Read(json, "path", binding.m_Path);
            ReadEnum(json, "property", quark::EAnimationProperty::LIGHT_2D_ENABLED, binding.m_Property);
            Read(json, "value", value);
            m_vBindings.push_back(std::move(binding));
            m_vDefaults.push_back(value);
            m_vHasDefaults.push_back(true);
        }
    }
    m_HasDefaultSprite = state.contains("default_sprite");
    Read(state, "default_sprite", m_DefaultSprite);
    Read(state, "default_sprite_index", m_DefaultSpriteIndex);
}

void CAnimatorComponent::Serialize(nlohmann::json& json) const
{
    json["controller"] = m_ControllerPath;
    json["update_mode"] = static_cast<int>(m_UpdateMode);
    json["culling_mode"] = static_cast<int>(m_CullingMode);
    json["speed"] = m_Speed;
    json["apply_root_motion"] = m_ApplyRootMotion;
    if (m_HasEmbeddedController)
    {
        json["embedded_controller"] = quark::animator::ToJson(m_EmbeddedController);
    }
}

void CAnimatorComponent::Deserialize(const nlohmann::json& json)
{
    m_ControllerPath.clear();
    m_HasEmbeddedController = false;
    m_EmbeddedController = {};
    if (quark::animator::IsLegacyJson(json))
    {
        m_EmbeddedController = quark::animator::FromJson(json);
        m_HasEmbeddedController = true;
    }
    else if (const auto it = json.find("embedded_controller"); it != json.end() && it->is_object())
    {
        m_EmbeddedController = quark::animator::FromJson(*it);
        m_HasEmbeddedController = true;
    }
    quark::json_fields::Read(json, "controller", m_ControllerPath);
    quark::json_fields::ReadEnum(json, "update_mode", EAnimatorUpdateMode::UNSCALED_TIME, m_UpdateMode);
    quark::json_fields::ReadEnum(json, "culling_mode", EAnimatorCullingMode::CULL_COMPLETELY, m_CullingMode);
    quark::json_fields::Read(json, "speed", m_Speed);
    m_ApplyRootMotion = false;
    quark::json_fields::Read(json, "apply_root_motion", m_ApplyRootMotion);
    m_Speed = std::isfinite(m_Speed) ? std::clamp(m_Speed, 0.0f, quark::animator::MAX_SPEED) : 1.0f;
    ResetRuntime();
}
