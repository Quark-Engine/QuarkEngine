#ifndef __EDITOR_EDITOR_HIERARCHY_FILTER_H__
#define __EDITOR_EDITOR_HIERARCHY_FILTER_H__

#include "scene.h"

#include <cstddef>
#include <string>
#include <vector>

struct SHierarchyComponentUsage
{
    std::string m_Name;
    int m_EntityCount = 0;
};

class CHierarchyFilter
{
public:
    void Update(const std::string& query, const CScene& scene);
    bool IsActive() const;
    bool Matches(int entityIndex) const;
    bool IsVisible(int entityIndex) const;

    static std::vector<SHierarchyComponentUsage> CollectComponents(const CScene& scene);
    static bool HasComponent(const std::string& query, const std::string& componentName);
    static std::string SetComponent(const std::string& query, const std::string& componentName);

private:
    enum class ETermKind
    {
        TEXT,
        TAG,
        COMPONENT
    };

    struct STerm
    {
        ETermKind m_Kind = ETermKind::TEXT;
        std::string m_Text;
        bool m_IsExact = false;
        size_t m_Begin = 0;
        size_t m_End = 0;
    };

    static std::vector<STerm> Parse(const std::string& query);
    static bool MatchesTerm(const CEntity& entity, const std::vector<std::string>& vComponentNames, const STerm& term);

    bool m_IsActive = false;
    std::vector<bool> m_vMatches;
    std::vector<bool> m_vVisible;
};

#endif // __EDITOR_EDITOR_HIERARCHY_FILTER_H__
