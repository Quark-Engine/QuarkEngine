#include "component.h"

#include "engine/json_fields.h"

#include <algorithm>

void CShadowCaster2DComponent::Serialize(nlohmann::json& json) const
{
    json["source"] = static_cast<int>(m_Source);
    json["self_shadows"] = m_SelfShadows;
}

void CShadowCaster2DComponent::Deserialize(const nlohmann::json& json)
{
    using namespace quark::json_fields;
    int source = static_cast<int>(m_Source);
    Read(json, "source", source);
    m_Source =
        static_cast<EShadowCaster2DSource>(std::clamp(source, 0, static_cast<int>(EShadowCaster2DSource::COLLIDER)));
    Read(json, "self_shadows", m_SelfShadows);
}
