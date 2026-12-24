#include "engine/animator.h"

#include "engine/json_fields.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace quark::animator
{
    namespace
    {
        constexpr float MAX_EXIT_TIME = 1000.0f;
        constexpr float MAX_DURATION = 1000.0f;
        constexpr float MAX_POSITION = 100000.0f;
        constexpr float EMPTY_STATE_LENGTH = 1.0f;
        constexpr float EXIT_TIME_EPSILON = 0.000001f;
        constexpr int MAX_RESOLVE_DEPTH = 64;
        constexpr std::array<const char*, 4> A_PARAMETER_TYPES = { "float", "int", "bool", "trigger" };
        constexpr std::array<const char*, 6> A_CONDITION_MODES = { "if",   "if_not", "greater",
                                                                   "less", "equals", "not_equal" };
        constexpr std::array<const char*, 5> A_INTERRUPTION_SOURCES = { "none", "current_state", "next_state",
                                                                        "current_then_next", "next_then_current" };
        constexpr std::array<const char*, 2> A_LAYER_BLENDINGS = { "override", "additive" };

        struct SLayerPoseValue
        {
            float m_Value = 0.0f;
            float m_Reference = 0.0f;
        };

        struct SLayerPose
        {
            bool m_HasSprite = false;
            std::string m_SpritePath;
            std::string m_Sprite;
            int m_SpriteIndex = 0;
            std::map<std::pair<std::string, int>, SLayerPoseValue> m_Values;
            std::vector<SAnimatorSkeletonSample> m_vSkeletonSamples;
        };

        struct SMotionSample
        {
            const SAnimationClip* m_pClip = nullptr;
            float m_Weight = 1.0f;
            float m_TimeScale = 1.0f;
            float m_CycleOffset = 0.0f;
        };

        bool IsValidLayer(const SAnimatorController& controller, int layer)
        {
            return layer >= 0 && layer < static_cast<int>(controller.m_vLayers.size());
        }

        bool IsValidParameter(const SAnimatorController& controller, int parameter)
        {
            return parameter >= 0 && parameter < static_cast<int>(controller.m_vParameters.size());
        }

        float ClampFinite(float value, float minValue, float maxValue, float fallback)
        {
            return std::isfinite(value) ? std::clamp(value, minValue, maxValue) : fallback;
        }

        float NormalizeValue(EAnimatorParameterType type, float value)
        {
            if (!std::isfinite(value))
            {
                return 0.0f;
            }
            switch (type)
            {
                case EAnimatorParameterType::INT:
                    return std::round(value);
                case EAnimatorParameterType::BOOL:
                case EAnimatorParameterType::TRIGGER:
                    return value != 0.0f ? 1.0f : 0.0f;
                case EAnimatorParameterType::FLOAT:
                    break;
            }
            return value;
        }

        void SyncRuntime(const SAnimatorController& controller, SAnimatorRuntime& runtime)
        {
            const size_t count = controller.m_vParameters.size();
            for (size_t i = runtime.m_vParameters.size(); i < count; ++i)
            {
                const SAnimatorParameter& parameter = controller.m_vParameters[i];
                runtime.m_vParameters.push_back(NormalizeValue(parameter.m_Type, parameter.m_Default));
            }
            runtime.m_vParameters.resize(count);
            for (size_t i = runtime.m_vLayers.size(); i < controller.m_vLayers.size(); ++i)
            {
                SAnimatorLayerRuntime layerRuntime;
                layerRuntime.m_Weight = i == 0 ? 1.0f : controller.m_vLayers[i].m_Weight;
                runtime.m_vLayers.push_back(layerRuntime);
            }
            runtime.m_vLayers.resize(controller.m_vLayers.size());
        }

        void EnsureStarted(const SAnimatorController& controller, SAnimatorRuntime& runtime)
        {
            if (!runtime.m_Started)
            {
                Reset(controller, runtime);
            }
            SyncRuntime(controller, runtime);
        }

        const SAnimationClip* ResolveClip(const SAnimatorController& controller, const std::string& motion,
                                          const FAnimationClipResolver& fnResolve)
        {
            if (motion.empty() || motion.front() == blend_tree::MOTION_PREFIX)
            {
                return nullptr;
            }
            if (motion.front() == EMBEDDED_PREFIX)
            {
                return FindEmbeddedClip(controller, motion);
            }
            return fnResolve ? fnResolve(motion) : nullptr;
        }

        float ParameterValue(const SAnimatorController& controller, const SAnimatorRuntime& runtime,
                             const std::string& name, float fallback)
        {
            const int parameter = FindParameter(controller, name);
            return IsValidParameter(controller, parameter) &&
                    static_cast<size_t>(parameter) < runtime.m_vParameters.size()
                ? runtime.m_vParameters[static_cast<size_t>(parameter)]
                : fallback;
        }

        float StateSpeed(const SAnimatorController& controller, const SAnimatorRuntime& runtime,
                         const SAnimatorState& state)
        {
            float speed = state.m_Speed;
            if (state.m_SpeedParameterActive)
            {
                speed *= ParameterValue(controller, runtime, state.m_SpeedParameter, 1.0f);
            }
            return ClampFinite(speed, -MAX_SPEED, MAX_SPEED, 1.0f);
        }

        float StateCycleOffset(const SAnimatorController& controller, const SAnimatorRuntime& runtime,
                               const SAnimatorState& state)
        {
            return state.m_CycleOffsetParameterActive
                ? ParameterValue(controller, runtime, state.m_CycleOffsetParameter, 0.0f)
                : state.m_CycleOffset;
        }

        void CollectSamples(const SAnimatorController& controller, const SAnimatorRuntime& runtime,
                            const std::string& motion, const FAnimationClipResolver& fnResolve,
                            const SMotionSample& parent, int depth, std::vector<SMotionSample>& vOutSamples)
        {
            const int tree = FindBlendTree(controller, motion);
            if (tree < 0)
            {
                if (const SAnimationClip* pClip = ResolveClip(controller, motion, fnResolve))
                {
                    vOutSamples.push_back({ pClip, parent.m_Weight, parent.m_TimeScale, parent.m_CycleOffset });
                }
                return;
            }
            if (depth >= blend_tree::MAX_DEPTH)
            {
                return;
            }
            const SBlendTree& blendTree = controller.m_vBlendTrees[static_cast<size_t>(tree)];
            const std::vector<float> vWeights = GetBlendWeights(controller, runtime, blendTree);
            for (size_t i = 0; i < vWeights.size(); ++i)
            {
                const SBlendTreeChild& child = blendTree.m_vChildren[i];
                if (vWeights[i] <= 0.0f)
                {
                    continue;
                }
                CollectSamples(controller, runtime, child.m_Motion, fnResolve,
                               { nullptr, parent.m_Weight * vWeights[i], parent.m_TimeScale * child.m_TimeScale,
                                 parent.m_CycleOffset + child.m_CycleOffset },
                               depth + 1, vOutSamples);
            }
        }

        std::vector<SMotionSample> SampleMotion(const SAnimatorController& controller, const SAnimatorRuntime& runtime,
                                                const SAnimatorState& state, const FAnimationClipResolver& fnResolve)
        {
            std::vector<SMotionSample> vSamples;
            CollectSamples(controller, runtime, state.m_Motion, fnResolve, {}, 0, vSamples);
            return vSamples;
        }

        float SamplesLength(const std::vector<SMotionSample>& vSamples)
        {
            constexpr float MIN_TIME_SCALE = 0.01f;
            float length = 0.0f;
            float totalWeight = 0.0f;
            for (const SMotionSample& sample : vSamples)
            {
                length += sample.m_Weight * animation_clip::GetLength(*sample.m_pClip) /
                    std::max(std::fabs(sample.m_TimeScale), MIN_TIME_SCALE);
                totalWeight += sample.m_Weight;
            }
            return totalWeight > 0.0f ? length / totalWeight : EMPTY_STATE_LENGTH;
        }

        float StateLength(const SAnimatorController& controller, const SAnimatorRuntime& runtime,
                          const SAnimatorState& state, const FAnimationClipResolver& fnResolve)
        {
            return SamplesLength(SampleMotion(controller, runtime, state, fnResolve));
        }

        int FindStateInLayer(const SAnimatorLayer& layer, const std::string& name)
        {
            const std::string prefix = layer.m_Name + ".";
            const int index = FindStateByName(layer, name);
            return index < 0 && name.starts_with(prefix) ? FindStateByName(layer, name.substr(prefix.size())) : index;
        }

        const SAnimatorState* StateAt(const SAnimatorLayer& layer, int index)
        {
            return index >= 0 && index < static_cast<int>(layer.m_vStates.size())
                ? &layer.m_vStates[static_cast<size_t>(index)]
                : nullptr;
        }

        bool IsConditionMet(const SAnimatorController& controller, const SAnimatorRuntime& runtime,
                            const SAnimatorCondition& condition)
        {
            const int parameter = FindParameter(controller, condition.m_Parameter);
            if (!IsValidParameter(controller, parameter) ||
                static_cast<size_t>(parameter) >= runtime.m_vParameters.size())
            {
                return false;
            }
            const float value = runtime.m_vParameters[static_cast<size_t>(parameter)];
            switch (condition.m_Mode)
            {
                case EAnimatorConditionMode::IF:
                    return value != 0.0f;
                case EAnimatorConditionMode::IF_NOT:
                    return value == 0.0f;
                case EAnimatorConditionMode::GREATER:
                    return value > condition.m_Threshold;
                case EAnimatorConditionMode::LESS:
                    return value < condition.m_Threshold;
                case EAnimatorConditionMode::EQUALS:
                    return value == condition.m_Threshold;
                case EAnimatorConditionMode::NOT_EQUAL:
                    return value != condition.m_Threshold;
            }
            return false;
        }

        bool AreConditionsMet(const SAnimatorController& controller, const SAnimatorRuntime& runtime,
                              const SAnimatorTransition& transition)
        {
            return std::all_of(transition.m_vConditions.begin(), transition.m_vConditions.end(),
                               [&](const SAnimatorCondition& condition)
                               {
                                   return IsConditionMet(controller, runtime, condition);
                               });
        }

        bool CrossedExitTime(float exitTime, float previousNormalized, float currentNormalized, bool justEntered)
        {
            const float start = previousNormalized - exitTime - (justEntered ? EXIT_TIME_EPSILON : 0.0f);
            const float end = currentNormalized - exitTime;
            if (end < 0.0f)
            {
                return false;
            }
            if (exitTime >= 1.0f)
            {
                return start < 0.0f;
            }
            return std::floor(end) > start;
        }

        void ConsumeTriggers(const SAnimatorController& controller, SAnimatorRuntime& runtime,
                             const SAnimatorTransition& transition)
        {
            for (const SAnimatorCondition& condition : transition.m_vConditions)
            {
                const int parameter = FindParameter(controller, condition.m_Parameter);
                if (IsValidParameter(controller, parameter) &&
                    controller.m_vParameters[static_cast<size_t>(parameter)].m_Type ==
                        EAnimatorParameterType::TRIGGER &&
                    static_cast<size_t>(parameter) < runtime.m_vParameters.size())
                {
                    runtime.m_vParameters[static_cast<size_t>(parameter)] = 0.0f;
                }
            }
        }

        std::vector<int> CollectGroup(const SAnimatorLayer& layer, int from, int machine = ROOT_MACHINE)
        {
            std::vector<int> vGroup;
            bool hasSolo = false;
            for (size_t i = 0; i < layer.m_vTransitions.size(); ++i)
            {
                const SAnimatorTransition& transition = layer.m_vTransitions[i];
                if (transition.m_From == from && !transition.m_Mute &&
                    (from != ENTRY || transition.m_Machine == machine))
                {
                    vGroup.push_back(static_cast<int>(i));
                    hasSolo = hasSolo || transition.m_Solo;
                }
            }
            if (hasSolo)
            {
                std::erase_if(vGroup,
                              [&layer](int index)
                              {
                                  return !layer.m_vTransitions[static_cast<size_t>(index)].m_Solo;
                              });
            }
            return vGroup;
        }

        int ResolveTarget(const SAnimatorController& controller, SAnimatorRuntime& runtime, const SAnimatorLayer& layer,
                          int target, int machine, int depth);

        int ResolveEntry(const SAnimatorController& controller, SAnimatorRuntime& runtime, const SAnimatorLayer& layer,
                         int machine = ROOT_MACHINE, int depth = 0)
        {
            for (const int index : CollectGroup(layer, ENTRY, machine))
            {
                const SAnimatorTransition& transition = layer.m_vTransitions[static_cast<size_t>(index)];
                if (AreConditionsMet(controller, runtime, transition))
                {
                    ConsumeTriggers(controller, runtime, transition);
                    return ResolveTarget(controller, runtime, layer, transition.m_To, machine, depth);
                }
            }
            return ResolveTarget(controller, runtime, layer, GetDefaultState(layer, machine), machine, depth);
        }

        int ResolveExit(const SAnimatorController& controller, SAnimatorRuntime& runtime, const SAnimatorLayer& layer,
                        int machine, int depth)
        {
            const int index = FindMachine(layer, machine);
            if (index < 0)
            {
                return ResolveEntry(controller, runtime, layer, ROOT_MACHINE, depth);
            }
            const int parent = layer.m_vMachines[static_cast<size_t>(index)].m_Parent;
            for (const int candidate : CollectGroup(layer, machine))
            {
                const SAnimatorTransition& transition = layer.m_vTransitions[static_cast<size_t>(candidate)];
                if (AreConditionsMet(controller, runtime, transition))
                {
                    ConsumeTriggers(controller, runtime, transition);
                    return ResolveTarget(controller, runtime, layer, transition.m_To, parent, depth);
                }
            }
            return ResolveEntry(controller, runtime, layer, parent, depth);
        }

        int ResolveTarget(const SAnimatorController& controller, SAnimatorRuntime& runtime, const SAnimatorLayer& layer,
                          int target, int machine, int depth)
        {
            if (depth > MAX_RESOLVE_DEPTH)
            {
                return -1;
            }
            if (target == EXIT)
            {
                return ResolveExit(controller, runtime, layer, machine, depth + 1);
            }
            if (FindMachine(layer, target) >= 0)
            {
                return ResolveEntry(controller, runtime, layer, target, depth + 1);
            }
            return FindState(layer, target);
        }

        void EnterState(SAnimatorLayerRuntime& layerRuntime, int state, float time)
        {
            layerRuntime.m_State = state;
            layerRuntime.m_Time = time;
            layerRuntime.m_PreviousTime = time;
            layerRuntime.m_Length = 0.0f;
            layerRuntime.m_NextState = -1;
            layerRuntime.m_NextTime = 0.0f;
            layerRuntime.m_PreviousNextTime = 0.0f;
            layerRuntime.m_NextLength = 0.0f;
            layerRuntime.m_Transition = -1;
            layerRuntime.m_TransitionTime = 0.0f;
            layerRuntime.m_TransitionDuration = 0.0f;
        }

        void FinishTransition(SAnimatorLayerRuntime& layerRuntime)
        {
            const float previousTime = layerRuntime.m_PreviousNextTime;
            const float length = layerRuntime.m_NextLength;
            EnterState(layerRuntime, layerRuntime.m_NextState, layerRuntime.m_NextTime);
            layerRuntime.m_PreviousTime = previousTime;
            layerRuntime.m_Length = length;
        }

        void SyncLength(float length, float& time, float& storedLength)
        {
            if (storedLength > 0.0f && storedLength != length)
            {
                time *= length / storedLength;
            }
            storedLength = length;
        }

        void BeginTransition(const SAnimatorController& controller, const SAnimatorRuntime& runtime,
                             SAnimatorLayerRuntime& layerRuntime, const SAnimatorLayer& layer, int target,
                             int transitionIndex, float duration, bool fixedDuration, float offset,
                             const FAnimationClipResolver& fnResolve)
        {
            const SAnimatorState* pTarget = StateAt(layer, target);
            if (!pTarget)
            {
                return;
            }
            const float targetLength = StateLength(controller, runtime, *pTarget, fnResolve);
            const float targetTime = ClampFinite(offset, 0.0f, 1.0f, 0.0f) * targetLength;
            const SAnimatorState* pCurrent = StateAt(layer, layerRuntime.m_State);
            const float sourceLength = pCurrent ? StateLength(controller, runtime, *pCurrent, fnResolve) : 1.0f;
            const float seconds = std::max(0.0f, fixedDuration ? duration : duration * sourceLength);
            if (seconds <= 0.0f || !pCurrent)
            {
                EnterState(layerRuntime, target, targetTime);
                return;
            }
            layerRuntime.m_NextState = target;
            layerRuntime.m_NextTime = targetTime;
            layerRuntime.m_PreviousNextTime = targetTime;
            layerRuntime.m_NextLength = targetLength;
            layerRuntime.m_Transition = transitionIndex;
            layerRuntime.m_TransitionTime = 0.0f;
            layerRuntime.m_TransitionDuration = seconds;
        }

        bool TryTransitions(const SAnimatorController& controller, SAnimatorRuntime& runtime,
                            SAnimatorLayerRuntime& layerRuntime, const SAnimatorLayer& layer,
                            const std::vector<int>& vCandidates, int sourceState, float previousTime, float currentTime,
                            bool justEntered, int maxPriority, const FAnimationClipResolver& fnResolve, int& outTaken)
        {
            const SAnimatorState* pSource = StateAt(layer, sourceState);
            const float sourceLength = pSource ? StateLength(controller, runtime, *pSource, fnResolve) : 1.0f;
            const float previousNormalized = previousTime / sourceLength;
            const float currentNormalized = currentTime / sourceLength;
            int priority = 0;
            for (const int index : vCandidates)
            {
                if (maxPriority >= 0 && priority >= maxPriority)
                {
                    break;
                }
                ++priority;
                const SAnimatorTransition& transition = layer.m_vTransitions[static_cast<size_t>(index)];
                const bool fromAny = transition.m_From == ANY_STATE;
                if (fromAny && transition.m_To == EXIT)
                {
                    continue;
                }
                if (!transition.m_HasExitTime && transition.m_vConditions.empty())
                {
                    continue;
                }
                if (transition.m_HasExitTime &&
                    !CrossedExitTime(transition.m_ExitTime, previousNormalized, currentNormalized, justEntered))
                {
                    continue;
                }
                if (!AreConditionsMet(controller, runtime, transition))
                {
                    continue;
                }
                const std::vector<float> vParameters = runtime.m_vParameters;
                ConsumeTriggers(controller, runtime, transition);
                const int destination = ResolveTarget(controller, runtime, layer, transition.m_To,
                                                      pSource ? pSource->m_Machine : ROOT_MACHINE, 0);
                const bool toSelf = destination == layerRuntime.m_State || destination == layerRuntime.m_NextState;
                if (destination < 0 || (fromAny && !transition.m_CanTransitionToSelf && toSelf))
                {
                    runtime.m_vParameters = vParameters;
                    continue;
                }
                BeginTransition(controller, runtime, layerRuntime, layer, destination, index, transition.m_Duration,
                                transition.m_FixedDuration, transition.m_Offset, fnResolve);
                outTaken = index;
                return true;
            }
            return false;
        }

        void CollectStateEvents(const SAnimatorController& controller, const SAnimatorRuntime& runtime,
                                const SAnimatorState* pState, float fromTime, float toTime, int layer,
                                const FAnimationClipResolver& fnResolve, std::vector<SAnimatorFiredEvent>* pvEvents)
        {
            if (!pvEvents || !pState || toTime <= fromTime)
            {
                return;
            }
            const std::vector<SMotionSample> vSamples = SampleMotion(controller, runtime, *pState, fnResolve);
            const float length = SamplesLength(vSamples);
            for (const SMotionSample& sample : vSamples)
            {
                if (sample.m_TimeScale <= 0.0f)
                {
                    continue;
                }
                const float scale = animation_clip::GetLength(*sample.m_pClip) / length;
                std::vector<const SAnimationEvent*> vFired;
                animation_clip::CollectEvents(*sample.m_pClip, fromTime * scale, toTime * scale, vFired);
                for (const SAnimationEvent* pEvent : vFired)
                {
                    pvEvents->push_back({ *pEvent, sample.m_pClip->m_Name, layer });
                }
            }
        }

        void AdvanceLayer(const SAnimatorController& controller, SAnimatorRuntime& runtime, int layerIndex,
                          float deltaTime, const FAnimationClipResolver& fnResolve,
                          std::vector<SAnimatorFiredEvent>* pvEvents)
        {
            const SAnimatorLayer& layer = controller.m_vLayers[static_cast<size_t>(layerIndex)];
            SAnimatorLayerRuntime& layerRuntime = runtime.m_vLayers[static_cast<size_t>(layerIndex)];
            if (!StateAt(layer, layerRuntime.m_State))
            {
                const int entry = ResolveEntry(controller, runtime, layer);
                if (entry < 0)
                {
                    EnterState(layerRuntime, -1, 0.0f);
                    return;
                }
                EnterState(layerRuntime, entry, 0.0f);
            }
            if (layerRuntime.m_NextState >= 0 && !StateAt(layer, layerRuntime.m_NextState))
            {
                EnterState(layerRuntime, layerRuntime.m_State, layerRuntime.m_Time);
            }

            const SAnimatorState* pCurrent = StateAt(layer, layerRuntime.m_State);
            SyncLength(StateLength(controller, runtime, *pCurrent, fnResolve), layerRuntime.m_Time,
                       layerRuntime.m_Length);
            const float previousTime = layerRuntime.m_Time;
            layerRuntime.m_PreviousTime = previousTime;
            const bool justEntered = previousTime <= 0.0f;
            const float currentStep = deltaTime * StateSpeed(controller, runtime, *pCurrent);
            layerRuntime.m_Time = std::max(0.0f, layerRuntime.m_Time + currentStep);
            const bool active = layerIndex == 0 || layerRuntime.m_Weight > 0.0f;
            if (active)
            {
                CollectStateEvents(controller, runtime, pCurrent, previousTime, layerRuntime.m_Time, layerIndex,
                                   fnResolve, pvEvents);
            }

            if (layerRuntime.m_NextState >= 0)
            {
                const SAnimatorState* pNext = StateAt(layer, layerRuntime.m_NextState);
                SyncLength(StateLength(controller, runtime, *pNext, fnResolve), layerRuntime.m_NextTime,
                           layerRuntime.m_NextLength);
                const float previousNextTime = layerRuntime.m_NextTime;
                layerRuntime.m_PreviousNextTime = previousNextTime;
                layerRuntime.m_NextTime =
                    std::max(0.0f, layerRuntime.m_NextTime + deltaTime * StateSpeed(controller, runtime, *pNext));
                if (active)
                {
                    CollectStateEvents(controller, runtime, pNext, previousNextTime, layerRuntime.m_NextTime,
                                       layerIndex, fnResolve, pvEvents);
                }
                layerRuntime.m_TransitionTime += std::max(0.0f, deltaTime);
                if (layerRuntime.m_TransitionTime >= layerRuntime.m_TransitionDuration)
                {
                    FinishTransition(layerRuntime);
                    return;
                }

                int taken = -1;
                if (TryTransitions(controller, runtime, layerRuntime, layer, CollectGroup(layer, ANY_STATE),
                                   layerRuntime.m_State, previousTime, layerRuntime.m_Time, justEntered, -1, fnResolve,
                                   taken))
                {
                    return;
                }
                const SAnimatorTransition* pActive = layerRuntime.m_Transition >= 0 &&
                        layerRuntime.m_Transition < static_cast<int>(layer.m_vTransitions.size())
                    ? &layer.m_vTransitions[static_cast<size_t>(layerRuntime.m_Transition)]
                    : nullptr;
                if (!pActive || pActive->m_InterruptionSource == EAnimatorInterruptionSource::NONE)
                {
                    return;
                }
                const auto tryCurrent = [&]()
                {
                    const std::vector<int> vGroup = CollectGroup(layer, pCurrent->m_Id);
                    int priority = -1;
                    if (pActive->m_OrderedInterruption)
                    {
                        const auto it = std::find(vGroup.begin(), vGroup.end(), layerRuntime.m_Transition);
                        priority = it != vGroup.end() ? static_cast<int>(it - vGroup.begin()) : -1;
                    }
                    return TryTransitions(controller, runtime, layerRuntime, layer, vGroup, layerRuntime.m_State,
                                          previousTime, layerRuntime.m_Time, justEntered, priority, fnResolve, taken);
                };
                const auto tryNext = [&]()
                {
                    const int next = layerRuntime.m_NextState;
                    const float nextTime = layerRuntime.m_NextTime;
                    SAnimatorLayerRuntime candidate = layerRuntime;
                    FinishTransition(candidate);
                    if (TryTransitions(controller, runtime, candidate, layer,
                                       CollectGroup(layer, layer.m_vStates[static_cast<size_t>(next)].m_Id), next,
                                       previousNextTime, nextTime, previousNextTime <= 0.0f, -1, fnResolve, taken))
                    {
                        layerRuntime = candidate;
                        return true;
                    }
                    return false;
                };
                switch (pActive->m_InterruptionSource)
                {
                    case EAnimatorInterruptionSource::CURRENT_STATE:
                        tryCurrent();
                        break;
                    case EAnimatorInterruptionSource::NEXT_STATE:
                        tryNext();
                        break;
                    case EAnimatorInterruptionSource::CURRENT_THEN_NEXT:
                        if (!tryCurrent())
                        {
                            tryNext();
                        }
                        break;
                    case EAnimatorInterruptionSource::NEXT_THEN_CURRENT:
                        if (!tryNext())
                        {
                            tryCurrent();
                        }
                        break;
                    case EAnimatorInterruptionSource::NONE:
                        break;
                }
                return;
            }

            int taken = -1;
            if (TryTransitions(controller, runtime, layerRuntime, layer, CollectGroup(layer, ANY_STATE),
                               layerRuntime.m_State, previousTime, layerRuntime.m_Time, justEntered, -1, fnResolve,
                               taken))
            {
                return;
            }
            TryTransitions(controller, runtime, layerRuntime, layer, CollectGroup(layer, pCurrent->m_Id),
                           layerRuntime.m_State, previousTime, layerRuntime.m_Time, justEntered, -1, fnResolve, taken);
        }

        SLayerPose BlendLayerPoses(const SLayerPose& from, const SLayerPose& to, float weight)
        {
            SLayerPose result = from;
            result.m_vSkeletonSamples.insert(result.m_vSkeletonSamples.end(), to.m_vSkeletonSamples.begin(),
                                             to.m_vSkeletonSamples.end());
            const bool useTarget = weight >= 0.5f;
            if (to.m_HasSprite && (useTarget || !from.m_HasSprite))
            {
                result.m_HasSprite = true;
                result.m_SpritePath = to.m_SpritePath;
                result.m_Sprite = to.m_Sprite;
                result.m_SpriteIndex = to.m_SpriteIndex;
            }
            for (const auto& [key, value] : to.m_Values)
            {
                const auto it = result.m_Values.find(key);
                if (it == result.m_Values.end())
                {
                    result.m_Values[key] = value;
                    continue;
                }
                if (animation_clip::IsDiscrete(static_cast<EAnimationProperty>(key.second)))
                {
                    if (useTarget)
                    {
                        it->second = value;
                    }
                    continue;
                }
                it->second.m_Value += (value.m_Value - it->second.m_Value) * weight;
                it->second.m_Reference += (value.m_Reference - it->second.m_Reference) * weight;
            }
            return result;
        }

        float SampleTime(const SMotionSample& sample, float normalizedTime, float cycleOffset)
        {
            const SAnimationClip& clip = *sample.m_pClip;
            float phase = normalizedTime;
            if (sample.m_TimeScale < 0.0f)
            {
                phase = clip.m_LoopTime ? std::ceil(normalizedTime) - normalizedTime
                                        : 1.0f - std::min(normalizedTime, 1.0f);
            }
            return phase * animation_clip::GetLength(clip) +
                (sample.m_CycleOffset + cycleOffset + clip.m_CycleOffset) * animation_clip::GetLength(clip);
        }

        SLayerPose SampleClipPose(const SAnimationClip& clip, float clipTime)
        {
            SLayerPose pose;
            if (const SSpriteKey* pKey = animation_clip::EvaluateSprite(clip, clipTime))
            {
                pose.m_HasSprite = true;
                pose.m_SpritePath = clip.m_SpritePath;
                pose.m_Sprite = pKey->m_Sprite;
                pose.m_SpriteIndex = pKey->m_Index;
            }
            for (const SAnimationCurve& curve : clip.m_vCurves)
            {
                if (curve.m_vKeys.empty())
                {
                    continue;
                }
                SLayerPoseValue& value = pose.m_Values[{ curve.m_Path, static_cast<int>(curve.m_Property) }];
                value.m_Value = animation_clip::Evaluate(curve, clipTime);
                value.m_Reference = curve.m_vKeys.front().m_Value;
            }
            return pose;
        }

        SLayerPose SampleState(const SAnimatorController& controller, const SAnimatorRuntime& runtime,
                               const SAnimatorState& state, float time, float previousTime,
                               const FAnimationClipResolver& fnResolve)
        {
            SLayerPose result;
            const std::vector<SMotionSample> vSamples = SampleMotion(controller, runtime, state, fnResolve);
            const float length = SamplesLength(vSamples);
            const float cycleOffset = StateCycleOffset(controller, runtime, state);
            float totalWeight = 0.0f;
            for (const SMotionSample& sample : vSamples)
            {
                const SAnimationClip& clip = *sample.m_pClip;
                const float rootTime = SampleTime(sample, time / length, cycleOffset);
                const float clipTime = animation_clip::WrapTime(clip, rootTime);
                SLayerPose pose = SampleClipPose(clip, clipTime);
                if (!clip.m_ModelPath.empty())
                {
                    const float rate = animation_clip::GetLength(clip) / length;
                    const float step = (time - previousTime) * (sample.m_TimeScale < 0.0f ? -rate : rate);
                    pose.m_vSkeletonSamples.push_back({ &clip, clipTime, sample.m_Weight, rootTime, rootTime - step });
                }
                totalWeight += sample.m_Weight;
                result = totalWeight > sample.m_Weight ? BlendLayerPoses(result, pose, sample.m_Weight / totalWeight)
                                                       : std::move(pose);
            }
            return result;
        }

        void RemoveNodeTransitions(SAnimatorLayer& layer, int id)
        {
            std::erase_if(layer.m_vTransitions,
                          [id](const SAnimatorTransition& transition)
                          {
                              return transition.m_From == id || transition.m_To == id || transition.m_Machine == id;
                          });
        }

        void ClampMachines(SAnimatorLayer& layer)
        {
            for (SAnimatorStateMachine& machine : layer.m_vMachines)
            {
                std::vector<int> vVisited = { machine.m_Id };
                for (int parent = machine.m_Parent; parent != ROOT_MACHINE;)
                {
                    const int index = FindMachine(layer, parent);
                    if (index < 0 || std::find(vVisited.begin(), vVisited.end(), parent) != vVisited.end())
                    {
                        machine.m_Parent = ROOT_MACHINE;
                        break;
                    }
                    vVisited.push_back(parent);
                    parent = layer.m_vMachines[static_cast<size_t>(index)].m_Parent;
                }
            }
            for (SAnimatorState& state : layer.m_vStates)
            {
                state.m_Machine = FindMachine(layer, state.m_Machine) >= 0 ? state.m_Machine : ROOT_MACHINE;
            }
        }

        void KeepBlendTree(SAnimatorController& controller, std::string& motion, std::vector<int> vParents,
                           std::vector<int>& vKept)
        {
            if (motion.empty() || motion.front() != blend_tree::MOTION_PREFIX)
            {
                return;
            }
            const int index = FindBlendTree(controller, motion);
            if (index < 0 || vParents.size() >= static_cast<size_t>(blend_tree::MAX_DEPTH) ||
                std::find(vParents.begin(), vParents.end(), index) != vParents.end())
            {
                motion.clear();
                return;
            }
            if (std::find(vKept.begin(), vKept.end(), index) == vKept.end())
            {
                vKept.push_back(index);
            }
            vParents.push_back(index);
            for (SBlendTreeChild& child : controller.m_vBlendTrees[static_cast<size_t>(index)].m_vChildren)
            {
                KeepBlendTree(controller, child.m_Motion, vParents, vKept);
            }
        }

        void ClampBlendTrees(SAnimatorController& controller)
        {
            std::vector<int> vKept;
            for (SAnimatorLayer& layer : controller.m_vLayers)
            {
                for (SAnimatorState& state : layer.m_vStates)
                {
                    KeepBlendTree(controller, state.m_Motion, {}, vKept);
                }
            }
            std::sort(vKept.begin(), vKept.end());
            std::vector<SBlendTree> vTrees;
            for (const int index : vKept)
            {
                vTrees.push_back(blend_tree::Clamp(controller.m_vBlendTrees[static_cast<size_t>(index)]));
            }
            controller.m_vBlendTrees = std::move(vTrees);
        }

        template <size_t N> const char* EnumName(const std::array<const char*, N>& aNames, int value)
        {
            return value >= 0 && value < static_cast<int>(N) ? aNames[static_cast<size_t>(value)] : aNames[0];
        }

        template <size_t N>
        int EnumValue(const std::array<const char*, N>& aNames, const nlohmann::json& json, const char* pKey)
        {
            std::string name;
            json_fields::Read(json, pKey, name);
            const auto it = std::find_if(aNames.begin(), aNames.end(),
                                         [&name](const char* pName)
                                         {
                                             return name == pName;
                                         });
            return it != aNames.end() ? static_cast<int>(it - aNames.begin()) : 0;
        }

        void ReadPosition(const nlohmann::json& json, const char* pKey, float& outX, float& outY)
        {
            if (const auto it = json.find(pKey); it != json.end() && json_fields::IsNumberArray(*it, 2))
            {
                outX = (*it)[0].get<float>();
                outY = (*it)[1].get<float>();
            }
        }

        SAnimatorStateMachine ReadMachine(const nlohmann::json& json)
        {
            SAnimatorStateMachine machine;
            json_fields::Read(json, "id", machine.m_Id);
            json_fields::Read(json, "parent", machine.m_Parent);
            json_fields::Read(json, "name", machine.m_Name);
            json_fields::Read(json, "default_state", machine.m_DefaultState);
            ReadPosition(json, "position", machine.m_X, machine.m_Y);
            ReadPosition(json, "entry", machine.m_EntryX, machine.m_EntryY);
            ReadPosition(json, "any_state", machine.m_AnyStateX, machine.m_AnyStateY);
            ReadPosition(json, "exit", machine.m_ExitX, machine.m_ExitY);
            ReadPosition(json, "parent_node", machine.m_ParentX, machine.m_ParentY);
            return machine;
        }

        std::vector<SAnimatorCondition> ReadConditions(const nlohmann::json& json)
        {
            std::vector<SAnimatorCondition> vConditions;
            if (const auto it = json.find("conditions"); it != json.end() && it->is_array())
            {
                for (const nlohmann::json& entry : *it)
                {
                    if (!entry.is_object() || vConditions.size() >= static_cast<size_t>(MAX_CONDITIONS))
                    {
                        continue;
                    }
                    SAnimatorCondition condition;
                    json_fields::Read(entry, "parameter", condition.m_Parameter);
                    condition.m_Mode = static_cast<EAnimatorConditionMode>(EnumValue(A_CONDITION_MODES, entry, "mode"));
                    json_fields::Read(entry, "threshold", condition.m_Threshold);
                    vConditions.push_back(std::move(condition));
                }
            }
            return vConditions;
        }

        nlohmann::json WriteConditions(const std::vector<SAnimatorCondition>& vConditions)
        {
            nlohmann::json conditions = nlohmann::json::array();
            for (const SAnimatorCondition& condition : vConditions)
            {
                conditions.push_back({ { "parameter", condition.m_Parameter },
                                       { "mode", EnumName(A_CONDITION_MODES, static_cast<int>(condition.m_Mode)) },
                                       { "threshold", condition.m_Threshold } });
            }
            return conditions;
        }

        void ReadParameters(const nlohmann::json& json, SAnimatorController& controller)
        {
            if (const auto it = json.find("parameters"); it != json.end() && it->is_array())
            {
                for (const nlohmann::json& element : *it)
                {
                    if (!element.is_object() || controller.m_vParameters.size() >= static_cast<size_t>(MAX_PARAMETERS))
                    {
                        continue;
                    }
                    SAnimatorParameter parameter;
                    json_fields::Read(element, "name", parameter.m_Name);
                    parameter.m_Type =
                        static_cast<EAnimatorParameterType>(EnumValue(A_PARAMETER_TYPES, element, "type"));
                    json_fields::Read(element, "default", parameter.m_Default);
                    controller.m_vParameters.push_back(std::move(parameter));
                }
            }
        }

        SAnimatorController FromLegacyJson(const nlohmann::json& json)
        {
            using json_fields::Read;
            SAnimatorController controller;
            SAnimatorLayer& layer = controller.m_vLayers.front();
            constexpr float COLUMN_SPACING = 240.0f;
            constexpr float ROW_SPACING = 80.0f;
            constexpr int COLUMNS = 3;
            const nlohmann::json& clips = json["clips"];
            for (const nlohmann::json& element : clips)
            {
                if (!element.is_object() || controller.m_vEmbeddedClips.size() >= static_cast<size_t>(MAX_STATES))
                {
                    continue;
                }
                SAnimationClip clip;
                clip.m_Name = "Clip";
                std::string sprite;
                float fps = 12.0f;
                Read(element, "name", clip.m_Name);
                Read(element, "sprite", sprite);
                Read(element, "fps", fps);
                Read(element, "loop", clip.m_LoopTime);
                clip.m_SampleRate =
                    ClampFinite(fps, animation_clip::MIN_SAMPLE_RATE, animation_clip::MAX_SAMPLE_RATE, 12.0f);
                std::vector<int> vFrames;
                if (const auto frames = element.find("frames"); frames != element.end() && frames->is_array())
                {
                    for (const nlohmann::json& frame : *frames)
                    {
                        if (frame.is_number_integer() && frame.get<int>() >= 0 &&
                            vFrames.size() < static_cast<size_t>(animation_clip::MAX_SPRITE_KEYS))
                        {
                            vFrames.push_back(frame.get<int>());
                        }
                    }
                }
                if (vFrames.empty())
                {
                    vFrames.push_back(0);
                }
                const float frameTime = 1.0f / ClampFinite(fps, 0.1f, 120.0f, 12.0f);
                for (size_t i = 0; i < vFrames.size(); ++i)
                {
                    clip.m_vSpriteKeys.push_back({ static_cast<float>(i) * frameTime, sprite, vFrames[i] });
                }
                const int index = static_cast<int>(controller.m_vEmbeddedClips.size());
                controller.m_vEmbeddedClips.push_back(std::move(clip));
                const float x = 300.0f + static_cast<float>(index % COLUMNS) * COLUMN_SPACING;
                const float y = 200.0f + static_cast<float>(index / COLUMNS) * ROW_SPACING;
                AddState(layer, controller.m_vEmbeddedClips.back().m_Name, EmbeddedMotion(index), x, y);
            }
            ReadParameters(json, controller);
            int defaultClip = 0;
            Read(json, "default_clip", defaultClip);
            if (defaultClip >= 0 && defaultClip < static_cast<int>(layer.m_vStates.size()))
            {
                layer.m_DefaultState = layer.m_vStates[static_cast<size_t>(defaultClip)].m_Id;
            }
            if (const auto it = json.find("transitions"); it != json.end() && it->is_array())
            {
                const int stateCount = static_cast<int>(layer.m_vStates.size());
                for (const nlohmann::json& element : *it)
                {
                    if (!element.is_object())
                    {
                        continue;
                    }
                    int from = 0;
                    int to = 0;
                    SAnimatorTransition transition;
                    Read(element, "from", from);
                    Read(element, "to", to);
                    Read(element, "has_exit_time", transition.m_HasExitTime);
                    Read(element, "exit_time", transition.m_ExitTime);
                    transition.m_vConditions = ReadConditions(element);
                    if ((from != ANY_STATE && (from < 0 || from >= stateCount)) || to < 0 || to >= stateCount)
                    {
                        continue;
                    }
                    transition.m_From = from == ANY_STATE ? ANY_STATE : layer.m_vStates[static_cast<size_t>(from)].m_Id;
                    transition.m_To = layer.m_vStates[static_cast<size_t>(to)].m_Id;
                    transition.m_HasExitTime = transition.m_HasExitTime || transition.m_vConditions.empty();
                    transition.m_Duration = 0.0f;
                    transition.m_CanTransitionToSelf = false;
                    layer.m_vTransitions.push_back(std::move(transition));
                }
            }
            return Clamp(controller);
        }
    } // anonymous

    int FindParameter(const SAnimatorController& controller, const std::string& name)
    {
        for (size_t i = 0; i < controller.m_vParameters.size(); ++i)
        {
            if (controller.m_vParameters[i].m_Name == name)
            {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    int FindState(const SAnimatorLayer& layer, int id)
    {
        for (size_t i = 0; i < layer.m_vStates.size(); ++i)
        {
            if (layer.m_vStates[i].m_Id == id)
            {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    int FindStateByName(const SAnimatorLayer& layer, const std::string& name)
    {
        for (size_t i = 0; i < layer.m_vStates.size(); ++i)
        {
            if (layer.m_vStates[i].m_Name == name)
            {
                return static_cast<int>(i);
            }
        }
        for (size_t i = 0; i < layer.m_vStates.size(); ++i)
        {
            if (layer.m_vStates[i].m_Machine != ROOT_MACHINE && GetStatePath(layer, layer.m_vStates[i]) == name)
            {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    int FindMachine(const SAnimatorLayer& layer, int id)
    {
        for (size_t i = 0; i < layer.m_vMachines.size(); ++i)
        {
            if (layer.m_vMachines[i].m_Id == id)
            {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    int FindBlendTree(const SAnimatorController& controller, const std::string& motion)
    {
        const int id = blend_tree::ParseMotion(motion);
        for (size_t i = 0; id >= 0 && i < controller.m_vBlendTrees.size(); ++i)
        {
            if (controller.m_vBlendTrees[i].m_Id == id)
            {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    std::vector<int> GetMachineChain(const SAnimatorLayer& layer, int machine)
    {
        std::vector<int> vChain;
        for (int index = FindMachine(layer, machine); index >= 0 && vChain.size() <= layer.m_vMachines.size();
             index = FindMachine(layer, layer.m_vMachines[static_cast<size_t>(index)].m_Parent))
        {
            vChain.insert(vChain.begin(), layer.m_vMachines[static_cast<size_t>(index)].m_Id);
        }
        vChain.insert(vChain.begin(), ROOT_MACHINE);
        return vChain;
    }

    int GetNodeMachine(const SAnimatorLayer& layer, int id)
    {
        if (const int state = FindState(layer, id); state >= 0)
        {
            return layer.m_vStates[static_cast<size_t>(state)].m_Machine;
        }
        const int machine = FindMachine(layer, id);
        return machine >= 0 ? layer.m_vMachines[static_cast<size_t>(machine)].m_Parent : ROOT_MACHINE;
    }

    std::string GetStatePath(const SAnimatorLayer& layer, const SAnimatorState& state)
    {
        std::string path;
        for (const int id : GetMachineChain(layer, state.m_Machine))
        {
            if (const int machine = FindMachine(layer, id); machine >= 0)
            {
                path += layer.m_vMachines[static_cast<size_t>(machine)].m_Name + ".";
            }
        }
        return path + state.m_Name;
    }

    std::vector<const SAnimationClip*> CollectMotionClips(const SAnimatorController& controller,
                                                          const std::string& motion,
                                                          const FAnimationClipResolver& fnResolve)
    {
        std::vector<const SAnimationClip*> vpClips;
        std::vector<std::string> vMotions = { motion };
        std::vector<int> vVisited;
        for (size_t i = 0; i < vMotions.size(); ++i)
        {
            const int tree = FindBlendTree(controller, vMotions[i]);
            if (tree < 0)
            {
                if (const SAnimationClip* pClip = ResolveClip(controller, vMotions[i], fnResolve))
                {
                    vpClips.push_back(pClip);
                }
                continue;
            }
            if (std::find(vVisited.begin(), vVisited.end(), tree) != vVisited.end())
            {
                continue;
            }
            vVisited.push_back(tree);
            for (const SBlendTreeChild& child : controller.m_vBlendTrees[static_cast<size_t>(tree)].m_vChildren)
            {
                vMotions.push_back(child.m_Motion);
            }
        }
        return vpClips;
    }

    int FindLayer(const SAnimatorController& controller, const std::string& name)
    {
        for (size_t i = 0; i < controller.m_vLayers.size(); ++i)
        {
            if (controller.m_vLayers[i].m_Name == name)
            {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    std::string EmbeddedMotion(int clip)
    {
        return std::string(1, EMBEDDED_PREFIX) + std::to_string(clip);
    }

    const SAnimationClip* FindEmbeddedClip(const SAnimatorController& controller, const std::string& motion)
    {
        if (motion.size() < 2 || motion.front() != EMBEDDED_PREFIX)
        {
            return nullptr;
        }
        int index = 0;
        for (size_t i = 1; i < motion.size(); ++i)
        {
            if (motion[i] < '0' || motion[i] > '9' || index > MAX_EMBEDDED_CLIPS)
            {
                return nullptr;
            }
            index = index * 10 + (motion[i] - '0');
        }
        return index < static_cast<int>(controller.m_vEmbeddedClips.size())
            ? &controller.m_vEmbeddedClips[static_cast<size_t>(index)]
            : nullptr;
    }

    void Reset(const SAnimatorController& controller, SAnimatorRuntime& runtime)
    {
        runtime.m_vParameters.clear();
        runtime.m_vLayers.clear();
        runtime.m_Started = true;
        SyncRuntime(controller, runtime);
        for (size_t i = 0; i < controller.m_vLayers.size(); ++i)
        {
            const int entry = ResolveEntry(controller, runtime, controller.m_vLayers[i]);
            EnterState(runtime.m_vLayers[i], entry, 0.0f);
        }
    }

    void Advance(const SAnimatorController& controller, SAnimatorRuntime& runtime, float deltaTime,
                 const FAnimationClipResolver& fnResolve, std::vector<SAnimatorFiredEvent>* pvEvents)
    {
        EnsureStarted(controller, runtime);
        const float step = std::isfinite(deltaTime) ? std::max(0.0f, deltaTime) : 0.0f;
        for (size_t i = 0; i < controller.m_vLayers.size(); ++i)
        {
            AdvanceLayer(controller, runtime, static_cast<int>(i), step, fnResolve, pvEvents);
        }
    }

    void EvaluatePose(const SAnimatorController& controller, const SAnimatorRuntime& runtime,
                      const FAnimationClipResolver& fnResolve, SAnimatorPose& outPose)
    {
        outPose = {};
        if (!runtime.m_Started)
        {
            return;
        }
        SLayerPose combined;
        const size_t layerCount = std::min(controller.m_vLayers.size(), runtime.m_vLayers.size());
        for (size_t i = 0; i < layerCount; ++i)
        {
            const SAnimatorLayer& layer = controller.m_vLayers[i];
            const SAnimatorLayerRuntime& layerRuntime = runtime.m_vLayers[i];
            const float weight = i == 0 ? 1.0f : std::clamp(layerRuntime.m_Weight, 0.0f, 1.0f);
            const SAnimatorState* pCurrent = StateAt(layer, layerRuntime.m_State);
            if (!pCurrent || (i > 0 && weight <= 0.0f))
            {
                continue;
            }
            SLayerPose currentPose = SampleState(controller, runtime, *pCurrent, layerRuntime.m_Time,
                                                 layerRuntime.m_PreviousTime, fnResolve);
            bool writeDefaults = pCurrent->m_WriteDefaults;
            SAnimatorSkeletonLayer skeletonLayer;
            skeletonLayer.m_Index = static_cast<int>(i);
            skeletonLayer.m_vSamples = currentPose.m_vSkeletonSamples;
            skeletonLayer.m_Weight = weight;
            skeletonLayer.m_Additive = i > 0 && layer.m_Blending == EAnimatorLayerBlending::ADDITIVE;
            if (const SAnimatorState* pNext = StateAt(layer, layerRuntime.m_NextState))
            {
                const SLayerPose nextPose = SampleState(controller, runtime, *pNext, layerRuntime.m_NextTime,
                                                        layerRuntime.m_PreviousNextTime, fnResolve);
                const float progress = layerRuntime.m_TransitionDuration > 0.0f
                    ? std::clamp(layerRuntime.m_TransitionTime / layerRuntime.m_TransitionDuration, 0.0f, 1.0f)
                    : 1.0f;
                skeletonLayer.m_vNextSamples = nextPose.m_vSkeletonSamples;
                skeletonLayer.m_Blend = progress;
                currentPose = BlendLayerPoses(currentPose, nextPose, progress);
                writeDefaults = progress >= 0.5f ? pNext->m_WriteDefaults : writeDefaults;
            }
            if (!skeletonLayer.m_vSamples.empty() || !skeletonLayer.m_vNextSamples.empty())
            {
                skeletonLayer.m_vMaskBones = i > 0 ? layer.m_vMaskBones : std::vector<std::string>();
                outPose.m_vSkeletonLayers.push_back(std::move(skeletonLayer));
            }
            if (i == 0)
            {
                combined = std::move(currentPose);
                outPose.m_WriteDefaults = writeDefaults;
                continue;
            }
            const bool additive = layer.m_Blending == EAnimatorLayerBlending::ADDITIVE;
            if (currentPose.m_HasSprite && !additive && weight >= 0.5f)
            {
                combined.m_HasSprite = true;
                combined.m_SpritePath = currentPose.m_SpritePath;
                combined.m_Sprite = currentPose.m_Sprite;
                combined.m_SpriteIndex = currentPose.m_SpriteIndex;
            }
            for (const auto& [key, value] : currentPose.m_Values)
            {
                const bool discrete = animation_clip::IsDiscrete(static_cast<EAnimationProperty>(key.second));
                const auto it = combined.m_Values.find(key);
                if (it == combined.m_Values.end())
                {
                    if (!additive)
                    {
                        combined.m_Values[key] = value;
                    }
                    continue;
                }
                if (discrete)
                {
                    if (!additive && weight >= 0.5f)
                    {
                        it->second.m_Value = value.m_Value;
                    }
                    continue;
                }
                if (additive)
                {
                    it->second.m_Value += (value.m_Value - value.m_Reference) * weight;
                }
                else
                {
                    it->second.m_Value += (value.m_Value - it->second.m_Value) * weight;
                }
            }
        }
        outPose.m_HasSprite = combined.m_HasSprite;
        outPose.m_SpritePath = combined.m_SpritePath;
        outPose.m_Sprite = combined.m_Sprite;
        outPose.m_SpriteIndex = combined.m_SpriteIndex;
        outPose.m_vValues.reserve(combined.m_Values.size());
        for (const auto& [key, value] : combined.m_Values)
        {
            outPose.m_vValues.push_back({ key.first, static_cast<EAnimationProperty>(key.second), value.m_Value });
        }
    }

    bool AnimatesSkeleton(const SAnimatorController& controller, const FAnimationClipResolver& fnResolve)
    {
        return std::any_of(controller.m_vLayers.begin(), controller.m_vLayers.end(),
                           [&](const SAnimatorLayer& layer)
                           {
                               return std::any_of(layer.m_vStates.begin(), layer.m_vStates.end(),
                                                  [&](const SAnimatorState& state)
                                                  {
                                                      const std::vector<const SAnimationClip*> vpClips =
                                                          CollectMotionClips(controller, state.m_Motion, fnResolve);
                                                      return std::any_of(vpClips.begin(), vpClips.end(),
                                                                         [](const SAnimationClip* pClip)
                                                                         {
                                                                             return !pClip->m_ModelPath.empty();
                                                                         });
                                                  });
                           });
    }

    void CollectBindings(const SAnimatorController& controller, const FAnimationClipResolver& fnResolve,
                         std::vector<SAnimatorBinding>& vOutBindings, bool& outAnimatesSprite)
    {
        vOutBindings.clear();
        outAnimatesSprite = false;
        for (const SAnimatorLayer& layer : controller.m_vLayers)
        {
            for (const SAnimatorState& state : layer.m_vStates)
            {
                for (const SAnimationClip* pClip : CollectMotionClips(controller, state.m_Motion, fnResolve))
                {
                    outAnimatesSprite = outAnimatesSprite || !pClip->m_vSpriteKeys.empty();
                    for (const SAnimationCurve& curve : pClip->m_vCurves)
                    {
                        const SAnimatorBinding binding{ curve.m_Path, curve.m_Property };
                        if (std::find(vOutBindings.begin(), vOutBindings.end(), binding) == vOutBindings.end())
                        {
                            vOutBindings.push_back(binding);
                        }
                    }
                }
            }
        }
    }

    bool Play(const SAnimatorController& controller, SAnimatorRuntime& runtime, const std::string& state, int layer,
              float normalizedTime, const FAnimationClipResolver& fnResolve)
    {
        EnsureStarted(controller, runtime);
        for (size_t i = 0; i < controller.m_vLayers.size(); ++i)
        {
            if (layer >= 0 && static_cast<int>(i) != layer)
            {
                continue;
            }
            const SAnimatorLayer& candidate = controller.m_vLayers[i];
            const int index = FindStateInLayer(candidate, state);
            if (index < 0)
            {
                continue;
            }
            const float length =
                StateLength(controller, runtime, candidate.m_vStates[static_cast<size_t>(index)], fnResolve);
            const float time = std::isfinite(normalizedTime) ? std::max(0.0f, normalizedTime) * length : 0.0f;
            EnterState(runtime.m_vLayers[i], index, time);
            return true;
        }
        return false;
    }

    bool CrossFade(const SAnimatorController& controller, SAnimatorRuntime& runtime, const std::string& state,
                   float duration, int layer, bool fixedDuration, const FAnimationClipResolver& fnResolve)
    {
        EnsureStarted(controller, runtime);
        for (size_t i = 0; i < controller.m_vLayers.size(); ++i)
        {
            if (layer >= 0 && static_cast<int>(i) != layer)
            {
                continue;
            }
            const SAnimatorLayer& candidate = controller.m_vLayers[i];
            const int index = FindStateInLayer(candidate, state);
            if (index < 0)
            {
                continue;
            }
            SAnimatorLayerRuntime& layerRuntime = runtime.m_vLayers[i];
            if (layerRuntime.m_NextState >= 0)
            {
                FinishTransition(layerRuntime);
            }
            BeginTransition(controller, runtime, layerRuntime, candidate, index, -1,
                            ClampFinite(duration, 0.0f, MAX_DURATION, 0.0f), fixedDuration, 0.0f, fnResolve);
            return true;
        }
        return false;
    }

    bool SetParameter(const SAnimatorController& controller, SAnimatorRuntime& runtime, int parameter, float value)
    {
        if (!IsValidParameter(controller, parameter))
        {
            return false;
        }
        EnsureStarted(controller, runtime);
        const EAnimatorParameterType type = controller.m_vParameters[static_cast<size_t>(parameter)].m_Type;
        runtime.m_vParameters[static_cast<size_t>(parameter)] = NormalizeValue(type, value);
        return true;
    }

    float GetParameter(const SAnimatorController& controller, const SAnimatorRuntime& runtime, int parameter)
    {
        if (!IsValidParameter(controller, parameter))
        {
            return 0.0f;
        }
        const SAnimatorParameter& definition = controller.m_vParameters[static_cast<size_t>(parameter)];
        return runtime.m_Started && static_cast<size_t>(parameter) < runtime.m_vParameters.size()
            ? runtime.m_vParameters[static_cast<size_t>(parameter)]
            : NormalizeValue(definition.m_Type, definition.m_Default);
    }

    const SAnimatorState* GetCurrentState(const SAnimatorController& controller, const SAnimatorRuntime& runtime,
                                          int layer)
    {
        if (!runtime.m_Started || !IsValidLayer(controller, layer) ||
            static_cast<size_t>(layer) >= runtime.m_vLayers.size())
        {
            return nullptr;
        }
        return StateAt(controller.m_vLayers[static_cast<size_t>(layer)],
                       runtime.m_vLayers[static_cast<size_t>(layer)].m_State);
    }

    const SAnimatorState* GetNextState(const SAnimatorController& controller, const SAnimatorRuntime& runtime,
                                       int layer)
    {
        if (!runtime.m_Started || !IsValidLayer(controller, layer) ||
            static_cast<size_t>(layer) >= runtime.m_vLayers.size())
        {
            return nullptr;
        }
        return StateAt(controller.m_vLayers[static_cast<size_t>(layer)],
                       runtime.m_vLayers[static_cast<size_t>(layer)].m_NextState);
    }

    const SAnimationClip* GetCurrentClip(const SAnimatorController& controller, const SAnimatorRuntime& runtime,
                                         int layer, const FAnimationClipResolver& fnResolve)
    {
        const SAnimatorState* pState = GetCurrentState(controller, runtime, layer);
        if (!pState)
        {
            return nullptr;
        }
        const std::vector<SMotionSample> vSamples = SampleMotion(controller, runtime, *pState, fnResolve);
        const auto it = std::max_element(vSamples.begin(), vSamples.end(),
                                         [](const SMotionSample& left, const SMotionSample& right)
                                         {
                                             return left.m_Weight < right.m_Weight;
                                         });
        return it != vSamples.end() ? it->m_pClip : nullptr;
    }

    std::vector<float> GetBlendWeights(const SAnimatorController& controller, const SAnimatorRuntime& runtime,
                                       const SBlendTree& tree)
    {
        const auto fnValue = [&](const std::string& name)
        {
            return GetParameter(controller, runtime, FindParameter(controller, name));
        };
        std::vector<float> vDirectWeights;
        if (tree.m_Type == EBlendTreeType::DIRECT)
        {
            for (const SBlendTreeChild& child : tree.m_vChildren)
            {
                vDirectWeights.push_back(fnValue(child.m_DirectParameter));
            }
        }
        return blend_tree::ComputeWeights(tree, fnValue(tree.m_ParameterX), fnValue(tree.m_ParameterY), vDirectWeights);
    }

    float GetStateLength(const SAnimatorController& controller, const SAnimatorRuntime& runtime,
                         const SAnimatorState& state, const FAnimationClipResolver& fnResolve)
    {
        return StateLength(controller, runtime, state, fnResolve);
    }

    float GetStateNormalizedTime(const SAnimatorController& controller, const SAnimatorRuntime& runtime, int layer,
                                 const FAnimationClipResolver& fnResolve)
    {
        const SAnimatorState* pState = GetCurrentState(controller, runtime, layer);
        if (!pState)
        {
            return 0.0f;
        }
        return runtime.m_vLayers[static_cast<size_t>(layer)].m_Time /
            StateLength(controller, runtime, *pState, fnResolve);
    }

    bool IsStateFinished(const SAnimatorController& controller, const SAnimatorRuntime& runtime, int layer,
                         const FAnimationClipResolver& fnResolve)
    {
        const SAnimatorState* pState = GetCurrentState(controller, runtime, layer);
        if (!pState)
        {
            return false;
        }
        const std::vector<SMotionSample> vSamples = SampleMotion(controller, runtime, *pState, fnResolve);
        return !vSamples.empty() && runtime.m_vLayers[static_cast<size_t>(layer)].m_Time >= SamplesLength(vSamples) &&
            std::none_of(vSamples.begin(), vSamples.end(),
                         [](const SMotionSample& sample)
                         {
                             return sample.m_pClip->m_LoopTime;
                         });
    }

    bool IsInTransition(const SAnimatorRuntime& runtime, int layer)
    {
        return layer >= 0 && static_cast<size_t>(layer) < runtime.m_vLayers.size() &&
            runtime.m_vLayers[static_cast<size_t>(layer)].m_NextState >= 0;
    }

    float GetTransitionProgress(const SAnimatorRuntime& runtime, int layer)
    {
        if (!IsInTransition(runtime, layer))
        {
            return 0.0f;
        }
        const SAnimatorLayerRuntime& layerRuntime = runtime.m_vLayers[static_cast<size_t>(layer)];
        return layerRuntime.m_TransitionDuration > 0.0f
            ? std::clamp(layerRuntime.m_TransitionTime / layerRuntime.m_TransitionDuration, 0.0f, 1.0f)
            : 1.0f;
    }

    float GetLayerWeight(const SAnimatorController& controller, const SAnimatorRuntime& runtime, int layer)
    {
        if (!IsValidLayer(controller, layer))
        {
            return 0.0f;
        }
        if (layer == 0)
        {
            return 1.0f;
        }
        return runtime.m_Started && static_cast<size_t>(layer) < runtime.m_vLayers.size()
            ? runtime.m_vLayers[static_cast<size_t>(layer)].m_Weight
            : controller.m_vLayers[static_cast<size_t>(layer)].m_Weight;
    }

    void SetLayerWeight(const SAnimatorController& controller, SAnimatorRuntime& runtime, int layer, float weight)
    {
        if (!IsValidLayer(controller, layer) || layer == 0)
        {
            return;
        }
        EnsureStarted(controller, runtime);
        runtime.m_vLayers[static_cast<size_t>(layer)].m_Weight = ClampFinite(weight, 0.0f, 1.0f, 0.0f);
    }

    int AddState(SAnimatorLayer& layer, const std::string& name, const std::string& motion, float x, float y,
                 int machine)
    {
        if (layer.m_vStates.size() >= static_cast<size_t>(MAX_STATES))
        {
            return -1;
        }
        SAnimatorState state;
        state.m_Id = std::max(1, layer.m_NextStateId);
        layer.m_NextStateId = state.m_Id + 1;
        state.m_Machine = FindMachine(layer, machine) >= 0 ? machine : ROOT_MACHINE;
        state.m_Name = UniqueStateName(layer, name.empty() ? "New State" : name, state.m_Machine);
        state.m_Motion = motion;
        state.m_X = x;
        state.m_Y = y;
        layer.m_vStates.push_back(std::move(state));
        const SAnimatorState& added = layer.m_vStates.back();
        SetDefaultState(layer, added.m_Machine, GetDefaultState(layer, added.m_Machine));
        return added.m_Id;
    }

    int AddMachine(SAnimatorLayer& layer, const std::string& name, float x, float y, int parent)
    {
        if (layer.m_vMachines.size() >= static_cast<size_t>(MAX_MACHINES))
        {
            return -1;
        }
        SAnimatorStateMachine machine;
        machine.m_Id = std::max(1, layer.m_NextStateId);
        layer.m_NextStateId = machine.m_Id + 1;
        machine.m_Parent = FindMachine(layer, parent) >= 0 ? parent : ROOT_MACHINE;
        machine.m_Name = UniqueStateName(layer, name.empty() ? "New StateMachine" : name, machine.m_Parent);
        machine.m_X = x;
        machine.m_Y = y;
        layer.m_vMachines.push_back(std::move(machine));
        const SAnimatorStateMachine& added = layer.m_vMachines.back();
        SetDefaultState(layer, added.m_Parent, GetDefaultState(layer, added.m_Parent));
        return added.m_Id;
    }

    std::string AddBlendTree(SAnimatorController& controller)
    {
        if (controller.m_vBlendTrees.size() >= static_cast<size_t>(MAX_BLEND_TREES))
        {
            return "";
        }
        SBlendTree tree;
        for (const SBlendTree& other : controller.m_vBlendTrees)
        {
            tree.m_Id = std::max(tree.m_Id, other.m_Id);
        }
        ++tree.m_Id;
        for (const SAnimatorParameter& parameter : controller.m_vParameters)
        {
            if (parameter.m_Type != EAnimatorParameterType::FLOAT)
            {
                continue;
            }
            if (tree.m_ParameterX.empty())
            {
                tree.m_ParameterX = parameter.m_Name;
                tree.m_ParameterY = parameter.m_Name;
            }
            else
            {
                tree.m_ParameterY = parameter.m_Name;
                break;
            }
        }
        controller.m_vBlendTrees.push_back(tree);
        return blend_tree::MakeMotion(tree.m_Id);
    }

    void RemoveState(SAnimatorLayer& layer, int id)
    {
        const int index = FindState(layer, id);
        if (index < 0)
        {
            return;
        }
        const int machine = layer.m_vStates[static_cast<size_t>(index)].m_Machine;
        layer.m_vStates.erase(layer.m_vStates.begin() + index);
        RemoveNodeTransitions(layer, id);
        SetDefaultState(layer, machine, GetDefaultState(layer, machine));
    }

    void RemoveMachine(SAnimatorLayer& layer, int id)
    {
        const int index = FindMachine(layer, id);
        if (index < 0)
        {
            return;
        }
        const int parent = layer.m_vMachines[static_cast<size_t>(index)].m_Parent;
        std::vector<int> vStates;
        std::vector<int> vMachines;
        for (const SAnimatorState& state : layer.m_vStates)
        {
            if (state.m_Machine == id)
            {
                vStates.push_back(state.m_Id);
            }
        }
        for (const SAnimatorStateMachine& machine : layer.m_vMachines)
        {
            if (machine.m_Parent == id)
            {
                vMachines.push_back(machine.m_Id);
            }
        }
        for (const int state : vStates)
        {
            RemoveState(layer, state);
        }
        for (const int machine : vMachines)
        {
            RemoveMachine(layer, machine);
        }
        layer.m_vMachines.erase(layer.m_vMachines.begin() + FindMachine(layer, id));
        RemoveNodeTransitions(layer, id);
        SetDefaultState(layer, parent, GetDefaultState(layer, parent));
    }

    bool MoveToMachine(SAnimatorLayer& layer, int id, int machine)
    {
        const std::vector<int> vChain = GetMachineChain(layer, machine);
        const int state = FindState(layer, id);
        const int moved = FindMachine(layer, id);
        const int source = GetNodeMachine(layer, id);
        if ((state < 0 && moved < 0) || source == vChain.back() ||
            std::find(vChain.begin(), vChain.end(), id) != vChain.end())
        {
            return false;
        }
        const int target = vChain.back();
        if (state >= 0)
        {
            SAnimatorState& node = layer.m_vStates[static_cast<size_t>(state)];
            node.m_Name = UniqueStateName(layer, node.m_Name, target);
            node.m_Machine = target;
        }
        else
        {
            SAnimatorStateMachine& node = layer.m_vMachines[static_cast<size_t>(moved)];
            node.m_Name = UniqueStateName(layer, node.m_Name, target);
            node.m_Parent = target;
        }
        std::erase_if(layer.m_vTransitions,
                      [id](const SAnimatorTransition& transition)
                      {
                          return transition.m_From == ENTRY && transition.m_To == id;
                      });
        SetDefaultState(layer, source, GetDefaultState(layer, source));
        SetDefaultState(layer, target, GetDefaultState(layer, target));
        return true;
    }

    int GetDefaultState(const SAnimatorLayer& layer, int machine)
    {
        const int index = FindMachine(layer, machine);
        const int stored =
            index >= 0 ? layer.m_vMachines[static_cast<size_t>(index)].m_DefaultState : layer.m_DefaultState;
        const bool exists = FindState(layer, stored) >= 0 || FindMachine(layer, stored) >= 0;
        if (exists && GetNodeMachine(layer, stored) == machine)
        {
            return stored;
        }
        for (const SAnimatorState& state : layer.m_vStates)
        {
            if (state.m_Machine == machine)
            {
                return state.m_Id;
            }
        }
        for (const SAnimatorStateMachine& child : layer.m_vMachines)
        {
            if (child.m_Parent == machine)
            {
                return child.m_Id;
            }
        }
        return -1;
    }

    void SetDefaultState(SAnimatorLayer& layer, int machine, int id)
    {
        const int index = FindMachine(layer, machine);
        int& stored = index >= 0 ? layer.m_vMachines[static_cast<size_t>(index)].m_DefaultState : layer.m_DefaultState;
        stored = id;
        stored = GetDefaultState(layer, machine);
    }

    bool IsNodeNameUsed(const SAnimatorLayer& layer, int machine, const std::string& name, int ignoredId)
    {
        return std::any_of(layer.m_vStates.begin(), layer.m_vStates.end(),
                           [&](const SAnimatorState& state)
                           {
                               return state.m_Machine == machine && state.m_Name == name && state.m_Id != ignoredId;
                           }) ||
            std::any_of(layer.m_vMachines.begin(), layer.m_vMachines.end(),
                        [&](const SAnimatorStateMachine& child)
                        {
                            return child.m_Parent == machine && child.m_Name == name && child.m_Id != ignoredId;
                        });
    }

    std::string UniqueStateName(const SAnimatorLayer& layer, const std::string& base, int machine)
    {
        if (!IsNodeNameUsed(layer, machine, base))
        {
            return base;
        }
        for (int i = 0;; ++i)
        {
            std::string name = base + " " + std::to_string(i);
            if (!IsNodeNameUsed(layer, machine, name))
            {
                return name;
            }
        }
    }

    std::string UniqueParameterName(const SAnimatorController& controller, const std::string& base)
    {
        if (FindParameter(controller, base) < 0)
        {
            return base;
        }
        for (int i = 0;; ++i)
        {
            std::string name = base + " " + std::to_string(i);
            if (FindParameter(controller, name) < 0)
            {
                return name;
            }
        }
    }

    void RenameParameter(SAnimatorController& controller, int parameter, const std::string& name)
    {
        if (!IsValidParameter(controller, parameter))
        {
            return;
        }
        std::string& current = controller.m_vParameters[static_cast<size_t>(parameter)].m_Name;
        for (SAnimatorLayer& layer : controller.m_vLayers)
        {
            for (SAnimatorTransition& transition : layer.m_vTransitions)
            {
                for (SAnimatorCondition& condition : transition.m_vConditions)
                {
                    if (condition.m_Parameter == current)
                    {
                        condition.m_Parameter = name;
                    }
                }
            }
            for (SAnimatorState& state : layer.m_vStates)
            {
                if (state.m_SpeedParameter == current)
                {
                    state.m_SpeedParameter = name;
                }
                if (state.m_CycleOffsetParameter == current)
                {
                    state.m_CycleOffsetParameter = name;
                }
            }
        }
        for (SBlendTree& tree : controller.m_vBlendTrees)
        {
            tree.m_ParameterX = tree.m_ParameterX == current ? name : tree.m_ParameterX;
            tree.m_ParameterY = tree.m_ParameterY == current ? name : tree.m_ParameterY;
            for (SBlendTreeChild& child : tree.m_vChildren)
            {
                child.m_DirectParameter = child.m_DirectParameter == current ? name : child.m_DirectParameter;
            }
        }
        current = name;
    }

    void RemoveParameter(SAnimatorController& controller, int parameter)
    {
        if (!IsValidParameter(controller, parameter))
        {
            return;
        }
        const std::string name = controller.m_vParameters[static_cast<size_t>(parameter)].m_Name;
        controller.m_vParameters.erase(controller.m_vParameters.begin() + parameter);
        for (SBlendTree& tree : controller.m_vBlendTrees)
        {
            tree.m_ParameterX = tree.m_ParameterX == name ? "" : tree.m_ParameterX;
            tree.m_ParameterY = tree.m_ParameterY == name ? "" : tree.m_ParameterY;
            for (SBlendTreeChild& child : tree.m_vChildren)
            {
                child.m_DirectParameter = child.m_DirectParameter == name ? "" : child.m_DirectParameter;
            }
        }
        for (SAnimatorLayer& layer : controller.m_vLayers)
        {
            for (SAnimatorTransition& transition : layer.m_vTransitions)
            {
                std::erase_if(transition.m_vConditions,
                              [&name](const SAnimatorCondition& condition)
                              {
                                  return condition.m_Parameter == name;
                              });
            }
            for (SAnimatorState& state : layer.m_vStates)
            {
                if (state.m_SpeedParameter == name)
                {
                    state.m_SpeedParameter.clear();
                    state.m_SpeedParameterActive = false;
                }
                if (state.m_CycleOffsetParameter == name)
                {
                    state.m_CycleOffsetParameter.clear();
                    state.m_CycleOffsetParameterActive = false;
                }
            }
        }
    }

    bool IsConditionModeAllowed(EAnimatorParameterType type, EAnimatorConditionMode mode)
    {
        switch (type)
        {
            case EAnimatorParameterType::BOOL:
                return mode == EAnimatorConditionMode::IF || mode == EAnimatorConditionMode::IF_NOT;
            case EAnimatorParameterType::TRIGGER:
                return mode == EAnimatorConditionMode::IF;
            case EAnimatorParameterType::FLOAT:
                return mode == EAnimatorConditionMode::GREATER || mode == EAnimatorConditionMode::LESS;
            case EAnimatorParameterType::INT:
                return mode != EAnimatorConditionMode::IF && mode != EAnimatorConditionMode::IF_NOT;
        }
        return false;
    }

    EAnimatorConditionMode DefaultConditionMode(EAnimatorParameterType type)
    {
        switch (type)
        {
            case EAnimatorParameterType::BOOL:
            case EAnimatorParameterType::TRIGGER:
                return EAnimatorConditionMode::IF;
            case EAnimatorParameterType::INT:
                return EAnimatorConditionMode::GREATER;
            case EAnimatorParameterType::FLOAT:
                break;
        }
        return EAnimatorConditionMode::GREATER;
    }

    SAnimatorController Clamp(const SAnimatorController& controller)
    {
        SAnimatorController clamped = controller;
        if (clamped.m_vParameters.size() > static_cast<size_t>(MAX_PARAMETERS))
        {
            clamped.m_vParameters.resize(static_cast<size_t>(MAX_PARAMETERS));
        }
        for (SAnimatorParameter& parameter : clamped.m_vParameters)
        {
            parameter.m_Default = NormalizeValue(parameter.m_Type, parameter.m_Default);
        }
        if (clamped.m_vEmbeddedClips.size() > static_cast<size_t>(MAX_EMBEDDED_CLIPS))
        {
            clamped.m_vEmbeddedClips.resize(static_cast<size_t>(MAX_EMBEDDED_CLIPS));
        }
        for (SAnimationClip& clip : clamped.m_vEmbeddedClips)
        {
            clip = animation_clip::Clamp(clip);
        }
        if (clamped.m_vLayers.empty())
        {
            clamped.m_vLayers.emplace_back();
        }
        if (clamped.m_vLayers.size() > static_cast<size_t>(MAX_LAYERS))
        {
            clamped.m_vLayers.resize(static_cast<size_t>(MAX_LAYERS));
        }
        for (size_t layerIndex = 0; layerIndex < clamped.m_vLayers.size(); ++layerIndex)
        {
            SAnimatorLayer& layer = clamped.m_vLayers[layerIndex];
            layer.m_Weight = layerIndex == 0 ? 1.0f : ClampFinite(layer.m_Weight, 0.0f, 1.0f, 1.0f);
            if (layer.m_vStates.size() > static_cast<size_t>(MAX_STATES))
            {
                layer.m_vStates.resize(static_cast<size_t>(MAX_STATES));
            }
            if (layer.m_vMachines.size() > static_cast<size_t>(MAX_MACHINES))
            {
                layer.m_vMachines.resize(static_cast<size_t>(MAX_MACHINES));
            }
            int maxId = 0;
            std::vector<int> vSeen;
            const auto fnClampNode = [&](int& id, float& x, float& y)
            {
                if (id <= 0 || std::find(vSeen.begin(), vSeen.end(), id) != vSeen.end())
                {
                    id = std::max(layer.m_NextStateId, maxId + 1);
                }
                vSeen.push_back(id);
                maxId = std::max(maxId, id);
                x = ClampFinite(x, -MAX_POSITION, MAX_POSITION, 0.0f);
                y = ClampFinite(y, -MAX_POSITION, MAX_POSITION, 0.0f);
            };
            for (SAnimatorState& state : layer.m_vStates)
            {
                fnClampNode(state.m_Id, state.m_X, state.m_Y);
                state.m_Speed = ClampFinite(state.m_Speed, -MAX_SPEED, MAX_SPEED, 1.0f);
                state.m_CycleOffset = ClampFinite(state.m_CycleOffset, -MAX_EXIT_TIME, MAX_EXIT_TIME, 0.0f);
            }
            for (SAnimatorStateMachine& machine : layer.m_vMachines)
            {
                fnClampNode(machine.m_Id, machine.m_X, machine.m_Y);
            }
            layer.m_NextStateId = std::max(layer.m_NextStateId, maxId + 1);
            ClampMachines(layer);
            std::erase_if(layer.m_vTransitions,
                          [&layer](const SAnimatorTransition& transition)
                          {
                              const auto fnIsNode = [&layer](int id)
                              {
                                  return FindState(layer, id) >= 0 || FindMachine(layer, id) >= 0;
                              };
                              const bool fromNode = fnIsNode(transition.m_From);
                              const bool validFrom =
                                  fromNode || transition.m_From == ANY_STATE || transition.m_From == ENTRY;
                              const bool validTo = fnIsNode(transition.m_To) || (transition.m_To == EXIT && fromNode);
                              return !validFrom || !validTo;
                          });
            if (layer.m_vTransitions.size() > static_cast<size_t>(MAX_TRANSITIONS))
            {
                layer.m_vTransitions.resize(static_cast<size_t>(MAX_TRANSITIONS));
            }
            for (SAnimatorTransition& transition : layer.m_vTransitions)
            {
                transition.m_ExitTime = ClampFinite(transition.m_ExitTime, 0.0f, MAX_EXIT_TIME, 0.75f);
                transition.m_Duration = ClampFinite(transition.m_Duration, 0.0f, MAX_DURATION, 0.0f);
                transition.m_Offset = ClampFinite(transition.m_Offset, 0.0f, 1.0f, 0.0f);
                if (transition.m_vConditions.size() > static_cast<size_t>(MAX_CONDITIONS))
                {
                    transition.m_vConditions.resize(static_cast<size_t>(MAX_CONDITIONS));
                }
                for (SAnimatorCondition& condition : transition.m_vConditions)
                {
                    condition.m_Threshold = std::isfinite(condition.m_Threshold) ? condition.m_Threshold : 0.0f;
                }
                if (transition.m_From != ENTRY || FindMachine(layer, transition.m_Machine) < 0)
                {
                    transition.m_Machine = ROOT_MACHINE;
                }
                if (transition.m_From == ENTRY || FindMachine(layer, transition.m_From) >= 0)
                {
                    transition.m_HasExitTime = false;
                    transition.m_Duration = 0.0f;
                }
            }
            SetDefaultState(layer, ROOT_MACHINE, layer.m_DefaultState);
            for (const SAnimatorStateMachine& machine : layer.m_vMachines)
            {
                SetDefaultState(layer, machine.m_Id, machine.m_DefaultState);
            }
        }
        ClampBlendTrees(clamped);
        return clamped;
    }

    nlohmann::json ToJson(const SAnimatorController& controller)
    {
        nlohmann::json parameters = nlohmann::json::array();
        for (const SAnimatorParameter& parameter : controller.m_vParameters)
        {
            parameters.push_back({ { "name", parameter.m_Name },
                                   { "type", EnumName(A_PARAMETER_TYPES, static_cast<int>(parameter.m_Type)) },
                                   { "default", parameter.m_Default } });
        }
        nlohmann::json layers = nlohmann::json::array();
        for (const SAnimatorLayer& layer : controller.m_vLayers)
        {
            nlohmann::json states = nlohmann::json::array();
            for (const SAnimatorState& state : layer.m_vStates)
            {
                states.push_back({ { "id", state.m_Id },
                                   { "machine", state.m_Machine },
                                   { "name", state.m_Name },
                                   { "motion", state.m_Motion },
                                   { "speed", state.m_Speed },
                                   { "speed_parameter_active", state.m_SpeedParameterActive },
                                   { "speed_parameter", state.m_SpeedParameter },
                                   { "cycle_offset", state.m_CycleOffset },
                                   { "cycle_offset_parameter_active", state.m_CycleOffsetParameterActive },
                                   { "cycle_offset_parameter", state.m_CycleOffsetParameter },
                                   { "write_defaults", state.m_WriteDefaults },
                                   { "tag", state.m_Tag },
                                   { "position", { state.m_X, state.m_Y } } });
            }
            nlohmann::json transitions = nlohmann::json::array();
            for (const SAnimatorTransition& transition : layer.m_vTransitions)
            {
                transitions.push_back(
                    { { "from", transition.m_From },
                      { "to", transition.m_To },
                      { "machine", transition.m_Machine },
                      { "solo", transition.m_Solo },
                      { "mute", transition.m_Mute },
                      { "has_exit_time", transition.m_HasExitTime },
                      { "exit_time", transition.m_ExitTime },
                      { "fixed_duration", transition.m_FixedDuration },
                      { "duration", transition.m_Duration },
                      { "offset", transition.m_Offset },
                      { "interruption_source",
                        EnumName(A_INTERRUPTION_SOURCES, static_cast<int>(transition.m_InterruptionSource)) },
                      { "ordered_interruption", transition.m_OrderedInterruption },
                      { "can_transition_to_self", transition.m_CanTransitionToSelf },
                      { "conditions", WriteConditions(transition.m_vConditions) } });
            }
            nlohmann::json machines = nlohmann::json::array();
            for (const SAnimatorStateMachine& machine : layer.m_vMachines)
            {
                machines.push_back({ { "id", machine.m_Id },
                                     { "parent", machine.m_Parent },
                                     { "name", machine.m_Name },
                                     { "default_state", machine.m_DefaultState },
                                     { "position", { machine.m_X, machine.m_Y } },
                                     { "entry", { machine.m_EntryX, machine.m_EntryY } },
                                     { "any_state", { machine.m_AnyStateX, machine.m_AnyStateY } },
                                     { "exit", { machine.m_ExitX, machine.m_ExitY } },
                                     { "parent_node", { machine.m_ParentX, machine.m_ParentY } } });
            }
            layers.push_back({ { "name", layer.m_Name },
                               { "weight", layer.m_Weight },
                               { "blending", EnumName(A_LAYER_BLENDINGS, static_cast<int>(layer.m_Blending)) },
                               { "mask_bones", layer.m_vMaskBones },
                               { "ik_pass", layer.m_IkPass },
                               { "default_state", layer.m_DefaultState },
                               { "next_state_id", layer.m_NextStateId },
                               { "entry", { layer.m_EntryX, layer.m_EntryY } },
                               { "any_state", { layer.m_AnyStateX, layer.m_AnyStateY } },
                               { "exit", { layer.m_ExitX, layer.m_ExitY } },
                               { "states", std::move(states) },
                               { "machines", std::move(machines) },
                               { "transitions", std::move(transitions) } });
        }
        nlohmann::json json = { { "type", "AnimatorController" },
                                { "version", 1 },
                                { "parameters", std::move(parameters) },
                                { "layers", std::move(layers) } };
        if (!controller.m_vEmbeddedClips.empty())
        {
            nlohmann::json clips = nlohmann::json::array();
            for (const SAnimationClip& clip : controller.m_vEmbeddedClips)
            {
                clips.push_back(animation_clip::ToJson(clip));
            }
            json["embedded_clips"] = std::move(clips);
        }
        if (!controller.m_vBlendTrees.empty())
        {
            nlohmann::json trees = nlohmann::json::array();
            for (const SBlendTree& tree : controller.m_vBlendTrees)
            {
                trees.push_back(blend_tree::ToJson(tree));
            }
            json["blend_trees"] = std::move(trees);
        }
        return json;
    }

    SAnimatorController FromJson(const nlohmann::json& json)
    {
        using json_fields::Read;
        if (!json.is_object())
        {
            return Clamp({});
        }
        if (IsLegacyJson(json))
        {
            return FromLegacyJson(json);
        }
        SAnimatorController controller;
        controller.m_vLayers.clear();
        ReadParameters(json, controller);
        if (const auto it = json.find("layers"); it != json.end() && it->is_array())
        {
            for (const nlohmann::json& element : *it)
            {
                if (!element.is_object() || controller.m_vLayers.size() >= static_cast<size_t>(MAX_LAYERS))
                {
                    continue;
                }
                SAnimatorLayer layer;
                Read(element, "name", layer.m_Name);
                Read(element, "weight", layer.m_Weight);
                layer.m_Blending =
                    static_cast<EAnimatorLayerBlending>(EnumValue(A_LAYER_BLENDINGS, element, "blending"));
                if (const auto bones = element.find("mask_bones"); bones != element.end() && bones->is_array())
                {
                    for (const nlohmann::json& bone : *bones)
                    {
                        if (bone.is_string() && layer.m_vMaskBones.size() < static_cast<size_t>(MAX_MASK_BONES))
                        {
                            layer.m_vMaskBones.push_back(bone.get<std::string>());
                        }
                    }
                }
                Read(element, "ik_pass", layer.m_IkPass);
                Read(element, "default_state", layer.m_DefaultState);
                Read(element, "next_state_id", layer.m_NextStateId);
                ReadPosition(element, "entry", layer.m_EntryX, layer.m_EntryY);
                ReadPosition(element, "any_state", layer.m_AnyStateX, layer.m_AnyStateY);
                ReadPosition(element, "exit", layer.m_ExitX, layer.m_ExitY);
                if (const auto states = element.find("states"); states != element.end() && states->is_array())
                {
                    for (const nlohmann::json& entry : *states)
                    {
                        if (!entry.is_object() || layer.m_vStates.size() >= static_cast<size_t>(MAX_STATES))
                        {
                            continue;
                        }
                        SAnimatorState state;
                        Read(entry, "id", state.m_Id);
                        Read(entry, "machine", state.m_Machine);
                        Read(entry, "name", state.m_Name);
                        Read(entry, "motion", state.m_Motion);
                        Read(entry, "speed", state.m_Speed);
                        Read(entry, "speed_parameter_active", state.m_SpeedParameterActive);
                        Read(entry, "speed_parameter", state.m_SpeedParameter);
                        Read(entry, "cycle_offset", state.m_CycleOffset);
                        Read(entry, "cycle_offset_parameter_active", state.m_CycleOffsetParameterActive);
                        Read(entry, "cycle_offset_parameter", state.m_CycleOffsetParameter);
                        Read(entry, "write_defaults", state.m_WriteDefaults);
                        Read(entry, "tag", state.m_Tag);
                        ReadPosition(entry, "position", state.m_X, state.m_Y);
                        layer.m_vStates.push_back(std::move(state));
                    }
                }
                if (const auto machines = element.find("machines"); machines != element.end() && machines->is_array())
                {
                    for (const nlohmann::json& entry : *machines)
                    {
                        if (entry.is_object() && layer.m_vMachines.size() < static_cast<size_t>(MAX_MACHINES))
                        {
                            layer.m_vMachines.push_back(ReadMachine(entry));
                        }
                    }
                }
                if (const auto transitions = element.find("transitions");
                    transitions != element.end() && transitions->is_array())
                {
                    for (const nlohmann::json& entry : *transitions)
                    {
                        if (!entry.is_object() || layer.m_vTransitions.size() >= static_cast<size_t>(MAX_TRANSITIONS))
                        {
                            continue;
                        }
                        SAnimatorTransition transition;
                        Read(entry, "from", transition.m_From);
                        Read(entry, "to", transition.m_To);
                        Read(entry, "machine", transition.m_Machine);
                        Read(entry, "solo", transition.m_Solo);
                        Read(entry, "mute", transition.m_Mute);
                        Read(entry, "has_exit_time", transition.m_HasExitTime);
                        Read(entry, "exit_time", transition.m_ExitTime);
                        Read(entry, "fixed_duration", transition.m_FixedDuration);
                        Read(entry, "duration", transition.m_Duration);
                        Read(entry, "offset", transition.m_Offset);
                        transition.m_InterruptionSource = static_cast<EAnimatorInterruptionSource>(
                            EnumValue(A_INTERRUPTION_SOURCES, entry, "interruption_source"));
                        Read(entry, "ordered_interruption", transition.m_OrderedInterruption);
                        Read(entry, "can_transition_to_self", transition.m_CanTransitionToSelf);
                        transition.m_vConditions = ReadConditions(entry);
                        layer.m_vTransitions.push_back(std::move(transition));
                    }
                }
                controller.m_vLayers.push_back(std::move(layer));
            }
        }
        if (const auto it = json.find("embedded_clips"); it != json.end() && it->is_array())
        {
            for (const nlohmann::json& element : *it)
            {
                if (controller.m_vEmbeddedClips.size() < static_cast<size_t>(MAX_EMBEDDED_CLIPS))
                {
                    controller.m_vEmbeddedClips.push_back(animation_clip::FromJson(element));
                }
            }
        }
        if (const auto it = json.find("blend_trees"); it != json.end() && it->is_array())
        {
            for (const nlohmann::json& element : *it)
            {
                if (controller.m_vBlendTrees.size() < static_cast<size_t>(MAX_BLEND_TREES))
                {
                    controller.m_vBlendTrees.push_back(blend_tree::FromJson(element));
                }
            }
        }
        return Clamp(controller);
    }

    bool IsLegacyJson(const nlohmann::json& json)
    {
        const auto it = json.find("clips");
        return it != json.end() && it->is_array() && !json.contains("layers");
    }

    bool Load(const std::string& path, SAnimatorController& outController)
    {
        std::ifstream file(path, std::ios::binary);
        if (!file)
        {
            return false;
        }
        const nlohmann::json json = nlohmann::json::parse(file, nullptr, false);
        if (!json.is_object())
        {
            return false;
        }
        outController = FromJson(json);
        return true;
    }

    bool Save(const std::string& path, const SAnimatorController& controller)
    {
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        if (!file)
        {
            return false;
        }
        file << ToJson(controller).dump(4);
        return static_cast<bool>(file);
    }
} // quark::animator
