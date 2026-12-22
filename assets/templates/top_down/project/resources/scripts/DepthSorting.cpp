#include "DepthSorting.hpp"

#include <cmath>

void DepthSorting::OnLateUpdate(float deltaTime)
{
    constexpr float ORDERS_PER_UNIT = 16.0f;
    for (CScriptEntity* pEntity : Scene::FindEntitiesWithTag(m_Tag))
    {
        const float order = std::round(-pEntity->GetWorldPosition().y * ORDERS_PER_UNIT);
        SpriteRenderer::SetOrderInLayer(pEntity, static_cast<int>(order));
    }
}

REGISTER_SCRIPT(DepthSorting)
