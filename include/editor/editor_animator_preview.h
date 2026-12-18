#ifndef __EDITOR_EDITOR_ANIMATOR_PREVIEW_H__
#define __EDITOR_EDITOR_ANIMATOR_PREVIEW_H__

class CEditor;
class CAnimatorComponent;

class CAnimatorPreview
{
public:
    void Update(CEditor& editor, float deltaTime);
    void Start(CEditor& editor, int entityIndex, int clip);
    void Stop(CEditor& editor);

private:
    CAnimatorComponent* FindAnimator(CEditor& editor, int& entityIndex) const;

    int m_EntityId = -1;
};

#endif // __EDITOR_EDITOR_ANIMATOR_PREVIEW_H__
