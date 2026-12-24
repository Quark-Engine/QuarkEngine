#include "engine/asset_paths.h"

#include <filesystem>

namespace quark
{
    CAssetPaths& CAssetPaths::Get()
    {
        static CAssetPaths s_Instance;
        return s_Instance;
    }

    void CAssetPaths::SetProjectRoot(const std::string& projectPath)
    {
        if (m_ProjectRoot != projectPath)
        {
            m_ProjectRoot = projectPath;
            m_ResolvedPaths.clear();
        }
    }

    std::string CAssetPaths::Resolve(const std::string& path)
    {
        if (path.empty() || m_ProjectRoot.empty() || std::filesystem::path(path).is_absolute())
        {
            return path;
        }
        const auto it = m_ResolvedPaths.find(path);
        if (it != m_ResolvedPaths.end())
        {
            return it->second;
        }
        const std::filesystem::path root(m_ProjectRoot);
        std::error_code error;
        for (const std::filesystem::path& candidate : { root / path, root / "resources" / path })
        {
            if (std::filesystem::is_regular_file(candidate, error))
            {
                const std::string resolved = candidate.lexically_normal().generic_string();
                m_ResolvedPaths.emplace(path, resolved);
                return resolved;
            }
        }
        return path;
    }

    void CAssetPaths::Invalidate()
    {
        m_ResolvedPaths.clear();
    }
} // quark
