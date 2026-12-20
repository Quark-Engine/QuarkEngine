#ifndef __ENGINE_ANIMATION_ASSETS_H__
#define __ENGINE_ANIMATION_ASSETS_H__

#include "engine/animation_clip.h"
#include "engine/animator.h"

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace quark
{
    class CAnimationAssets
    {
    public:
        static CAnimationAssets& Get();

        const SAnimationClip* GetClip(const std::string& path);
        const SAnimatorController* GetController(const std::string& path);
        void SetClip(const std::string& path, const SAnimationClip& clip);
        void SetController(const std::string& path, const SAnimatorController& controller);
        bool SaveClip(const std::string& path);
        bool SaveController(const std::string& path);
        void Forget(const std::string& path);
        void Invalidate();
        std::uint64_t GetGeneration() const
        {
            return m_Generation;
        }
        void MarkChanged()
        {
            ++m_Generation;
        }

        static bool IsClipPath(const std::string& path);
        static bool IsControllerPath(const std::string& path);

    private:
        std::unordered_map<std::string, std::unique_ptr<SAnimationClip>> m_Clips;
        std::unordered_map<std::string, std::unique_ptr<SAnimatorController>> m_Controllers;
        std::unordered_set<std::string> m_Missing;
        std::uint64_t m_Generation = 1;
    };
} // quark

#endif // __ENGINE_ANIMATION_ASSETS_H__
