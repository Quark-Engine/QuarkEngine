#include "scripting/script_tween.h"

#include "entity.h"
#include "scripting/script_call_guard.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace quark::script
{
    namespace
    {
        constexpr float MIN_PASS_SECONDS = 0.0001f;
        constexpr int MAX_PASSES_PER_FRAME = 64;

        using TTweenValue = std::array<float, 4>;

        float SanitizeSeconds(float seconds)
        {
            return std::isfinite(seconds) ? std::max(0.0f, seconds) : 0.0f;
        }

        TTweenValue FromVector(const Vec3& vector)
        {
            return { vector.x, vector.y, vector.z, 0.0f };
        }

        TTweenValue FromColor(const Color& color)
        {
            return { static_cast<float>(color.r), static_cast<float>(color.g), static_cast<float>(color.b),
                     static_cast<float>(color.a) };
        }

        Color ToColor(const TTweenValue& aValue)
        {
            const auto channel = [](float value)
            {
                return static_cast<std::uint8_t>(std::lround(std::clamp(value, 0.0f, 255.0f)));
            };
            return Color{ channel(aValue[0]), channel(aValue[1]), channel(aValue[2]), channel(aValue[3]) };
        }

        bool IsUiEntity(const CEntity& entity)
        {
            return entity.GetTextComponent() || entity.GetImageComponent() || entity.GetPanelComponent() ||
                entity.GetProgressBarComponent() || entity.GetCanvasGroupComponent() ||
                entity.GetRectTransformComponent();
        }

        TTweenValue ReadColor(CScriptEntity& entity)
        {
            const CEntity& raw = *entity.GetRawEntity();
            if (const CTextComponent* pText = raw.GetTextComponent())
            {
                return FromColor(pText->m_Color);
            }
            if (const CImageComponent* pImage = raw.GetImageComponent())
            {
                return FromColor(pImage->m_Color);
            }
            if (const CPanelComponent* pPanel = raw.GetPanelComponent())
            {
                return FromColor(pPanel->m_BackgroundColor);
            }
            if (const CProgressBarComponent* pProgress = raw.GetProgressBarComponent())
            {
                return FromColor(pProgress->m_FillColor);
            }
            if (raw.Get<CSpriteRendererComponent>())
            {
                return FromColor(g_SceneCallbacks.pfnSpriteGetColor(&entity));
            }
            if (raw.Get<CLight2DComponent>())
            {
                return FromColor(g_SceneCallbacks.pfnLight2DGetColor(&entity));
            }
            return FromColor(g_RenderCallbacks.pfnGetMaterialColor(&entity));
        }

        void WriteColor(CScriptEntity& entity, const Color& color)
        {
            const CEntity& raw = *entity.GetRawEntity();
            if (raw.Get<CSpriteRendererComponent>())
            {
                g_SceneCallbacks.pfnSpriteSetColor(&entity, color);
            }
            else if (IsUiEntity(raw))
            {
                g_SceneCallbacks.pfnUiSetColor(&entity, color);
            }
            else if (raw.Get<CLight2DComponent>())
            {
                g_SceneCallbacks.pfnLight2DSetColor(&entity, color);
            }
            else
            {
                g_RenderCallbacks.pfnSetMaterialColor(&entity, color);
            }
        }

        TTweenValue ReadProperty(CScriptEntity& entity, ETweenProperty property)
        {
            switch (property)
            {
                case ETweenProperty::POSITION:
                    return FromVector(entity.GetTransform().position);
                case ETweenProperty::ROTATION:
                    return FromVector(entity.GetTransform().rotation);
                case ETweenProperty::SCALE:
                    return FromVector(entity.GetTransform().scale);
                case ETweenProperty::ANCHORED_POSITION:
                {
                    const Vec2 position = g_SceneCallbacks.pfnUiGetAnchoredPosition(&entity);
                    return { position.x, position.y, 0.0f, 0.0f };
                }
                case ETweenProperty::ALPHA:
                    if (IsUiEntity(*entity.GetRawEntity()))
                    {
                        return { g_SceneCallbacks.pfnUiGetAlpha(&entity), 0.0f, 0.0f, 0.0f };
                    }
                    return { ReadColor(entity)[3] / 255.0f, 0.0f, 0.0f, 0.0f };
                case ETweenProperty::COLOR:
                    return ReadColor(entity);
                default:
                    return {};
            }
        }

        void WriteProperty(CScriptEntity& entity, ETweenProperty property, const TTweenValue& aValue)
        {
            const Vec3 vector = { aValue[0], aValue[1], aValue[2] };
            switch (property)
            {
                case ETweenProperty::POSITION:
                    entity.GetTransform().position = vector;
                    break;
                case ETweenProperty::ROTATION:
                    entity.GetTransform().rotation = vector;
                    break;
                case ETweenProperty::SCALE:
                    entity.GetTransform().scale = vector;
                    break;
                case ETweenProperty::ANCHORED_POSITION:
                    g_SceneCallbacks.pfnUiSetAnchoredPosition(&entity, { aValue[0], aValue[1] });
                    break;
                case ETweenProperty::ALPHA:
                    if (IsUiEntity(*entity.GetRawEntity()))
                    {
                        g_SceneCallbacks.pfnUiSetAlpha(&entity, aValue[0]);
                    }
                    else
                    {
                        TTweenValue aColor = ReadColor(entity);
                        aColor[3] = aValue[0] * 255.0f;
                        WriteColor(entity, ToColor(aColor));
                    }
                    break;
                case ETweenProperty::COLOR:
                    WriteColor(entity, ToColor(aValue));
                    break;
                default:
                    break;
            }
        }
    } // anonymous

    CScriptTweenSystem::~CScriptTweenSystem()
    {
        Clear();
    }

    std::uint64_t CScriptTweenSystem::Start(IScript* pOwner, const STweenDescription& description)
    {
        auto pTween = std::make_unique<STween>();
        pTween->m_pOwner = pOwner;
        pTween->m_pEntity = description.m_pEntity;
        pTween->m_OnComplete = description.m_OnComplete;
        pTween->m_Loops = description.m_Loops;
        pTween->m_LoopMode = description.m_LoopMode;
        pTween->m_Unscaled = description.m_Unscaled;
        float groupBegin = 0.0f;
        for (int i = 0; i < description.m_StepCount; ++i)
        {
            STimelineStep step;
            step.m_Step = description.m_pSteps[i];
            if (!step.m_Step.m_Joined)
            {
                groupBegin = pTween->m_Duration;
            }
            step.m_Begin = groupBegin + SanitizeSeconds(step.m_Step.m_Delay);
            step.m_End = step.m_Begin + SanitizeSeconds(step.m_Step.m_Duration);
            pTween->m_Duration = std::max(pTween->m_Duration, step.m_End);
            const ETweenProperty property = step.m_Step.m_Property;
            pTween->m_NeedsEntity = pTween->m_NeedsEntity ||
                (property != ETweenProperty::NONE && property != ETweenProperty::VALUE &&
                 property != ETweenProperty::FUNCTION);
            pTween->m_vSteps.push_back(step);
        }
        const bool isEntityMissing =
            pTween->m_NeedsEntity && (!pTween->m_pEntity || !pTween->m_pEntity->GetRawEntity());
        if (pTween->m_vSteps.empty() || pTween->m_Loops == 0 || isEntityMissing)
        {
            Release(*pTween);
            return 0;
        }
        pTween->m_Id = m_NextId++;
        m_vTweens.push_back(std::move(pTween));
        return m_vTweens.back()->m_Id;
    }

    CScriptTweenSystem::STween* CScriptTweenSystem::Find(std::uint64_t tweenId)
    {
        const auto iterator = std::find_if(m_vTweens.begin(), m_vTweens.end(),
                                           [tweenId](const std::unique_ptr<STween>& pTween)
                                           {
                                               return pTween->m_Id == tweenId && !pTween->m_Dead;
                                           });
        return iterator != m_vTweens.end() ? iterator->get() : nullptr;
    }

    bool CScriptTweenSystem::Control(std::uint64_t tweenId, ETweenAction action)
    {
        STween* pTween = Find(tweenId);
        if (!pTween)
        {
            return false;
        }
        switch (action)
        {
            case ETweenAction::QUERY:
                break;
            case ETweenAction::KILL:
                pTween->m_Dead = true;
                break;
            case ETweenAction::COMPLETE:
            {
                ++m_UpdateDepth;
                const bool isLastForward =
                    pTween->m_LoopMode == ETweenLoop::RESTART || pTween->m_Loops < 0 || (pTween->m_Loops % 2) != 0;
                PlayPass(*pTween, isLastForward ? pTween->m_Duration : 0.0f, isLastForward);
                Finish(*pTween);
                --m_UpdateDepth;
                break;
            }
            case ETweenAction::PAUSE:
                pTween->m_Paused = true;
                break;
            case ETweenAction::RESUME:
                pTween->m_Paused = false;
                break;
        }
        Purge();
        return true;
    }

    int CScriptTweenSystem::KillEntity(const CEntity* pEntity)
    {
        int count = 0;
        for (const std::unique_ptr<STween>& pTween : m_vTweens)
        {
            if (pEntity && !pTween->m_Dead && pTween->m_pEntity && pTween->m_pEntity->GetRawEntity() == pEntity)
            {
                pTween->m_Dead = true;
                ++count;
            }
        }
        Purge();
        return count;
    }

    void CScriptTweenSystem::KillOwner(IScript* pOwner)
    {
        for (const std::unique_ptr<STween>& pTween : m_vTweens)
        {
            if (pOwner && pTween->m_pOwner == pOwner)
            {
                pTween->m_Dead = true;
            }
        }
        Purge();
    }

    void CScriptTweenSystem::Update(float deltaTime, float unscaledDeltaTime, const FOwnerFilter& isOwnerAlive)
    {
        ++m_UpdateDepth;
        const size_t tweenCount = m_vTweens.size();
        for (size_t i = 0; i < tweenCount; ++i)
        {
            STween& tween = *m_vTweens[i];
            if (tween.m_Dead || tween.m_Paused)
            {
                continue;
            }
            const bool isEntityGone = tween.m_pEntity && !tween.m_pEntity->GetRawEntity();
            if (isEntityGone || !isOwnerAlive(tween.m_pOwner))
            {
                tween.m_Dead = true;
                continue;
            }
            Advance(tween, tween.m_Unscaled ? unscaledDeltaTime : deltaTime);
        }
        --m_UpdateDepth;
        Purge();
    }

    void CScriptTweenSystem::Advance(STween& tween, float deltaTime)
    {
        float remaining = std::max(0.0f, deltaTime);
        const float passDuration = std::max(tween.m_Duration, MIN_PASS_SECONDS);
        for (int i = 0; i < MAX_PASSES_PER_FRAME && !tween.m_Dead; ++i)
        {
            const bool forward = tween.m_LoopMode == ETweenLoop::RESTART || (tween.m_Pass % 2) == 0;
            const float step = std::min(remaining, passDuration - tween.m_Time);
            tween.m_Time += step;
            remaining -= step;
            const bool isPassOver = tween.m_Time >= passDuration;
            const float passTime = isPassOver ? tween.m_Duration : tween.m_Time;
            PlayPass(tween, forward ? passTime : tween.m_Duration - passTime, forward);
            if (!isPassOver || tween.m_Dead)
            {
                return;
            }
            ++tween.m_Pass;
            if (tween.m_Loops > 0 && tween.m_Pass >= tween.m_Loops)
            {
                Finish(tween);
                return;
            }
            tween.m_Time = 0.0f;
            for (STimelineStep& timelineStep : tween.m_vSteps)
            {
                timelineStep.m_Fired = false;
            }
            if (tween.m_LoopMode == ETweenLoop::RESTART)
            {
                Rewind(tween);
            }
            if (remaining <= 0.0f)
            {
                return;
            }
        }
        tween.m_Time = 0.0f;
    }

    void CScriptTweenSystem::PlayPass(STween& tween, float time, bool forward)
    {
        const int stepCount = static_cast<int>(tween.m_vSteps.size());
        for (int i = 0; i < stepCount && !tween.m_Dead; ++i)
        {
            STimelineStep& step = tween.m_vSteps[static_cast<size_t>(forward ? i : stepCount - 1 - i)];
            const bool isReached = forward ? time >= step.m_Begin : time <= step.m_End;
            if (!isReached || step.m_Fired)
            {
                continue;
            }
            const float duration = step.m_End - step.m_Begin;
            const float progress =
                duration > 0.0f ? std::clamp((time - step.m_Begin) / duration, 0.0f, 1.0f) : (forward ? 1.0f : 0.0f);
            step.m_Fired = forward ? time >= step.m_End : time <= step.m_Begin;
            if (step.m_Step.m_Property == ETweenProperty::FUNCTION)
            {
                if (forward)
                {
                    Invoke(tween, step.m_Step.m_Callback, "tween callback", 0.0f);
                }
                continue;
            }
            ApplyStep(tween, step, progress);
        }
    }

    void CScriptTweenSystem::Rewind(STween& tween)
    {
        for (auto step = tween.m_vSteps.rbegin(); step != tween.m_vSteps.rend(); ++step)
        {
            const ETweenProperty property = step->m_Step.m_Property;
            if (step->m_Captured && property != ETweenProperty::FUNCTION && property != ETweenProperty::VALUE)
            {
                ApplyStep(tween, *step, 0.0f);
            }
        }
    }

    void CScriptTweenSystem::Finish(STween& tween)
    {
        if (tween.m_Dead)
        {
            return;
        }
        tween.m_Dead = true;
        Invoke(tween, tween.m_OnComplete, "tween OnComplete", 1.0f);
    }

    void CScriptTweenSystem::ApplyStep(STween& tween, STimelineStep& step, float progress)
    {
        STweenStep& data = step.m_Step;
        if (data.m_Property == ETweenProperty::NONE)
        {
            return;
        }
        const float eased = Math::Ease(data.m_Ease, progress);
        if (data.m_Property == ETweenProperty::VALUE)
        {
            Invoke(tween, data.m_Callback, "tween Value",
                   progress >= 1.0f ? data.m_aTarget[0] : Math::Lerp(data.m_aStart[0], data.m_aTarget[0], eased));
            return;
        }
        if (!tween.m_pEntity || !tween.m_pEntity->GetRawEntity())
        {
            tween.m_Dead = true;
            return;
        }
        if (!step.m_Captured)
        {
            step.m_Captured = true;
            const TTweenValue aStart = ReadProperty(*tween.m_pEntity, data.m_Property);
            for (size_t i = 0; i < aStart.size(); ++i)
            {
                data.m_aStart[i] = aStart[i];
                if (data.m_Relative)
                {
                    data.m_aTarget[i] += aStart[i];
                }
                else if (data.m_Property == ETweenProperty::ROTATION && i < 3)
                {
                    data.m_aTarget[i] = aStart[i] + Math::DeltaAngle(aStart[i], data.m_aTarget[i]);
                }
            }
        }
        TTweenValue aValue{};
        for (size_t i = 0; i < aValue.size(); ++i)
        {
            aValue[i] = progress >= 1.0f ? data.m_aTarget[i] : Math::Lerp(data.m_aStart[i], data.m_aTarget[i], eased);
        }
        WriteProperty(*tween.m_pEntity, data.m_Property, aValue);
    }

    void CScriptTweenSystem::Invoke(STween& tween, STweenCallback& callback, const char* pLabel, float value)
    {
        if (!callback.m_pfnInvoke)
        {
            return;
        }
        const bool succeeded = CScriptCallGuard::Run(tween.m_pOwner, pLabel,
                                                     [&]()
                                                     {
                                                         callback.m_pfnInvoke(value, callback.m_pUserData);
                                                     });
        if (!succeeded)
        {
            tween.m_Dead = true;
        }
    }

    void CScriptTweenSystem::Release(STween& tween)
    {
        const auto release = [](STweenCallback& callback)
        {
            if (callback.m_pfnDestroy && callback.m_pUserData)
            {
                callback.m_pfnDestroy(callback.m_pUserData);
            }
            callback = {};
        };
        for (STimelineStep& step : tween.m_vSteps)
        {
            release(step.m_Step.m_Callback);
        }
        release(tween.m_OnComplete);
    }

    void CScriptTweenSystem::Purge()
    {
        if (m_UpdateDepth > 0)
        {
            return;
        }
        std::vector<std::unique_ptr<STween>> vDead;
        for (std::unique_ptr<STween>& pTween : m_vTweens)
        {
            if (pTween->m_Dead)
            {
                vDead.push_back(std::move(pTween));
            }
        }
        std::erase(m_vTweens, nullptr);
        for (const std::unique_ptr<STween>& pTween : vDead)
        {
            Release(*pTween);
        }
    }

    void CScriptTweenSystem::Clear()
    {
        std::vector<std::unique_ptr<STween>> vTweens = std::move(m_vTweens);
        m_vTweens.clear();
        m_UpdateDepth = 0;
        for (const std::unique_ptr<STween>& pTween : vTweens)
        {
            Release(*pTween);
        }
    }
} // quark::script
