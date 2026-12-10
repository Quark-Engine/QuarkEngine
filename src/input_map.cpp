#include "input_map.h"

#include "QuarkCore/QuarkCore.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>
#include <sstream>

using Json = nlohmann::json;

namespace
{
    const char* BindingTypeToString(EInputBindingType type)
    {
        switch (type)
        {
            case EInputBindingType::KEY:
                return "key";
            case EInputBindingType::MOUSE_BUTTON:
                return "mouse";
            case EInputBindingType::GAMEPAD_BUTTON:
                return "gamepad";
        }
        return "key";
    }

    EInputBindingType BindingTypeFromString(const std::string& text)
    {
        if (text == "mouse")
        {
            return EInputBindingType::MOUSE_BUTTON;
        }
        if (text == "gamepad")
        {
            return EInputBindingType::GAMEPAD_BUTTON;
        }
        return EInputBindingType::KEY;
    }

    std::string KeyCodeDisplayName(int keyCode)
    {
        if (keyCode >= KEY_A && keyCode <= KEY_Z)
        {
            return std::string(1, static_cast<char>('A' + (keyCode - KEY_A)));
        }
        if (keyCode >= KEY_ZERO && keyCode <= KEY_NINE)
        {
            return std::string(1, static_cast<char>('0' + (keyCode - KEY_ZERO)));
        }
        if (keyCode >= KEY_F1 && keyCode <= KEY_F12)
        {
            return "F" + std::to_string(1 + (keyCode - KEY_F1));
        }

        switch (keyCode)
        {
            case KEY_SPACE:
                return "Space";
            case KEY_ENTER:
                return "Enter";
            case KEY_ESCAPE:
                return "Escape";
            case KEY_TAB:
                return "Tab";
            case KEY_BACKSPACE:
                return "Backspace";
            case KEY_DELETE:
                return "Delete";
            case KEY_INSERT:
                return "Insert";
            case KEY_HOME:
                return "Home";
            case KEY_END:
                return "End";
            case KEY_PAGE_UP:
                return "PageUp";
            case KEY_PAGE_DOWN:
                return "PageDown";
            case KEY_UP:
                return "Up";
            case KEY_DOWN:
                return "Down";
            case KEY_LEFT:
                return "Left";
            case KEY_RIGHT:
                return "Right";
            case KEY_LEFT_SHIFT:
                return "Left Shift";
            case KEY_RIGHT_SHIFT:
                return "Right Shift";
            case KEY_LEFT_CONTROL:
                return "Left Ctrl";
            case KEY_RIGHT_CONTROL:
                return "Right Ctrl";
            case KEY_LEFT_ALT:
                return "Left Alt";
            case KEY_RIGHT_ALT:
                return "Right Alt";
            case KEY_APOSTROPHE:
                return "'";
            case KEY_COMMA:
                return ",";
            case KEY_MINUS:
                return "-";
            case KEY_PERIOD:
                return ".";
            case KEY_SLASH:
                return "/";
            case KEY_SEMICOLON:
                return ";";
            case KEY_EQUAL:
                return "=";
            case KEY_LEFT_BRACKET:
                return "[";
            case KEY_BACKSLASH:
                return "\\";
            case KEY_RIGHT_BRACKET:
                return "]";
            case KEY_GRAVE:
                return "`";
            default:
                break;
        }

        return "Key " + std::to_string(keyCode);
    }

    std::string MouseButtonDisplayName(int button)
    {
        switch (button)
        {
            case MOUSE_BUTTON_LEFT:
                return "LMB";
            case MOUSE_BUTTON_RIGHT:
                return "RMB";
            case MOUSE_BUTTON_MIDDLE:
                return "MMB";
            case MOUSE_BUTTON_SIDE:
                return "Mouse 4";
            case MOUSE_BUTTON_EXTRA:
                return "Mouse 5";
            default:
                break;
        }
        return "Mouse " + std::to_string(button);
    }

    std::string GamepadButtonDisplayName(int button)
    {
        switch (button)
        {
            case GAMEPAD_BUTTON_LEFT_FACE_UP:
                return "Gamepad D-Up";
            case GAMEPAD_BUTTON_LEFT_FACE_RIGHT:
                return "Gamepad D-Right";
            case GAMEPAD_BUTTON_LEFT_FACE_DOWN:
                return "Gamepad D-Down";
            case GAMEPAD_BUTTON_LEFT_FACE_LEFT:
                return "Gamepad D-Left";
            case GAMEPAD_BUTTON_RIGHT_FACE_UP:
                return "Gamepad Y";
            case GAMEPAD_BUTTON_RIGHT_FACE_RIGHT:
                return "Gamepad B";
            case GAMEPAD_BUTTON_RIGHT_FACE_DOWN:
                return "Gamepad A";
            case GAMEPAD_BUTTON_RIGHT_FACE_LEFT:
                return "Gamepad X";
            case GAMEPAD_BUTTON_LEFT_TRIGGER_1:
                return "Gamepad LB";
            case GAMEPAD_BUTTON_LEFT_TRIGGER_2:
                return "Gamepad LT";
            case GAMEPAD_BUTTON_RIGHT_TRIGGER_1:
                return "Gamepad RB";
            case GAMEPAD_BUTTON_RIGHT_TRIGGER_2:
                return "Gamepad RT";
            case GAMEPAD_BUTTON_MIDDLE_LEFT:
                return "Gamepad Back";
            case GAMEPAD_BUTTON_MIDDLE:
                return "Gamepad Guide";
            case GAMEPAD_BUTTON_MIDDLE_RIGHT:
                return "Gamepad Start";
            case GAMEPAD_BUTTON_LEFT_THUMB:
                return "Gamepad L3";
            case GAMEPAD_BUTTON_RIGHT_THUMB:
                return "Gamepad R3";
            default:
                break;
        }
        return "Gamepad " + std::to_string(button);
    }
} // anonymous

std::vector<SInputAction> CInputMap::CreateDefaultActions()
{
    return { { "MoveForward",
               { { EInputBindingType::KEY, KEY_W, 0 },
                 { EInputBindingType::KEY, KEY_UP, 0 },
                 { EInputBindingType::GAMEPAD_BUTTON, GAMEPAD_BUTTON_LEFT_FACE_UP, 0 } } },
             { "MoveBackward",
               { { EInputBindingType::KEY, KEY_S, 0 },
                 { EInputBindingType::KEY, KEY_DOWN, 0 },
                 { EInputBindingType::GAMEPAD_BUTTON, GAMEPAD_BUTTON_LEFT_FACE_DOWN, 0 } } },
             { "MoveLeft",
               { { EInputBindingType::KEY, KEY_A, 0 },
                 { EInputBindingType::KEY, KEY_LEFT, 0 },
                 { EInputBindingType::GAMEPAD_BUTTON, GAMEPAD_BUTTON_LEFT_FACE_LEFT, 0 } } },
             { "MoveRight",
               { { EInputBindingType::KEY, KEY_D, 0 },
                 { EInputBindingType::KEY, KEY_RIGHT, 0 },
                 { EInputBindingType::GAMEPAD_BUTTON, GAMEPAD_BUTTON_LEFT_FACE_RIGHT, 0 } } },
             { "Jump",
               { { EInputBindingType::KEY, KEY_SPACE, 0 },
                 { EInputBindingType::GAMEPAD_BUTTON, GAMEPAD_BUTTON_RIGHT_FACE_DOWN, 0 } } },
             { "Fire",
               { { EInputBindingType::MOUSE_BUTTON, MOUSE_BUTTON_LEFT, 0 },
                 { EInputBindingType::GAMEPAD_BUTTON, GAMEPAD_BUTTON_RIGHT_TRIGGER_2, 0 } } },
             { "Sprint",
               { { EInputBindingType::KEY, KEY_LEFT_SHIFT, 0 },
                 { EInputBindingType::GAMEPAD_BUTTON, GAMEPAD_BUTTON_LEFT_THUMB, 0 } } },
             { "Interact",
               { { EInputBindingType::KEY, KEY_E, 0 },
                 { EInputBindingType::GAMEPAD_BUTTON, GAMEPAD_BUTTON_RIGHT_FACE_LEFT, 0 } } },
             { "Pause",
               { { EInputBindingType::KEY, KEY_ESCAPE, 0 },
                 { EInputBindingType::GAMEPAD_BUTTON, GAMEPAD_BUTTON_MIDDLE_RIGHT, 0 } } } };
}

std::string CInputMap::GetBindingDisplayName(const SInputBinding& binding)
{
    switch (binding.m_Type)
    {
        case EInputBindingType::KEY:
            return KeyCodeDisplayName(binding.m_Code);
        case EInputBindingType::MOUSE_BUTTON:
            return MouseButtonDisplayName(binding.m_Code);
        case EInputBindingType::GAMEPAD_BUTTON:
            return GamepadButtonDisplayName(binding.m_Code);
    }
    return "None";
}

void CInputMap::SetActions(const std::vector<SInputAction>& vActions)
{
    m_vActions = vActions;
}

void CInputMap::ResetToDefaults()
{
    m_vActions = CreateDefaultActions();
}

const SInputAction* CInputMap::FindAction(const std::string& actionName) const
{
    for (const auto& action : m_vActions)
    {
        if (action.m_Name == actionName)
        {
            return &action;
        }
    }
    return nullptr;
}

SInputAction* CInputMap::FindActionMutable(const std::string& actionName)
{
    for (auto& action : m_vActions)
    {
        if (action.m_Name == actionName)
        {
            return &action;
        }
    }
    return nullptr;
}

bool CInputMap::IsActionDown(const std::string& actionName) const
{
    const SInputAction* pAction = FindAction(actionName);
    if (!pAction)
    {
        return false;
    }

    for (const auto& binding : pAction->m_vBindings)
    {
        switch (binding.m_Type)
        {
            case EInputBindingType::KEY:
                if (IsKeyDown(static_cast<KeyboardKey>(binding.m_Code)))
                {
                    return true;
                }
                break;
            case EInputBindingType::MOUSE_BUTTON:
                if (IsMouseButtonDown(static_cast<MouseButton>(binding.m_Code)))
                {
                    return true;
                }
                break;
            case EInputBindingType::GAMEPAD_BUTTON:
                if (IsGamepadAvailable(binding.m_GamepadIndex) &&
                    IsGamepadButtonDown(binding.m_GamepadIndex, binding.m_Code))
                {
                    return true;
                }
                break;
        }
    }
    return false;
}

bool CInputMap::IsActionPressed(const std::string& actionName) const
{
    const SInputAction* pAction = FindAction(actionName);
    if (!pAction)
    {
        return false;
    }

    for (const auto& binding : pAction->m_vBindings)
    {
        switch (binding.m_Type)
        {
            case EInputBindingType::KEY:
                if (IsKeyPressed(static_cast<KeyboardKey>(binding.m_Code)))
                {
                    return true;
                }
                break;
            case EInputBindingType::MOUSE_BUTTON:
                if (IsMouseButtonPressed(static_cast<MouseButton>(binding.m_Code)))
                {
                    return true;
                }
                break;
            case EInputBindingType::GAMEPAD_BUTTON:
                if (IsGamepadAvailable(binding.m_GamepadIndex) &&
                    IsGamepadButtonPressed(binding.m_GamepadIndex, binding.m_Code))
                {
                    return true;
                }
                break;
        }
    }
    return false;
}

bool CInputMap::IsActionReleased(const std::string& actionName) const
{
    const SInputAction* pAction = FindAction(actionName);
    if (!pAction)
    {
        return false;
    }

    for (const auto& binding : pAction->m_vBindings)
    {
        switch (binding.m_Type)
        {
            case EInputBindingType::KEY:
                if (IsKeyReleased(static_cast<KeyboardKey>(binding.m_Code)))
                {
                    return true;
                }
                break;
            case EInputBindingType::MOUSE_BUTTON:
                if (IsMouseButtonReleased(static_cast<MouseButton>(binding.m_Code)))
                {
                    return true;
                }
                break;
            case EInputBindingType::GAMEPAD_BUTTON:
                if (IsGamepadAvailable(binding.m_GamepadIndex) &&
                    IsGamepadButtonReleased(binding.m_GamepadIndex, binding.m_Code))
                {
                    return true;
                }
                break;
        }
    }
    return false;
}

float CInputMap::GetActionAxis(const std::string& negativeAction, const std::string& positiveAction) const
{
    float axis = 0.0f;
    if (IsActionDown(positiveAction))
    {
        axis += 1.0f;
    }
    if (IsActionDown(negativeAction))
    {
        axis -= 1.0f;
    }
    return axis;
}

bool CInputMap::RebindAction(const std::string& actionName, const SInputBinding& binding, int slotIndex)
{
    if (actionName.empty())
    {
        return false;
    }

    SInputAction* pAction = FindActionMutable(actionName);
    if (!pAction)
    {
        SInputAction created;
        created.m_Name = actionName;
        created.m_vBindings.push_back(binding);
        m_vActions.push_back(std::move(created));
        return true;
    }

    if (slotIndex < 0 || slotIndex >= static_cast<int>(pAction->m_vBindings.size()))
    {
        pAction->m_vBindings.push_back(binding);
    }
    else
    {
        pAction->m_vBindings[static_cast<size_t>(slotIndex)] = binding;
    }
    return true;
}

std::string CInputMap::GetActionBindingsDisplay(const std::string& actionName) const
{
    const SInputAction* pAction = FindAction(actionName);
    if (!pAction || pAction->m_vBindings.empty())
    {
        return "Unbound";
    }

    std::string out;
    for (size_t i = 0; i < pAction->m_vBindings.size(); ++i)
    {
        if (i > 0)
        {
            out += " / ";
        }
        out += GetBindingDisplayName(pAction->m_vBindings[i]);
    }
    return out;
}

bool CInputMap::SaveToFile(const std::string& filePath) const
{
    if (filePath.empty())
    {
        return false;
    }

    Json root = Json::object();
    Json actionsJson = Json::array();
    for (const auto& action : m_vActions)
    {
        Json actionObj = Json::object();
        actionObj["name"] = action.m_Name;
        Json bindingsArr = Json::array();
        for (const auto& binding : action.m_vBindings)
        {
            Json bObj = Json::object();
            bObj["type"] = BindingTypeToString(binding.m_Type);
            bObj["code"] = binding.m_Code;
            bObj["gamepad"] = binding.m_GamepadIndex;
            bindingsArr.push_back(std::move(bObj));
        }
        actionObj["bindings"] = std::move(bindingsArr);
        actionsJson.push_back(std::move(actionObj));
    }
    root["input_actions"] = std::move(actionsJson);

    std::ofstream file(filePath, std::ios::trunc);
    if (!file.is_open())
    {
        return false;
    }
    file << root.dump(4);
    return static_cast<bool>(file);
}

bool CInputMap::LoadFromFile(const std::string& filePath)
{
    if (filePath.empty())
    {
        return false;
    }

    std::ifstream file(filePath);
    if (!file.is_open())
    {
        return false;
    }

    try
    {
        Json root;
        file >> root;
        if (!root.contains("input_actions") || !root["input_actions"].is_array())
        {
            return false;
        }

        std::vector<SInputAction> vLoaded;
        for (const auto& actionObj : root["input_actions"])
        {
            if (!actionObj.is_object() || !actionObj.contains("name") || !actionObj["name"].is_string())
            {
                continue;
            }
            SInputAction action;
            action.m_Name = actionObj["name"].get<std::string>();
            if (actionObj.contains("bindings") && actionObj["bindings"].is_array())
            {
                for (const auto& bObj : actionObj["bindings"])
                {
                    if (!bObj.is_object() || !bObj.contains("code") || !bObj["code"].is_number_integer())
                    {
                        continue;
                    }
                    SInputBinding binding;
                    if (bObj.contains("type") && bObj["type"].is_string())
                    {
                        binding.m_Type = BindingTypeFromString(bObj["type"].get<std::string>());
                    }
                    binding.m_Code = bObj["code"].get<int>();
                    if (bObj.contains("gamepad") && bObj["gamepad"].is_number_integer())
                    {
                        binding.m_GamepadIndex = bObj["gamepad"].get<int>();
                    }
                    action.m_vBindings.push_back(binding);
                }
            }
            vLoaded.push_back(std::move(action));
        }

        if (!vLoaded.empty())
        {
            m_vActions = std::move(vLoaded);
            return true;
        }
    }
    catch (...)
    {
        return false;
    }

    return false;
}
