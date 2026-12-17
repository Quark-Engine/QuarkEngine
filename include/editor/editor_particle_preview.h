#ifndef __EDITOR_EDITOR_PARTICLE_PREVIEW_H__
#define __EDITOR_EDITOR_PARTICLE_PREVIEW_H__

#include <vector>

class CEditor;
class CViewportState;

class CParticlePreview
{
public:
    void Update(CEditor& editor, float deltaTime);
    void Restart(CEditor& editor);
    void DrawGizmos(const CEditor& editor) const;
    void DrawOverlay(CEditor& editor, const CViewportState& viewport);

private:
    bool IsPaused(const CEditor& editor) const;

    std::vector<int> m_vEntities;
    int m_Selected = -1;
    bool m_Stopped = false;
};

#endif // __EDITOR_EDITOR_PARTICLE_PREVIEW_H__
