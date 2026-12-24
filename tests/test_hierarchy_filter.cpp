#include "test_harness.h"

#include "editor/editor_hierarchy_filter.h"
#include "engine/component_factory_registry.h"
#include "scripting/script_component.h"

#include <memory>
#include <string>
#include <vector>

namespace
{
    void AddEntity(CScene& scene, const std::string& name, int parentId, const std::vector<std::string>& vTypeNames)
    {
        const CComponentFactoryRegistry factories;
        CEntity entity;
        entity.m_Id = static_cast<int>(scene.m_vEntities.size());
        entity.m_Name = name;
        entity.m_ParentId = parentId;
        for (const std::string& typeName : vTypeNames)
        {
            entity.GetComponents()->AddComponent(factories.Create(typeName));
        }
        scene.m_vEntities.push_back(entity);
    }

    CScene MakeScene()
    {
        CScene scene;
        AddEntity(scene, "Level", -1, {});
        AddEntity(scene, "Red Lamp", 0, { "Light" });
        AddEntity(scene, "Hero", 0, { "Sprite Renderer", "Rigidbody 2D" });
        AddEntity(scene, "Crate", -1, { "Rigidbody" });
        AddEntity(scene, "Enemy", -1, { "Sprite Renderer" });
        scene.m_vEntities[2].m_vTags = { "Main Player" };
        const std::shared_ptr<CScriptComponent> pScript = std::make_shared<CScriptComponent>();
        pScript->m_ScriptName = "EnemyChase";
        scene.m_vEntities[4].GetComponents()->AddComponent(pScript);
        return scene;
    }

    std::string FindMatches(const CScene& scene, const std::string& query)
    {
        CHierarchyFilter filter;
        filter.Update(query, scene);
        std::string matches;
        for (int entityIndex = 0; entityIndex < static_cast<int>(scene.m_vEntities.size()); ++entityIndex)
        {
            if (filter.Matches(entityIndex))
            {
                matches += std::to_string(entityIndex);
            }
        }
        return matches;
    }
} // anonymous

TEST(HierarchyFilter, EmptyQueryShowsEverything)
{
    const CScene scene = MakeScene();
    CHierarchyFilter filter;
    for (const std::string& query : { std::string(), std::string("   "), std::string("t:"), std::string("tag: ") })
    {
        filter.Update(query, scene);
        CHECK(!filter.IsActive());
        CHECK(filter.Matches(0) && filter.IsVisible(4));
    }
}

TEST(HierarchyFilter, FindsNamesAndTags)
{
    const CScene scene = MakeScene();
    CHECK(FindMatches(scene, "LAMP") == "1");
    CHECK(FindMatches(scene, "red lamp") == "1");
    CHECK(FindMatches(scene, "\"red lamp\"") == "1");
    CHECK(FindMatches(scene, "\"lamp red\"").empty());
    CHECK(FindMatches(scene, "player") == "2");
    CHECK(FindMatches(scene, "tag:player") == "2");
    CHECK(FindMatches(scene, "tag: main player") == "2");
    CHECK(FindMatches(scene, "tag:hero").empty());
}

TEST(HierarchyFilter, FindsComponentsAndScripts)
{
    const CScene scene = MakeScene();
    CHECK(FindMatches(scene, "t:light") == "1");
    CHECK(FindMatches(scene, "t:SpriteRenderer") == "24");
    CHECK(FindMatches(scene, "t:\"sprite renderer\"") == "24");
    CHECK(FindMatches(scene, "t:rigid") == "23");
    CHECK(FindMatches(scene, "t:rigidbody") == "3");
    CHECK(FindMatches(scene, "t:enemychase") == "4");
    CHECK(FindMatches(scene, "t:script") == "4");
    CHECK(FindMatches(scene, "t:sprite hero") == "2");
    CHECK(FindMatches(scene, "t:sprite t:rigid") == "2");
    CHECK(FindMatches(scene, "t:camera").empty());
}

TEST(HierarchyFilter, KeepsParentsOfMatchesVisible)
{
    CScene scene = MakeScene();
    CHierarchyFilter filter;
    filter.Update("t:light", scene);
    CHECK(filter.IsActive());
    CHECK(filter.IsVisible(0) && !filter.Matches(0));
    CHECK(filter.IsVisible(1) && filter.Matches(1));
    CHECK(!filter.IsVisible(2) && !filter.IsVisible(3));
    CHECK(!filter.Matches(-1) && !filter.IsVisible(99));

    scene.m_vEntities[0].m_ParentId = 1;
    filter.Update("t:light", scene);
    CHECK(filter.IsVisible(0) && filter.IsVisible(1));
}

TEST(HierarchyFilter, ChangesTheComponentInTheQuery)
{
    CHECK(CHierarchyFilter::SetComponent("", "Sprite Renderer") == "t:SpriteRenderer");
    CHECK(CHierarchyFilter::SetComponent("Hero t:Light tag:\"Main Player\"", "Camera") ==
          "t:Camera Hero tag:\"Main Player\"");
    CHECK(CHierarchyFilter::SetComponent("t:Light Hero", "") == "Hero");
    CHECK(CHierarchyFilter::HasComponent("hero t:SpriteRenderer", "Sprite Renderer"));
    CHECK(CHierarchyFilter::HasComponent("t:sprite", ""));
    CHECK(!CHierarchyFilter::HasComponent("t:sprite", "Sprite Renderer"));
    CHECK(!CHierarchyFilter::HasComponent("light", "Light"));
}

TEST(HierarchyFilter, CountsComponentsOfTheScene)
{
    int spriteCount = 0;
    int scriptCount = 0;
    for (const SHierarchyComponentUsage& usage : CHierarchyFilter::CollectComponents(MakeScene()))
    {
        spriteCount += usage.m_Name == "Sprite Renderer" ? usage.m_EntityCount : 0;
        scriptCount += usage.m_Name == "EnemyChase" ? usage.m_EntityCount : 0;
        CHECK(usage.m_Name != "Camera");
    }
    CHECK(spriteCount == 2);
    CHECK(scriptCount == 1);
}
