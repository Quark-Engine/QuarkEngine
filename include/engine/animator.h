#ifndef __ENGINE_ANIMATOR_H__
#define __ENGINE_ANIMATOR_H__

#include "nlohmann/json.hpp"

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

    struct SAnimationClip
    {
        std::string m_Name = "Clip";
        std::string m_Sprite;
        std::vector<int> m_vFrames = { 0 };
        float m_FramesPerSecond = 12.0f;
        bool m_Loop = true;

        bool operator==(const SAnimationClip& other) const = default;
    };

    struct SAnimatorParameter
    {
        std::string m_Name = "Parameter";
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

    struct SAnimatorTransition
    {
        int m_From = 0;
        int m_To = 0;
        bool m_HasExitTime = false;
        float m_ExitTime = 1.0f;
        std::vector<SAnimatorCondition> m_vConditions;

        bool operator==(const SAnimatorTransition& other) const = default;
    };

    struct SAnimatorController
    {
        std::vector<SAnimationClip> m_vClips;
        std::vector<SAnimatorParameter> m_vParameters;
        std::vector<SAnimatorTransition> m_vTransitions;
        int m_DefaultClip = 0;

        bool operator==(const SAnimatorController& other) const = default;
    };

    struct SAnimatorRuntime
    {
        int m_Clip = -1;
        float m_Time = 0.0f;
        std::vector<float> m_vParameters;
        bool m_Started = false;
    };

    namespace animator
    {
        constexpr int ANY_STATE = -1;
        constexpr int MAX_CLIPS = 256;
        constexpr int MAX_FRAMES = 1024;
        constexpr int MAX_PARAMETERS = 256;
        constexpr int MAX_TRANSITIONS = 1024;
        constexpr int MAX_CONDITIONS = 32;
        constexpr float MIN_FPS = 0.1f;
        constexpr float MAX_FPS = 120.0f;

        int FindClip(const SAnimatorController& controller, const std::string& name);
        int FindParameter(const SAnimatorController& controller, const std::string& name);
        float GetClipLength(const SAnimationClip& clip);
        int GetFrame(const SAnimationClip& clip, float time);
        bool IsFinished(const SAnimationClip& clip, float time);
        float GetNormalizedTime(const SAnimationClip& clip, float time);

        void Reset(const SAnimatorController& controller, SAnimatorRuntime& runtime);
        void Advance(const SAnimatorController& controller, SAnimatorRuntime& runtime, float deltaTime);
        bool Play(const SAnimatorController& controller, SAnimatorRuntime& runtime, int clip);
        bool SetParameter(const SAnimatorController& controller, SAnimatorRuntime& runtime, int parameter, float value);
        float GetParameter(const SAnimatorController& controller, const SAnimatorRuntime& runtime, int parameter);
        const SAnimationClip* GetCurrentClip(const SAnimatorController& controller, const SAnimatorRuntime& runtime);

        void RemoveClip(SAnimatorController& controller, int clip);
        void RenameParameter(SAnimatorController& controller, int parameter, const std::string& name);
        void RemoveParameter(SAnimatorController& controller, int parameter);
        SAnimatorController Clamp(const SAnimatorController& controller);
        nlohmann::json ToJson(const SAnimatorController& controller);
        SAnimatorController FromJson(const nlohmann::json& json);
    } // animator
} // quark

#endif // __ENGINE_ANIMATOR_H__
