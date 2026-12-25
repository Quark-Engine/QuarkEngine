#include "scripting/save_store.h"

#include "engine/json_fields.h"
#include "nlohmann/json.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>

namespace fs = std::filesystem;

namespace quark::script
{
    namespace
    {
        constexpr int SAVE_VERSION = 1;
        constexpr size_t MAX_SLOT_LENGTH = 100;
        constexpr const char* SAVE_FORMAT = "quark-save";
        constexpr const char* SAVE_EXTENSION = ".save";

        bool IsReservedName(const std::string& slot)
        {
            constexpr std::array<const char*, 4> A_DEVICES = { "con", "prn", "aux", "nul" };
            constexpr size_t NUMBERED_DEVICE_LENGTH = 4;
            std::string name = slot.substr(0, slot.find('.'));
            std::transform(name.begin(), name.end(), name.begin(),
                           [](unsigned char symbol)
                           {
                               return static_cast<char>(std::tolower(symbol));
                           });
            const bool isNumbered = name.size() == NUMBERED_DEVICE_LENGTH &&
                (name.starts_with("com") || name.starts_with("lpt")) && name.back() >= '0' && name.back() <= '9';
            return isNumbered || std::find(A_DEVICES.begin(), A_DEVICES.end(), name) != A_DEVICES.end();
        }

        bool ReadHeader(std::istream& input, SSaveSlot& outSlot, std::string& outError)
        {
            using namespace quark::json_fields;
            std::string line;
            std::getline(input, line);
            const nlohmann::json header = nlohmann::json::parse(line, nullptr, false);
            if (!header.is_object() || header.value("format", nlohmann::json()) != SAVE_FORMAT)
            {
                outError = "the file is not a save";
                return false;
            }
            int version = 0;
            Read(header, "version", version);
            if (version != SAVE_VERSION)
            {
                outError = "the save was made by another version of the engine";
                return false;
            }
            SSaveSlot slot;
            Read(header, "description", slot.m_Description);
            Read(header, "scene", slot.m_SceneName);
            if (const auto it = header.find("time"); it != header.end() && it->is_number_integer())
            {
                slot.m_Time = it->get<std::int64_t>();
            }
            outSlot = std::move(slot);
            return true;
        }
    } // anonymous

    CSaveStore::CSaveStore(fs::path directory) : m_Directory(std::move(directory))
    {
    }

    bool CSaveStore::IsValidSlot(const std::string& slot)
    {
        constexpr const char* FORBIDDEN = "<>:\"/\\|?*";
        if (slot.empty() || slot.size() > MAX_SLOT_LENGTH || slot.front() == ' ' || slot.front() == '.' ||
            slot.back() == ' ' || slot.back() == '.' || IsReservedName(slot))
        {
            return false;
        }
        return std::none_of(slot.begin(), slot.end(),
                            [](unsigned char symbol)
                            {
                                return symbol < ' ' ||
                                    std::string(FORBIDDEN).find(static_cast<char>(symbol)) != std::string::npos;
                            });
    }

    bool CSaveStore::Write(const SSaveSlot& slot, const std::string& state, std::string& outError) const
    {
        const nlohmann::json header = { { "format", SAVE_FORMAT },
                                        { "version", SAVE_VERSION },
                                        { "description", slot.m_Description },
                                        { "scene", slot.m_SceneName },
                                        { "time", slot.m_Time } };
        std::error_code error;
        fs::create_directories(m_Directory, error);
        const fs::path filePath = GetFilePath(slot.m_Name);
        fs::path temporaryPath = filePath;
        temporaryPath += ".tmp";
        {
            std::ofstream file(temporaryPath, std::ios::binary | std::ios::trunc);
            file << header.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) << '\n' << state;
            file.close();
            if (!file)
            {
                fs::remove(temporaryPath, error);
                outError = "cannot write to '" + m_Directory.generic_string() + "'";
                return false;
            }
        }
        fs::rename(temporaryPath, filePath, error);
        if (error)
        {
            outError = "cannot replace '" + filePath.generic_string() + "'";
            fs::remove(temporaryPath, error);
            return false;
        }
        return true;
    }

    bool CSaveStore::Read(const std::string& slot, SSaveSlot& outSlot, std::string* pOutState,
                          std::string& outError) const
    {
        std::ifstream file;
        if (IsValidSlot(slot))
        {
            file.open(GetFilePath(slot), std::ios::binary);
        }
        if (!file.is_open())
        {
            outError = "there is no such save";
            return false;
        }
        if (!ReadHeader(file, outSlot, outError))
        {
            return false;
        }
        outSlot.m_Name = slot;
        if (pOutState)
        {
            pOutState->assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
        }
        return true;
    }

    bool CSaveStore::Exists(const std::string& slot) const
    {
        std::error_code error;
        return IsValidSlot(slot) && fs::is_regular_file(GetFilePath(slot), error);
    }

    bool CSaveStore::Delete(const std::string& slot) const
    {
        std::error_code error;
        return Exists(slot) && fs::remove(GetFilePath(slot), error);
    }

    std::vector<SSaveSlot> CSaveStore::GetSlots() const
    {
        std::vector<SSaveSlot> vSlots;
        std::error_code error;
        for (fs::directory_iterator it(m_Directory, error); !error && it != fs::directory_iterator();
             it.increment(error))
        {
            SSaveSlot slot;
            std::string readError;
            const std::u8string name = it->path().stem().u8string();
            if (it->path().extension() == SAVE_EXTENSION &&
                Read(std::string(name.begin(), name.end()), slot, nullptr, readError))
            {
                vSlots.push_back(std::move(slot));
            }
        }
        std::sort(vSlots.begin(), vSlots.end(),
                  [](const SSaveSlot& first, const SSaveSlot& second)
                  {
                      return first.m_Time != second.m_Time ? first.m_Time > second.m_Time
                                                           : first.m_Name < second.m_Name;
                  });
        return vSlots;
    }

    fs::path CSaveStore::GetFilePath(const std::string& slot) const
    {
        const std::string fileName = slot + SAVE_EXTENSION;
        return m_Directory / std::u8string(fileName.begin(), fileName.end());
    }
} // quark::script
