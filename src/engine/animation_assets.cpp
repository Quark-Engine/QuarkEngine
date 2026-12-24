#include "engine/animation_assets.h"

#include "engine/asset_paths.h"
#include "engine/skeletal_animation.h"

#include <algorithm>
#include <cctype>
#include <string>

namespace quark
{
    namespace
    {
        bool HasExtension(const std::string& path, const char* pExtension)
        {
            const std::string extension = pExtension;
            if (path.size() < extension.size())
            {
                return false;
            }
            return std::equal(extension.rbegin(), extension.rend(), path.rbegin(),
                              [](char left, char right)
                              {
                                  return std::tolower(static_cast<unsigned char>(left)) ==
                                      std::tolower(static_cast<unsigned char>(right));
                              });
        }
    } // anonymous

    CAnimationAssets& CAnimationAssets::Get()
    {
        static CAnimationAssets s_Instance;
        return s_Instance;
    }

    const SAnimationClip* CAnimationAssets::GetClip(const std::string& path)
    {
        if (path.empty())
        {
            return nullptr;
        }
        if (const auto it = m_Clips.find(path); it != m_Clips.end())
        {
            return it->second.get();
        }
        if (m_Missing.contains(path))
        {
            return nullptr;
        }
        auto pClip = std::make_unique<SAnimationClip>();
        if (!animation_clip::Load(CAssetPaths::Get().Resolve(path), *pClip))
        {
            m_Missing.insert(path);
            return nullptr;
        }
        if (const SSkeletonClip* pSource = CSkeletonClips::Get().Find(pClip->m_ModelPath, pClip->m_ModelAnimation))
        {
            pClip->m_ModelDuration = pSource->m_Duration;
        }
        return m_Clips.emplace(path, std::move(pClip)).first->second.get();
    }

    const SAnimatorController* CAnimationAssets::GetController(const std::string& path)
    {
        if (path.empty())
        {
            return nullptr;
        }
        if (const auto it = m_Controllers.find(path); it != m_Controllers.end())
        {
            return it->second.get();
        }
        if (m_Missing.contains(path))
        {
            return nullptr;
        }
        auto pController = std::make_unique<SAnimatorController>();
        if (!animator::Load(CAssetPaths::Get().Resolve(path), *pController))
        {
            m_Missing.insert(path);
            return nullptr;
        }
        return m_Controllers.emplace(path, std::move(pController)).first->second.get();
    }

    void CAnimationAssets::SetClip(const std::string& path, const SAnimationClip& clip)
    {
        if (path.empty())
        {
            return;
        }
        m_Missing.erase(path);
        auto& pClip = m_Clips[path];
        if (!pClip)
        {
            pClip = std::make_unique<SAnimationClip>();
        }
        *pClip = animation_clip::Clamp(clip);
        ++m_Generation;
    }

    void CAnimationAssets::SetController(const std::string& path, const SAnimatorController& controller)
    {
        if (path.empty())
        {
            return;
        }
        m_Missing.erase(path);
        auto& pController = m_Controllers[path];
        if (!pController)
        {
            pController = std::make_unique<SAnimatorController>();
        }
        *pController = animator::Clamp(controller);
        ++m_Generation;
    }

    bool CAnimationAssets::SaveClip(const std::string& path)
    {
        const auto it = m_Clips.find(path);
        return it != m_Clips.end() && animation_clip::Save(CAssetPaths::Get().Resolve(path), *it->second);
    }

    bool CAnimationAssets::SaveController(const std::string& path)
    {
        const auto it = m_Controllers.find(path);
        return it != m_Controllers.end() && animator::Save(CAssetPaths::Get().Resolve(path), *it->second);
    }

    void CAnimationAssets::Forget(const std::string& path)
    {
        m_Missing.erase(path);
        if (m_Clips.erase(path) > 0 || m_Controllers.erase(path) > 0)
        {
            ++m_Generation;
        }
    }

    void CAnimationAssets::Invalidate()
    {
        m_Clips.clear();
        m_Controllers.clear();
        m_Missing.clear();
        CSkeletonClips::Get().Invalidate();
        ++m_Generation;
    }

    bool CAnimationAssets::IsClipPath(const std::string& path)
    {
        return HasExtension(path, ".anim");
    }

    bool CAnimationAssets::IsControllerPath(const std::string& path)
    {
        return HasExtension(path, ".controller");
    }
} // quark
