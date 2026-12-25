#ifndef __SCRIPTING_SAVE_STORE_H__
#define __SCRIPTING_SAVE_STORE_H__

#include "QuarkEngine/SDK.h"

#include <filesystem>
#include <string>
#include <vector>

namespace quark::script
{
    class CSaveStore
    {
    public:
        explicit CSaveStore(std::filesystem::path directory);

        static bool IsValidSlot(const std::string& slot);

        bool Write(const SSaveSlot& slot, const std::string& state, std::string& outError) const;
        bool Read(const std::string& slot, SSaveSlot& outSlot, std::string* pOutState, std::string& outError) const;
        bool Exists(const std::string& slot) const;
        bool Delete(const std::string& slot) const;
        std::vector<SSaveSlot> GetSlots() const;

    private:
        std::filesystem::path GetFilePath(const std::string& slot) const;

        std::filesystem::path m_Directory;
    };
} // quark::script

#endif // __SCRIPTING_SAVE_STORE_H__
