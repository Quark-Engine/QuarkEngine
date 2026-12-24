#include "test_harness.h"

#include "component.h"
#include "engine/animator.h"
#include "engine/animator_ik.h"
#include "engine/skeletal_animation.h"
#include "entity.h"
#include "humanoid_fixture.h"
#include "QuarkEngine/SDK.h"
#include "scene.h"
#include "scripting/script_component.h"
#include "scripting/script_engine.h"

#include <array>
#include <memory>
#include <string>
#include <utility>
#include <vector>

using namespace quark::script;

namespace
{
    constexpr const char* WALK_PATH = "test/script_walk.glb";

    class CTestHumanScript : public IScript
    {
    public:
        bool m_HandlesMove = false;
        bool m_PlacesFeet = false;
        Vec3 m_Moved = { 0.0f, 0.0f, 0.0f };
        Vec3 m_LeftFoot = { 0.0f, 0.0f, 0.0f };
        int m_IkCalls = 0;

        bool OnAnimatorMove(const Vec3& deltaPosition, const Quaternion& deltaRotation) override
        {
            m_Moved = m_Moved + deltaPosition;
            return m_HandlesMove;
        }

        void OnAnimatorIK(int layer) override
        {
            ++m_IkCalls;
            m_LeftFoot = Animator::GetIKPosition(m_Entity, EAvatarIkGoal::LEFT_FOOT);
            if (m_PlacesFeet)
            {
                Animator::PlaceFeet(m_Entity);
            }
        }
    };

    struct SHumanScene
    {
        SHumanSkeleton m_Skeleton;
        Mesh m_Mesh = {};
        std::array<float, 3> m_aVertices = {};
        std::array<float, 3> m_aBindVertices = {};
        std::array<float, 3> m_aBindNormals = { 0.0f, 1.0f, 0.0f };
        std::array<unsigned char, 4> m_aBoneIndices = {};
        std::array<float, 4> m_aBoneWeights = { 1.0f, 0.0f, 0.0f, 0.0f };
        std::vector<Mat4> m_vBoneMatrices;
        std::vector<Mat4> m_vBoneOffsets;
        CScene m_Scene;

        explicit SHumanScene(bool ikPass)
            : m_Skeleton(MakeHumanRig(EBoneNaming::MIXAMO, 1.0f, 0.0f, 0.0f)),
              m_vBoneMatrices(m_Skeleton.m_vBones.size(), Mat4::identity()),
              m_vBoneOffsets(m_Skeleton.m_vBones.size(), Mat4::identity())
        {
            SetWalk();
            m_Mesh.vertexCount = 1;
            m_Mesh.vertices = m_aVertices.data();
            m_Mesh.bindVertices = m_aBindVertices.data();
            m_Mesh.bindNormals = m_aBindNormals.data();
            m_Mesh.boneIndices = m_aBoneIndices.data();
            m_Mesh.boneWeights = m_aBoneWeights.data();
            m_Mesh.boneOffsets = m_vBoneOffsets.data();
            m_Mesh.boneCount = static_cast<int>(m_vBoneOffsets.size());
            m_Mesh.boneOffsetCount = static_cast<int>(m_vBoneOffsets.size());

            CEntity hero(0);
            hero.m_Name = "Hero";
            CMeshComponent* pMesh = hero.GetMeshComponent();
            pMesh->m_Model.meshCount = 1;
            pMesh->m_Model.meshes = &m_Mesh;
            pMesh->m_Model.skeleton = m_Skeleton.m_Skeleton;
            pMesh->m_Model.boneMatrices = m_vBoneMatrices.data();
            auto pAnimator = std::make_shared<CAnimatorComponent>();
            quark::SAnimatorController& controller = pAnimator->m_EmbeddedController;
            controller.m_vEmbeddedClips = { MakeWalkClip() };
            controller.m_vLayers.front().m_IkPass = ikPass;
            quark::animator::AddState(controller.m_vLayers.front(), "Walk", quark::animator::EmbeddedMotion(0), 0.0f,
                                      0.0f);
            pAnimator->m_HasEmbeddedController = true;
            hero.GetComponents()->AddComponent(pAnimator);
            auto pScript = std::make_shared<CScriptComponent>();
            pScript->m_ScriptName = "CTestHumanScript";
            hero.GetComponents()->AddComponent(pScript);
            m_Scene.m_vEntities.push_back(std::move(hero));
        }
        SHumanScene(const SHumanScene&) = delete;
        SHumanScene& operator=(const SHumanScene&) = delete;
        ~SHumanScene()
        {
            CScriptEngine::Get().StopPlay(m_Scene);
            Hero().GetMeshComponent()->m_Model = {};
            quark::CSkeletonClips::Get().Invalidate();
        }

        CEntity& Hero()
        {
            return m_Scene.m_vEntities.front();
        }

        CTestHumanScript& Script()
        {
            return *static_cast<CTestHumanScript*>(Hero().GetScriptComponent()->m_pInstance);
        }

        Vec3 BonePosition(const std::string& bone)
        {
            Mat4 world;
            CHECK(quark::skeletal_animation::GetBoneWorld(m_Scene, 0, bone, world));
            return { world.m[12], world.m[13], world.m[14] };
        }

    private:
        static quark::SAnimationClip MakeWalkClip()
        {
            quark::SAnimationClip clip;
            clip.m_Name = "Walk";
            clip.m_LoopTime = true;
            clip.m_ModelPath = WALK_PATH;
            clip.m_ModelAnimation = "Walk";
            clip.m_ModelDuration = 1.0f;
            return clip;
        }

        void SetWalk() const
        {
            quark::SSkeletonModel model;
            model.m_Rig = m_Skeleton.m_Rig;
            quark::SSkeletonClip clip;
            clip.m_Name = "Walk";
            clip.m_Duration = 1.0f;
            clip.m_FrameRate = 1.0f;
            clip.m_vPoses = model.m_Rig.m_vBindPose;
            std::vector<Transform> vEnd = model.m_Rig.m_vBindPose;
            vEnd.front().translation.z += 2.0f;
            clip.m_vPoses.insert(clip.m_vPoses.end(), vEnd.begin(), vEnd.end());
            model.m_vClips = { clip };
            quark::CSkeletonClips::Get().SetModel(WALK_PATH, std::move(model));
        }
    };

    void AddFloor(CScene& scene, int id, const Vec3& position, const Vec3& size)
    {
        CEntity floor(id);
        floor.m_Name = "Floor" + std::to_string(id);
        floor.GetTransformComponent()->m_Position = position;
        auto pCollider = std::make_shared<CCollisionComponent>();
        pCollider->m_ColliderType = COLLIDER_BOX;
        pCollider->m_Size = size;
        floor.GetComponents()->AddComponent(pCollider);
        scene.m_vEntities.push_back(std::move(floor));
    }
} // anonymous

REGISTER_SCRIPT(CTestHumanScript)

TEST(AnimatorScripts, RootMotionMovesTheEntity)
{
    SHumanScene human(false);
    human.Hero().GetTransformComponent()->m_Rotation = Vec3{ 0.0f, 90.0f, 0.0f };
    human.Hero().Get<CAnimatorComponent>()->m_ApplyRootMotion = true;
    CScriptEngine& engine = CScriptEngine::Get();
    engine.StartPlay(human.m_Scene, "");
    for (int i = 0; i < 30; ++i)
    {
        engine.UpdatePlay(human.m_Scene, 0.05f);
    }
    const Vec3 position = human.Hero().GetTransformComponent()->m_Position;
    CHECK_NEAR(position.x, 3.0f, 0.01f);
    CHECK_NEAR(position.z, 0.0f, 0.01f);
    CHECK_NEAR(human.BonePosition("mixamorig:Hips").x, 3.0f, 0.01f);
    CHECK_NEAR(human.Script().m_Moved.x, 3.0f, 0.01f);

    CScriptEntity* pHero = Scene::FindEntityByName("Hero");
    CHECK(Animator::GetApplyRootMotion(pHero));
    CHECK_NEAR(Animator::GetDeltaPosition(pHero).x, 0.1f, 0.001f);
    human.Script().m_HandlesMove = true;
    engine.UpdatePlay(human.m_Scene, 0.05f);
    CHECK_NEAR(human.Hero().GetTransformComponent()->m_Position.x, position.x, 0.0001f);
    Animator::SetApplyRootMotion(pHero, false);
    engine.UpdatePlay(human.m_Scene, 0.05f);
    CHECK_NEAR(human.Hero().GetTransformComponent()->m_Position.x, position.x, 0.0001f);
    CHECK_NEAR(Animator::GetDeltaPosition(pHero).x, 0.0f, 0.0001f);
}

TEST(AnimatorScripts, FeetStandOnStairs)
{
    SHumanScene human(true);
    human.Hero().Get<CAnimatorComponent>()->m_Speed = 0.0f;
    AddFloor(human.m_Scene, 1, Vec3{ 0.5f, 0.1f, 0.0f }, Vec3{ 1.0f, 0.2f, 4.0f });
    AddFloor(human.m_Scene, 2, Vec3{ -0.5f, -0.2f, 0.0f }, Vec3{ 1.0f, 0.2f, 4.0f });
    CScriptEngine& engine = CScriptEngine::Get();
    engine.StartPlay(human.m_Scene, "");
    engine.UpdatePlay(human.m_Scene, 0.05f);
    CHECK(human.Script().m_IkCalls == 1);
    CHECK_NEAR(human.Script().m_LeftFoot.y, 0.08f, 0.001f);
    CHECK_NEAR(human.BonePosition("mixamorig:LeftFoot").y, 0.08f, 0.001f);
    human.Script().m_PlacesFeet = true;
    for (int i = 0; i < 60; ++i)
    {
        engine.UpdatePlay(human.m_Scene, 0.05f);
    }
    CHECK_NEAR(human.BonePosition("mixamorig:LeftFoot").y, 0.28f, 0.01f);
    CHECK_NEAR(human.BonePosition("mixamorig:RightFoot").y, -0.02f, 0.01f);
    CHECK_NEAR(human.BonePosition("mixamorig:Hips").y, 0.9f, 0.01f);

    CScriptEntity* pHero = Scene::FindEntityByName("Hero");
    CHECK(Animator::IsHuman(pHero));
    CHECK(Animator::GetHumanBoneName(pHero, EHumanBodyBone::LEFT_HAND) == "mixamorig:LeftHand");
    Vec3 position;
    Vec3 rotation;
    CHECK(Animator::GetBoneTransform(pHero, EHumanBodyBone::HEAD, position, rotation));
    CHECK_NEAR(position.y, 1.5f, 0.01f);
    CHECK(!Animator::PlaceFeet(pHero));
}
