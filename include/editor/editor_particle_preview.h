#ifndef __EDITOR_EDITOR_PARTICLE_PREVIEW_H__
#define __EDITOR_EDITOR_PARTICLE_PREVIEW_H__

#include <cstdint>
#include <vector>

class CEditor;
class CViewportState;

class CParticlePreview
{
public:
    void Update(CEditor& editor, float deltaTime);
    void Restart(CEditor& editor);
    void Resimulate(CEditor& editor);
    void DrawGizmos(const CEditor& editor) const;
    void DrawOverlay(CEditor& editor, const CViewportState& viewport);

private:
    void Reset();
    void ResetEmitters(CEditor& editor);
    void DrawPlayback(CEditor& editor);

    std::vector<int> m_vEntities;
    int m_Selected = -1;
    std::uint32_t m_Seed = 0;
    float m_Time = 0.0f;
    float m_Speed = 1.0f;
    bool m_Paused = false;
    bool m_Stopped = false;
};

#endif // __EDITOR_EDITOR_PARTICLE_PREVIEW_H__
