#ifndef __SCRIPTING_SCRIPT_CALLBACKS_H__
#define __SCRIPTING_SCRIPT_CALLBACKS_H__

namespace quark::script
{
    void RegisterInputCallbacks();
    void RegisterSceneCallbacks();
    void RegisterPhysicsCallbacks();
    void RegisterRenderCallbacks();
    void RegisterDebugCallbacks();
    void RegisterEventCallbacks();
    void RegisterCameraCallbacks();
    void RegisterApplicationCallbacks();
    void RegisterUiCallbacks();
    void RegisterParticleCallbacks();
    void RegisterSpriteCallbacks();
    void RegisterLight2DCallbacks();
    void RegisterAnimatorCallbacks();
    void RegisterAnimatorIkCallbacks();
    void RegisterAudioCallbacks();
    void RegisterSaveCallbacks();
} // quark::script

#endif // __SCRIPTING_SCRIPT_CALLBACKS_H__
