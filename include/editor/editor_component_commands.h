#ifndef __EDITOR_EDITOR_COMPONENT_COMMANDS_H__
#define __EDITOR_EDITOR_COMPONENT_COMMANDS_H__

#include "component.h"
#include "entity.h"

#include <cstddef>

class CEditor;

enum class EComponentCommand
{
    NONE,
    RESET,
    PASTE_VALUES,
    PASTE_AS_NEW
};

class CComponentCommands
{
public:
    static bool CanReset(const IComponent& component);
    static void Copy(CEditor& editor, const IComponent& component);
    static bool CanPasteValues(const CEditor& editor, const IComponent& component);
    static bool CanPasteAsNew(CEditor& editor, CEntity& entity);
    static void Request(CEditor& editor, EComponentCommand command, size_t componentIndex);
    static void ExecuteRequested(CEditor& editor);
    static void RefreshRuntime(CEditor& editor, int entityIndex, IComponent& component);
};

#endif // __EDITOR_EDITOR_COMPONENT_COMMANDS_H__
