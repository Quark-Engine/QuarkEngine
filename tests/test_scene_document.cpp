#include "test_harness.h"

#include "engine/scene_document.h"

#include "QuarkCore/QuarkCore.hpp"

#include <algorithm>
#include <stack>
#include <string>
#include <unordered_set>
#include <vector>

namespace
{
    int AddEntity(CScene& target, const std::string& name, int parentId, bool isGroup = false)
    {
        CEntity added(static_cast<int>(target.m_vEntities.size()));
        added.m_Name = name;
        added.m_ParentId = parentId;
        added.m_IsGroup = isGroup;
        target.m_vEntities.push_back(added);
        return static_cast<int>(target.m_vEntities.size()) - 1;
    }

    void ExpectVecNear(const Vec3& actual, const Vec3& expected, double eps)
    {
        CHECK_NEAR(actual.x, expected.x, eps);
        CHECK_NEAR(actual.y, expected.y, eps);
        CHECK_NEAR(actual.z, expected.z, eps);
    }
} // anonymous

TEST(CSceneDocumentSerialize, empty_scene_produces_a_valid_document)
{
    CComponentFactoryRegistry registry;
    CScene sceneUnderTest;
    const std::string document = quark::CSceneDocument::Serialize(sceneUnderTest);

    CScene restored;
    CHECK(quark::CSceneDocument::Deserialize(document, restored, registry));
    CHECK(restored.m_vEntities.empty());
}

TEST(CSceneDocumentDeserialize, rejects_malformed_documents_without_touching_the_scene)
{
    CComponentFactoryRegistry registry;
    CScene sceneUnderTest;
    AddEntity(sceneUnderTest, "keep", -1);

    CHECK(!quark::CSceneDocument::Deserialize("", sceneUnderTest, registry));
    CHECK(!quark::CSceneDocument::Deserialize("not json at all {", sceneUnderTest, registry));
    CHECK(!quark::CSceneDocument::Deserialize("[]", sceneUnderTest, registry));
    CHECK(!quark::CSceneDocument::Deserialize("{\"version\":\"1\"}", sceneUnderTest, registry));

    CHECK(sceneUnderTest.m_vEntities.size() == 1);
    CHECK(sceneUnderTest.m_vEntities[0].m_Name == "keep");
}

TEST(CSceneDocumentParse, parses_snapshots_for_worker_thread_deserialization)
{
    CScene source;
    AddEntity(source, "worker-parsed", -1);
    const std::string document = quark::CSceneDocument::Serialize(source, 0);
    const quark::SParsedSceneDocument parsed = quark::CSceneDocument::Parse(document);

    CHECK(parsed.m_IsValid);
    CComponentFactoryRegistry registry;
    CScene restored;
    CHECK(quark::CSceneDocument::Deserialize(parsed, restored, registry));
    CHECK(restored.m_vEntities.size() == 1);
    CHECK(restored.m_vEntities[0].m_Name == "worker-parsed");
}

TEST(CSceneDocumentParse, rejects_invalid_documents)
{
    CHECK(!quark::CSceneDocument::Parse("not json").m_IsValid);
    CHECK(!quark::CSceneDocument::Parse("{\"version\":\"1\"}").m_IsValid);
    CHECK(!quark::CSceneDocument::Parse("{\"entities\":[{\"components\":{}}]}").m_IsValid);
    CHECK(!quark::CSceneDocument::Parse("{\"entities\":[{\"tags\":[1]}]}").m_IsValid);
}

TEST(SceneSnapshot, round_trips_entity_identity_and_hierarchy)
{
    CComponentFactoryRegistry registry;
    CScene source;
    const int root = AddEntity(source, "root", -1);
    AddEntity(source, "child", root);
    AddEntity(source, "group", -1, true);

    const std::string document = quark::CSceneDocument::Serialize(source);
    CScene restored;
    CHECK(quark::CSceneDocument::Deserialize(document, restored, registry));

    CHECK(restored.m_vEntities.size() == 3);
    CHECK(restored.m_vEntities[0].m_Name == "root");
    CHECK(restored.m_vEntities[1].m_Name == "child");
    CHECK(restored.m_vEntities[1].m_ParentId == 0);
    CHECK(restored.m_vEntities[2].m_Name == "group");
    CHECK(restored.m_vEntities[2].m_IsGroup);
}

TEST(SceneSnapshot, round_trips_tags)
{
    CComponentFactoryRegistry registry;
    CScene source;
    const int index = AddEntity(source, "tagged", -1);
    source.m_vEntities[index].m_vTags = { "alpha", "beta" };

    CScene restored;
    CHECK(quark::CSceneDocument::Deserialize(quark::CSceneDocument::Serialize(source), restored, registry));

    CHECK(restored.m_vEntities[0].m_vTags.size() == 2);
    CHECK(restored.m_vEntities[0].m_vTags[0] == "alpha");
    CHECK(restored.m_vEntities[0].m_vTags[1] == "beta");
}

TEST(SceneSnapshot, round_trips_camera_component)
{
    CComponentFactoryRegistry registry;
    CScene source;
    const int index = AddEntity(source, "camera", -1);
    auto pCamera = std::make_shared<CCameraComponent>();
    pCamera->m_FieldOfView = 75.0f;
    source.m_vEntities[index].GetComponents()->AddComponent(pCamera);

    CScene restored;
    CHECK(quark::CSceneDocument::Deserialize(quark::CSceneDocument::Serialize(source), restored, registry));

    const CCameraComponent* pRestoredCamera = restored.m_vEntities[0].GetCameraComponent();
    CHECK(pRestoredCamera != nullptr);
    CHECK_NEAR(pRestoredCamera->m_FieldOfView, 75.0f, 0.001);
}

TEST(SceneSnapshot, round_trips_transform)
{
    CComponentFactoryRegistry registry;
    CScene source;
    const int index = AddEntity(source, "moved", -1);
    CTransformComponent* pTransform = source.m_vEntities[index].GetTransformComponent();
    pTransform->m_Position = { 1.5f, -2.0f, 3.25f };
    pTransform->m_Rotation = { 15.0f, 30.0f, 45.0f };
    pTransform->m_Scale = { 2.0f, 0.5f, 1.5f };

    CScene restored;
    CHECK(quark::CSceneDocument::Deserialize(quark::CSceneDocument::Serialize(source), restored, registry));

    const CTransformComponent* pRestored = restored.m_vEntities[0].GetTransformComponent();
    CHECK(pRestored != nullptr);
    ExpectVecNear(pRestored->m_Position, Vec3{ 1.5f, -2.0f, 3.25f }, 1e-6);
    ExpectVecNear(pRestored->m_Rotation, Vec3{ 15.0f, 30.0f, 45.0f }, 1e-6);
    ExpectVecNear(pRestored->m_Scale, Vec3{ 2.0f, 0.5f, 1.5f }, 1e-6);
}

TEST(SceneSnapshot, round_trips_collision_component)
{
    CComponentFactoryRegistry registry;
    CScene source;
    const int index = AddEntity(source, "collider", -1);

    CComponentManager* pComponents = source.m_vEntities[index].GetComponents();
    auto pCollision = std::make_shared<CCollisionComponent>();
    pCollision->m_ColliderType = COLLIDER_CAPSULE;
    pCollision->m_IsTrigger = true;
    pCollision->m_Size = { 1.0f, 2.0f, 3.0f };
    pCollision->m_Radius = 0.75f;
    pCollision->m_Height = 4.5f;
    pCollision->m_Center = { 0.5f, 1.5f, 2.5f };
    pComponents->AddComponent(pCollision);

    CScene restored;
    CHECK(quark::CSceneDocument::Deserialize(quark::CSceneDocument::Serialize(source), restored, registry));

    const CCollisionComponent* pRestored = restored.m_vEntities[0].GetCollisionComponent();
    CHECK_MSG(pRestored != nullptr, "collision component was dropped by the round-trip");
    if (!pRestored)
    {
        return;
    }
    CHECK(pRestored->m_ColliderType == COLLIDER_CAPSULE);
    CHECK(pRestored->m_IsTrigger);
    CHECK_NEAR(pRestored->m_Size.x, 1.0f, 1e-6);
    CHECK_NEAR(pRestored->m_Size.y, 2.0f, 1e-6);
    CHECK_NEAR(pRestored->m_Size.z, 3.0f, 1e-6);
    CHECK_NEAR(pRestored->m_Radius, 0.75f, 1e-6);
    CHECK_NEAR(pRestored->m_Height, 4.5f, 1e-6);
    CHECK_NEAR(pRestored->m_Center.x, 0.5f, 1e-6);
    CHECK_NEAR(pRestored->m_Center.y, 1.5f, 1e-6);
    CHECK_NEAR(pRestored->m_Center.z, 2.5f, 1e-6);
}

TEST(SceneSnapshot, round_trips_material_component)
{
    CComponentFactoryRegistry registry;
    CScene source;
    const int index = AddEntity(source, "textured", -1);

    CComponentManager* pComponents = source.m_vEntities[index].GetComponents();
    auto pMaterial = std::make_shared<CMaterialComponent>();
    pMaterial->m_Color = { 10, 20, 30, 40 };
    pMaterial->m_OutlineColor = { 50, 60, 70, 80 };
    pMaterial->m_TextureStretch = false;
    pMaterial->m_TextureRepeatU = 2.5f;
    pMaterial->m_TextureRepeatV = 3.5f;
    pMaterial->m_UvScale = { 1.25f, 0.75f };
    pMaterial->m_AlbedoTextureName = "albedo.png";
    pComponents->AddComponent(pMaterial);

    CScene restored;
    CHECK(quark::CSceneDocument::Deserialize(quark::CSceneDocument::Serialize(source), restored, registry));

    const CMaterialComponent* pRestored = restored.m_vEntities[0].GetMaterialComponent();
    CHECK(pRestored != nullptr);
    if (!pRestored)
    {
        return;
    }
    CHECK(pRestored->m_Color.r == 10);
    CHECK(pRestored->m_Color.g == 20);
    CHECK(pRestored->m_Color.b == 30);
    CHECK(pRestored->m_Color.a == 40);
    CHECK(pRestored->m_OutlineColor.r == 50);
    CHECK(!pRestored->m_TextureStretch);
    CHECK_NEAR(pRestored->m_TextureRepeatU, 2.5f, 1e-6);
    CHECK_NEAR(pRestored->m_TextureRepeatV, 3.5f, 1e-6);
    CHECK_NEAR(pRestored->m_UvScale.x, 1.25f, 1e-6);
    CHECK_NEAR(pRestored->m_UvScale.y, 0.75f, 1e-6);
    CHECK(pRestored->m_AlbedoTextureName == "albedo.png");
}

TEST(SceneSnapshot, round_trips_light_component)
{
    CComponentFactoryRegistry registry;
    CScene source;
    const int index = AddEntity(source, "light", -1);

    CComponentManager* pComponents = source.m_vEntities[index].GetComponents();
    auto pLight = std::make_shared<CLightComponent>();
    pLight->m_Light = CreateLighting({ 1.0f, 2.0f, 3.0f }, RED);
    pLight->m_Light.m_Intensity = 2.5f;
    pLight->m_Light.m_Range = 42.0f;
    pLight->m_Light.m_Light.type = LIGHT_POINT;
    pComponents->AddComponent(pLight);

    CScene restored;
    CHECK(quark::CSceneDocument::Deserialize(quark::CSceneDocument::Serialize(source), restored, registry));

    const CLightComponent* pRestored = restored.m_vEntities[0].GetLightComponent();
    CHECK(pRestored != nullptr);
    if (!pRestored)
    {
        return;
    }
    CHECK_NEAR(pRestored->m_Light.m_Intensity, 2.5f, 1e-4);
    CHECK_NEAR(pRestored->m_Light.m_Range, 42.0f, 1e-4);
    CHECK(pRestored->m_Light.m_Color.r == RED.r);
    CHECK(pRestored->m_Light.m_Color.g == RED.g);
    CHECK(pRestored->m_Light.m_Color.b == RED.b);
}

TEST(SceneSnapshot, round_trips_editable_mesh_vertices)
{
    CComponentFactoryRegistry registry;
    CScene source;
    const int index = AddEntity(source, "editable", -1);

    CMeshComponent* pMesh = source.m_vEntities[index].GetMeshComponent();
    pMesh->m_IsEditableMesh = true;
    pMesh->m_AssetName = "some.obj";
    SEditableVertex vertex;
    vertex.m_Position = { 0.25f, 0.5f, 0.75f };
    vertex.m_U = 0.125f;
    vertex.m_V = 0.875f;
    pMesh->m_EditableMesh.m_vVertices.push_back(vertex);
    pMesh->m_EditableMesh.m_vTriangles.push_back({ 0, 0, 0 });

    const std::string document = quark::CSceneDocument::Serialize(source);
    const quark::SParsedSceneDocument parsed = quark::CSceneDocument::Parse(document);
    CHECK(parsed.m_IsValid);
    CHECK(parsed.m_vEditableMeshes.size() == 1);
    if (!parsed.m_vEditableMeshes.empty())
    {
        CHECK(parsed.m_vEditableMeshes[0].m_EntityIndex == static_cast<size_t>(index));
        CHECK(parsed.m_vEditableMeshes[0].m_Mesh.m_vVertices.size() == 1);
        CHECK(parsed.m_vEditableMeshes[0].m_Mesh.m_vTriangles.size() == 1);
    }

    CScene restored;
    CHECK(quark::CSceneDocument::Deserialize(document, restored, registry));

    const CMeshComponent* pRestored = restored.m_vEntities[0].GetMeshComponent();
    CHECK(pRestored != nullptr);
    if (!pRestored)
    {
        return;
    }
    CHECK(pRestored->m_IsEditableMesh);
    CHECK(pRestored->m_AssetName == "some.obj");
    CHECK(pRestored->m_EditableMesh.m_vVertices.size() == 1);
    CHECK(pRestored->m_EditableMesh.m_vTriangles.size() == 1);
    ExpectVecNear(pRestored->m_EditableMesh.m_vVertices[0].m_Position, Vec3{ 0.25f, 0.5f, 0.75f }, 1e-6);
    CHECK_NEAR(pRestored->m_EditableMesh.m_vVertices[0].m_U, 0.125f, 1e-6);
    CHECK_NEAR(pRestored->m_EditableMesh.m_vVertices[0].m_V, 0.875f, 1e-6);
}

TEST(SceneSnapshot, keeps_entities_that_have_no_mesh)
{
    CComponentFactoryRegistry registry;
    CScene source;
    const int index = AddEntity(source, "bare", -1);

    CComponentManager* pComponents = source.m_vEntities[index].GetComponents();
    for (size_t i = 0; i < pComponents->GetComponentCount(); ++i)
    {
        if (pComponents->GetComponent(i)->GetType() == COMPONENT_MESH)
        {
            pComponents->RemoveComponent(i);
            break;
        }
    }

    CScene restored;
    CHECK(quark::CSceneDocument::Deserialize(quark::CSceneDocument::Serialize(source), restored, registry));

    CHECK_MSG(restored.m_vEntities.size() == 1, "a mesh-less entity was dropped by the round-trip");
    if (restored.m_vEntities.empty())
    {
        return;
    }
    CHECK(restored.m_vEntities[0].m_Name == "bare");
    CHECK(restored.m_vEntities[0].GetMeshComponent() == nullptr);
    CHECK(restored.m_vEntities[0].GetTransformComponent() != nullptr);
}

TEST(SceneSnapshot, reassigns_ids_to_match_the_entity_index)
{
    CComponentFactoryRegistry registry;
    CScene source;
    const int root = AddEntity(source, "root", -1);
    AddEntity(source, "child", root);

    CScene restored;
    CHECK(quark::CSceneDocument::Deserialize(quark::CSceneDocument::Serialize(source), restored, registry));

    CHECK(restored.m_vEntities[0].m_Id == 0);
    CHECK(restored.m_vEntities[1].m_Id == 1);
}

TEST(CSceneDocumentCaptureSnapshot, carries_selection_alongside_the_document)
{
    CScene sceneUnderTest;
    AddEntity(sceneUnderTest, "a", -1);
    AddEntity(sceneUnderTest, "b", -1);
    sceneUnderTest.m_Selected = 1;
    sceneUnderTest.m_vSelectedEntities = { 0, 1 };

    const quark::SSceneSnapshot snapshot = quark::CSceneDocument::CaptureSnapshot(sceneUnderTest);
    CHECK(snapshot.m_Selected == 1);
    CHECK(snapshot.m_vSelectedEntities.size() == 2);
    CHECK(snapshot.m_vSelectedEntities[0] == 0);
    CHECK(snapshot.m_vSelectedEntities[1] == 1);
    CHECK(!snapshot.m_vEntities.empty());
}

TEST(CSceneDocumentCaptureSnapshot, shares_unchanged_entities_with_the_previous_step)
{
    CScene sceneUnderTest;
    AddEntity(sceneUnderTest, "a", -1);
    AddEntity(sceneUnderTest, "b", -1);
    const quark::SSceneSnapshot first = quark::CSceneDocument::CaptureSnapshot(sceneUnderTest);
    CHECK(nlohmann::json::parse(first.Document()) ==
          nlohmann::json::parse(quark::CSceneDocument::Serialize(sceneUnderTest)));
    sceneUnderTest.m_vEntities[1].m_Name = "renamed";
    const quark::SSceneSnapshot second = quark::CSceneDocument::CaptureSnapshot(sceneUnderTest, &first);
    CHECK(second.m_vEntities.size() == 2);
    CHECK(second.m_vEntities[0] == first.m_vEntities[0]);
    CHECK(second.m_vEntities[1] != first.m_vEntities[1]);
    CHECK(!second.HasSameContent(first));
    CHECK(quark::CSceneDocument::CaptureSnapshot(sceneUnderTest).HasSameContent(second));
    CComponentFactoryRegistry registry;
    CScene restored;
    CHECK(quark::CSceneDocument::Deserialize(second.Document(), restored, registry));
    CHECK(restored.m_vEntities.size() == 2);
    CHECK(restored.m_vEntities[1].m_Name == "renamed");
}

TEST(CSceneDocumentCaptureSnapshot, serializes_only_the_changed_ids_it_is_given)
{
    CScene sceneUnderTest;
    AddEntity(sceneUnderTest, "a", -1);
    AddEntity(sceneUnderTest, "b", -1);
    AddEntity(sceneUnderTest, "c", -1);
    const quark::SSceneSnapshot first = quark::CSceneDocument::CaptureSnapshot(sceneUnderTest);
    CHECK(first.m_vEntityIds.size() == 3);
    CHECK(first.m_Revision != 0);
    sceneUnderTest.m_vEntities[0].m_Name = "a2";
    sceneUnderTest.m_vEntities[2].m_Name = "c2";
    const std::unordered_set<int> changed = { sceneUnderTest.m_vEntities[2].m_Id };
    const quark::SSceneSnapshot second = quark::CSceneDocument::CaptureSnapshot(sceneUnderTest, &first, &changed);
    CHECK(second.m_Revision != first.m_Revision);
    CHECK(second.m_vEntities[0] == first.m_vEntities[0]);
    CHECK(second.m_vEntities[1] == first.m_vEntities[1]);
    CHECK(second.m_vEntities[2] != first.m_vEntities[2]);
    CHECK(second.m_vEntities[2]->find("c2") != std::string::npos);
    std::swap(sceneUnderTest.m_vEntities[0], sceneUnderTest.m_vEntities[1]);
    const std::unordered_set<int> none;
    const quark::SSceneSnapshot third = quark::CSceneDocument::CaptureSnapshot(sceneUnderTest, &second, &none);
    CHECK(third.m_vEntities[0] == second.m_vEntities[1]);
    CHECK(third.m_vEntities[1] == second.m_vEntities[0]);
    sceneUnderTest.m_vEntities.push_back(CEntity(99));
    sceneUnderTest.m_vEntities.back().m_Name = "new";
    const quark::SSceneSnapshot fourth = quark::CSceneDocument::CaptureSnapshot(sceneUnderTest, &third, &none);
    CHECK(fourth.m_vEntities.size() == 4);
    CHECK(fourth.m_vEntities[3]->find("new") != std::string::npos);
}

TEST(CSceneDocumentCaptureSnapshot, document_restores_into_an_identical_scene)
{
    CComponentFactoryRegistry registry;
    CScene source;
    const int root = AddEntity(source, "root", -1);
    const int child = AddEntity(source, "child", root);
    source.m_vEntities[child].m_vTags = { "keep", "me" };
    CTransformComponent* pTransform = source.m_vEntities[child].GetTransformComponent();
    pTransform->m_Position = { 9.0f, 8.0f, 7.0f };
    pTransform->m_Rotation = { 1.0f, 2.0f, 3.0f };
    pTransform->m_Scale = { 4.0f, 5.0f, 6.0f };
    source.m_Selected = child;
    source.m_vSelectedEntities = { root, child };

    const quark::SSceneSnapshot before = quark::CSceneDocument::CaptureSnapshot(source);

    source.m_vEntities[child].GetTransformComponent()->m_Position = { -1.0f, 0.0f, 0.0f };
    source.m_vEntities[child].m_vTags.clear();
    source.m_vEntities.pop_back();
    source.m_Selected = 5;
    source.m_vSelectedEntities = { 7 };

    CHECK(quark::CSceneDocument::Deserialize(before.Document(), source, registry));
    source.m_Selected = before.m_Selected;
    source.m_vSelectedEntities = before.m_vSelectedEntities;

    CHECK(source.m_vEntities.size() == 2);
    CHECK(source.m_vEntities[child].m_Name == "child");
    CHECK(source.m_vEntities[child].m_vTags.size() == 2);
    ExpectVecNear(source.m_vEntities[child].GetTransformComponent()->m_Position, Vec3{ 9.0f, 8.0f, 7.0f }, 1e-6);
    ExpectVecNear(source.m_vEntities[child].GetTransformComponent()->m_Rotation, Vec3{ 1.0f, 2.0f, 3.0f }, 1e-6);
    ExpectVecNear(source.m_vEntities[child].GetTransformComponent()->m_Scale, Vec3{ 4.0f, 5.0f, 6.0f }, 1e-6);
    CHECK(source.m_Selected == child);
    CHECK(source.m_vSelectedEntities.size() == 2);
    CHECK(source.m_vSelectedEntities[0] == root);
    CHECK(source.m_vSelectedEntities[1] == child);
}

namespace
{
    class CSnapshotHistory
    {
    public:
        explicit CSnapshotHistory(CScene& scene, const CComponentFactoryRegistry& registries)
            : m_Scene(scene), m_Registry(registries)
        {
        }

        void Save()
        {
            m_Undo.push(quark::CSceneDocument::CaptureSnapshot(m_Scene));
            while (!m_Redo.empty())
            {
                m_Redo.pop();
            }
        }

        bool Undo()
        {
            if (m_Undo.empty())
            {
                return false;
            }
            const quark::SSceneSnapshot previous = m_Undo.top();
            m_Undo.pop();
            m_Redo.push(quark::CSceneDocument::CaptureSnapshot(m_Scene));
            Restore(previous);
            return true;
        }

        bool Redo()
        {
            if (m_Redo.empty())
            {
                return false;
            }
            const quark::SSceneSnapshot next = m_Redo.top();
            m_Redo.pop();
            m_Undo.push(quark::CSceneDocument::CaptureSnapshot(m_Scene));
            Restore(next);
            return true;
        }

    private:
        void Restore(const quark::SSceneSnapshot& snapshot)
        {
            CHECK(quark::CSceneDocument::Deserialize(snapshot.Document(), m_Scene, m_Registry));
            m_Scene.m_Selected = snapshot.m_Selected;
            m_Scene.m_vSelectedEntities = snapshot.m_vSelectedEntities;
        }

        CScene& m_Scene;
        const CComponentFactoryRegistry& m_Registry;
        std::stack<quark::SSceneSnapshot> m_Undo;
        std::stack<quark::SSceneSnapshot> m_Redo;
    };

    int CountEntities(const CScene& scene)
    {
        return static_cast<int>(scene.m_vEntities.size());
    }

    std::string NameAt(const CScene& scene, int index)
    {
        return scene.m_vEntities[index].m_Name;
    }
} // anonymous

TEST(SnapshotHistory, undo_and_redo_walk_a_multi_edit_session_backwards_and_forwards)
{
    CScene scene;
    CComponentFactoryRegistry registry;
    CSnapshotHistory history(scene, registry);

    AddEntity(scene, "before", -1);
    history.Save();
    AddEntity(scene, "added", -1);
    history.Save();
    scene.m_vEntities[0].m_Name = "renamed";
    history.Save();
    scene.m_vEntities.pop_back();
    CHECK(CountEntities(scene) == 1);
    CHECK(NameAt(scene, 0) == "renamed");

    CHECK(history.Undo());
    CHECK(CountEntities(scene) == 2);
    CHECK(NameAt(scene, 0) == "renamed");
    CHECK(NameAt(scene, 1) == "added");

    CHECK(history.Undo());
    CHECK(CountEntities(scene) == 2);
    CHECK(NameAt(scene, 0) == "before");

    CHECK(history.Undo());
    CHECK(CountEntities(scene) == 1);
    CHECK(NameAt(scene, 0) == "before");

    CHECK(!history.Undo());
    CHECK(CountEntities(scene) == 1);

    CHECK(history.Redo());
    CHECK(CountEntities(scene) == 2);
    CHECK(NameAt(scene, 0) == "before");

    CHECK(history.Redo());
    CHECK(CountEntities(scene) == 2);
    CHECK(NameAt(scene, 0) == "renamed");

    CHECK(history.Redo());
    CHECK(CountEntities(scene) == 1);
    CHECK(NameAt(scene, 0) == "renamed");
}

TEST(SnapshotHistory, saving_after_undo_drops_the_redo_branch)
{
    CScene scene;
    CComponentFactoryRegistry registry;
    CSnapshotHistory history(scene, registry);

    AddEntity(scene, "one", -1);
    history.Save();
    AddEntity(scene, "two", -1);
    history.Save();
    AddEntity(scene, "three", -1);
    CHECK(CountEntities(scene) == 3);

    CHECK(history.Undo());
    CHECK(CountEntities(scene) == 2);

    history.Save();
    CHECK(!history.Redo());
    CHECK(CountEntities(scene) == 2);
}

TEST(SnapshotHistory, undo_and_redo_on_empty_history_are_noops)
{
    CScene scene;
    CComponentFactoryRegistry registry;
    CSnapshotHistory history(scene, registry);

    CHECK(!history.Undo());
    CHECK(!history.Redo());
    CHECK(scene.m_vEntities.empty());

    AddEntity(scene, "one", -1);
    history.Save();
    AddEntity(scene, "two", -1);
    CHECK(CountEntities(scene) == 2);

    CHECK(history.Undo());
    CHECK(CountEntities(scene) == 1);
    CHECK(NameAt(scene, 0) == "one");

    CHECK(!history.Undo());
    CHECK(CountEntities(scene) == 1);

    CHECK(history.Redo());
    CHECK(CountEntities(scene) == 2);
    CHECK(NameAt(scene, 1) == "two");

    CHECK(!history.Redo());
    CHECK(CountEntities(scene) == 2);
}

namespace
{
    class CTestGaugeComponent : public IComponent
    {
    public:
        int m_Reading = 0;
        std::string m_Label;

        CTestGaugeComponent() = default;

        std::string GetTypeName() const override
        {
            return "Test Gauge";
        }
        EComponentType GetType() const override
        {
            return COMPONENT_CUSTOM;
        }

        void Serialize(nlohmann::json& json) const override
        {
            json["reading"] = m_Reading;
            json["label"] = m_Label;
        }

        void Deserialize(const nlohmann::json& json) override
        {
            if (json.contains("reading"))
            {
                m_Reading = json["reading"];
            }
            if (json.contains("label"))
            {
                m_Label = json["label"];
            }
        }
    };

    const char* const s_pGaugeTypeName = "Test Gauge";
} // anonymous

TEST(ComponentFactory, registered_custom_component_survives_a_snapshot_round_trip)
{
    CComponentFactoryRegistry registry;
    registry.Register(s_pGaugeTypeName,
                      []()
                      {
                          return std::make_shared<CTestGaugeComponent>();
                      });

    CScene source;
    const int index = AddEntity(source, "gauged", -1);
    auto pGauge = std::make_shared<CTestGaugeComponent>();
    pGauge->m_Reading = 42;
    pGauge->m_Label = "pressure";
    pGauge->m_Enabled = false;
    source.m_vEntities[index].m_pComponents->AddComponent(pGauge);

    const quark::SSceneSnapshot before = quark::CSceneDocument::CaptureSnapshot(source);

    source.m_vEntities.clear();

    CHECK(quark::CSceneDocument::Deserialize(before.Document(), source, registry));
    CHECK(source.m_vEntities.size() == 1);

    const auto pRestored = source.m_vEntities[0].m_pComponents->GetComponentOfType<CTestGaugeComponent>();
    CHECK(pRestored != nullptr);
    if (pRestored)
    {
        CHECK(pRestored->m_Reading == 42);
        CHECK(pRestored->m_Label == "pressure");
        CHECK(pRestored->m_Enabled == false);
    }

    registry.Unregister(s_pGaugeTypeName);
}

TEST(ComponentFactory, unregistered_custom_component_is_dropped_without_losing_the_entity)
{
    CComponentFactoryRegistry registry;
    CScene source;
    const int index = AddEntity(source, "gauged", -1);
    auto pGauge = std::make_shared<CTestGaugeComponent>();
    pGauge->m_Reading = 7;
    source.m_vEntities[index].m_pComponents->AddComponent(pGauge);

    const std::string document = quark::CSceneDocument::Serialize(source);

    CScene restored;
    CHECK(quark::CSceneDocument::Deserialize(document, restored, registry));
    CHECK(restored.m_vEntities.size() == 1);
    CHECK(restored.m_vEntities[0].m_pComponents->GetComponentOfType<CTestGaugeComponent>() == nullptr);
    CHECK(restored.m_vEntities[0].m_pComponents->GetTransform() != nullptr);
}

TEST(ComponentFactory, built_in_type_names_keep_resolving_alongside_plugin_registrations)
{
    CComponentFactoryRegistry registry;
    registry.Register(s_pGaugeTypeName,
                      []()
                      {
                          return std::make_shared<CTestGaugeComponent>();
                      });

    CHECK(registry.Create("Transform") != nullptr);
    CHECK(registry.Create("Mesh") != nullptr);
    CHECK(registry.Create("Material") != nullptr);
    CHECK(registry.Create("Light") != nullptr);
    CHECK(registry.Create("Collision") != nullptr);
    CHECK(registry.Create("Text") != nullptr);
    CHECK(registry.Create("3D Text") != nullptr);
    CHECK(registry.Create("Test Gauge") != nullptr);
    CHECK(registry.Create("Not A Real Component") == nullptr);

    registry.Unregister(s_pGaugeTypeName);
    CHECK(registry.Create("Test Gauge") == nullptr);
    CHECK(registry.Create("Transform") != nullptr);
}

TEST(ComponentFactory, empty_registrations_are_ignored)
{
    CComponentFactoryRegistry registry;
    CHECK(!registry.Register("",
                             []()
                             {
                                 return std::make_shared<CTestGaugeComponent>();
                             }));
    CHECK(!registry.Register("Null Factory", nullptr));
    CHECK(registry.Create("") == nullptr);
    CHECK(registry.Create("Null Factory") == nullptr);
}

TEST(ComponentFactory, built_in_type_names_cannot_be_replaced_or_unregistered)
{
    CComponentFactoryRegistry registry;
    const auto stolen = []()
    {
        return std::make_shared<CTestGaugeComponent>();
    };
    CHECK(!registry.Register("Transform", stolen));
    CHECK(!registry.Register("3D Text", stolen));

    const auto pTransform = registry.Create("Transform");
    CHECK(pTransform != nullptr);
    CHECK(pTransform->GetTypeName() == "Transform");

    registry.Unregister("Transform");
    CHECK(registry.Create("Transform") != nullptr);
}

TEST(ComponentFactory, IsBuiltIn_separates_reserved_type_names_from_registered_ones)
{
    CComponentFactoryRegistry registry;
    registry.Register(s_pGaugeTypeName,
                      []()
                      {
                          return std::make_shared<CTestGaugeComponent>();
                      });

    CHECK(registry.IsBuiltIn("Transform"));
    CHECK(registry.IsBuiltIn("3D Text"));
    CHECK(!registry.IsBuiltIn(s_pGaugeTypeName));
    CHECK(!registry.IsBuiltIn("Not A Real Component"));

    registry.Unregister(s_pGaugeTypeName);
    CHECK(!registry.IsBuiltIn(s_pGaugeTypeName));
}

TEST(ComponentFactory, TypeNames_lists_built_ins_and_registrations_in_a_stable_order)
{
    CComponentFactoryRegistry registry;
    const std::vector<std::string> vBuiltIns = registry.TypeNames();
    CHECK(vBuiltIns.size() == 49);
    CHECK(std::find(vBuiltIns.begin(), vBuiltIns.end(), "Animator") != vBuiltIns.end());
    CHECK(std::find(vBuiltIns.begin(), vBuiltIns.end(), "Tilemap") != vBuiltIns.end());
    CHECK(std::find(vBuiltIns.begin(), vBuiltIns.end(), "Audio Source") != vBuiltIns.end());
    CHECK(std::find(vBuiltIns.begin(), vBuiltIns.end(), "Audio Listener") != vBuiltIns.end());
    CHECK(std::find(vBuiltIns.begin(), vBuiltIns.end(), "Pixel Perfect Camera") != vBuiltIns.end());
    CHECK(std::find(vBuiltIns.begin(), vBuiltIns.end(), "Rigidbody") != vBuiltIns.end());
    CHECK(std::find(vBuiltIns.begin(), vBuiltIns.end(), "Script") != vBuiltIns.end());
    CHECK(std::find(vBuiltIns.begin(), vBuiltIns.end(), "Transform") != vBuiltIns.end());
    CHECK(vBuiltIns.front() == "3D Text");
    CHECK(std::find(vBuiltIns.begin(), vBuiltIns.end(), "Canvas") != vBuiltIns.end());
    CHECK(std::find(vBuiltIns.begin(), vBuiltIns.end(), "Image") != vBuiltIns.end());
    CHECK(std::find(vBuiltIns.begin(), vBuiltIns.end(), "Panel") != vBuiltIns.end());
    CHECK(std::find(vBuiltIns.begin(), vBuiltIns.end(), "Button") != vBuiltIns.end());
    CHECK(std::find(vBuiltIns.begin(), vBuiltIns.end(), "Selectable") == vBuiltIns.end());
    CHECK(std::find(vBuiltIns.begin(), vBuiltIns.end(), "Canvas Scaler") != vBuiltIns.end());
    CHECK(std::find(vBuiltIns.begin(), vBuiltIns.end(), "Graphic Raycaster") != vBuiltIns.end());
    CHECK(std::find(vBuiltIns.begin(), vBuiltIns.end(), "Rect Mask 2D") != vBuiltIns.end());
    CHECK(std::find(vBuiltIns.begin(), vBuiltIns.end(), "Event Trigger") != vBuiltIns.end());
    CHECK(std::find(vBuiltIns.begin(), vBuiltIns.end(), "Slider") != vBuiltIns.end());
    CHECK(std::find(vBuiltIns.begin(), vBuiltIns.end(), "Toggle") != vBuiltIns.end());
    CHECK(std::find(vBuiltIns.begin(), vBuiltIns.end(), "Progress Bar") != vBuiltIns.end());
    CHECK(std::find(vBuiltIns.begin(), vBuiltIns.end(), "Scroll View") != vBuiltIns.end());
    CHECK(std::find(vBuiltIns.begin(), vBuiltIns.end(), "Horizontal Layout Group") != vBuiltIns.end());
    CHECK(std::find(vBuiltIns.begin(), vBuiltIns.end(), "Vertical Layout Group") != vBuiltIns.end());
    CHECK(std::find(vBuiltIns.begin(), vBuiltIns.end(), "Grid Layout Group") != vBuiltIns.end());
    CHECK(std::find(vBuiltIns.begin(), vBuiltIns.end(), "Canvas Group") != vBuiltIns.end());
    CHECK(std::find(vBuiltIns.begin(), vBuiltIns.end(), "UI") != vBuiltIns.end());
    CHECK(std::find(vBuiltIns.begin(), vBuiltIns.end(), "Ui Button") != vBuiltIns.end());
    CHECK(std::find(vBuiltIns.begin(), vBuiltIns.end(), "Ui Inputfield") != vBuiltIns.end());
    CHECK(std::find(vBuiltIns.begin(), vBuiltIns.end(), "Ui Combo") != vBuiltIns.end());
    CHECK(std::find(vBuiltIns.begin(), vBuiltIns.end(), "Text") != vBuiltIns.end());
    CHECK(std::find(vBuiltIns.begin(), vBuiltIns.end(), "Rect Transform") != vBuiltIns.end());
    CHECK(vBuiltIns.back() == "Vertical Layout Group");
    CHECK(std::find(vBuiltIns.begin(), vBuiltIns.end(), "Camera") != vBuiltIns.end());

    registry.Register(s_pGaugeTypeName,
                      []()
                      {
                          return std::make_shared<CTestGaugeComponent>();
                      });
    const std::vector<std::string> vWithGauge = registry.TypeNames();
    CHECK(vWithGauge.size() == vBuiltIns.size() + 1);
    CHECK(std::is_sorted(vWithGauge.begin(), vWithGauge.end()));

    registry.Unregister(s_pGaugeTypeName);
    CHECK(registry.TypeNames() == vBuiltIns);
}

TEST(ComponentFactory, creates_ui_text_and_rect_transform_components)
{
    CComponentFactoryRegistry registry;

    CHECK(std::dynamic_pointer_cast<CTextComponent>(registry.Create("Text")) != nullptr);
    CHECK(std::dynamic_pointer_cast<CUiRectTransformComponent>(registry.Create("Rect Transform")) != nullptr);
    CHECK(std::dynamic_pointer_cast<CText3DComponent>(registry.Create("3D Text")) != nullptr);
}

TEST(ComponentFactory, separate_registries_do_not_share_registrations)
{
    CComponentFactoryRegistry hostRegistry;
    CComponentFactoryRegistry pluginRegistry;

    CHECK(hostRegistry.Register(s_pGaugeTypeName,
                                []()
                                {
                                    return std::make_shared<CTestGaugeComponent>();
                                }));

    CHECK(pluginRegistry.Create(s_pGaugeTypeName) == nullptr);
    CHECK(hostRegistry.Create(s_pGaugeTypeName) != nullptr);
    CHECK(pluginRegistry.Create("Transform") != nullptr);
}

TEST(PrefabDocument, serializes_and_instantiates_hierarchy_branch_with_descendants)
{
    CComponentFactoryRegistry registry;
    registry.Register(s_pGaugeTypeName,
                      []()
                      {
                          return std::make_shared<CTestGaugeComponent>();
                      });

    CScene source;
    AddEntity(source, "Unrelated", -1);
    const int root = AddEntity(source, "Vehicle", -1, true);
    const int body = AddEntity(source, "Body", root);
    const int turretGroup = AddEntity(source, "TurretGroup", root, true);
    const int cannon = AddEntity(source, "Cannon", turretGroup);

    source.m_vEntities[root].GetTransformComponent()->m_Position = { 5.0f, 0.0f, -2.0f };
    source.m_vEntities[body].GetTransformComponent()->m_Position = { 0.0f, 1.0f, 0.0f };
    source.m_vEntities[turretGroup].GetTransformComponent()->m_Position = { 0.0f, 2.0f, 0.5f };
    source.m_vEntities[cannon].GetTransformComponent()->m_Position = { 0.0f, 0.25f, 1.5f };
    source.m_vEntities[cannon].m_vTags = { "weapon", "primary" };

    auto pGauge = std::make_shared<CTestGaugeComponent>();
    pGauge->m_Reading = 108;
    pGauge->m_Label = "ammo";
    source.m_vEntities[cannon].GetComponents()->AddComponent(pGauge);

    const std::string prefabJson = quark::CSceneDocument::SerializePrefab(source, root);
    CHECK(!prefabJson.empty());

    const quark::SParsedSceneDocument parsed = quark::CSceneDocument::ParsePrefab(prefabJson);
    CHECK(parsed.m_IsValid);

    CScene target;
    AddEntity(target, "ExistingSceneEntity", -1);

    std::vector<int> vCreatedIndices;
    CHECK(quark::CSceneDocument::InstantiatePrefab(prefabJson, target, registry, -1, &vCreatedIndices));
    CHECK(!vCreatedIndices.empty() && vCreatedIndices[0] == 1);
    CHECK(target.m_vEntities.size() == 5);

    if (target.m_vEntities.size() == 5)
    {
        CHECK(target.m_vEntities[1].m_Name == "Vehicle");
        CHECK(target.m_vEntities[1].m_IsGroup);
        CHECK(target.m_vEntities[1].m_ParentId == -1);
        ExpectVecNear(target.m_vEntities[1].GetTransformComponent()->m_Position, Vec3{ 5.0f, 0.0f, -2.0f }, 1e-5);

        CHECK(target.m_vEntities[2].m_Name == "Body");
        CHECK(target.m_vEntities[2].m_ParentId == 1);
        ExpectVecNear(target.m_vEntities[2].GetTransformComponent()->m_Position, Vec3{ 0.0f, 1.0f, 0.0f }, 1e-5);

        CHECK(target.m_vEntities[3].m_Name == "TurretGroup");
        CHECK(target.m_vEntities[3].m_IsGroup);
        CHECK(target.m_vEntities[3].m_ParentId == 1);
        ExpectVecNear(target.m_vEntities[3].GetTransformComponent()->m_Position, Vec3{ 0.0f, 2.0f, 0.5f }, 1e-5);

        CHECK(target.m_vEntities[4].m_Name == "Cannon");
        CHECK(target.m_vEntities[4].m_ParentId == 3);
        ExpectVecNear(target.m_vEntities[4].GetTransformComponent()->m_Position, Vec3{ 0.0f, 0.25f, 1.5f }, 1e-5);
        CHECK(target.m_vEntities[4].m_vTags.size() == 2);

        const auto pRestoredGauge = target.m_vEntities[4].GetComponents()->GetComponentOfType<CTestGaugeComponent>();
        CHECK(pRestoredGauge != nullptr);
        if (pRestoredGauge)
        {
            CHECK(pRestoredGauge->m_Reading == 108);
            CHECK(pRestoredGauge->m_Label == "ammo");
        }
    }

    registry.Unregister(s_pGaugeTypeName);
}

TEST(PrefabDocument, decomposes_world_transform_when_saving_nested_child_as_prefab_root)
{
    CComponentFactoryRegistry registry;
    CScene source;
    const int parent = AddEntity(source, "ParentContainer", -1);
    const int subRoot = AddEntity(source, "Module", parent);
    const int leaf = AddEntity(source, "Sensor", subRoot);

    source.m_vEntities[parent].GetTransformComponent()->m_Position = { 10.0f, 20.0f, 30.0f };
    source.m_vEntities[subRoot].GetTransformComponent()->m_Position = { 1.0f, 2.0f, 3.0f };
    source.m_vEntities[leaf].GetTransformComponent()->m_Position = { 4.0f, 5.0f, 6.0f };

    const std::string prefabJson = quark::CSceneDocument::SerializePrefab(source, subRoot);
    CHECK(!prefabJson.empty());

    CScene target;
    std::vector<int> vCreatedIndices;
    CHECK(quark::CSceneDocument::InstantiatePrefab(prefabJson, target, registry, -1, &vCreatedIndices));
    CHECK(!vCreatedIndices.empty() && vCreatedIndices[0] == 0);
    CHECK(target.m_vEntities.size() == 2);
    if (target.m_vEntities.size() == 2)
    {
        CHECK(target.m_vEntities[0].m_ParentId == -1);
        ExpectVecNear(target.m_vEntities[0].GetTransformComponent()->m_Position, Vec3{ 11.0f, 22.0f, 33.0f }, 1e-4);
        CHECK(target.m_vEntities[1].m_ParentId == 0);
        ExpectVecNear(target.m_vEntities[1].GetTransformComponent()->m_Position, Vec3{ 4.0f, 5.0f, 6.0f }, 1e-4);
    }
}

TEST(PrefabDocument, instantiates_under_target_parent_and_uniquifies_names)
{
    CComponentFactoryRegistry registry;
    CScene source;
    const int root = AddEntity(source, "Crate", -1);
    AddEntity(source, "Lid", root);

    const std::string prefabJson = quark::CSceneDocument::SerializePrefab(source, root);
    CHECK(!prefabJson.empty());

    CScene target;
    const int folder = AddEntity(target, "Props", -1, true);

    std::vector<int> vFirstCreated;
    std::vector<int> vSecondCreated;
    CHECK(quark::CSceneDocument::InstantiatePrefab(prefabJson, target, registry, -1, &vFirstCreated));
    CHECK(quark::CSceneDocument::InstantiatePrefab(prefabJson, target, registry, folder, &vSecondCreated));

    CHECK(!vFirstCreated.empty() && vFirstCreated[0] == 1);
    CHECK(!vSecondCreated.empty() && vSecondCreated[0] == 3);
    CHECK(target.m_vEntities.size() == 5);
    if (target.m_vEntities.size() == 5)
    {
        CHECK(target.m_vEntities[1].m_Name == "Crate");
        CHECK(target.m_vEntities[1].m_ParentId == -1);
        CHECK(target.m_vEntities[2].m_Name == "Lid");
        CHECK(target.m_vEntities[2].m_ParentId == 1);

        CHECK(target.m_vEntities[3].m_Name == "Crate (1)");
        CHECK(target.m_vEntities[3].m_ParentId == folder);
        CHECK(target.m_vEntities[4].m_Name == "Lid (1)");
        CHECK(target.m_vEntities[4].m_ParentId == 3);
    }
}

TEST(PrefabDocument, remaps_ui_entity_references_inside_the_branch)
{
    CComponentFactoryRegistry registry;
    CScene source;
    const int outside = AddEntity(source, "Outside", -1);
    const int root = AddEntity(source, "Slider", -1);
    const int fill = AddEntity(source, "Fill", root);
    const int handle = AddEntity(source, "Handle", root);
    auto pSlider = std::make_shared<CSliderComponent>();
    pSlider->m_FillRectId = fill;
    pSlider->m_HandleRectId = handle;
    pSlider->m_Selectable.m_TargetGraphicId = handle;
    pSlider->m_vOnValueChanged = { { outside, "OnChanged" }, { -1, "OnSelf" } };
    source.m_vEntities[root].GetComponents()->AddComponent(pSlider);

    const std::string prefabJson = quark::CSceneDocument::SerializePrefab(source, root);
    CHECK(pSlider->m_FillRectId == fill);

    CScene target;
    AddEntity(target, "Existing", -1);
    AddEntity(target, "Other", -1);
    std::vector<int> vCreated;
    CHECK(quark::CSceneDocument::InstantiatePrefab(prefabJson, target, registry, -1, &vCreated));
    CHECK(vCreated.size() == 3);
    if (vCreated.size() != 3)
    {
        return;
    }
    const CSliderComponent* pLoaded = target.m_vEntities[vCreated[0]].GetSliderComponent();
    CHECK(pLoaded != nullptr);
    if (!pLoaded)
    {
        return;
    }
    CHECK(pLoaded->m_FillRectId == vCreated[1]);
    CHECK(pLoaded->m_HandleRectId == vCreated[2]);
    CHECK(pLoaded->m_Selectable.m_TargetGraphicId == vCreated[2]);
    CHECK(pLoaded->m_vOnValueChanged.size() == 2);
    CHECK(pLoaded->m_vOnValueChanged[0].m_TargetEntityId == -1);
    CHECK(pLoaded->m_vOnValueChanged[1].m_TargetEntityId == -1);
}

TEST(PrefabDocument, parses_legacy_single_entity_prefab_format)
{
    CComponentFactoryRegistry registry;
    const std::string legacyJson = R"({
        "name": "LegacyCube",
        "is_group": false,
        "tags": ["legacy"],
        "components": [
            {
                "type": "Transform",
                "data": {
                    "enabled": true,
                    "position": [3.0, 4.0, 5.0],
                    "rotation": [0.0, 0.0, 0.0],
                    "scale": [1.0, 1.0, 1.0]
                }
            },
            {
                "type": "Mesh",
                "data": {
                    "enabled": true,
                    "type": 0,
                    "asset": "",
                    "segments": 16
                }
            }
        ]
    })";

    CScene target;
    std::vector<int> vCreatedIndices;
    CHECK(quark::CSceneDocument::InstantiatePrefab(legacyJson, target, registry, -1, &vCreatedIndices));
    CHECK(vCreatedIndices.size() == 1 && vCreatedIndices[0] == 0);
    CHECK(target.m_vEntities.size() == 1);
    if (!target.m_vEntities.empty())
    {
        CHECK(target.m_vEntities[0].m_Name == "LegacyCube");
        CHECK(target.m_vEntities[0].m_vTags.size() == 1);
        ExpectVecNear(target.m_vEntities[0].GetTransformComponent()->m_Position, Vec3{ 3.0f, 4.0f, 5.0f }, 1e-5);
        CHECK(target.m_vEntities[0].GetMeshComponent() != nullptr);
        CHECK(target.m_vEntities[0].GetMeshComponent()->m_Type == OBJECT_CUBE);
    }
}

TEST(PrefabDocument, rejects_invalid_or_cyclic_prefab_documents)
{
    CComponentFactoryRegistry registry;
    CScene emptyScene;
    CHECK(quark::CSceneDocument::SerializePrefab(emptyScene, 0).empty());
    CHECK(quark::CSceneDocument::SerializePrefab(emptyScene, -1).empty());

    const std::string cyclicPrefab = R"({
        "version": "1",
        "entities": [
            { "name": "A", "parent_id": 1, "components": [] },
            { "name": "B", "parent_id": 0, "components": [] }
        ]
    })";
    CHECK(!quark::CSceneDocument::ParsePrefab(cyclicPrefab).m_IsValid);
    CHECK(!quark::CSceneDocument::InstantiatePrefab(cyclicPrefab, emptyScene, registry));
    CHECK(emptyScene.m_vEntities.empty());
}
