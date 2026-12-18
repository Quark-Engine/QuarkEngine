#include "engine/animator.h"

#include "engine/json_fields.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

namespace quark::animator
{
    namespace
    {
        constexpr float MAX_EXIT_TIME = 1000.0f;
        constexpr std::array<const char*, 4> A_PARAMETER_TYPES = { "float", "int", "bool", "trigger" };
        constexpr std::array<const char*, 6> A_CONDITION_MODES = { "if",   "if_not", "greater",
                                                                   "less", "equals", "not_equal" };

        bool IsValidClip(const SAnimatorController& controller, int clip)
        {
            return clip >= 0 && clip < static_cast<int>(controller.m_vClips.size());
        }

        bool IsValidParameter(const SAnimatorController& controller, int parameter)
        {
            return parameter >= 0 && parameter < static_cast<int>(controller.m_vParameters.size());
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

        void SyncParameters(const SAnimatorController& controller, SAnimatorRuntime& runtime)
        {
            const size_t count = controller.m_vParameters.size();
            for (size_t i = runtime.m_vParameters.size(); i < count; ++i)
            {
                const SAnimatorParameter& parameter = controller.m_vParameters[i];
                runtime.m_vParameters.push_back(NormalizeValue(parameter.m_Type, parameter.m_Default));
            }
            runtime.m_vParameters.resize(count);
        }

        void EnsureStarted(const SAnimatorController& controller, SAnimatorRuntime& runtime)
        {
            if (!runtime.m_Started)
            {
                Reset(controller, runtime);
            }
            SyncParameters(controller, runtime);
        }

        bool IsConditionMet(const SAnimatorController& controller, const SAnimatorRuntime& runtime,
                            const SAnimatorCondition& condition)
        {
            const int parameter = FindParameter(controller, condition.m_Parameter);
            if (!IsValidParameter(controller, parameter))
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

        bool CanTake(const SAnimatorController& controller, const SAnimatorRuntime& runtime,
                     const SAnimatorTransition& transition)
        {
            if (!IsValidClip(controller, transition.m_To))
            {
                return false;
            }
            const bool needsExitTime = transition.m_HasExitTime || transition.m_vConditions.empty();
            const SAnimationClip& clip = controller.m_vClips[static_cast<size_t>(runtime.m_Clip)];
            if (needsExitTime && GetNormalizedTime(clip, runtime.m_Time) < transition.m_ExitTime)
            {
                return false;
            }
            return std::all_of(transition.m_vConditions.begin(), transition.m_vConditions.end(),
                               [&](const SAnimatorCondition& condition)
                               {
                                   return IsConditionMet(controller, runtime, condition);
                               });
        }

        void Take(const SAnimatorController& controller, SAnimatorRuntime& runtime,
                  const SAnimatorTransition& transition)
        {
            for (const SAnimatorCondition& condition : transition.m_vConditions)
            {
                const int parameter = FindParameter(controller, condition.m_Parameter);
                if (IsValidParameter(controller, parameter) &&
                    controller.m_vParameters[static_cast<size_t>(parameter)].m_Type == EAnimatorParameterType::TRIGGER)
                {
                    runtime.m_vParameters[static_cast<size_t>(parameter)] = 0.0f;
                }
            }
            runtime.m_Clip = transition.m_To;
            runtime.m_Time = 0.0f;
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

        float ClampFinite(float value, float minValue, float maxValue, float fallback)
        {
            return std::isfinite(value) ? std::clamp(value, minValue, maxValue) : fallback;
        }
    } // anonymous

    int FindClip(const SAnimatorController& controller, const std::string& name)
    {
        for (size_t i = 0; i < controller.m_vClips.size(); ++i)
        {
            if (controller.m_vClips[i].m_Name == name)
            {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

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

    float GetClipLength(const SAnimationClip& clip)
    {
        const float fps = ClampFinite(clip.m_FramesPerSecond, MIN_FPS, MAX_FPS, MIN_FPS);
        return static_cast<float>(std::max<size_t>(clip.m_vFrames.size(), 1)) / fps;
    }

    int GetFrame(const SAnimationClip& clip, float time)
    {
        if (clip.m_vFrames.empty())
        {
            return 0;
        }
        const float fps = ClampFinite(clip.m_FramesPerSecond, MIN_FPS, MAX_FPS, MIN_FPS);
        const double frames = std::floor(std::max(0.0, static_cast<double>(time)) * fps);
        const double count = static_cast<double>(clip.m_vFrames.size());
        const double frame = clip.m_Loop ? std::fmod(frames, count) : std::min(frames, count - 1.0);
        return clip.m_vFrames[static_cast<size_t>(frame)];
    }

    bool IsFinished(const SAnimationClip& clip, float time)
    {
        return !clip.m_Loop && time >= GetClipLength(clip);
    }

    float GetNormalizedTime(const SAnimationClip& clip, float time)
    {
        return std::max(0.0f, time) / GetClipLength(clip);
    }

    void Reset(const SAnimatorController& controller, SAnimatorRuntime& runtime)
    {
        runtime.m_Clip = IsValidClip(controller, controller.m_DefaultClip) ? controller.m_DefaultClip
            : controller.m_vClips.empty()                                  ? -1
                                                                           : 0;
        runtime.m_Time = 0.0f;
        runtime.m_vParameters.clear();
        runtime.m_Started = true;
        SyncParameters(controller, runtime);
    }

    void Advance(const SAnimatorController& controller, SAnimatorRuntime& runtime, float deltaTime)
    {
        EnsureStarted(controller, runtime);
        if (!IsValidClip(controller, runtime.m_Clip))
        {
            runtime.m_Clip = controller.m_vClips.empty()
                ? -1
                : std::clamp(controller.m_DefaultClip, 0, static_cast<int>(controller.m_vClips.size()) - 1);
            runtime.m_Time = 0.0f;
            if (runtime.m_Clip < 0)
            {
                return;
            }
        }
        if (std::isfinite(deltaTime) && deltaTime > 0.0f)
        {
            runtime.m_Time += deltaTime;
        }
        for (const bool anyState : { true, false })
        {
            for (const SAnimatorTransition& transition : controller.m_vTransitions)
            {
                const bool matches = anyState ? transition.m_From == ANY_STATE && transition.m_To != runtime.m_Clip
                                              : transition.m_From == runtime.m_Clip;
                if (matches && CanTake(controller, runtime, transition))
                {
                    Take(controller, runtime, transition);
                    return;
                }
            }
        }
    }

    bool Play(const SAnimatorController& controller, SAnimatorRuntime& runtime, int clip)
    {
        if (!IsValidClip(controller, clip))
        {
            return false;
        }
        EnsureStarted(controller, runtime);
        runtime.m_Clip = clip;
        runtime.m_Time = 0.0f;
        return true;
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

    const SAnimationClip* GetCurrentClip(const SAnimatorController& controller, const SAnimatorRuntime& runtime)
    {
        return runtime.m_Started && IsValidClip(controller, runtime.m_Clip)
            ? &controller.m_vClips[static_cast<size_t>(runtime.m_Clip)]
            : nullptr;
    }

    void RemoveClip(SAnimatorController& controller, int clip)
    {
        if (!IsValidClip(controller, clip))
        {
            return;
        }
        controller.m_vClips.erase(controller.m_vClips.begin() + clip);
        std::erase_if(controller.m_vTransitions,
                      [clip](const SAnimatorTransition& transition)
                      {
                          return transition.m_From == clip || transition.m_To == clip;
                      });
        for (SAnimatorTransition& transition : controller.m_vTransitions)
        {
            transition.m_From -= transition.m_From > clip ? 1 : 0;
            transition.m_To -= transition.m_To > clip ? 1 : 0;
        }
        if (controller.m_DefaultClip == clip)
        {
            controller.m_DefaultClip = 0;
        }
        else if (controller.m_DefaultClip > clip)
        {
            --controller.m_DefaultClip;
        }
    }

    void RenameParameter(SAnimatorController& controller, int parameter, const std::string& name)
    {
        if (!IsValidParameter(controller, parameter))
        {
            return;
        }
        std::string& current = controller.m_vParameters[static_cast<size_t>(parameter)].m_Name;
        for (SAnimatorTransition& transition : controller.m_vTransitions)
        {
            for (SAnimatorCondition& condition : transition.m_vConditions)
            {
                if (condition.m_Parameter == current)
                {
                    condition.m_Parameter = name;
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
        for (SAnimatorTransition& transition : controller.m_vTransitions)
        {
            std::erase_if(transition.m_vConditions,
                          [&name](const SAnimatorCondition& condition)
                          {
                              return condition.m_Parameter == name;
                          });
        }
    }

    SAnimatorController Clamp(const SAnimatorController& controller)
    {
        SAnimatorController clamped = controller;
        if (clamped.m_vClips.size() > static_cast<size_t>(MAX_CLIPS))
        {
            clamped.m_vClips.resize(static_cast<size_t>(MAX_CLIPS));
        }
        for (SAnimationClip& clip : clamped.m_vClips)
        {
            std::erase_if(clip.m_vFrames,
                          [](int frame)
                          {
                              return frame < 0;
                          });
            if (clip.m_vFrames.size() > static_cast<size_t>(MAX_FRAMES))
            {
                clip.m_vFrames.resize(static_cast<size_t>(MAX_FRAMES));
            }
            if (clip.m_vFrames.empty())
            {
                clip.m_vFrames.push_back(0);
            }
            clip.m_FramesPerSecond = ClampFinite(clip.m_FramesPerSecond, MIN_FPS, MAX_FPS, MIN_FPS);
        }
        if (clamped.m_vParameters.size() > static_cast<size_t>(MAX_PARAMETERS))
        {
            clamped.m_vParameters.resize(static_cast<size_t>(MAX_PARAMETERS));
        }
        for (SAnimatorParameter& parameter : clamped.m_vParameters)
        {
            parameter.m_Default = NormalizeValue(parameter.m_Type, parameter.m_Default);
        }
        const int clipCount = static_cast<int>(clamped.m_vClips.size());
        std::erase_if(clamped.m_vTransitions,
                      [clipCount](const SAnimatorTransition& transition)
                      {
                          return transition.m_From < ANY_STATE || transition.m_From >= clipCount ||
                              transition.m_To < 0 || transition.m_To >= clipCount;
                      });
        if (clamped.m_vTransitions.size() > static_cast<size_t>(MAX_TRANSITIONS))
        {
            clamped.m_vTransitions.resize(static_cast<size_t>(MAX_TRANSITIONS));
        }
        for (SAnimatorTransition& transition : clamped.m_vTransitions)
        {
            transition.m_ExitTime = ClampFinite(transition.m_ExitTime, 0.0f, MAX_EXIT_TIME, 1.0f);
            if (transition.m_vConditions.size() > static_cast<size_t>(MAX_CONDITIONS))
            {
                transition.m_vConditions.resize(static_cast<size_t>(MAX_CONDITIONS));
            }
            for (SAnimatorCondition& condition : transition.m_vConditions)
            {
                condition.m_Threshold = std::isfinite(condition.m_Threshold) ? condition.m_Threshold : 0.0f;
            }
        }
        clamped.m_DefaultClip = clipCount > 0 ? std::clamp(clamped.m_DefaultClip, 0, clipCount - 1) : 0;
        return clamped;
    }

    nlohmann::json ToJson(const SAnimatorController& controller)
    {
        nlohmann::json clips = nlohmann::json::array();
        for (const SAnimationClip& clip : controller.m_vClips)
        {
            clips.push_back({ { "name", clip.m_Name },
                              { "sprite", clip.m_Sprite },
                              { "frames", clip.m_vFrames },
                              { "fps", clip.m_FramesPerSecond },
                              { "loop", clip.m_Loop } });
        }
        nlohmann::json parameters = nlohmann::json::array();
        for (const SAnimatorParameter& parameter : controller.m_vParameters)
        {
            parameters.push_back({ { "name", parameter.m_Name },
                                   { "type", EnumName(A_PARAMETER_TYPES, static_cast<int>(parameter.m_Type)) },
                                   { "default", parameter.m_Default } });
        }
        nlohmann::json transitions = nlohmann::json::array();
        for (const SAnimatorTransition& transition : controller.m_vTransitions)
        {
            nlohmann::json conditions = nlohmann::json::array();
            for (const SAnimatorCondition& condition : transition.m_vConditions)
            {
                conditions.push_back({ { "parameter", condition.m_Parameter },
                                       { "mode", EnumName(A_CONDITION_MODES, static_cast<int>(condition.m_Mode)) },
                                       { "threshold", condition.m_Threshold } });
            }
            transitions.push_back({ { "from", transition.m_From },
                                    { "to", transition.m_To },
                                    { "has_exit_time", transition.m_HasExitTime },
                                    { "exit_time", transition.m_ExitTime },
                                    { "conditions", std::move(conditions) } });
        }
        return { { "clips", std::move(clips) },
                 { "parameters", std::move(parameters) },
                 { "transitions", std::move(transitions) },
                 { "default_clip", controller.m_DefaultClip } };
    }

    SAnimatorController FromJson(const nlohmann::json& json)
    {
        using json_fields::Read;
        SAnimatorController controller;
        if (!json.is_object())
        {
            return controller;
        }
        if (const auto it = json.find("clips"); it != json.end() && it->is_array())
        {
            for (const nlohmann::json& element : *it)
            {
                if (!element.is_object() || controller.m_vClips.size() >= static_cast<size_t>(MAX_CLIPS))
                {
                    continue;
                }
                SAnimationClip clip;
                Read(element, "name", clip.m_Name);
                Read(element, "sprite", clip.m_Sprite);
                Read(element, "fps", clip.m_FramesPerSecond);
                Read(element, "loop", clip.m_Loop);
                if (const auto frames = element.find("frames"); frames != element.end() && frames->is_array())
                {
                    clip.m_vFrames.clear();
                    for (const nlohmann::json& frame : *frames)
                    {
                        if (frame.is_number_integer() && clip.m_vFrames.size() < static_cast<size_t>(MAX_FRAMES))
                        {
                            clip.m_vFrames.push_back(frame.get<int>());
                        }
                    }
                }
                controller.m_vClips.push_back(std::move(clip));
            }
        }
        if (const auto it = json.find("parameters"); it != json.end() && it->is_array())
        {
            for (const nlohmann::json& element : *it)
            {
                if (!element.is_object() || controller.m_vParameters.size() >= static_cast<size_t>(MAX_PARAMETERS))
                {
                    continue;
                }
                SAnimatorParameter parameter;
                Read(element, "name", parameter.m_Name);
                parameter.m_Type = static_cast<EAnimatorParameterType>(EnumValue(A_PARAMETER_TYPES, element, "type"));
                Read(element, "default", parameter.m_Default);
                controller.m_vParameters.push_back(std::move(parameter));
            }
        }
        if (const auto it = json.find("transitions"); it != json.end() && it->is_array())
        {
            for (const nlohmann::json& element : *it)
            {
                if (!element.is_object() || controller.m_vTransitions.size() >= static_cast<size_t>(MAX_TRANSITIONS))
                {
                    continue;
                }
                SAnimatorTransition transition;
                Read(element, "from", transition.m_From);
                Read(element, "to", transition.m_To);
                Read(element, "has_exit_time", transition.m_HasExitTime);
                Read(element, "exit_time", transition.m_ExitTime);
                if (const auto conditions = element.find("conditions");
                    conditions != element.end() && conditions->is_array())
                {
                    for (const nlohmann::json& entry : *conditions)
                    {
                        if (!entry.is_object() ||
                            transition.m_vConditions.size() >= static_cast<size_t>(MAX_CONDITIONS))
                        {
                            continue;
                        }
                        SAnimatorCondition condition;
                        Read(entry, "parameter", condition.m_Parameter);
                        condition.m_Mode =
                            static_cast<EAnimatorConditionMode>(EnumValue(A_CONDITION_MODES, entry, "mode"));
                        Read(entry, "threshold", condition.m_Threshold);
                        transition.m_vConditions.push_back(std::move(condition));
                    }
                }
                controller.m_vTransitions.push_back(std::move(transition));
            }
        }
        Read(json, "default_clip", controller.m_DefaultClip);
        return Clamp(controller);
    }
} // quark::animator
