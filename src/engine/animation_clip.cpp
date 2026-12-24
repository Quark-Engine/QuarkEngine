#include "engine/animation_clip.h"

#include "engine/json_fields.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <string>
#include <vector>

namespace quark::animation_clip
{
    namespace
    {
        constexpr float TIME_EPSILON = 0.0001f;

        struct SPropertyInfo
        {
            const char* m_pName;
            const char* m_pComponent;
            bool m_Discrete;
        };

        constexpr std::array<SPropertyInfo, static_cast<size_t>(EAnimationProperty::COUNT)> A_PROPERTIES = { {
            { "position.x", "Transform", false },
            { "position.y", "Transform", false },
            { "position.z", "Transform", false },
            { "rotation.x", "Transform", false },
            { "rotation.y", "Transform", false },
            { "rotation.z", "Transform", false },
            { "scale.x", "Transform", false },
            { "scale.y", "Transform", false },
            { "scale.z", "Transform", false },
            { "color.r", "Sprite Renderer", false },
            { "color.g", "Sprite Renderer", false },
            { "color.b", "Sprite Renderer", false },
            { "color.a", "Sprite Renderer", false },
            { "flip_x", "Sprite Renderer", true },
            { "flip_y", "Sprite Renderer", true },
            { "enabled", "Sprite Renderer", true },
            { "order_in_layer", "Sprite Renderer", true },
            { "light_2d.intensity", "Light 2D", false },
            { "light_2d.outer_radius", "Light 2D", false },
            { "light_2d.color.r", "Light 2D", false },
            { "light_2d.color.g", "Light 2D", false },
            { "light_2d.color.b", "Light 2D", false },
            { "light_2d.enabled", "Light 2D", true },
        } };

        constexpr std::array<const char*, 4> A_TANGENT_MODES = { "auto", "free", "linear", "constant" };

        float ClampFinite(float value, float minValue, float maxValue, float fallback)
        {
            return std::isfinite(value) ? std::clamp(value, minValue, maxValue) : fallback;
        }

        float GetSampleRate(const SAnimationClip& clip)
        {
            return ClampFinite(clip.m_SampleRate, MIN_SAMPLE_RATE, MAX_SAMPLE_RATE, 12.0f);
        }

        bool IsValidProperty(EAnimationProperty property)
        {
            const int value = static_cast<int>(property);
            return value >= 0 && value < static_cast<int>(EAnimationProperty::COUNT);
        }

        float Slope(const SAnimationKey& from, const SAnimationKey& to)
        {
            const float dt = to.m_Time - from.m_Time;
            return dt > TIME_EPSILON ? (to.m_Value - from.m_Value) / dt : 0.0f;
        }

        void SortCurve(SAnimationCurve& curve)
        {
            std::stable_sort(curve.m_vKeys.begin(), curve.m_vKeys.end(),
                             [](const SAnimationKey& left, const SAnimationKey& right)
                             {
                                 return left.m_Time < right.m_Time;
                             });
        }

        int ReadTangentMode(const nlohmann::json& json)
        {
            std::string name;
            json_fields::Read(json, "mode", name);
            const auto it = std::find_if(A_TANGENT_MODES.begin(), A_TANGENT_MODES.end(),
                                         [&name](const char* pName)
                                         {
                                             return name == pName;
                                         });
            return it != A_TANGENT_MODES.end() ? static_cast<int>(it - A_TANGENT_MODES.begin()) : 0;
        }
    } // anonymous

    float GetLength(const SAnimationClip& clip)
    {
        const float frame = 1.0f / GetSampleRate(clip);
        float length = clip.m_ModelPath.empty() ? 0.0f : clip.m_ModelDuration;
        for (const SSpriteKey& key : clip.m_vSpriteKeys)
        {
            length = std::max(length, key.m_Time + frame);
        }
        for (const SAnimationCurve& curve : clip.m_vCurves)
        {
            for (const SAnimationKey& key : curve.m_vKeys)
            {
                length = std::max(length, key.m_Time);
            }
        }
        for (const SAnimationEvent& event : clip.m_vEvents)
        {
            length = std::max(length, event.m_Time);
        }
        return std::max(length, frame);
    }

    float WrapTime(const SAnimationClip& clip, float time)
    {
        const float length = GetLength(clip);
        const float safeTime = std::isfinite(time) ? std::max(0.0f, time) : 0.0f;
        if (!clip.m_LoopTime)
        {
            return std::min(safeTime, length);
        }
        const float wrapped = std::fmod(safeTime, length);
        return wrapped < 0.0f ? wrapped + length : wrapped;
    }

    float GetNormalizedTime(const SAnimationClip& clip, float time)
    {
        return (std::isfinite(time) ? std::max(0.0f, time) : 0.0f) / GetLength(clip);
    }

    bool IsFinished(const SAnimationClip& clip, float time)
    {
        return !clip.m_LoopTime && time >= GetLength(clip);
    }

    float SnapTime(const SAnimationClip& clip, float time)
    {
        return FrameToTime(clip, TimeToFrame(clip, time));
    }

    int TimeToFrame(const SAnimationClip& clip, float time)
    {
        const float safeTime = std::isfinite(time) ? std::clamp(time, 0.0f, MAX_TIME) : 0.0f;
        return static_cast<int>(std::lround(safeTime * GetSampleRate(clip)));
    }

    float FrameToTime(const SAnimationClip& clip, int frame)
    {
        return static_cast<float>(std::max(0, frame)) / GetSampleRate(clip);
    }

    float Evaluate(const SAnimationCurve& curve, float time)
    {
        const std::vector<SAnimationKey>& vKeys = curve.m_vKeys;
        if (vKeys.empty())
        {
            return 0.0f;
        }
        if (time <= vKeys.front().m_Time)
        {
            return vKeys.front().m_Value;
        }
        if (time >= vKeys.back().m_Time)
        {
            return vKeys.back().m_Value;
        }
        const auto next = std::upper_bound(vKeys.begin(), vKeys.end(), time,
                                           [](float value, const SAnimationKey& key)
                                           {
                                               return value < key.m_Time;
                                           });
        const SAnimationKey& to = *next;
        const SAnimationKey& from = *(next - 1);
        if (IsDiscrete(curve.m_Property) || from.m_Mode == EAnimationTangentMode::CONSTANT ||
            to.m_Mode == EAnimationTangentMode::CONSTANT)
        {
            return from.m_Value;
        }
        const float dt = to.m_Time - from.m_Time;
        if (dt <= TIME_EPSILON)
        {
            return to.m_Value;
        }
        const float s = (time - from.m_Time) / dt;
        const float s2 = s * s;
        const float s3 = s2 * s;
        const float h00 = 2.0f * s3 - 3.0f * s2 + 1.0f;
        const float h10 = s3 - 2.0f * s2 + s;
        const float h01 = -2.0f * s3 + 3.0f * s2;
        const float h11 = s3 - s2;
        return h00 * from.m_Value + h10 * dt * from.m_OutTangent + h01 * to.m_Value + h11 * dt * to.m_InTangent;
    }

    const SSpriteKey* EvaluateSprite(const SAnimationClip& clip, float time)
    {
        const SSpriteKey* pResult = nullptr;
        for (const SSpriteKey& key : clip.m_vSpriteKeys)
        {
            if (key.m_Time <= time + TIME_EPSILON && (!pResult || key.m_Time >= pResult->m_Time))
            {
                pResult = &key;
            }
        }
        if (!pResult && !clip.m_vSpriteKeys.empty())
        {
            pResult = &*std::min_element(clip.m_vSpriteKeys.begin(), clip.m_vSpriteKeys.end(),
                                         [](const SSpriteKey& left, const SSpriteKey& right)
                                         {
                                             return left.m_Time < right.m_Time;
                                         });
        }
        return pResult;
    }

    void CollectEvents(const SAnimationClip& clip, float fromTime, float toTime,
                       std::vector<const SAnimationEvent*>& vOutEvents)
    {
        if (clip.m_vEvents.empty() || !std::isfinite(fromTime) || !std::isfinite(toTime) || toTime <= fromTime)
        {
            return;
        }
        const float length = GetLength(clip);
        const auto collectRange = [&clip, &vOutEvents](float start, float end, bool includeStart)
        {
            for (const SAnimationEvent& event : clip.m_vEvents)
            {
                const bool afterStart = includeStart ? event.m_Time >= start : event.m_Time > start;
                if (afterStart && event.m_Time <= end)
                {
                    vOutEvents.push_back(&event);
                }
            }
        };
        if (!clip.m_LoopTime)
        {
            collectRange(std::min(fromTime, length), std::min(toTime, length), fromTime <= 0.0f);
            return;
        }
        const double startLoop = std::floor(static_cast<double>(fromTime) / length);
        const double endLoop = std::floor(static_cast<double>(toTime) / length);
        constexpr double MAX_LOOPS = 8.0;
        const double lastLoop = std::min(endLoop, startLoop + MAX_LOOPS);
        for (double loop = startLoop; loop <= lastLoop; loop += 1.0)
        {
            const float loopStart = static_cast<float>(loop * length);
            const float start = loop == startLoop ? fromTime - loopStart : 0.0f;
            const float end = loop == endLoop ? toTime - loopStart : length;
            collectRange(start, end, loop != startLoop || fromTime <= 0.0f);
        }
    }

    SAnimationCurve* FindCurve(SAnimationClip& clip, const std::string& path, EAnimationProperty property)
    {
        for (SAnimationCurve& curve : clip.m_vCurves)
        {
            if (curve.m_Path == path && curve.m_Property == property)
            {
                return &curve;
            }
        }
        return nullptr;
    }

    const SAnimationCurve* FindCurve(const SAnimationClip& clip, const std::string& path, EAnimationProperty property)
    {
        for (const SAnimationCurve& curve : clip.m_vCurves)
        {
            if (curve.m_Path == path && curve.m_Property == property)
            {
                return &curve;
            }
        }
        return nullptr;
    }

    void SetKey(SAnimationCurve& curve, float time, float value)
    {
        const float safeTime = ClampFinite(time, 0.0f, MAX_TIME, 0.0f);
        const float safeValue = std::isfinite(value) ? value : 0.0f;
        for (SAnimationKey& key : curve.m_vKeys)
        {
            if (std::abs(key.m_Time - safeTime) <= TIME_EPSILON)
            {
                key.m_Value = safeValue;
                RecalculateTangents(curve);
                return;
            }
        }
        if (curve.m_vKeys.size() >= static_cast<size_t>(MAX_CURVE_KEYS))
        {
            return;
        }
        SAnimationKey key;
        key.m_Time = safeTime;
        key.m_Value = safeValue;
        key.m_Mode = IsDiscrete(curve.m_Property) ? EAnimationTangentMode::CONSTANT : EAnimationTangentMode::AUTO;
        curve.m_vKeys.push_back(key);
        SortCurve(curve);
        RecalculateTangents(curve);
    }

    void SetSpriteKey(SAnimationClip& clip, float time, const std::string& sprite, int index)
    {
        const float safeTime = ClampFinite(time, 0.0f, MAX_TIME, 0.0f);
        for (SSpriteKey& key : clip.m_vSpriteKeys)
        {
            if (std::abs(key.m_Time - safeTime) <= TIME_EPSILON)
            {
                key.m_Sprite = sprite;
                key.m_Index = std::max(0, index);
                return;
            }
        }
        if (clip.m_vSpriteKeys.size() >= static_cast<size_t>(MAX_SPRITE_KEYS))
        {
            return;
        }
        clip.m_vSpriteKeys.push_back({ safeTime, sprite, std::max(0, index) });
        SortKeys(clip);
    }

    void SortKeys(SAnimationClip& clip)
    {
        std::stable_sort(clip.m_vSpriteKeys.begin(), clip.m_vSpriteKeys.end(),
                         [](const SSpriteKey& left, const SSpriteKey& right)
                         {
                             return left.m_Time < right.m_Time;
                         });
        for (SAnimationCurve& curve : clip.m_vCurves)
        {
            SortCurve(curve);
            RecalculateTangents(curve);
        }
        std::stable_sort(clip.m_vEvents.begin(), clip.m_vEvents.end(),
                         [](const SAnimationEvent& left, const SAnimationEvent& right)
                         {
                             return left.m_Time < right.m_Time;
                         });
    }

    void RecalculateTangents(SAnimationCurve& curve)
    {
        std::vector<SAnimationKey>& vKeys = curve.m_vKeys;
        const size_t count = vKeys.size();
        for (size_t i = 0; i < count; ++i)
        {
            SAnimationKey& key = vKeys[i];
            const SAnimationKey* pPrevious = i > 0 ? &vKeys[i - 1] : nullptr;
            const SAnimationKey* pNext = i + 1 < count ? &vKeys[i + 1] : nullptr;
            switch (key.m_Mode)
            {
                case EAnimationTangentMode::AUTO:
                {
                    float tangent = 0.0f;
                    if (pPrevious && pNext)
                    {
                        const bool extreme = (key.m_Value >= pPrevious->m_Value && key.m_Value >= pNext->m_Value) ||
                            (key.m_Value <= pPrevious->m_Value && key.m_Value <= pNext->m_Value);
                        tangent = extreme ? 0.0f : Slope(*pPrevious, *pNext);
                    }
                    key.m_InTangent = tangent;
                    key.m_OutTangent = tangent;
                    break;
                }
                case EAnimationTangentMode::LINEAR:
                    key.m_InTangent = pPrevious ? Slope(*pPrevious, key) : 0.0f;
                    key.m_OutTangent = pNext ? Slope(key, *pNext) : 0.0f;
                    break;
                case EAnimationTangentMode::CONSTANT:
                    key.m_InTangent = 0.0f;
                    key.m_OutTangent = 0.0f;
                    break;
                case EAnimationTangentMode::FREE:
                    break;
            }
        }
    }

    bool IsDiscrete(EAnimationProperty property)
    {
        return IsValidProperty(property) && A_PROPERTIES[static_cast<size_t>(property)].m_Discrete;
    }

    const char* GetPropertyName(EAnimationProperty property)
    {
        return IsValidProperty(property) ? A_PROPERTIES[static_cast<size_t>(property)].m_pName : "";
    }

    const char* GetPropertyComponent(EAnimationProperty property)
    {
        return IsValidProperty(property) ? A_PROPERTIES[static_cast<size_t>(property)].m_pComponent : "";
    }

    EAnimationProperty FindProperty(const std::string& name)
    {
        for (size_t i = 0; i < A_PROPERTIES.size(); ++i)
        {
            if (name == A_PROPERTIES[i].m_pName)
            {
                return static_cast<EAnimationProperty>(i);
            }
        }
        return EAnimationProperty::COUNT;
    }

    SAnimationClip Clamp(const SAnimationClip& clip)
    {
        SAnimationClip clamped = clip;
        clamped.m_SampleRate = GetSampleRate(clip);
        clamped.m_ModelDuration = ClampFinite(clip.m_ModelDuration, 0.0f, MAX_TIME, 0.0f);
        clamped.m_CycleOffset = ClampFinite(clip.m_CycleOffset, -MAX_TIME, MAX_TIME, 0.0f);
        if (clamped.m_vSpriteKeys.size() > static_cast<size_t>(MAX_SPRITE_KEYS))
        {
            clamped.m_vSpriteKeys.resize(static_cast<size_t>(MAX_SPRITE_KEYS));
        }
        for (SSpriteKey& key : clamped.m_vSpriteKeys)
        {
            key.m_Time = ClampFinite(key.m_Time, 0.0f, MAX_TIME, 0.0f);
            key.m_Index = std::max(0, key.m_Index);
        }
        std::erase_if(clamped.m_vCurves,
                      [](const SAnimationCurve& curve)
                      {
                          return !IsValidProperty(curve.m_Property);
                      });
        if (clamped.m_vCurves.size() > static_cast<size_t>(MAX_CURVES))
        {
            clamped.m_vCurves.resize(static_cast<size_t>(MAX_CURVES));
        }
        for (SAnimationCurve& curve : clamped.m_vCurves)
        {
            if (curve.m_vKeys.size() > static_cast<size_t>(MAX_CURVE_KEYS))
            {
                curve.m_vKeys.resize(static_cast<size_t>(MAX_CURVE_KEYS));
            }
            for (SAnimationKey& key : curve.m_vKeys)
            {
                key.m_Time = ClampFinite(key.m_Time, 0.0f, MAX_TIME, 0.0f);
                key.m_Value = std::isfinite(key.m_Value) ? key.m_Value : 0.0f;
                key.m_InTangent = std::isfinite(key.m_InTangent) ? key.m_InTangent : 0.0f;
                key.m_OutTangent = std::isfinite(key.m_OutTangent) ? key.m_OutTangent : 0.0f;
                const int mode = static_cast<int>(key.m_Mode);
                key.m_Mode = mode >= 0 && mode < static_cast<int>(A_TANGENT_MODES.size()) ? key.m_Mode
                                                                                          : EAnimationTangentMode::AUTO;
            }
        }
        if (clamped.m_vEvents.size() > static_cast<size_t>(MAX_EVENTS))
        {
            clamped.m_vEvents.resize(static_cast<size_t>(MAX_EVENTS));
        }
        for (SAnimationEvent& event : clamped.m_vEvents)
        {
            event.m_Time = ClampFinite(event.m_Time, 0.0f, MAX_TIME, 0.0f);
            event.m_Float = std::isfinite(event.m_Float) ? event.m_Float : 0.0f;
        }
        SortKeys(clamped);
        return clamped;
    }

    nlohmann::json ToJson(const SAnimationClip& clip)
    {
        nlohmann::json spriteKeys = nlohmann::json::array();
        for (const SSpriteKey& key : clip.m_vSpriteKeys)
        {
            spriteKeys.push_back({ { "time", key.m_Time }, { "sprite", key.m_Sprite }, { "index", key.m_Index } });
        }
        nlohmann::json curves = nlohmann::json::array();
        for (const SAnimationCurve& curve : clip.m_vCurves)
        {
            nlohmann::json keys = nlohmann::json::array();
            for (const SAnimationKey& key : curve.m_vKeys)
            {
                keys.push_back({ { "time", key.m_Time },
                                 { "value", key.m_Value },
                                 { "in", key.m_InTangent },
                                 { "out", key.m_OutTangent },
                                 { "mode", A_TANGENT_MODES[static_cast<size_t>(key.m_Mode)] } });
            }
            curves.push_back(
                { { "path", curve.m_Path }, { "property", GetPropertyName(curve.m_Property) }, { "keys", keys } });
        }
        nlohmann::json events = nlohmann::json::array();
        for (const SAnimationEvent& event : clip.m_vEvents)
        {
            events.push_back({ { "time", event.m_Time },
                               { "function", event.m_Function },
                               { "float", event.m_Float },
                               { "int", event.m_Int },
                               { "string", event.m_String } });
        }
        nlohmann::json json = { { "type", "AnimationClip" },
                                { "version", 1 },
                                { "name", clip.m_Name },
                                { "sample_rate", clip.m_SampleRate },
                                { "loop_time", clip.m_LoopTime },
                                { "cycle_offset", clip.m_CycleOffset },
                                { "sprite_path", clip.m_SpritePath },
                                { "sprite_keys", std::move(spriteKeys) },
                                { "curves", std::move(curves) },
                                { "events", std::move(events) } };
        if (!clip.m_ModelPath.empty())
        {
            json["model"] = { { "file", clip.m_ModelPath },
                              { "animation", clip.m_ModelAnimation },
                              { "duration", clip.m_ModelDuration },
                              { "bake_root_rotation", clip.m_BakeRootRotation },
                              { "bake_root_position_y", clip.m_BakeRootPositionY },
                              { "bake_root_position_xz", clip.m_BakeRootPositionXz } };
        }
        return json;
    }

    SAnimationClip FromJson(const nlohmann::json& json)
    {
        using json_fields::Read;
        SAnimationClip clip;
        if (!json.is_object())
        {
            return clip;
        }
        Read(json, "name", clip.m_Name);
        Read(json, "sample_rate", clip.m_SampleRate);
        Read(json, "loop_time", clip.m_LoopTime);
        Read(json, "cycle_offset", clip.m_CycleOffset);
        Read(json, "sprite_path", clip.m_SpritePath);
        if (const auto it = json.find("model"); it != json.end() && it->is_object())
        {
            Read(*it, "file", clip.m_ModelPath);
            Read(*it, "animation", clip.m_ModelAnimation);
            Read(*it, "duration", clip.m_ModelDuration);
            Read(*it, "bake_root_rotation", clip.m_BakeRootRotation);
            Read(*it, "bake_root_position_y", clip.m_BakeRootPositionY);
            Read(*it, "bake_root_position_xz", clip.m_BakeRootPositionXz);
        }
        if (const auto it = json.find("sprite_keys"); it != json.end() && it->is_array())
        {
            for (const nlohmann::json& element : *it)
            {
                if (!element.is_object() || clip.m_vSpriteKeys.size() >= static_cast<size_t>(MAX_SPRITE_KEYS))
                {
                    continue;
                }
                SSpriteKey key;
                Read(element, "time", key.m_Time);
                Read(element, "sprite", key.m_Sprite);
                Read(element, "index", key.m_Index);
                clip.m_vSpriteKeys.push_back(std::move(key));
            }
        }
        if (const auto it = json.find("curves"); it != json.end() && it->is_array())
        {
            for (const nlohmann::json& element : *it)
            {
                if (!element.is_object() || clip.m_vCurves.size() >= static_cast<size_t>(MAX_CURVES))
                {
                    continue;
                }
                SAnimationCurve curve;
                Read(element, "path", curve.m_Path);
                std::string property;
                Read(element, "property", property);
                curve.m_Property = FindProperty(property);
                if (const auto keys = element.find("keys"); keys != element.end() && keys->is_array())
                {
                    for (const nlohmann::json& entry : *keys)
                    {
                        if (!entry.is_object() || curve.m_vKeys.size() >= static_cast<size_t>(MAX_CURVE_KEYS))
                        {
                            continue;
                        }
                        SAnimationKey key;
                        Read(entry, "time", key.m_Time);
                        Read(entry, "value", key.m_Value);
                        Read(entry, "in", key.m_InTangent);
                        Read(entry, "out", key.m_OutTangent);
                        key.m_Mode = static_cast<EAnimationTangentMode>(ReadTangentMode(entry));
                        curve.m_vKeys.push_back(key);
                    }
                }
                clip.m_vCurves.push_back(std::move(curve));
            }
        }
        if (const auto it = json.find("events"); it != json.end() && it->is_array())
        {
            for (const nlohmann::json& element : *it)
            {
                if (!element.is_object() || clip.m_vEvents.size() >= static_cast<size_t>(MAX_EVENTS))
                {
                    continue;
                }
                SAnimationEvent event;
                Read(element, "time", event.m_Time);
                Read(element, "function", event.m_Function);
                Read(element, "float", event.m_Float);
                Read(element, "int", event.m_Int);
                Read(element, "string", event.m_String);
                clip.m_vEvents.push_back(std::move(event));
            }
        }
        return Clamp(clip);
    }

    bool Load(const std::string& path, SAnimationClip& outClip)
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
        outClip = FromJson(json);
        return true;
    }

    bool Save(const std::string& path, const SAnimationClip& clip)
    {
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        if (!file)
        {
            return false;
        }
        file << ToJson(clip).dump(4);
        return static_cast<bool>(file);
    }
} // quark::animation_clip
