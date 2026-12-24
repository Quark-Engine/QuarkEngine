#include "component.h"

#include "engine/json_fields.h"

#include <algorithm>
#include <string>

void CSpriteRendererComponent::Serialize(nlohmann::json& json) const
{
    json["sprite"] = m_Sprite;
    json["sprite_index"] = m_SpriteIndex;
    json["color"] = { m_Color.r, m_Color.g, m_Color.b, m_Color.a };
    json["flip_x"] = m_FlipX;
    json["flip_y"] = m_FlipY;
    json["lit"] = m_IsLit;
    quark::CSortingLayers::Get().WriteLayer(json, m_SortingLayerId);
    json["order_in_layer"] = m_OrderInLayer;
}

void CSpriteRendererComponent::Deserialize(const nlohmann::json& json)
{
    using namespace quark::json_fields;
    Read(json, "sprite", m_Sprite);
    Read(json, "sprite_index", m_SpriteIndex);
    Read(json, "color", m_Color);
    Read(json, "flip_x", m_FlipX);
    Read(json, "flip_y", m_FlipY);
    Read(json, "lit", m_IsLit);
    m_SortingLayerId = quark::CSortingLayers::Get().ReadLayer(json);
    Read(json, "order_in_layer", m_OrderInLayer);
    m_SpriteIndex = std::max(0, m_SpriteIndex);
}
