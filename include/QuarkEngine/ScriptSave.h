/**
 * @file ScriptSave.h
 * @brief Saving and loading the whole game. Included by SDK.h.
 */
#ifndef __QUARKENGINE_SCRIPT_SAVE_H__
#define __QUARKENGINE_SCRIPT_SAVE_H__

#include "QuarkEngine/SDK.h"

#include <cstdint>
#include <limits>
#include <map>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace quark::script
{
    /** @brief Type of a value in CSaveData. */
    enum class ESaveValueType
    {
        BOOL,        ///< True or false.
        INT,         ///< Whole number.
        FLOAT,       ///< Number with a fraction.
        STRING,      ///< Text.
        VEC3,        ///< Three-component vector.
        COLOR,       ///< Color with alpha.
        ENTITY,      ///< Entity of the saved scene.
        INT_LIST,    ///< List of whole numbers.
        FLOAT_LIST,  ///< List of numbers.
        STRING_LIST, ///< List of texts.
    };

    /** @brief One value of CSaveData. Only the member that matches m_Type is used. */
    struct SSaveValue
    {
        ESaveValueType m_Type = ESaveValueType::INT; ///< Which member holds the value.
        std::int64_t m_Int = 0;                      ///< BOOL, INT, or the entity id of ENTITY.
        double m_Float = 0.0;                        ///< FLOAT.
        std::string m_String;                        ///< STRING.
        Vec3 m_Vec3 = { 0.0f, 0.0f, 0.0f };          ///< VEC3.
        Color m_Color = { 255, 255, 255, 255 };      ///< COLOR.
        std::vector<int> m_vInts;                    ///< INT_LIST.
        std::vector<float> m_vFloats;                ///< FLOAT_LIST.
        std::vector<std::string> m_vStrings;         ///< STRING_LIST.
    };

    /**
     * @brief Named values that a script adds to a save.
     *
     * The engine passes an empty object to IScript::OnSave() and the filled one to
     * IScript::OnLoad(). Every script has its own object, so keys of different scripts never
     * clash.
     *
     * A getter returns its default value when the key is missing or holds another type. Saves
     * made before a key was added to the game therefore still load.
     *
     * @code
     * void OnSave(CSaveData& data) override
     * {
     *     data.SetStringList("Inventory", m_vItems);
     *     data.SetEntity("Target", m_pTarget);
     * }
     *
     * void OnLoad(const CSaveData& data) override
     * {
     *     m_vItems = data.GetStringList("Inventory");
     *     m_pTarget = data.GetEntity("Target");
     * }
     * @endcode
     */
    class CSaveData
    {
    public:
        /**
         * @brief Stores true or false.
         *
         * @param key Key; case-sensitive.
         * @param value Value.
         */
        void SetBool(const std::string& key, bool value)
        {
            Add(key, ESaveValueType::BOOL).m_Int = value ? 1 : 0;
        }

        /**
         * @brief Returns a stored bool.
         *
         * @param key Key; case-sensitive.
         * @param defaultValue Returned when the key is missing or holds another type.
         * @return Stored value or defaultValue.
         */
        bool GetBool(const std::string& key, bool defaultValue = false) const
        {
            const SSaveValue* pValue = Find(key, ESaveValueType::BOOL);
            return pValue ? pValue->m_Int != 0 : defaultValue;
        }

        /**
         * @brief Stores a whole number.
         *
         * @param key Key; case-sensitive.
         * @param value Value.
         */
        void SetInt(const std::string& key, int value)
        {
            Add(key, ESaveValueType::INT).m_Int = value;
        }

        /**
         * @brief Returns a stored whole number.
         *
         * @param key Key; case-sensitive.
         * @param defaultValue Returned when the key is missing or holds another type.
         * @return Stored value or defaultValue.
         */
        int GetInt(const std::string& key, int defaultValue = 0) const
        {
            const SSaveValue* pValue = Find(key, ESaveValueType::INT);
            const bool isInRange = pValue && pValue->m_Int >= std::numeric_limits<int>::min() &&
                pValue->m_Int <= std::numeric_limits<int>::max();
            return isInRange ? static_cast<int>(pValue->m_Int) : defaultValue;
        }

        /**
         * @brief Stores a number.
         *
         * @param key Key; case-sensitive.
         * @param value Value.
         */
        void SetFloat(const std::string& key, float value)
        {
            Add(key, ESaveValueType::FLOAT).m_Float = value;
        }

        /**
         * @brief Returns a stored number. Also reads values stored with SetInt().
         *
         * @param key Key; case-sensitive.
         * @param defaultValue Returned when the key is missing or holds another type.
         * @return Stored value or defaultValue.
         */
        float GetFloat(const std::string& key, float defaultValue = 0.0f) const
        {
            if (const SSaveValue* pValue = Find(key, ESaveValueType::FLOAT))
            {
                return static_cast<float>(pValue->m_Float);
            }
            const SSaveValue* pValue = Find(key, ESaveValueType::INT);
            return pValue ? static_cast<float>(pValue->m_Int) : defaultValue;
        }

        /**
         * @brief Stores a text.
         *
         * @param key Key; case-sensitive.
         * @param value UTF-8 text.
         */
        void SetString(const std::string& key, const std::string& value)
        {
            Add(key, ESaveValueType::STRING).m_String = value;
        }

        /**
         * @brief Returns a stored text.
         *
         * @param key Key; case-sensitive.
         * @param defaultValue Returned when the key is missing or holds another type.
         * @return Stored value or defaultValue.
         */
        std::string GetString(const std::string& key, const std::string& defaultValue = "") const
        {
            const SSaveValue* pValue = Find(key, ESaveValueType::STRING);
            return pValue ? pValue->m_String : defaultValue;
        }

        /**
         * @brief Stores a vector.
         *
         * @param key Key; case-sensitive.
         * @param value Value.
         */
        void SetVec3(const std::string& key, const Vec3& value)
        {
            Add(key, ESaveValueType::VEC3).m_Vec3 = value;
        }

        /**
         * @brief Returns a stored vector.
         *
         * @param key Key; case-sensitive.
         * @param defaultValue Returned when the key is missing or holds another type.
         * @return Stored value or defaultValue.
         */
        Vec3 GetVec3(const std::string& key, const Vec3& defaultValue = { 0.0f, 0.0f, 0.0f }) const
        {
            const SSaveValue* pValue = Find(key, ESaveValueType::VEC3);
            return pValue ? pValue->m_Vec3 : defaultValue;
        }

        /**
         * @brief Stores a color.
         *
         * @param key Key; case-sensitive.
         * @param value Value.
         */
        void SetColor(const std::string& key, const Color& value)
        {
            Add(key, ESaveValueType::COLOR).m_Color = value;
        }

        /**
         * @brief Returns a stored color.
         *
         * @param key Key; case-sensitive.
         * @param defaultValue Returned when the key is missing or holds another type.
         * @return Stored value or defaultValue.
         */
        Color GetColor(const std::string& key, const Color& defaultValue = { 255, 255, 255, 255 }) const
        {
            const SSaveValue* pValue = Find(key, ESaveValueType::COLOR);
            return pValue ? pValue->m_Color : defaultValue;
        }

        /**
         * @brief Stores a reference to an entity of the scene.
         *
         * @param key Key; case-sensitive.
         * @param pEntity Entity; null and destroyed entities are stored as an empty reference.
         */
        void SetEntity(const std::string& key, const CScriptEntity* pEntity)
        {
            Add(key, ESaveValueType::ENTITY).m_Int = pEntity ? pEntity->GetId() : -1;
        }

        /**
         * @brief Finds the entity that was stored under a key.
         *
         * @param key Key; case-sensitive.
         * @return Entity of the loaded scene, or null when the key is missing or the reference is
         *         empty.
         */
        CScriptEntity* GetEntity(const std::string& key) const
        {
            const SSaveValue* pValue = Find(key, ESaveValueType::ENTITY);
            return pValue && pValue->m_Int >= 0 ? Scene::FindEntityById(static_cast<int>(pValue->m_Int)) : nullptr;
        }

        /**
         * @brief Stores a list of whole numbers.
         *
         * @param key Key; case-sensitive.
         * @param vValues Values.
         */
        void SetIntList(const std::string& key, const std::vector<int>& vValues)
        {
            Add(key, ESaveValueType::INT_LIST).m_vInts = vValues;
        }

        /**
         * @brief Returns a stored list of whole numbers.
         *
         * @param key Key; case-sensitive.
         * @return Stored list; empty when the key is missing or holds another type.
         */
        std::vector<int> GetIntList(const std::string& key) const
        {
            const SSaveValue* pValue = Find(key, ESaveValueType::INT_LIST);
            return pValue ? pValue->m_vInts : std::vector<int>();
        }

        /**
         * @brief Stores a list of numbers.
         *
         * @param key Key; case-sensitive.
         * @param vValues Values.
         */
        void SetFloatList(const std::string& key, const std::vector<float>& vValues)
        {
            Add(key, ESaveValueType::FLOAT_LIST).m_vFloats = vValues;
        }

        /**
         * @brief Returns a stored list of numbers.
         *
         * @param key Key; case-sensitive.
         * @return Stored list; empty when the key is missing or holds another type.
         */
        std::vector<float> GetFloatList(const std::string& key) const
        {
            const SSaveValue* pValue = Find(key, ESaveValueType::FLOAT_LIST);
            return pValue ? pValue->m_vFloats : std::vector<float>();
        }

        /**
         * @brief Stores a list of texts.
         *
         * @param key Key; case-sensitive.
         * @param vValues Values.
         */
        void SetStringList(const std::string& key, const std::vector<std::string>& vValues)
        {
            Add(key, ESaveValueType::STRING_LIST).m_vStrings = vValues;
        }

        /**
         * @brief Returns a stored list of texts.
         *
         * @param key Key; case-sensitive.
         * @return Stored list; empty when the key is missing or holds another type.
         */
        std::vector<std::string> GetStringList(const std::string& key) const
        {
            const SSaveValue* pValue = Find(key, ESaveValueType::STRING_LIST);
            return pValue ? pValue->m_vStrings : std::vector<std::string>();
        }

        /**
         * @brief Checks whether a key exists.
         *
         * @param key Key; case-sensitive.
         * @return True when a value of any type is stored under the key.
         */
        bool HasKey(const std::string& key) const
        {
            return m_Values.contains(key);
        }

        /**
         * @brief Stores a value of any supported type.
         *
         * @param key Key; case-sensitive.
         * @param value Value with its type.
         */
        void SetValue(const std::string& key, SSaveValue value)
        {
            m_Values[key] = std::move(value);
        }

        /**
         * @brief Returns all stored values.
         *
         * @return Values by key.
         */
        const std::map<std::string, SSaveValue>& GetValues() const
        {
            return m_Values;
        }

    private:
        SSaveValue& Add(const std::string& key, ESaveValueType type)
        {
            SSaveValue& value = m_Values[key];
            value = {};
            value.m_Type = type;
            return value;
        }

        const SSaveValue* Find(const std::string& key, ESaveValueType type) const
        {
            const auto it = m_Values.find(key);
            return it != m_Values.end() && it->second.m_Type == type ? &it->second : nullptr;
        }

        std::map<std::string, SSaveValue> m_Values;
    };

    /** @brief One save, as listed by SaveGame::GetSlots(). */
    struct SSaveSlot
    {
        std::string m_Name;        ///< Name of the slot, for SaveGame::Load().
        std::string m_Description; ///< Text passed to SaveGame::Save().
        std::string m_SceneName;   ///< Name of the scene that was active.
        std::int64_t m_Time = 0;   ///< When the game was saved, in seconds since January 1, 1970 UTC.
    };

    /**
     * @brief Saves the whole game to a slot and loads it back.
     *
     * A save holds every entity with its components, also the ones created or destroyed while
     * playing, the script fields listed in QUARK_PROPERTIES() and the public fields shown in the
     * inspector, the values added in IScript::OnSave(), velocities of rigidbodies, states and
     * parameters of animators, additively loaded scenes, entities marked with
     * SceneManager::DontDestroyOnLoad(), the persistent data of SceneManager and the time scale.
     *
     * Timers, tweens, coroutines, particles and the position of playing sounds are not saved.
     * Start them again in IScript::OnLoad() when the game needs them.
     *
     * Saves are files in the `saves` folder of Application::GetPersistentDataPath().
     *
     * @code
     * void OnUpdate(float deltaTime) override
     * {
     *     if (Input::IsKeyPressed(Key::F5))
     *     {
     *         SaveGame::Save("quick");
     *     }
     *     if (Input::IsKeyPressed(Key::F9) && SaveGame::HasSave("quick"))
     *     {
     *         SaveGame::Load("quick");
     *     }
     * }
     * @endcode
     */
    class SaveGame
    {
    public:
        /** @brief EventBus event sent after a save was written. The payload is the slot name. */
        static constexpr const char* SAVED_EVENT = "SaveGame.Saved";
        /** @brief EventBus event sent when saving or loading failed. The payload is the slot name. */
        static constexpr const char* FAILED_EVENT = "SaveGame.Failed";

        /**
         * @brief Saves the game at the end of the current frame.
         *
         * A save in the same slot is replaced. The old file stays intact until the new one is
         * completely written.
         *
         * @param slot Name of the slot, such as "slot1". It becomes a file name, so characters like
         *             `/`, `:` and `?` are not allowed.
         * @param description Text for the list of saves, for example "Forest, level 12".
         * @return True when the game will be saved; false when the name is not allowed. Errors of the
         *         disk are reported with FAILED_EVENT and in the console.
         */
        static bool Save(const std::string& slot, const std::string& description = "")
        {
            return g_SceneCallbacks.pfnSaveGame && g_SceneCallbacks.pfnSaveGame(slot.c_str(), description.c_str());
        }

        /**
         * @brief Loads a save at the end of the current frame.
         *
         * All entities are replaced, including those marked with SceneManager::DontDestroyOnLoad().
         * Scripts of the old scene receive OnDestroy(). Scripts of the save receive OnCreate() and
         * OnStart(); then their fields and all components get the saved values and OnLoad() is
         * called.
         *
         * @param slot Name of the slot.
         * @return True when the save will be loaded; false when it does not exist or was made by
         *         another version of the engine. The current game goes on when the file is damaged.
         */
        static bool Load(const std::string& slot)
        {
            return g_SceneCallbacks.pfnLoadGame && g_SceneCallbacks.pfnLoadGame(slot.c_str());
        }

        /**
         * @brief Checks whether a slot has a save.
         *
         * @param slot Name of the slot.
         * @return True when the save exists.
         */
        static bool HasSave(const std::string& slot)
        {
            return g_SceneCallbacks.pfnHasSave && g_SceneCallbacks.pfnHasSave(slot.c_str());
        }

        /**
         * @brief Deletes a save.
         *
         * @param slot Name of the slot.
         * @return True when the save was deleted; false when it does not exist.
         */
        static bool Delete(const std::string& slot)
        {
            return g_SceneCallbacks.pfnDeleteSave && g_SceneCallbacks.pfnDeleteSave(slot.c_str());
        }

        /**
         * @brief Lists the saves for a menu.
         *
         * @code
         * for (const SSaveSlot& slot : SaveGame::GetSlots())
         * {
         *     Debug::Log(slot.m_Name + ": " + slot.m_Description);
         * }
         * @endcode
         *
         * @return Saves, the newest first.
         */
        static std::vector<SSaveSlot> GetSlots()
        {
            std::vector<SSaveSlot> vSlots;
            if (g_SceneCallbacks.pfnVisitSaves)
            {
                g_SceneCallbacks.pfnVisitSaves(
                    [](const SSaveSlot& slot, void* pData)
                    {
                        static_cast<std::vector<SSaveSlot>*>(pData)->push_back(slot);
                    },
                    &vSlots);
            }
            return vSlots;
        }

        /**
         * @brief Checks whether a save is being loaded.
         *
         * Use it in OnCreate() and OnStart() to skip work whose result is already in the save, such
         * as spawning enemies.
         *
         * @code
         * void OnStart() override
         * {
         *     if (!SaveGame::IsLoading())
         *     {
         *         SpawnEnemies();
         *     }
         * }
         * @endcode
         *
         * @return True from the first OnDestroy() of the old scene to the last OnLoad() of the save.
         */
        static bool IsLoading()
        {
            return g_SceneCallbacks.pfnIsLoadingSave && g_SceneCallbacks.pfnIsLoadingSave();
        }
    };

    /** @cond INTERNAL */
    namespace detail
    {
        template <typename TField> void SaveField(CSaveData& data, const char* pName, const TField& field)
        {
            if constexpr (std::is_same_v<TField, bool>)
            {
                data.SetBool(pName, field);
            }
            else if constexpr (std::is_integral_v<TField> || std::is_enum_v<TField>)
            {
                SSaveValue value;
                value.m_Int = static_cast<std::int64_t>(field);
                data.SetValue(pName, std::move(value));
            }
            else if constexpr (std::is_floating_point_v<TField>)
            {
                SSaveValue value;
                value.m_Type = ESaveValueType::FLOAT;
                value.m_Float = static_cast<double>(field);
                data.SetValue(pName, std::move(value));
            }
            else if constexpr (std::is_same_v<TField, std::string>)
            {
                data.SetString(pName, field);
            }
            else if constexpr (std::is_same_v<TField, Vec3>)
            {
                data.SetVec3(pName, field);
            }
            else if constexpr (std::is_same_v<TField, Color>)
            {
                data.SetColor(pName, field);
            }
            else if constexpr (std::is_same_v<TField, SEntityRef>)
            {
                SSaveValue value;
                value.m_Type = ESaveValueType::ENTITY;
                value.m_Int = field.m_pResolved ? field.m_pResolved->GetId() : field.m_EntityId;
                data.SetValue(pName, std::move(value));
            }
            else if constexpr (std::is_base_of_v<SAssetRef, TField>)
            {
                data.SetString(pName, field.m_Path);
            }
        }

        template <typename TField> void LoadField(const CSaveData& data, const char* pName, TField& field)
        {
            if constexpr (std::is_same_v<TField, bool>)
            {
                field = data.GetBool(pName, field);
            }
            else if constexpr (std::is_arithmetic_v<TField> || std::is_enum_v<TField>)
            {
                const auto it = data.GetValues().find(pName);
                if (it == data.GetValues().end())
                {
                    return;
                }
                if (it->second.m_Type == ESaveValueType::INT)
                {
                    field = static_cast<TField>(it->second.m_Int);
                }
                else if constexpr (std::is_floating_point_v<TField>)
                {
                    if (it->second.m_Type == ESaveValueType::FLOAT)
                    {
                        field = static_cast<TField>(it->second.m_Float);
                    }
                }
            }
            else if constexpr (std::is_same_v<TField, std::string>)
            {
                field = data.GetString(pName, field);
            }
            else if constexpr (std::is_same_v<TField, Vec3>)
            {
                field = data.GetVec3(pName, field);
            }
            else if constexpr (std::is_same_v<TField, Color>)
            {
                field = data.GetColor(pName, field);
            }
            else if constexpr (std::is_same_v<TField, SEntityRef>)
            {
                if (data.HasKey(pName))
                {
                    field.m_pResolved = data.GetEntity(pName);
                    field.m_EntityId = field.m_pResolved ? field.m_pResolved->GetId() : -1;
                }
            }
            else if constexpr (std::is_base_of_v<SAssetRef, TField>)
            {
                field.m_Path = data.GetString(pName, field.m_Path);
            }
        }
    } // detail
    /** @endcond */
} // quark::script

using CSaveData = ::quark::script::CSaveData; ///< Global alias of quark::script::CSaveData.
using SSaveSlot = ::quark::script::SSaveSlot; ///< Global alias of quark::script::SSaveSlot.
using SaveGame = ::quark::script::SaveGame;   ///< Global alias of quark::script::SaveGame.

#endif // __QUARKENGINE_SCRIPT_SAVE_H__
