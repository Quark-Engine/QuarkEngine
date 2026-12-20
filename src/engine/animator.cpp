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

        const SAnimationClip* ResolveState(const SAnimatorController& controller, const SAnimatorState& state,
                                           const FAnimationClipResolver& fnResolve)
        {
            if (state.m_Motion.empty())
            {
                return nullptr;
            }
            if (state.m_Motion.front() == EMBEDDED_PREFIX)
            {
                return FindEmbeddedClip(controller, state.m_Motion);
            }
            return fnResolve ? fnResolve(state.m_Motion) : nullptr;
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
                               const SAnimatorState& state, const SAnimationClip* pClip)
        {
            const float offset = state.m_CycleOffsetParameterActive
                ? ParameterValue(controller, runtime, state.m_CycleOffsetParameter, 0.0f)
                : state.m_CycleOffset;
            return offset + (pClip ? pClip->m_CycleOffset : 0.0f);
        }

        float StateLength(const SAnimatorController& controller, const SAnimatorState& state,
                          const FAnimationClipResolver& fnResolve)
        {
            const SAnimationClip* pClip = ResolveState(controller, state, fnResolve);
            return pClip ? animation_clip::GetLength(*pClip) : EMPTY_STATE_LENGTH;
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

        std::vector<int> CollectGroup(const SAnimatorLayer& layer, int from)
        {
            std::vector<int> vGroup;
            bool hasSolo = false;
            for (size_t i = 0; i < layer.m_vTransitions.size(); ++i)
            {
                const SAnimatorTransition& transition = layer.m_vTransitions[i];
                if (transition.m_From == from && !transition.m_Mute)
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

        int ResolveEntry(const SAnimatorController& controller, SAnimatorRuntime& runtime, const SAnimatorLayer& layer)
        {
            for (const int index : CollectGroup(layer, ENTRY))
            {
                const SAnimatorTransition& transition = layer.m_vTransitions[static_cast<size_t>(index)];
                const int target = FindState(layer, transition.m_To);
                if (target >= 0 && AreConditionsMet(controller, runtime, transition))
                {
                    ConsumeTriggers(controller, runtime, transition);
                    return target;
                }
            }
            const int defaultState = FindState(layer, layer.m_DefaultState);
            return defaultState >= 0 ? defaultState : (layer.m_vStates.empty() ? -1 : 0);
        }

        void EnterState(SAnimatorLayerRuntime& layerRuntime, int state, float time)
        {
            layerRuntime.m_State = state;
            layerRuntime.m_Time = time;
            layerRuntime.m_NextState = -1;
            layerRuntime.m_NextTime = 0.0f;
            layerRuntime.m_Transition = -1;
            layerRuntime.m_TransitionTime = 0.0f;
            layerRuntime.m_TransitionDuration = 0.0f;
        }

        void BeginTransition(const SAnimatorController& controller, SAnimatorLayerRuntime& layerRuntime,
                             const SAnimatorLayer& layer, int target, int transitionIndex, float duration,
                             bool fixedDuration, float offset, const FAnimationClipResolver& fnResolve)
        {
            const SAnimatorState* pTarget = StateAt(layer, target);
            if (!pTarget)
            {
                return;
            }
            const float targetTime =
                ClampFinite(offset, 0.0f, 1.0f, 0.0f) * StateLength(controller, *pTarget, fnResolve);
            const SAnimatorState* pCurrent = StateAt(layer, layerRuntime.m_State);
            const float sourceLength = pCurrent ? StateLength(controller, *pCurrent, fnResolve) : 1.0f;
            const float seconds = std::max(0.0f, fixedDuration ? duration : duration * sourceLength);
            if (seconds <= 0.0f || !pCurrent)
            {
                EnterState(layerRuntime, target, targetTime);
                return;
            }
            layerRuntime.m_NextState = target;
            layerRuntime.m_NextTime = targetTime;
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
            const float sourceLength = pSource ? StateLength(controller, *pSource, fnResolve) : 1.0f;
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
                const int target = transition.m_To == EXIT ? EXIT : FindState(layer, transition.m_To);
                if (target == -1 || (fromAny && target == EXIT))
                {
                    continue;
                }
                if (fromAny && !transition.m_CanTransitionToSelf &&
                    (target == layerRuntime.m_State || target == layerRuntime.m_NextState))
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
                ConsumeTriggers(controller, runtime, transition);
                const int destination = target == EXIT ? ResolveEntry(controller, runtime, layer) : target;
                if (destination < 0)
                {
                    continue;
                }
                BeginTransition(controller, layerRuntime, layer, destination, index, transition.m_Duration,
                                transition.m_FixedDuration, transition.m_Offset, fnResolve);
                outTaken = index;
                return true;
            }
            return false;
        }

        void CollectStateEvents(const SAnimatorController& controller, const SAnimatorState* pState, float fromTime,
                                float toTime, int layer, const FAnimationClipResolver& fnResolve,
                                std::vector<SAnimatorFiredEvent>* pvEvents)
        {
            if (!pvEvents || !pState || toTime <= fromTime)
            {
                return;
            }
            const SAnimationClip* pClip = ResolveState(controller, *pState, fnResolve);
            if (!pClip)
            {
                return;
            }
            std::vector<const SAnimationEvent*> vFired;
            animation_clip::CollectEvents(*pClip, fromTime, toTime, vFired);
            for (const SAnimationEvent* pEvent : vFired)
            {
                pvEvents->push_back({ *pEvent, pClip->m_Name, layer });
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
            const float previousTime = layerRuntime.m_Time;
            const bool justEntered = previousTime <= 0.0f;
            const float currentStep = deltaTime * StateSpeed(controller, runtime, *pCurrent);
            layerRuntime.m_Time = std::max(0.0f, layerRuntime.m_Time + currentStep);
            const bool active = layerIndex == 0 || layerRuntime.m_Weight > 0.0f;
            if (active)
            {
                CollectStateEvents(controller, pCurrent, previousTime, layerRuntime.m_Time, layerIndex, fnResolve,
                                   pvEvents);
            }

            if (layerRuntime.m_NextState >= 0)
            {
                const SAnimatorState* pNext = StateAt(layer, layerRuntime.m_NextState);
                const float previousNextTime = layerRuntime.m_NextTime;
                layerRuntime.m_NextTime =
                    std::max(0.0f, layerRuntime.m_NextTime + deltaTime * StateSpeed(controller, runtime, *pNext));
                if (active)
                {
                    CollectStateEvents(controller, pNext, previousNextTime, layerRuntime.m_NextTime, layerIndex,
                                       fnResolve, pvEvents);
                }
                layerRuntime.m_TransitionTime += std::max(0.0f, deltaTime);
                if (layerRuntime.m_TransitionTime >= layerRuntime.m_TransitionDuration)
                {
                    EnterState(layerRuntime, layerRuntime.m_NextState, layerRuntime.m_NextTime);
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
                    EnterState(candidate, next, nextTime);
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

        void SampleState(const SAnimatorController& controller, const SAnimatorRuntime& runtime,
                         const SAnimatorState* pState, float time, const FAnimationClipResolver& fnResolve,
                         SLayerPose& outPose)
        {
            if (!pState)
            {
                return;
            }
            const SAnimationClip* pClip = ResolveState(controller, *pState, fnResolve);
            if (!pClip)
            {
                return;
            }
            const float length = animation_clip::GetLength(*pClip);
            const float offsetTime = time + StateCycleOffset(controller, runtime, *pState, pClip) * length;
            const float clipTime = animation_clip::WrapTime(*pClip, offsetTime);
            if (const SSpriteKey* pKey = animation_clip::EvaluateSprite(*pClip, clipTime))
            {
                outPose.m_HasSprite = true;
                outPose.m_SpritePath = pClip->m_SpritePath;
                outPose.m_Sprite = pKey->m_Sprite;
                outPose.m_SpriteIndex = pKey->m_Index;
            }
            for (const SAnimationCurve& curve : pClip->m_vCurves)
            {
                if (curve.m_vKeys.empty())
                {
                    continue;
                }
                SLayerPoseValue& value = outPose.m_Values[{ curve.m_Path, static_cast<int>(curve.m_Property) }];
                value.m_Value = animation_clip::Evaluate(curve, clipTime);
                value.m_Reference = curve.m_vKeys.front().m_Value;
            }
        }

        SLayerPose BlendLayerPoses(const SLayerPose& from, const SLayerPose& to, float weight)
        {
            SLayerPose result = from;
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
        return -1;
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
            SLayerPose currentPose;
            SampleState(controller, runtime, pCurrent, layerRuntime.m_Time, fnResolve, currentPose);
            bool writeDefaults = pCurrent->m_WriteDefaults;
            if (const SAnimatorState* pNext = StateAt(layer, layerRuntime.m_NextState))
            {
                SLayerPose nextPose;
                SampleState(controller, runtime, pNext, layerRuntime.m_NextTime, fnResolve, nextPose);
                const float progress = layerRuntime.m_TransitionDuration > 0.0f
                    ? std::clamp(layerRuntime.m_TransitionTime / layerRuntime.m_TransitionDuration, 0.0f, 1.0f)
                    : 1.0f;
                currentPose = BlendLayerPoses(currentPose, nextPose, progress);
                writeDefaults = progress >= 0.5f ? pNext->m_WriteDefaults : writeDefaults;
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

    void CollectBindings(const SAnimatorController& controller, const FAnimationClipResolver& fnResolve,
                         std::vector<SAnimatorBinding>& vOutBindings, bool& outAnimatesSprite)
    {
        vOutBindings.clear();
        outAnimatesSprite = false;
        for (const SAnimatorLayer& layer : controller.m_vLayers)
        {
            for (const SAnimatorState& state : layer.m_vStates)
            {
                const SAnimationClip* pClip = ResolveState(controller, state, fnResolve);
                if (!pClip)
                {
                    continue;
                }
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
            const int index = FindStateByName(candidate, state);
            if (index < 0)
            {
                continue;
            }
            const float length = StateLength(controller, candidate.m_vStates[static_cast<size_t>(index)], fnResolve);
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
            const int index = FindStateByName(candidate, state);
            if (index < 0)
            {
                continue;
            }
            SAnimatorLayerRuntime& layerRuntime = runtime.m_vLayers[i];
            if (layerRuntime.m_NextState >= 0)
            {
                EnterState(layerRuntime, layerRuntime.m_NextState, layerRuntime.m_NextTime);
            }
            BeginTransition(controller, layerRuntime, candidate, index, -1,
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

    float GetStateLength(const SAnimatorController& controller, const SAnimatorState& state,
                         const FAnimationClipResolver& fnResolve)
    {
        return StateLength(controller, state, fnResolve);
    }

    float GetStateNormalizedTime(const SAnimatorController& controller, const SAnimatorRuntime& runtime, int layer,
                                 const FAnimationClipResolver& fnResolve)
    {
        const SAnimatorState* pState = GetCurrentState(controller, runtime, layer);
        if (!pState)
        {
            return 0.0f;
        }
        return runtime.m_vLayers[static_cast<size_t>(layer)].m_Time / StateLength(controller, *pState, fnResolve);
    }

    bool IsStateFinished(const SAnimatorController& controller, const SAnimatorRuntime& runtime, int layer,
                         const FAnimationClipResolver& fnResolve)
    {
        const SAnimatorState* pState = GetCurrentState(controller, runtime, layer);
        if (!pState)
        {
            return false;
        }
        const SAnimationClip* pClip = ResolveState(controller, *pState, fnResolve);
        return pClip && animation_clip::IsFinished(*pClip, runtime.m_vLayers[static_cast<size_t>(layer)].m_Time);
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

    int AddState(SAnimatorLayer& layer, const std::string& name, const std::string& motion, float x, float y)
    {
        if (layer.m_vStates.size() >= static_cast<size_t>(MAX_STATES))
        {
            return -1;
        }
        SAnimatorState state;
        state.m_Id = std::max(1, layer.m_NextStateId);
        layer.m_NextStateId = state.m_Id + 1;
        state.m_Name = UniqueStateName(layer, name.empty() ? "New State" : name);
        state.m_Motion = motion;
        state.m_X = x;
        state.m_Y = y;
        layer.m_vStates.push_back(std::move(state));
        if (FindState(layer, layer.m_DefaultState) < 0)
        {
            layer.m_DefaultState = layer.m_vStates.back().m_Id;
        }
        return layer.m_vStates.back().m_Id;
    }

    void RemoveState(SAnimatorLayer& layer, int id)
    {
        const int index = FindState(layer, id);
        if (index < 0)
        {
            return;
        }
        layer.m_vStates.erase(layer.m_vStates.begin() + index);
        std::erase_if(layer.m_vTransitions,
                      [id](const SAnimatorTransition& transition)
                      {
                          return transition.m_From == id || transition.m_To == id;
                      });
        if (layer.m_DefaultState == id)
        {
            layer.m_DefaultState = layer.m_vStates.empty() ? -1 : layer.m_vStates.front().m_Id;
        }
    }

    std::string UniqueStateName(const SAnimatorLayer& layer, const std::string& base)
    {
        if (FindStateByName(layer, base) < 0)
        {
            return base;
        }
        for (int i = 0;; ++i)
        {
            std::string name = base + " " + std::to_string(i);
            if (FindStateByName(layer, name) < 0)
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
            int maxId = 0;
            std::vector<int> vSeen;
            for (SAnimatorState& state : layer.m_vStates)
            {
                if (state.m_Id <= 0 || std::find(vSeen.begin(), vSeen.end(), state.m_Id) != vSeen.end())
                {
                    state.m_Id = std::max(layer.m_NextStateId, maxId + 1);
                }
                vSeen.push_back(state.m_Id);
                maxId = std::max(maxId, state.m_Id);
                state.m_Speed = ClampFinite(state.m_Speed, -MAX_SPEED, MAX_SPEED, 1.0f);
                state.m_CycleOffset = ClampFinite(state.m_CycleOffset, -MAX_EXIT_TIME, MAX_EXIT_TIME, 0.0f);
                state.m_X = ClampFinite(state.m_X, -MAX_POSITION, MAX_POSITION, 0.0f);
                state.m_Y = ClampFinite(state.m_Y, -MAX_POSITION, MAX_POSITION, 0.0f);
            }
            layer.m_NextStateId = std::max(layer.m_NextStateId, maxId + 1);
            std::erase_if(layer.m_vTransitions,
                          [&layer](const SAnimatorTransition& transition)
                          {
                              const bool validFrom = transition.m_From == ANY_STATE || transition.m_From == ENTRY ||
                                  FindState(layer, transition.m_From) >= 0;
                              const bool fromState = transition.m_From != ANY_STATE && transition.m_From != ENTRY;
                              const bool validTo =
                                  FindState(layer, transition.m_To) >= 0 || (transition.m_To == EXIT && fromState);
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
                if (transition.m_From == ENTRY)
                {
                    transition.m_HasExitTime = false;
                    transition.m_Duration = 0.0f;
                }
            }
            if (FindState(layer, layer.m_DefaultState) < 0)
            {
                layer.m_DefaultState = layer.m_vStates.empty() ? -1 : layer.m_vStates.front().m_Id;
            }
        }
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
            layers.push_back({ { "name", layer.m_Name },
                               { "weight", layer.m_Weight },
                               { "blending", EnumName(A_LAYER_BLENDINGS, static_cast<int>(layer.m_Blending)) },
                               { "default_state", layer.m_DefaultState },
                               { "next_state_id", layer.m_NextStateId },
                               { "entry", { layer.m_EntryX, layer.m_EntryY } },
                               { "any_state", { layer.m_AnyStateX, layer.m_AnyStateY } },
                               { "exit", { layer.m_ExitX, layer.m_ExitY } },
                               { "states", std::move(states) },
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
