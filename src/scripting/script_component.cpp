#include "scripting/script_component.h"
#include "entity.h"

#include <algorithm>

namespace quark::script
{
    SScriptTransform CScriptEntity::GetFallbackTransform()
    {
        CTransformComponent* pTransform = GetTransformComponent();
        if (pTransform)
        {
            pTransform->ClearLocalMatrixOverride();
            m_pPosition = &pTransform->m_Position;
            m_pRotation = &pTransform->m_Rotation;
            m_pScale = &pTransform->m_Scale;
            m_pHasLocalMatrixOverride = &pTransform->m_HasLocalMatrixOverride;
            return SScriptTransform{ *m_pPosition, *m_pRotation, *m_pScale };
        }
        static Vec3 s_DummyPos{ 0.0f, 0.0f, 0.0f };
        static Vec3 s_DummyRot{ 0.0f, 0.0f, 0.0f };
        static Vec3 s_DummyScale{ 1.0f, 1.0f, 1.0f };
        return SScriptTransform{ s_DummyPos, s_DummyRot, s_DummyScale };
    }

    int CScriptEntity::GetId() const
    {
        return m_pEntity ? m_pEntity->m_Id : -1;
    }

    std::string CScriptEntity::GetName() const
    {
        return m_pEntity ? m_pEntity->m_Name : "";
    }

    void CScriptEntity::SetName(const std::string& name)
    {
        if (m_pEntity)
        {
            m_pEntity->m_Name = name;
        }
    }

    bool CScriptEntity::HasTag(const std::string& tag) const
    {
        if (!m_pEntity)
        {
            return false;
        }
        for (const std::string& existing : m_pEntity->m_vTags)
        {
            if (existing == tag)
            {
                return true;
            }
        }
        return false;
    }

    void CScriptEntity::AddTag(const std::string& tag)
    {
        if (m_pEntity && !tag.empty() && !HasTag(tag))
        {
            m_pEntity->m_vTags.push_back(tag);
        }
    }

    void CScriptEntity::RemoveTag(const std::string& tag)
    {
        if (!m_pEntity)
        {
            return;
        }
        std::vector<std::string>& vTags = m_pEntity->m_vTags;
        vTags.erase(std::remove(vTags.begin(), vTags.end(), tag), vTags.end());
    }

    std::vector<std::string> CScriptEntity::GetTags() const
    {
        return m_pEntity ? m_pEntity->m_vTags : std::vector<std::string>{};
    }

    int CScriptEntity::GetLayer() const
    {
        return m_pEntity ? m_pEntity->m_Layer : 0;
    }

    void CScriptEntity::SetLayer(int layer)
    {
        if (m_pEntity)
        {
            m_pEntity->m_Layer = std::clamp(layer, 0, 31);
        }
    }

    Color CScriptEntity::GetMaterialColor() const
    {
        if (m_pEntity)
        {
            if (const CMaterialComponent* pMat = m_pEntity->GetMaterialComponent())
            {
                return pMat->m_Color;
            }
        }
        return WHITE;
    }

    void CScriptEntity::SetMaterialColor(const Color& color)
    {
        if (!m_pEntity)
        {
            return;
        }
        CMaterialComponent* pMat = m_pEntity->GetMaterialComponent();
        if (!pMat && m_pEntity->GetComponents())
        {
            m_pEntity->GetComponents()->AddComponent(std::make_shared<CMaterialComponent>());
            pMat = m_pEntity->GetMaterialComponent();
        }
        if (pMat)
        {
            pMat->m_Color = color;
        }
        if (CMeshComponent* pMesh = m_pEntity->GetMeshComponent())
        {
            for (int i = 0; i < pMesh->m_Model.materialCount; ++i)
            {
                if (pMesh->m_Model.materials && pMesh->m_Model.materials[i].maps)
                {
                    pMesh->m_Model.materials[i].maps[MATERIAL_MAP_DIFFUSE].color = color;
                }
            }
        }
    }

    Color CScriptEntity::GetLightColor() const
    {
        if (m_pEntity)
        {
            if (const CLightComponent* pLight = m_pEntity->GetLightComponent())
            {
                return pLight->m_Light.m_Color;
            }
        }
        return WHITE;
    }

    void CScriptEntity::SetLightColor(const Color& color)
    {
        if (m_pEntity)
        {
            if (CLightComponent* pLight = m_pEntity->GetLightComponent())
            {
                pLight->m_Light.m_Color = color;
                pLight->m_Light.m_Light.color = color;
            }
        }
    }

    float CScriptEntity::GetLightIntensity() const
    {
        if (m_pEntity)
        {
            if (const CLightComponent* pLight = m_pEntity->GetLightComponent())
            {
                return pLight->m_Light.m_Intensity;
            }
        }
        return 1.0f;
    }

    void CScriptEntity::SetLightIntensity(float intensity)
    {
        if (m_pEntity)
        {
            if (CLightComponent* pLight = m_pEntity->GetLightComponent())
            {
                pLight->m_Light.m_Intensity = intensity;
            }
        }
    }

    float CScriptEntity::GetLightRange() const
    {
        if (m_pEntity)
        {
            if (const CLightComponent* pLight = m_pEntity->GetLightComponent())
            {
                return pLight->m_Light.m_Range;
            }
        }
        return 10.0f;
    }

    void CScriptEntity::SetLightRange(float range)
    {
        if (m_pEntity)
        {
            if (CLightComponent* pLight = m_pEntity->GetLightComponent())
            {
                pLight->m_Light.m_Range = range;
            }
        }
    }

    bool CScriptEntity::IsLightEnabled() const
    {
        if (m_pEntity)
        {
            if (const CLightComponent* pLight = m_pEntity->GetLightComponent())
            {
                return pLight->m_Enabled && pLight->m_Light.m_Enabled;
            }
        }
        return false;
    }

    void CScriptEntity::SetLightEnabled(bool enabled)
    {
        if (m_pEntity)
        {
            if (CLightComponent* pLight = m_pEntity->GetLightComponent())
            {
                pLight->m_Enabled = enabled;
                pLight->m_Light.m_Enabled = enabled;
                pLight->m_Light.m_Light.enabled = enabled ? 1 : 0;
            }
        }
    }

    CTransformComponent* CScriptEntity::GetTransformComponent()
    {
        return m_pEntity ? m_pEntity->GetTransformComponent() : nullptr;
    }

    CMeshComponent* CScriptEntity::GetMeshComponent()
    {
        return m_pEntity ? m_pEntity->GetMeshComponent() : nullptr;
    }

    CMaterialComponent* CScriptEntity::GetMaterialComponent()
    {
        return m_pEntity ? m_pEntity->GetMaterialComponent() : nullptr;
    }

    CLightComponent* CScriptEntity::GetLightComponent()
    {
        return m_pEntity ? m_pEntity->GetLightComponent() : nullptr;
    }

    CCameraComponent* CScriptEntity::GetCameraComponent()
    {
        return m_pEntity ? m_pEntity->GetCameraComponent() : nullptr;
    }

    CCollisionComponent* CScriptEntity::GetCollisionComponent()
    {
        return m_pEntity ? m_pEntity->GetCollisionComponent() : nullptr;
    }

    CRigidbodyComponent* CScriptEntity::GetRigidbodyComponent()
    {
        return m_pEntity ? m_pEntity->GetRigidbodyComponent() : nullptr;
    }

    CScriptComponent::CScriptComponent() : IComponent(COMPONENT_SCRIPT, "Script")
    {
    }

    CScriptComponent::~CScriptComponent() = default;

    CScriptComponent::CScriptComponent(const CScriptComponent& other)
        : IComponent(other), m_ScriptName(other.m_ScriptName), m_ScriptPath(other.m_ScriptPath),
          m_vFields(other.m_vFields), m_pInstance(nullptr), m_pScriptEntity(nullptr)
    {
    }

    CScriptComponent& CScriptComponent::operator=(const CScriptComponent& other)
    {
        if (this == &other)
        {
            return *this;
        }

        IComponent::operator=(other);
        m_ScriptName = other.m_ScriptName;
        m_ScriptPath = other.m_ScriptPath;
        m_vFields = other.m_vFields;
        m_pInstance = nullptr;
        m_pScriptEntity = nullptr;
        return *this;
    }

    EComponentType CScriptComponent::GetType() const
    {
        return COMPONENT_SCRIPT;
    }

    std::string CScriptComponent::GetTypeName() const
    {
        return "Script";
    }

    void CScriptComponent::ForEachEntityReference(const std::function<void(int&)>& fnVisit)
    {
        for (SScriptField& field : m_vFields)
        {
            if (field.m_Type == EScriptFieldType::ENTITY_REF)
            {
                fnVisit(field.m_EntityIdValue);
            }
        }
    }

    void CScriptComponent::Serialize(nlohmann::json& json) const
    {
        json["script_name"] = m_ScriptName;
        json["script_path"] = m_ScriptPath;

        nlohmann::json fieldsArray = nlohmann::json::array();
        for (const auto& field : m_vFields)
        {
            nlohmann::json fieldJson;
            fieldJson["name"] = field.m_Name;
            fieldJson["type"] = static_cast<int>(field.m_Type);
            switch (field.m_Type)
            {
                case EScriptFieldType::FLOAT:
                    fieldJson["value"] = field.m_FloatValue;
                    break;
                case EScriptFieldType::INT:
                    fieldJson["value"] = field.m_IntValue;
                    break;
                case EScriptFieldType::BOOL:
                    fieldJson["value"] = field.m_BoolValue;
                    break;
                case EScriptFieldType::STRING:
                    fieldJson["value"] = field.m_StringValue;
                    break;
                case EScriptFieldType::VEC3:
                    fieldJson["value"] = { field.m_Vec3Value.x, field.m_Vec3Value.y, field.m_Vec3Value.z };
                    break;
                case EScriptFieldType::COLOR:
                    fieldJson["value"] = { field.m_ColorValue.r, field.m_ColorValue.g, field.m_ColorValue.b,
                                           field.m_ColorValue.a };
                    break;
                case EScriptFieldType::ENTITY_REF:
                    fieldJson["value"] = field.m_EntityIdValue;
                    break;
                case EScriptFieldType::ASSET_REF:
                    fieldJson["value"] = field.m_AssetPathValue;
                    break;
            }
            fieldsArray.push_back(fieldJson);
        }
        json["fields"] = fieldsArray;
    }

    void CScriptComponent::Deserialize(const nlohmann::json& json)
    {
        if (json.contains("script_name") && json["script_name"].is_string())
        {
            m_ScriptName = json["script_name"].get<std::string>();
        }
        if (json.contains("script_path") && json["script_path"].is_string())
        {
            m_ScriptPath = json["script_path"].get<std::string>();
        }

        if (json.contains("fields") && json["fields"].is_array())
        {
            m_vFields.clear();
            for (const auto& fieldJson : json["fields"])
            {
                if (!fieldJson.contains("name") || !fieldJson.contains("type"))
                {
                    continue;
                }

                SScriptField field;
                field.m_Name = fieldJson["name"].get<std::string>();
                field.m_Type = static_cast<EScriptFieldType>(fieldJson["type"].get<int>());

                if (fieldJson.contains("value"))
                {
                    const auto& val = fieldJson["value"];
                    switch (field.m_Type)
                    {
                        case EScriptFieldType::FLOAT:
                            if (val.is_number())
                            {
                                field.m_FloatValue = val.get<float>();
                            }
                            break;
                        case EScriptFieldType::INT:
                            if (val.is_number())
                            {
                                field.m_IntValue = val.get<int>();
                            }
                            break;
                        case EScriptFieldType::BOOL:
                            if (val.is_boolean())
                            {
                                field.m_BoolValue = val.get<bool>();
                            }
                            break;
                        case EScriptFieldType::STRING:
                            if (val.is_string())
                            {
                                field.m_StringValue = val.get<std::string>();
                            }
                            break;
                        case EScriptFieldType::VEC3:
                            if (val.is_array() && val.size() >= 3)
                            {
                                field.m_Vec3Value = { val[0].get<float>(), val[1].get<float>(), val[2].get<float>() };
                            }
                            break;
                        case EScriptFieldType::COLOR:
                            if (val.is_array() && val.size() >= 4)
                            {
                                field.m_ColorValue = { static_cast<unsigned char>(val[0].get<int>()),
                                                       static_cast<unsigned char>(val[1].get<int>()),
                                                       static_cast<unsigned char>(val[2].get<int>()),
                                                       static_cast<unsigned char>(val[3].get<int>()) };
                            }
                            break;
                        case EScriptFieldType::ENTITY_REF:
                            if (val.is_number_integer())
                            {
                                field.m_EntityIdValue = val.get<int>();
                            }
                            break;
                        case EScriptFieldType::ASSET_REF:
                            if (val.is_string())
                            {
                                field.m_AssetPathValue = val.get<std::string>();
                            }
                            break;
                    }
                }
                m_vFields.push_back(field);
            }
        }
    }

    SScriptField* CScriptComponent::FindField(const std::string& name)
    {
        for (auto& field : m_vFields)
        {
            if (field.m_Name == name)
            {
                return &field;
            }
        }
        return nullptr;
    }

    const SScriptField* CScriptComponent::FindField(const std::string& name) const
    {
        for (const auto& field : m_vFields)
        {
            if (field.m_Name == name)
            {
                return &field;
            }
        }
        return nullptr;
    }

    void CScriptComponent::SetFieldValue(const std::string& name, float value)
    {
        SScriptField* pField = FindField(name);
        if (pField)
        {
            pField->m_FloatValue = value;
        }
    }

    void CScriptComponent::SetFieldValue(const std::string& name, int value)
    {
        SScriptField* pField = FindField(name);
        if (pField)
        {
            pField->m_IntValue = value;
        }
    }

    void CScriptComponent::SetFieldValue(const std::string& name, bool value)
    {
        SScriptField* pField = FindField(name);
        if (pField)
        {
            pField->m_BoolValue = value;
        }
    }

    void CScriptComponent::SetFieldValue(const std::string& name, const std::string& value)
    {
        SScriptField* pField = FindField(name);
        if (pField)
        {
            pField->m_StringValue = value;
        }
    }

    void CScriptComponent::SetFieldValue(const std::string& name, const Vec3& value)
    {
        SScriptField* pField = FindField(name);
        if (pField)
        {
            pField->m_Vec3Value = value;
        }
    }

    void CScriptComponent::SetFieldValue(const std::string& name, const Color& value)
    {
        SScriptField* pField = FindField(name);
        if (pField)
        {
            pField->m_ColorValue = value;
        }
    }

    void CScriptComponent::SetFieldEntityId(const std::string& name, int entityId)
    {
        SScriptField* pField = FindField(name);
        if (pField)
        {
            pField->m_EntityIdValue = entityId;
        }
    }

    void CScriptComponent::SetFieldAssetPath(const std::string& name, const std::string& assetPath)
    {
        SScriptField* pField = FindField(name);
        if (pField)
        {
            pField->m_AssetPathValue = assetPath;
        }
    }

    void CScriptComponent::SyncWithHeaderFields(const std::vector<SScriptField>& vHeaderFields)
    {
        std::vector<SScriptField> vUpdated;
        vUpdated.reserve(vHeaderFields.size());

        for (const auto& headerField : vHeaderFields)
        {
            const SScriptField* pExisting = FindField(headerField.m_Name);
            if (pExisting && pExisting->m_Type == headerField.m_Type)
            {
                vUpdated.push_back(*pExisting);
                vUpdated.back().m_AssetFilter = headerField.m_AssetFilter;
            }
            else
            {
                vUpdated.push_back(headerField);
            }
        }

        m_vFields = std::move(vUpdated);
    }

    std::vector<std::string> CScriptComponent::ApplyFieldsToInstance(FScriptFieldSetter pfnSetField)
    {
        std::vector<std::string> vUnreached;
        if (!m_pInstance)
        {
            return vUnreached;
        }
        for (const SScriptField& field : m_vFields)
        {
            bool applied = false;
            const auto fnApply = [&](auto pfnSet, auto pfnGet, const auto& value)
            {
                (m_pInstance->*pfnSet)(field.m_Name, value);
                std::decay_t<decltype(value)> current = value;
                applied = (m_pInstance->*pfnGet)(field.m_Name, current) ||
                    (pfnSetField && pfnSetField(m_pInstance, field.m_Name.c_str(), &value));
            };
            switch (field.m_Type)
            {
                case EScriptFieldType::FLOAT:
                    fnApply(&IScript::SetPropertyFloat, &IScript::GetPropertyFloat, field.m_FloatValue);
                    break;
                case EScriptFieldType::INT:
                    fnApply(&IScript::SetPropertyInt, &IScript::GetPropertyInt, field.m_IntValue);
                    break;
                case EScriptFieldType::BOOL:
                    fnApply(&IScript::SetPropertyBool, &IScript::GetPropertyBool, field.m_BoolValue);
                    break;
                case EScriptFieldType::STRING:
                    fnApply(&IScript::SetPropertyString, &IScript::GetPropertyString, field.m_StringValue);
                    break;
                case EScriptFieldType::VEC3:
                    fnApply(&IScript::SetPropertyVec3, &IScript::GetPropertyVec3, field.m_Vec3Value);
                    break;
                case EScriptFieldType::COLOR:
                    fnApply(&IScript::SetPropertyColor, &IScript::GetPropertyColor, field.m_ColorValue);
                    break;
                case EScriptFieldType::ENTITY_REF:
                {
                    SEntityRef value;
                    value.m_EntityId = field.m_EntityIdValue;
                    value.m_pResolved = Scene::FindEntityById(field.m_EntityIdValue);
                    fnApply(&IScript::SetPropertyEntityRef, &IScript::GetPropertyEntityRef, value);
                    break;
                }
                case EScriptFieldType::ASSET_REF:
                {
                    SAssetRef value;
                    value.m_Path = field.m_AssetPathValue;
                    fnApply(&IScript::SetPropertyAssetRef, &IScript::GetPropertyAssetRef, value);
                    break;
                }
            }
            if (!applied)
            {
                vUnreached.push_back(field.m_Name);
            }
        }
        return vUnreached;
    }
} // quark::script
