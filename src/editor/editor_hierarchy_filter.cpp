#include "editor/editor_hierarchy_filter.h"

#include "component.h"
#include "scripting/script_component.h"

#include <algorithm>
#include <cctype>
#include <map>
#include <memory>

namespace
{
    bool IsSpace(char character)
    {
        return std::isspace(static_cast<unsigned char>(character)) != 0;
    }

    std::string ToLower(std::string text)
    {
        std::transform(text.begin(), text.end(), text.begin(),
                       [](unsigned char character)
                       {
                           return static_cast<char>(std::tolower(character));
                       });
        return text;
    }

    std::string RemoveSpaces(std::string text)
    {
        text.erase(std::remove_if(text.begin(), text.end(), IsSpace), text.end());
        return text;
    }

    std::string NormalizeComponentName(const std::string& name)
    {
        return RemoveSpaces(ToLower(name));
    }

    bool Contains(const std::string& text, const std::string& lowerNeedle)
    {
        return ToLower(text).find(lowerNeedle) != std::string::npos;
    }

    size_t SkipSpaces(const std::string& text, size_t position)
    {
        while (position < text.size() && IsSpace(text[position]))
        {
            ++position;
        }
        return position;
    }

    std::vector<std::string> CollectComponentNames(const CEntity& entity)
    {
        std::vector<std::string> vNames;
        const CComponentManager* pComponents = entity.GetComponents();
        if (!pComponents)
        {
            return vNames;
        }
        for (const std::shared_ptr<IComponent>& pComponent : pComponents->GetAllComponents())
        {
            if (!pComponent)
            {
                continue;
            }
            vNames.push_back(pComponent->GetTypeName());
            if (pComponent->GetType() == COMPONENT_SCRIPT)
            {
                const std::string& scriptName = static_cast<const CScriptComponent&>(*pComponent).m_ScriptName;
                if (!scriptName.empty())
                {
                    vNames.push_back(scriptName);
                }
            }
        }
        return vNames;
    }
} // anonymous

void CHierarchyFilter::Update(const std::string& query, const CScene& scene)
{
    std::vector<STerm> vTerms = Parse(query);
    m_IsActive = !vTerms.empty();
    m_vMatches.clear();
    m_vVisible.clear();
    if (!m_IsActive)
    {
        return;
    }

    const size_t entityCount = scene.m_vEntities.size();
    std::vector<std::vector<std::string>> vvComponentNames(entityCount);
    const bool needsComponents = std::any_of(vTerms.begin(), vTerms.end(),
                                             [](const STerm& term)
                                             {
                                                 return term.m_Kind == ETermKind::COMPONENT;
                                             });
    if (needsComponents)
    {
        for (size_t entityIndex = 0; entityIndex < entityCount; ++entityIndex)
        {
            for (const std::string& name : CollectComponentNames(scene.m_vEntities[entityIndex]))
            {
                const std::string normalized = NormalizeComponentName(name);
                vvComponentNames[entityIndex].push_back(normalized);
                for (STerm& term : vTerms)
                {
                    term.m_IsExact =
                        term.m_IsExact || (term.m_Kind == ETermKind::COMPONENT && term.m_Text == normalized);
                }
            }
        }
    }

    m_vMatches.assign(entityCount, false);
    m_vVisible.assign(entityCount, false);
    for (size_t entityIndex = 0; entityIndex < entityCount; ++entityIndex)
    {
        const CEntity& entity = scene.m_vEntities[entityIndex];
        const std::vector<std::string>& vNames = vvComponentNames[entityIndex];
        if (!std::all_of(vTerms.begin(), vTerms.end(),
                         [&entity, &vNames](const STerm& term)
                         {
                             return MatchesTerm(entity, vNames, term);
                         }))
        {
            continue;
        }
        m_vMatches[entityIndex] = true;
        int visibleIndex = static_cast<int>(entityIndex);
        while (visibleIndex >= 0 && visibleIndex < static_cast<int>(entityCount) &&
               !m_vVisible[static_cast<size_t>(visibleIndex)])
        {
            m_vVisible[static_cast<size_t>(visibleIndex)] = true;
            visibleIndex = scene.m_vEntities[static_cast<size_t>(visibleIndex)].m_ParentId;
        }
    }
}

bool CHierarchyFilter::IsActive() const
{
    return m_IsActive;
}

bool CHierarchyFilter::Matches(int entityIndex) const
{
    return !m_IsActive ||
        (entityIndex >= 0 && entityIndex < static_cast<int>(m_vMatches.size()) &&
         m_vMatches[static_cast<size_t>(entityIndex)]);
}

bool CHierarchyFilter::IsVisible(int entityIndex) const
{
    return !m_IsActive ||
        (entityIndex >= 0 && entityIndex < static_cast<int>(m_vVisible.size()) &&
         m_vVisible[static_cast<size_t>(entityIndex)]);
}

std::vector<SHierarchyComponentUsage> CHierarchyFilter::CollectComponents(const CScene& scene)
{
    std::map<std::string, int> counts;
    for (const CEntity& entity : scene.m_vEntities)
    {
        for (const std::string& name : CollectComponentNames(entity))
        {
            ++counts[name];
        }
    }
    std::vector<SHierarchyComponentUsage> vUsages;
    for (const auto& [name, entityCount] : counts)
    {
        SHierarchyComponentUsage usage;
        usage.m_Name = name;
        usage.m_EntityCount = entityCount;
        vUsages.push_back(usage);
    }
    return vUsages;
}

bool CHierarchyFilter::HasComponent(const std::string& query, const std::string& componentName)
{
    const std::vector<STerm> vTerms = Parse(query);
    return std::any_of(vTerms.begin(), vTerms.end(),
                       [&componentName](const STerm& term)
                       {
                           return term.m_Kind == ETermKind::COMPONENT &&
                               (componentName.empty() || term.m_Text == NormalizeComponentName(componentName));
                       });
}

std::string CHierarchyFilter::SetComponent(const std::string& query, const std::string& componentName)
{
    std::string result = componentName.empty() ? std::string() : "t:" + RemoveSpaces(componentName);
    for (const STerm& term : Parse(query))
    {
        if (term.m_Kind == ETermKind::COMPONENT)
        {
            continue;
        }
        if (!result.empty())
        {
            result += ' ';
        }
        result += query.substr(term.m_Begin, term.m_End - term.m_Begin);
    }
    return result;
}

std::vector<CHierarchyFilter::STerm> CHierarchyFilter::Parse(const std::string& query)
{
    const std::string lower = ToLower(query);
    std::vector<STerm> vTerms;
    size_t position = SkipSpaces(lower, 0);
    while (position < lower.size())
    {
        STerm term;
        term.m_Begin = position;
        if (lower.compare(position, 4, "tag:") == 0)
        {
            term.m_Kind = ETermKind::TAG;
            position = SkipSpaces(lower, position + 4);
        }
        else if (lower.compare(position, 2, "t:") == 0)
        {
            term.m_Kind = ETermKind::COMPONENT;
            position = SkipSpaces(lower, position + 2);
        }

        if (position < lower.size() && lower[position] == '"')
        {
            const size_t begin = position + 1;
            const size_t end = std::min(lower.find('"', begin), lower.size());
            term.m_Text = lower.substr(begin, end - begin);
            position = std::min(end + 1, lower.size());
        }
        else
        {
            const size_t begin = position;
            while (position < lower.size() && !IsSpace(lower[position]))
            {
                ++position;
            }
            term.m_Text = lower.substr(begin, position - begin);
        }
        term.m_End = position;

        if (term.m_Kind == ETermKind::COMPONENT)
        {
            term.m_Text = RemoveSpaces(term.m_Text);
        }
        if (!term.m_Text.empty())
        {
            vTerms.push_back(term);
        }
        position = SkipSpaces(lower, position);
    }
    return vTerms;
}

bool CHierarchyFilter::MatchesTerm(const CEntity& entity, const std::vector<std::string>& vComponentNames,
                                   const STerm& term)
{
    if (term.m_Kind == ETermKind::COMPONENT)
    {
        return std::any_of(vComponentNames.begin(), vComponentNames.end(),
                           [&term](const std::string& name)
                           {
                               return term.m_IsExact ? name == term.m_Text
                                                     : name.find(term.m_Text) != std::string::npos;
                           });
    }
    if (term.m_Kind == ETermKind::TEXT && Contains(entity.m_Name, term.m_Text))
    {
        return true;
    }
    return std::any_of(entity.m_vTags.begin(), entity.m_vTags.end(),
                       [&term](const std::string& tag)
                       {
                           return Contains(tag, term.m_Text);
                       });
}
