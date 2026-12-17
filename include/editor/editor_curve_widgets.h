#ifndef __EDITOR_EDITOR_CURVE_WIDGETS_H__
#define __EDITOR_EDITOR_CURVE_WIDGETS_H__

#include "engine/particle_settings.h"

#include <vector>

struct SCurveWidgetResult
{
    std::vector<quark::SParticleColorKey> m_vColorKeys;
    std::vector<quark::SParticleCurveKey> m_vCurveKeys;
    bool m_Started = false;
    bool m_Changed = false;
};

class CCurveWidgets
{
public:
    static SCurveWidgetResult EditGradient(const char* pId, const std::vector<quark::SParticleColorKey>& vKeys);
    static SCurveWidgetResult EditCurve(const char* pId, const std::vector<quark::SParticleCurveKey>& vKeys);
};

#endif // __EDITOR_EDITOR_CURVE_WIDGETS_H__
