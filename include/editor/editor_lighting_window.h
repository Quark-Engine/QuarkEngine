#ifndef __EDITOR_EDITOR_LIGHTING_WINDOW_H__
#define __EDITOR_EDITOR_LIGHTING_WINDOW_H__

class CEditor;

class CLightingWindow
{
public:
    void Draw(CEditor& editor);

    bool m_Visible = false;

private:
    static void DrawFog(CEditor& editor);
};

#endif // __EDITOR_EDITOR_LIGHTING_WINDOW_H__
