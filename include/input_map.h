#ifndef __INPUT_MAP_H__
#define __INPUT_MAP_H__

#include <string>
#include <vector>

enum class EInputBindingType
{
    KEY = 0,
    MOUSE_BUTTON = 1,
    GAMEPAD_BUTTON = 2
};

struct SInputBinding
{
    EInputBindingType m_Type = EInputBindingType::KEY;
    int m_Code = 0;
    int m_GamepadIndex = 0;

    bool operator==(const SInputBinding& other) const
    {
        return m_Type == other.m_Type &&
               m_Code == other.m_Code &&
               m_GamepadIndex == other.m_GamepadIndex;
    }
};

struct SInputAction
{
    std::string m_Name;
    std::vector<SInputBinding> m_vBindings;
};

class CInputMap
{
public:
    static std::vector<SInputAction> CreateDefaultActions();
    static std::string GetBindingDisplayName(const SInputBinding& binding);

    void SetActions(const std::vector<SInputAction>& vActions);
    const std::vector<SInputAction>& GetActions() const
    {
        return m_vActions;
    }
    std::vector<SInputAction>& GetActionsMutable()
    {
        return m_vActions;
    }
    void ResetToDefaults();

    const SInputAction* FindAction(const std::string& actionName) const;
    SInputAction* FindActionMutable(const std::string& actionName);

    bool IsActionDown(const std::string& actionName) const;
    bool IsActionPressed(const std::string& actionName) const;
    bool IsActionReleased(const std::string& actionName) const;
    float GetActionAxis(const std::string& negativeAction, const std::string& positiveAction) const;

    bool RebindAction(const std::string& actionName, const SInputBinding& binding, int slotIndex = 0);
    std::string GetActionBindingsDisplay(const std::string& actionName) const;

    bool SaveToFile(const std::string& filePath) const;
    bool LoadFromFile(const std::string& filePath);

private:
    std::vector<SInputAction> m_vActions;
};

#endif // __INPUT_MAP_H__
