#ifndef __EDITOR_EDITOR_ENTITY_CLIPBOARD_H__
#define __EDITOR_EDITOR_ENTITY_CLIPBOARD_H__

class CEditor;

class CEntityClipboard
{
public:
    static void Copy(CEditor& editor);
    static void Paste(CEditor& editor);
    static bool HasContent(const CEditor& editor);
};

#endif // __EDITOR_EDITOR_ENTITY_CLIPBOARD_H__
