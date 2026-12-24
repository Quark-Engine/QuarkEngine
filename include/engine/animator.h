#ifndef __ENGINE_ANIMATOR_H__
#define __ENGINE_ANIMATOR_H__

#include "engine/animation_clip.h"
#include "engine/blend_tree.h"
#include "nlohmann/json.hpp"

#include <functional>
#include <string>
#include <vector>

namespace quark
{
    enum class EAnimatorParameterType
    {
        FLOAT = 0,
        INT = 1,
        BOOL = 2,
        TRIGGER = 3
    };

    enum class EAnimatorConditionMode
    {
        IF = 0,
        IF_NOT = 1,
        GREATER = 2,
        LESS = 3,
        EQUALS = 4,
        NOT_EQUAL = 5
    };

    enum class EAnimatorInterruptionSource
    {
        NONE = 0,
        CURRENT_STATE = 1,
        NEXT_STATE = 2,
        CURRENT_THEN_NEXT = 3,
        NEXT_THEN_CURRENT = 4
    };

    enum class EAnimatorLayerBlending
    {
        OVERRIDE = 0,
        ADDITIVE = 1
    };

    struct SAnimatorParameter
    {
        std::string m_Name = "New Float";
        EAnimatorParameterType m_Type = EAnimatorParameterType::FLOAT;
        float m_Default = 0.0f;

        bool operator==(const SAnimatorParameter& other) const = default;
    };

    struct SAnimatorCondition
    {
        std::string m_Parameter;
        EAnimatorConditionMode m_Mode = EAnimatorConditionMode::IF;
        float m_Threshold = 0.0f;

        bool operator==(const SAnimatorCondition& other) const = default;
    };

    struct SAnimatorState
    {
        int m_Id = 0;
        int m_Machine = 0;
        std::string m_Name = "New State";
        std::string m_Motion;
        float m_Speed = 1.0f;
        bool m_SpeedParameterActive = false;
        std::string m_SpeedParameter;
        float m_CycleOffset = 0.0f;
        bool m_CycleOffsetParameterActive = false;
        std::string m_CycleOffsetParameter;
        bool m_WriteDefaults = true;
        std::string m_Tag;
        float m_X = 0.0f;
        float m_Y = 0.0f;

        bool operator==(const SAnimatorState& other) const = default;
    };

    struct SAnimatorTransition
    {
        int m_From = 0;
        int m_To = 0;
        int m_Machine = 0;
        bool m_Solo = false;
        bool m_Mute = false;
        bool m_HasExitTime = true;
        float m_ExitTime = 0.75f;
        bool m_FixedDuration = true;
        float m_Duration = 0.25f;
        float m_Offset = 0.0f;
        EAnimatorInterruptionSource m_InterruptionSource = EAnimatorInterruptionSource::NONE;
        bool m_OrderedInterruption = true;
        bool m_CanTransitionToSelf = true;
        std::vector<SAnimatorCondition> m_vConditions;

        bool operator==(const SAnimatorTransition& other) const = default;
    };

    struct SAnimatorStateMachine
    {
        int m_Id = 0;
        int m_Parent = 0;
        std::string m_Name = "New StateMachine";
        int m_DefaultState = -1;
        float m_X = 0.0f;
        float m_Y = 0.0f;
        float m_EntryX = 50.0f;
        float m_EntryY = 120.0f;
        float m_AnyStateX = 50.0f;
        float m_AnyStateY = 40.0f;
        float m_ExitX = 800.0f;
        float m_ExitY = 120.0f;
        float m_ParentX = 50.0f;
        float m_ParentY = 220.0f;

        bool operator==(const SAnimatorStateMachine& other) const = default;
    };

    struct SAnimatorLayer
    {
        std::string m_Name = "Base Layer";
        float m_Weight = 1.0f;
        EAnimatorLayerBlending m_Blending = EAnimatorLayerBlending::OVERRIDE;
        std::vector<std::string> m_vMaskBones;
        bool m_IkPass = false;
        std::vector<SAnimatorState> m_vStates;
        std::vector<SAnimatorStateMachine> m_vMachines;
        std::vector<SAnimatorTransition> m_vTransitions;
        int m_DefaultState = -1;
        int m_NextStateId = 1;
        float m_EntryX = 50.0f;
        float m_EntryY = 120.0f;
        float m_AnyStateX = 50.0f;
        float m_AnyStateY = 40.0f;
        float m_ExitX = 800.0f;
        float m_ExitY = 120.0f;

        bool operator==(const SAnimatorLayer& other) const = default;
    };

    struct SAnimatorController
    {
        std::vector<SAnimatorParameter> m_vParameters;
        std::vector<SAnimatorLayer> m_vLayers = { SAnimatorLayer{} };
        std::vector<SAnimationClip> m_vEmbeddedClips;
        std::vector<SBlendTree> m_vBlendTrees;

        bool operator==(const SAnimatorController& other) const = default;
    };

    struct SAnimatorLayerRuntime
    {
        int m_State = -1;
        float m_Time = 0.0f;
        float m_PreviousTime = 0.0f;
        float m_Length = 0.0f;
        int m_NextState = -1;
        float m_NextTime = 0.0f;
        float m_PreviousNextTime = 0.0f;
        float m_NextLength = 0.0f;
        int m_Transition = -1;
        float m_TransitionTime = 0.0f;
        float m_TransitionDuration = 0.0f;
        float m_Weight = 1.0f;
    };

    struct SAnimatorRuntime
    {
        std::vector<float> m_vParameters;
        std::vector<SAnimatorLayerRuntime> m_vLayers;
        bool m_Started = false;
    };

    struct SAnimatorPoseValue
    {
        std::string m_Path;
        EAnimationProperty m_Property = EAnimationProperty::POSITION_X;
        float m_Value = 0.0f;
    };

    struct SAnimatorSkeletonSample
    {
        const SAnimationClip* m_pClip = nullptr;
        float m_Time = 0.0f;
        float m_Weight = 1.0f;
        float m_RootTime = 0.0f;
        float m_PreviousRootTime = 0.0f;
    };

    struct SAnimatorSkeletonLayer
    {
        int m_Index = 0;
        std::vector<SAnimatorSkeletonSample> m_vSamples;
        std::vector<SAnimatorSkeletonSample> m_vNextSamples;
        float m_Blend = 0.0f;
        float m_Weight = 1.0f;
        bool m_Additive = false;
        std::vector<std::string> m_vMaskBones;
    };

    struct SAnimatorPose
    {
        bool m_HasSprite = false;
        std::string m_SpritePath;
        std::string m_Sprite;
        int m_SpriteIndex = 0;
        bool m_WriteDefaults = true;
        std::vector<SAnimatorPoseValue> m_vValues;
        std::vector<SAnimatorSkeletonLayer> m_vSkeletonLayers;
    };

    struct SAnimatorBinding
    {
        std::string m_Path;
        EAnimationProperty m_Property = EAnimationProperty::POSITION_X;

        bool operator==(const SAnimatorBinding& other) const = default;
    };

    struct SAnimatorFiredEvent
    {
        SAnimationEvent m_Event;
        std::string m_Clip;
        int m_Layer = 0;
    };

    using FAnimationClipResolver = std::function<const SAnimationClip*(const std::string& motion)>;

    namespace animator
    {
        constexpr int ANY_STATE = -1;
        constexpr int ENTRY = -2;
        constexpr int EXIT = -3;
        constexpr int ROOT_MACHINE = 0;
        constexpr int MAX_LAYERS = 32;
        constexpr int MAX_STATES = 512;
        constexpr int MAX_PARAMETERS = 256;
        constexpr int MAX_TRANSITIONS = 2048;
        constexpr int MAX_CONDITIONS = 32;
        constexpr int MAX_EMBEDDED_CLIPS = 256;
        constexpr int MAX_BLEND_TREES = 256;
        constexpr int MAX_MACHINES = 256;
        constexpr int MAX_MASK_BONES = 256;
        constexpr float MAX_SPEED = 100.0f;
        constexpr char EMBEDDED_PREFIX = '#';

        int FindParameter(const SAnimatorController& controller, const std::string& name);
        int FindState(const SAnimatorLayer& layer, int id);
        int FindStateByName(const SAnimatorLayer& layer, const std::string& name);
        int FindMachine(const SAnimatorLayer& layer, int id);
        int FindLayer(const SAnimatorController& controller, const std::string& name);
        int FindBlendTree(const SAnimatorController& controller, const std::string& motion);
        std::string GetStatePath(const SAnimatorLayer& layer, const SAnimatorState& state);
        std::vector<int> GetMachineChain(const SAnimatorLayer& layer, int machine);
        int GetNodeMachine(const SAnimatorLayer& layer, int id);
        std::vector<const SAnimationClip*> CollectMotionClips(const SAnimatorController& controller,
                                                              const std::string& motion,
                                                              const FAnimationClipResolver& fnResolve);
        std::string EmbeddedMotion(int clip);
        const SAnimationClip* FindEmbeddedClip(const SAnimatorController& controller, const std::string& motion);

        void Reset(const SAnimatorController& controller, SAnimatorRuntime& runtime);
        void Advance(const SAnimatorController& controller, SAnimatorRuntime& runtime, float deltaTime,
                     const FAnimationClipResolver& fnResolve, std::vector<SAnimatorFiredEvent>* pvEvents);
        void EvaluatePose(const SAnimatorController& controller, const SAnimatorRuntime& runtime,
                          const FAnimationClipResolver& fnResolve, SAnimatorPose& outPose);
        void CollectBindings(const SAnimatorController& controller, const FAnimationClipResolver& fnResolve,
                             std::vector<SAnimatorBinding>& vOutBindings, bool& outAnimatesSprite);
        bool AnimatesSkeleton(const SAnimatorController& controller, const FAnimationClipResolver& fnResolve);
        bool Play(const SAnimatorController& controller, SAnimatorRuntime& runtime, const std::string& state, int layer,
                  float normalizedTime, const FAnimationClipResolver& fnResolve);
        bool CrossFade(const SAnimatorController& controller, SAnimatorRuntime& runtime, const std::string& state,
                       float duration, int layer, bool fixedDuration, const FAnimationClipResolver& fnResolve);
        bool SetParameter(const SAnimatorController& controller, SAnimatorRuntime& runtime, int parameter, float value);
        float GetParameter(const SAnimatorController& controller, const SAnimatorRuntime& runtime, int parameter);
        const SAnimatorState* GetCurrentState(const SAnimatorController& controller, const SAnimatorRuntime& runtime,
                                              int layer);
        const SAnimatorState* GetNextState(const SAnimatorController& controller, const SAnimatorRuntime& runtime,
                                           int layer);
        const SAnimationClip* GetCurrentClip(const SAnimatorController& controller, const SAnimatorRuntime& runtime,
                                             int layer, const FAnimationClipResolver& fnResolve);
        std::vector<float> GetBlendWeights(const SAnimatorController& controller, const SAnimatorRuntime& runtime,
                                           const SBlendTree& tree);
        float GetStateLength(const SAnimatorController& controller, const SAnimatorRuntime& runtime,
                             const SAnimatorState& state, const FAnimationClipResolver& fnResolve);
        float GetStateNormalizedTime(const SAnimatorController& controller, const SAnimatorRuntime& runtime, int layer,
                                     const FAnimationClipResolver& fnResolve);
        bool IsStateFinished(const SAnimatorController& controller, const SAnimatorRuntime& runtime, int layer,
                             const FAnimationClipResolver& fnResolve);
        bool IsInTransition(const SAnimatorRuntime& runtime, int layer);
        float GetTransitionProgress(const SAnimatorRuntime& runtime, int layer);
        float GetLayerWeight(const SAnimatorController& controller, const SAnimatorRuntime& runtime, int layer);
        void SetLayerWeight(const SAnimatorController& controller, SAnimatorRuntime& runtime, int layer, float weight);

        int AddState(SAnimatorLayer& layer, const std::string& name, const std::string& motion, float x, float y,
                     int machine = ROOT_MACHINE);
        int AddMachine(SAnimatorLayer& layer, const std::string& name, float x, float y, int parent = ROOT_MACHINE);
        std::string AddBlendTree(SAnimatorController& controller);
        void RemoveState(SAnimatorLayer& layer, int id);
        void RemoveMachine(SAnimatorLayer& layer, int id);
        bool MoveToMachine(SAnimatorLayer& layer, int id, int machine);
        int GetDefaultState(const SAnimatorLayer& layer, int machine);
        void SetDefaultState(SAnimatorLayer& layer, int machine, int id);
        bool IsNodeNameUsed(const SAnimatorLayer& layer, int machine, const std::string& name, int ignoredId = -1);
        std::string UniqueStateName(const SAnimatorLayer& layer, const std::string& base, int machine = ROOT_MACHINE);
        std::string UniqueParameterName(const SAnimatorController& controller, const std::string& base);
        void RenameParameter(SAnimatorController& controller, int parameter, const std::string& name);
        void RemoveParameter(SAnimatorController& controller, int parameter);
        bool IsConditionModeAllowed(EAnimatorParameterType type, EAnimatorConditionMode mode);
        EAnimatorConditionMode DefaultConditionMode(EAnimatorParameterType type);

        SAnimatorController Clamp(const SAnimatorController& controller);
        nlohmann::json ToJson(const SAnimatorController& controller);
        SAnimatorController FromJson(const nlohmann::json& json);
        bool IsLegacyJson(const nlohmann::json& json);
        bool Load(const std::string& path, SAnimatorController& outController);
        bool Save(const std::string& path, const SAnimatorController& controller);
    } // animator
} // quark

#endif // __ENGINE_ANIMATOR_H__
