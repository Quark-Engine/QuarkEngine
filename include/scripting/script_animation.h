#ifndef __SCRIPTING_SCRIPT_ANIMATION_H__
#define __SCRIPTING_SCRIPT_ANIMATION_H__

#include "component.h"
#include "scene.h"

namespace quark::script
{
    void UpdateAnimators(CScene& scene, float deltaTime, EAnimatorUpdateMode mode);
} // quark::script

#endif // __SCRIPTING_SCRIPT_ANIMATION_H__
