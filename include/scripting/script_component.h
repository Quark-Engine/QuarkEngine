#ifndef __SCRIPT_COMPONENT_H__
#define __SCRIPT_COMPONENT_H__

#include "component.h"
#include "QuarkEngine/SDK.h"
#include "nlohmann/json.hpp"
#include <memory>
#include <string>
#include <vector>

namespace quark::script
{
    using FScriptFieldSetter = bool (*)(IScript* pScript, const char* pField, const void* pValue);
    using FScriptFieldSaver = void (*)(const IScript* pScript, CSaveData& data);
    using FScriptFieldLoader = void (*)(IScript* pScript, const CSaveData& data);

    enum class EScriptFieldType
    {
        FLOAT,
        INT,
        BOOL,
        STRING,
        VEC3,
        COLOR,
        ENTITY_REF,
        ASSET_REF
    };

    struct SScriptField
    {
        std::string m_Name;
        EScriptFieldType m_Type = EScriptFieldType::FLOAT;
        float m_FloatValue = 0.0f;
        int m_IntValue = 0;
        bool m_BoolValue = false;
        std::string m_StringValue;
        Vec3 m_Vec3Value = { 0.0f, 0.0f, 0.0f };
        Color m_ColorValue = { 255, 255, 255, 255 };
        int m_EntityIdValue = -1;
        std::string m_AssetPathValue;
        std::string m_AssetFilter;
    };

    class CScriptComponent : public IComponent
    {
    public:
        std::string m_ScriptName;
        std::string m_ScriptPath;
        std::vector<SScriptField> m_vFields;

        IScript* m_pInstance = nullptr;
        std::unique_ptr<CScriptEntity> m_pScriptEntity;
        bool m_IsStarted = false;

        CScriptComponent();
        ~CScriptComponent() override;

        CScriptComponent(const CScriptComponent& other);
        CScriptComponent& operator=(const CScriptComponent& other);

        EComponentType GetType() const override;
        std::string GetTypeName() const override;

        void Serialize(nlohmann::json& json) const override;
        void Deserialize(const nlohmann::json& json) override;
        void ForEachEntityReference(const std::function<void(int&)>& fnVisit) override;

        SScriptField* FindField(const std::string& name);
        const SScriptField* FindField(const std::string& name) const;

        void SetFieldValue(const std::string& name, float value);
        void SetFieldValue(const std::string& name, int value);
        void SetFieldValue(const std::string& name, bool value);
        void SetFieldValue(const std::string& name, const std::string& value);
        void SetFieldValue(const std::string& name, const Vec3& value);
        void SetFieldValue(const std::string& name, const Color& value);
        void SetFieldEntityId(const std::string& name, int entityId);
        void SetFieldAssetPath(const std::string& name, const std::string& assetPath);

        void SyncWithHeaderFields(const std::vector<SScriptField>& vHeaderFields);
        std::vector<std::string> ApplyFieldsToInstance(FScriptFieldSetter pfnSetField);
    };
} // quark::script

using CScriptComponent = ::quark::script::CScriptComponent;

#endif // __SCRIPT_COMPONENT_H__
