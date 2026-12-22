#include "editor/editor_animation_clipboard.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace
{
    constexpr float TIME_EPSILON = 0.0001f;

    bool IsSelected(const std::vector<SAnimationKeySelection>& vSelection, int row, float time)
    {
        return std::any_of(vSelection.begin(), vSelection.end(),
                           [row, time](const SAnimationKeySelection& selection)
                           {
                               return selection.m_Row == row && std::fabs(selection.m_Time - time) < TIME_EPSILON;
                           });
    }

    template <typename T>
    std::vector<T> CollectKeys(const std::vector<T>& vKeys, const std::vector<SAnimationKeySelection>& vSelection,
                               int row)
    {
        std::vector<T> vResult;
        for (const T& key : vKeys)
        {
            if (IsSelected(vSelection, row, key.m_Time))
            {
                vResult.push_back(key);
            }
        }
        return vResult;
    }

    template <typename T>
    void InsertKeys(std::vector<T>& vTarget, const std::vector<T>& vKeys, int row, float time,
                    std::vector<SAnimationKeySelection>& vOutSelection)
    {
        for (T key : vKeys)
        {
            key.m_Time += time;
            if (key.m_Time > quark::animation_clip::MAX_TIME)
            {
                continue;
            }
            std::erase_if(vTarget,
                          [&key](const T& existing)
                          {
                              return std::fabs(existing.m_Time - key.m_Time) < TIME_EPSILON;
                          });
            vOutSelection.push_back({ row, key.m_Time });
            vTarget.push_back(std::move(key));
        }
        std::stable_sort(vTarget.begin(), vTarget.end(),
                         [](const T& left, const T& right)
                         {
                             return left.m_Time < right.m_Time;
                         });
    }
} // anonymous

bool CAnimationClipboard::IsEmpty() const
{
    return m_Content.m_vSpriteKeys.empty() && m_Content.m_vCurves.empty() && m_Content.m_vEvents.empty();
}

bool CAnimationClipboard::CopyKeys(const quark::SAnimationClip& clip,
                                   const std::vector<SAnimationKeySelection>& vSelection)
{
    quark::SAnimationClip content;
    content.m_SpritePath = clip.m_SpritePath;
    content.m_vSpriteKeys = CollectKeys(clip.m_vSpriteKeys, vSelection, SAnimationKeySelection::SPRITE_ROW);
    float start = quark::animation_clip::MAX_TIME;
    for (const quark::SSpriteKey& key : content.m_vSpriteKeys)
    {
        start = std::min(start, key.m_Time);
    }
    for (size_t i = 0; i < clip.m_vCurves.size(); ++i)
    {
        const quark::SAnimationCurve& source = clip.m_vCurves[i];
        quark::SAnimationCurve curve;
        curve.m_Path = source.m_Path;
        curve.m_Property = source.m_Property;
        curve.m_vKeys = CollectKeys(source.m_vKeys, vSelection, static_cast<int>(i));
        for (const quark::SAnimationKey& key : curve.m_vKeys)
        {
            start = std::min(start, key.m_Time);
        }
        if (!curve.m_vKeys.empty())
        {
            content.m_vCurves.push_back(std::move(curve));
        }
    }
    if (content.m_vSpriteKeys.empty() && content.m_vCurves.empty())
    {
        return false;
    }
    for (quark::SSpriteKey& key : content.m_vSpriteKeys)
    {
        key.m_Time -= start;
    }
    for (quark::SAnimationCurve& curve : content.m_vCurves)
    {
        for (quark::SAnimationKey& key : curve.m_vKeys)
        {
            key.m_Time -= start;
        }
    }
    m_Content = std::move(content);
    return true;
}

bool CAnimationClipboard::CopyEvent(const quark::SAnimationClip& clip, int index)
{
    if (index < 0 || index >= static_cast<int>(clip.m_vEvents.size()))
    {
        return false;
    }
    quark::SAnimationClip content;
    content.m_vEvents.push_back(clip.m_vEvents[static_cast<size_t>(index)]);
    m_Content = std::move(content);
    return true;
}

std::vector<SAnimationKeySelection> CAnimationClipboard::PasteKeys(quark::SAnimationClip& clip, float time) const
{
    std::vector<SAnimationKeySelection> vSelection;
    if (!m_Content.m_vSpriteKeys.empty())
    {
        if (clip.m_vSpriteKeys.empty())
        {
            clip.m_SpritePath = m_Content.m_SpritePath;
        }
        InsertKeys(clip.m_vSpriteKeys, m_Content.m_vSpriteKeys, SAnimationKeySelection::SPRITE_ROW, time, vSelection);
    }
    for (const quark::SAnimationCurve& source : m_Content.m_vCurves)
    {
        quark::SAnimationCurve* pCurve = quark::animation_clip::FindCurve(clip, source.m_Path, source.m_Property);
        if (!pCurve)
        {
            if (clip.m_vCurves.size() >= static_cast<size_t>(quark::animation_clip::MAX_CURVES))
            {
                continue;
            }
            clip.m_vCurves.push_back({ source.m_Path, source.m_Property, {} });
            pCurve = &clip.m_vCurves.back();
        }
        const int row = static_cast<int>(pCurve - clip.m_vCurves.data());
        InsertKeys(pCurve->m_vKeys, source.m_vKeys, row, time, vSelection);
        quark::animation_clip::RecalculateTangents(*pCurve);
    }
    return vSelection;
}

int CAnimationClipboard::PasteEvent(quark::SAnimationClip& clip, float time) const
{
    if (m_Content.m_vEvents.empty() || clip.m_vEvents.size() >= static_cast<size_t>(quark::animation_clip::MAX_EVENTS))
    {
        return -1;
    }
    quark::SAnimationEvent event = m_Content.m_vEvents.front();
    event.m_Time = time;
    clip.m_vEvents.push_back(std::move(event));
    return static_cast<int>(clip.m_vEvents.size()) - 1;
}
