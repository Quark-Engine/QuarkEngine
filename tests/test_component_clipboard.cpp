#include "test_harness.h"

#include "editor/editor_component_clipboard.h"
#include "engine/component_factory_registry.h"
#include "scripting/script_component.h"

#include <memory>
#include <string>
#include <utility>

namespace
{
    CEntity MakeEntity(const std::string& name)
    {
        CEntity entity;
        entity.m_Name = name;
        return entity;
    }

    nlohmann::json ToJson(const IComponent& component)
    {
        nlohmann::json json = nlohmann::json::object();
        component.Serialize(json);
        return json;
    }

    class CPluginThing : public IComponent
    {
    public:
        CPluginThing() : IComponent(COMPONENT_CUSTOM, "Plugin Thing")
        {
        }

        std::string GetTypeName() const override
        {
            return "Plugin Thing";
        }

        void Serialize(nlohmann::json& json) const override
        {
            json["power"] = m_Power;
        }

        void Deserialize(const nlohmann::json& json) override
        {
            m_Power = json.value("power", 0);
        }

    private:
        int m_Power = 0;
    };

    void ChangeValues(nlohmann::json& json)
    {
        if (json.is_structured())
        {
            for (nlohmann::json& element : json)
            {
                ChangeValues(element);
            }
        }
        else if (json.is_boolean())
        {
            json = !json.get<bool>();
        }
        else if (json.is_number_integer())
        {
            json = json.get<int>() == 0 ? 1 : 0;
        }
        else if (json.is_number())
        {
            json = json.get<double>() * 0.5 + 0.25;
        }
        else if (json.is_string() && json.get<std::string>().empty())
        {
            json = "changed";
        }
    }
} // anonymous

TEST(ComponentClipboard, RestoresDefaultsOfEveryBuiltInComponent)
{
    const CComponentFactoryRegistry factories;
    const CScene scene;
    int changedTypes = 0;
    for (const std::string& typeName : factories.TypeNames())
    {
        if (typeName == "Script")
        {
            continue;
        }
        const std::shared_ptr<IComponent> pDefault = factories.Create(typeName);
        const std::shared_ptr<IComponent> pTarget = factories.Create(typeName);
        const nlohmann::json defaults = ToJson(*pDefault);
        nlohmann::json changed = defaults;
        ChangeValues(changed);
        pTarget->Deserialize(changed);
        pTarget->m_Enabled = false;
        changedTypes += ToJson(*pTarget) != defaults ? 1 : 0;

        CComponentClipboard clipboard;
        clipboard.Copy(*pDefault, scene);
        CHECK_MSG(clipboard.ApplyTo(*pTarget, scene), typeName.c_str());
        CHECK_MSG(ToJson(*pTarget) == defaults, typeName.c_str());
        CHECK_MSG(pTarget->m_Enabled, typeName.c_str());
    }
    CHECK(changedTypes > 30);
}

TEST(ComponentClipboard, CopiesOfAnEntityKeepEveryComponent)
{
    CComponentFactoryRegistry factories;
    factories.Register("Plugin Thing",
                       []()
                       {
                           return std::make_shared<CPluginThing>();
                       });
    for (const std::string& typeName : factories.TypeNames())
    {
        CEntity source = MakeEntity("source");
        const std::shared_ptr<IComponent> pComponent = factories.Create(typeName);
        nlohmann::json changed = ToJson(*pComponent);
        ChangeValues(changed);
        pComponent->Deserialize(changed);
        source.GetComponents()->GetAllComponents().clear();
        source.GetComponents()->AddComponent(pComponent);

        CEntity copy = source;
        copy.GetComponents()->CloneCustomComponents(*source.GetComponents(), factories);
        CHECK_MSG(copy.GetComponents()->GetAllComponents().size() == 1, typeName.c_str());
        nlohmann::json expected;
        nlohmann::json actual;
        source.GetComponents()->Serialize(expected);
        copy.GetComponents()->Serialize(actual);
        CHECK_MSG(actual == expected, typeName.c_str());
    }
}

TEST(ComponentClipboard, PastesOnlyIntoTheSameType)
{
    const CScene scene;
    CComponentClipboard clipboard;
    CMaterialComponent material;
    CHECK(clipboard.IsEmpty());
    CHECK(!clipboard.ApplyTo(material, scene));

    CRigidbodyComponent body;
    body.m_Mass = 7.0f;
    clipboard.Copy(body, scene);
    CRigidbodyComponent target;
    CHECK(!clipboard.CanApplyTo(material));
    CHECK(clipboard.ApplyTo(target, scene));
    CHECK_NEAR(target.m_Mass, 7.0f, 1e-6f);
}

TEST(ComponentClipboard, ClearsTheModelOfAMesh)
{
    const CScene scene;
    CComponentClipboard clipboard;
    clipboard.Copy(CMeshComponent(), scene);
    CMeshComponent target;
    target.m_AssetName = "rock.obj";
    CHECK(clipboard.ApplyTo(target, scene));
    CHECK(target.m_AssetName.empty());
}

TEST(ComponentClipboard, KeepsScriptsOfDifferentClassesApart)
{
    const CScene scene;
    CScriptComponent source;
    source.m_ScriptName = "CEnemy";
    quark::script::SScriptField field;
    field.m_Name = "m_Speed";
    field.m_FloatValue = 4.0f;
    source.m_vFields.push_back(field);
    CComponentClipboard clipboard;
    clipboard.Copy(source, scene);

    CScriptComponent other;
    other.m_ScriptName = "CPlayer";
    CHECK(!clipboard.CanApplyTo(other));
    other.m_ScriptName = "CEnemy";
    CHECK(clipboard.ApplyTo(other, scene));
    CHECK(other.m_vFields.size() == 1);
    CHECK_NEAR(other.m_vFields.front().m_FloatValue, 4.0f, 1e-6f);
}

TEST(ComponentClipboard, FollowsReferencedEntitiesByName)
{
    CScene scene;
    scene.m_vEntities.push_back(MakeEntity("Floor"));
    scene.m_vEntities.push_back(MakeEntity("Door"));
    scene.m_vEntities.push_back(MakeEntity("Lamp"));
    CButtonComponent source;
    source.m_vOnClick = { { 1, "SetActive" }, { 2, "SetActive" }, { -1, "Quit" } };
    CComponentClipboard clipboard;
    clipboard.Copy(source, scene);

    CButtonComponent target;
    CHECK(clipboard.ApplyTo(target, scene));
    CHECK(target.m_vOnClick.size() == 3);
    CHECK(target.m_vOnClick[0].m_TargetEntityId == 1);

    scene.m_vEntities.erase(scene.m_vEntities.begin());
    scene.m_vEntities.back().m_Name = "Torch";
    CHECK(clipboard.ApplyTo(target, scene));
    CHECK(target.m_vOnClick[0].m_TargetEntityId == 0);
    CHECK(target.m_vOnClick[1].m_TargetEntityId == -1);
    CHECK(target.m_vOnClick[2].m_TargetEntityId == -1);
}
