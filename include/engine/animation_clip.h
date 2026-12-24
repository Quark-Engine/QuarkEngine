#ifndef __ENGINE_ANIMATION_CLIP_H__
#define __ENGINE_ANIMATION_CLIP_H__

#include "nlohmann/json.hpp"

#include <string>
#include <vector>

namespace quark
{
    enum class EAnimationProperty
    {
        POSITION_X = 0,
        POSITION_Y = 1,
        POSITION_Z = 2,
        ROTATION_X = 3,
        ROTATION_Y = 4,
        ROTATION_Z = 5,
        SCALE_X = 6,
        SCALE_Y = 7,
        SCALE_Z = 8,
        SPRITE_COLOR_R = 9,
        SPRITE_COLOR_G = 10,
        SPRITE_COLOR_B = 11,
        SPRITE_COLOR_A = 12,
        SPRITE_FLIP_X = 13,
        SPRITE_FLIP_Y = 14,
        SPRITE_ENABLED = 15,
        SPRITE_ORDER_IN_LAYER = 16,
        LIGHT_2D_INTENSITY = 17,
        LIGHT_2D_OUTER_RADIUS = 18,
        LIGHT_2D_COLOR_R = 19,
        LIGHT_2D_COLOR_G = 20,
        LIGHT_2D_COLOR_B = 21,
        LIGHT_2D_ENABLED = 22,
        COUNT = 23
    };

    enum class EAnimationTangentMode
    {
        AUTO = 0,
        FREE = 1,
        LINEAR = 2,
        CONSTANT = 3
    };

    struct SAnimationKey
    {
        float m_Time = 0.0f;
        float m_Value = 0.0f;
        float m_InTangent = 0.0f;
        float m_OutTangent = 0.0f;
        EAnimationTangentMode m_Mode = EAnimationTangentMode::AUTO;

        bool operator==(const SAnimationKey& other) const = default;
    };

    struct SAnimationCurve
    {
        std::string m_Path;
        EAnimationProperty m_Property = EAnimationProperty::POSITION_X;
        std::vector<SAnimationKey> m_vKeys;

        bool operator==(const SAnimationCurve& other) const = default;
    };

    struct SSpriteKey
    {
        float m_Time = 0.0f;
        std::string m_Sprite;
        int m_Index = 0;

        bool operator==(const SSpriteKey& other) const = default;
    };

    struct SAnimationEvent
    {
        float m_Time = 0.0f;
        std::string m_Function;
        float m_Float = 0.0f;
        int m_Int = 0;
        std::string m_String;

        bool operator==(const SAnimationEvent& other) const = default;
    };

    struct SAnimationClip
    {
        std::string m_Name = "New Animation";
        float m_SampleRate = 12.0f;
        bool m_LoopTime = true;
        float m_CycleOffset = 0.0f;
        std::string m_ModelPath;
        std::string m_ModelAnimation;
        float m_ModelDuration = 0.0f;
        bool m_BakeRootRotation = false;
        bool m_BakeRootPositionY = true;
        bool m_BakeRootPositionXz = false;
        std::string m_SpritePath;
        std::vector<SSpriteKey> m_vSpriteKeys;
        std::vector<SAnimationCurve> m_vCurves;
        std::vector<SAnimationEvent> m_vEvents;

        bool operator==(const SAnimationClip& other) const = default;
    };

    namespace animation_clip
    {
        constexpr int MAX_SPRITE_KEYS = 4096;
        constexpr int MAX_CURVES = 256;
        constexpr int MAX_CURVE_KEYS = 4096;
        constexpr int MAX_EVENTS = 1024;
        constexpr float MIN_SAMPLE_RATE = 1.0f;
        constexpr float MAX_SAMPLE_RATE = 240.0f;
        constexpr float MAX_TIME = 3600.0f;

        float GetLength(const SAnimationClip& clip);
        float WrapTime(const SAnimationClip& clip, float time);
        float GetNormalizedTime(const SAnimationClip& clip, float time);
        bool IsFinished(const SAnimationClip& clip, float time);
        float SnapTime(const SAnimationClip& clip, float time);
        int TimeToFrame(const SAnimationClip& clip, float time);
        float FrameToTime(const SAnimationClip& clip, int frame);

        float Evaluate(const SAnimationCurve& curve, float time);
        const SSpriteKey* EvaluateSprite(const SAnimationClip& clip, float time);
        void CollectEvents(const SAnimationClip& clip, float fromTime, float toTime,
                           std::vector<const SAnimationEvent*>& vOutEvents);

        SAnimationCurve* FindCurve(SAnimationClip& clip, const std::string& path, EAnimationProperty property);
        const SAnimationCurve* FindCurve(const SAnimationClip& clip, const std::string& path,
                                         EAnimationProperty property);
        void SetKey(SAnimationCurve& curve, float time, float value);
        void SetSpriteKey(SAnimationClip& clip, float time, const std::string& sprite, int index);
        void SortKeys(SAnimationClip& clip);
        void RecalculateTangents(SAnimationCurve& curve);

        bool IsDiscrete(EAnimationProperty property);
        const char* GetPropertyName(EAnimationProperty property);
        const char* GetPropertyComponent(EAnimationProperty property);
        EAnimationProperty FindProperty(const std::string& name);

        SAnimationClip Clamp(const SAnimationClip& clip);
        nlohmann::json ToJson(const SAnimationClip& clip);
        SAnimationClip FromJson(const nlohmann::json& json);
        bool Load(const std::string& path, SAnimationClip& outClip);
        bool Save(const std::string& path, const SAnimationClip& clip);
    } // animation_clip
} // quark

#endif // __ENGINE_ANIMATION_CLIP_H__
