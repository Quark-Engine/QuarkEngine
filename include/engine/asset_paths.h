#ifndef __ENGINE_ASSET_PATHS_H__
#define __ENGINE_ASSET_PATHS_H__

#include <string>
#include <unordered_map>

namespace quark
{
    class CAssetPaths
    {
    public:
        static CAssetPaths& Get();

        void SetProjectRoot(const std::string& projectPath);
        const std::string& GetProjectRoot() const
        {
            return m_ProjectRoot;
        }
        std::string Resolve(const std::string& path);
        void Invalidate();

    private:
        std::string m_ProjectRoot;
        std::unordered_map<std::string, std::string> m_ResolvedPaths;
    };
} // quark

#endif // __ENGINE_ASSET_PATHS_H__
