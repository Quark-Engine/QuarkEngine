#ifndef __EDITOR_EDITOR_ANIMATION_CLIPBOARD_H__
#define __EDITOR_EDITOR_ANIMATION_CLIPBOARD_H__

#include "engine/animation_clip.h"

#include <vector>

struct SAnimationKeySelection
{
    static constexpr int SPRITE_ROW = -1;

    int m_Row = 0;
    float m_Time = 0.0f;
};

class CAnimationClipboard
{
public:
    bool IsEmpty() const;
    bool CopyKeys(const quark::SAnimationClip& clip, const std::vector<SAnimationKeySelection>& vSelection);
    bool CopyEvent(const quark::SAnimationClip& clip, int index);
    std::vector<SAnimationKeySelection> PasteKeys(quark::SAnimationClip& clip, float time) const;
    int PasteEvent(quark::SAnimationClip& clip, float time) const;

private:
    quark::SAnimationClip m_Content;
};

#endif // __EDITOR_EDITOR_ANIMATION_CLIPBOARD_H__
