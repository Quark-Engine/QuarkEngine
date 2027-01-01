#include "editor/apk_archive.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <limits>
#include <unordered_set>

namespace fs = std::filesystem;

namespace
{
    constexpr std::uint32_t LOCAL_HEADER_SIGNATURE = 0x04034b50u;
    constexpr std::uint32_t CENTRAL_HEADER_SIGNATURE = 0x02014b50u;
    constexpr std::uint32_t END_SIGNATURE = 0x06054b50u;
    constexpr std::uint16_t DATA_DESCRIPTOR_FLAG = 0x0008u;
    constexpr std::uint16_t DOS_DATE_1980 = 0x0021u;
    constexpr size_t END_RECORD_SIZE = 22;
    constexpr size_t MAX_COMMENT_SIZE = 0xffff;

    struct SZipEntry
    {
        std::string m_Name;
        std::uint16_t m_Version = 20;
        std::uint16_t m_Flags = 0;
        std::uint16_t m_Method = 0;
        std::uint16_t m_Time = 0;
        std::uint16_t m_Date = DOS_DATE_1980;
        std::uint32_t m_Crc = 0;
        std::uint32_t m_CompressedSize = 0;
        std::uint32_t m_Size = 0;
        std::uint32_t m_Offset = 0;
    };

    constexpr std::array<std::uint32_t, 256> MakeCrcTable()
    {
        std::array<std::uint32_t, 256> aTable{};
        for (std::uint32_t i = 0; i < 256; ++i)
        {
            std::uint32_t value = i;
            for (int bit = 0; bit < 8; ++bit)
            {
                value = (value & 1u) != 0 ? 0xedb88320u ^ (value >> 1) : value >> 1;
            }
            aTable[i] = value;
        }
        return aTable;
    }

    constexpr std::array<std::uint32_t, 256> CRC_TABLE = MakeCrcTable();

    std::uint16_t Read16(const std::vector<unsigned char>& vData, size_t offset)
    {
        return static_cast<std::uint16_t>(vData[offset] | (vData[offset + 1] << 8));
    }

    std::uint32_t Read32(const std::vector<unsigned char>& vData, size_t offset)
    {
        return static_cast<std::uint32_t>(vData[offset]) | (static_cast<std::uint32_t>(vData[offset + 1]) << 8) |
            (static_cast<std::uint32_t>(vData[offset + 2]) << 16) |
            (static_cast<std::uint32_t>(vData[offset + 3]) << 24);
    }

    void Write16(std::vector<unsigned char>& vOut, std::uint16_t value)
    {
        vOut.push_back(static_cast<unsigned char>(value & 0xffu));
        vOut.push_back(static_cast<unsigned char>(value >> 8));
    }

    void Write32(std::vector<unsigned char>& vOut, std::uint32_t value)
    {
        Write16(vOut, static_cast<std::uint16_t>(value & 0xffffu));
        Write16(vOut, static_cast<std::uint16_t>(value >> 16));
    }

    bool ReadFile(const fs::path& path, std::vector<unsigned char>& vData)
    {
        std::ifstream file(path, std::ios::binary);
        if (!file)
        {
            return false;
        }
        vData.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
        return !file.bad();
    }

    void WriteLocalHeader(std::vector<unsigned char>& vOut, const SZipEntry& entry)
    {
        Write32(vOut, LOCAL_HEADER_SIGNATURE);
        Write16(vOut, entry.m_Version);
        Write16(vOut, entry.m_Flags);
        Write16(vOut, entry.m_Method);
        Write16(vOut, entry.m_Time);
        Write16(vOut, entry.m_Date);
        Write32(vOut, entry.m_Crc);
        Write32(vOut, entry.m_CompressedSize);
        Write32(vOut, entry.m_Size);
        Write16(vOut, static_cast<std::uint16_t>(entry.m_Name.size()));
        Write16(vOut, 0);
        vOut.insert(vOut.end(), entry.m_Name.begin(), entry.m_Name.end());
    }

    void WriteCentralHeader(std::vector<unsigned char>& vOut, const SZipEntry& entry)
    {
        Write32(vOut, CENTRAL_HEADER_SIGNATURE);
        Write16(vOut, entry.m_Version);
        Write16(vOut, entry.m_Version);
        Write16(vOut, entry.m_Flags);
        Write16(vOut, entry.m_Method);
        Write16(vOut, entry.m_Time);
        Write16(vOut, entry.m_Date);
        Write32(vOut, entry.m_Crc);
        Write32(vOut, entry.m_CompressedSize);
        Write32(vOut, entry.m_Size);
        Write16(vOut, static_cast<std::uint16_t>(entry.m_Name.size()));
        Write16(vOut, 0);
        Write16(vOut, 0);
        Write16(vOut, 0);
        Write16(vOut, 0);
        Write32(vOut, 0);
        Write32(vOut, entry.m_Offset);
        vOut.insert(vOut.end(), entry.m_Name.begin(), entry.m_Name.end());
    }

    bool FitsZip32(size_t value)
    {
        return value < std::numeric_limits<std::uint32_t>::max();
    }
} // anonymous

std::uint32_t CApkArchive::Crc32(const std::vector<unsigned char>& vData)
{
    std::uint32_t crc = 0xffffffffu;
    for (const unsigned char value : vData)
    {
        crc = CRC_TABLE[(crc ^ value) & 0xffu] ^ (crc >> 8);
    }
    return crc ^ 0xffffffffu;
}

bool CApkArchive::AddFiles(const fs::path& inputPath, const std::vector<SApkEntry>& vEntries,
                           const fs::path& outputPath, std::string& errorMessage,
                           const std::unordered_map<std::string, std::string>& renames)
{
    std::vector<unsigned char> vInput;
    if (!ReadFile(inputPath, vInput) || vInput.size() < END_RECORD_SIZE)
    {
        errorMessage = "Failed to read the APK " + inputPath.string();
        return false;
    }

    size_t endOffset = std::string::npos;
    const size_t searchStart =
        vInput.size() > END_RECORD_SIZE + MAX_COMMENT_SIZE ? vInput.size() - END_RECORD_SIZE - MAX_COMMENT_SIZE : 0;
    for (size_t offset = vInput.size() - END_RECORD_SIZE + 1; offset-- > searchStart;)
    {
        if (Read32(vInput, offset) == END_SIGNATURE)
        {
            endOffset = offset;
            break;
        }
    }
    if (endOffset == std::string::npos)
    {
        errorMessage = "The APK produced by aapt2 is not a valid ZIP archive";
        return false;
    }

    std::unordered_set<std::string> addedNames;
    for (const SApkEntry& entry : vEntries)
    {
        addedNames.insert(entry.m_Name);
    }

    const std::uint16_t entryCount = Read16(vInput, endOffset + 10);
    size_t centralOffset = Read32(vInput, endOffset + 16);
    std::vector<unsigned char> vOutput;
    std::vector<SZipEntry> vWritten;
    for (std::uint16_t index = 0; index < entryCount; ++index)
    {
        if (centralOffset + 46 > vInput.size() || Read32(vInput, centralOffset) != CENTRAL_HEADER_SIGNATURE)
        {
            errorMessage = "The APK central directory is damaged";
            return false;
        }
        SZipEntry entry;
        entry.m_Version = Read16(vInput, centralOffset + 6);
        entry.m_Flags = static_cast<std::uint16_t>(Read16(vInput, centralOffset + 8) & ~DATA_DESCRIPTOR_FLAG);
        entry.m_Method = Read16(vInput, centralOffset + 10);
        entry.m_Time = Read16(vInput, centralOffset + 12);
        entry.m_Date = Read16(vInput, centralOffset + 14);
        entry.m_Crc = Read32(vInput, centralOffset + 16);
        entry.m_CompressedSize = Read32(vInput, centralOffset + 20);
        entry.m_Size = Read32(vInput, centralOffset + 24);
        const std::uint16_t nameLength = Read16(vInput, centralOffset + 28);
        const std::uint16_t extraLength = Read16(vInput, centralOffset + 30);
        const std::uint16_t commentLength = Read16(vInput, centralOffset + 32);
        const size_t localOffset = Read32(vInput, centralOffset + 42);
        if (centralOffset + 46 + nameLength > vInput.size() || localOffset + 30 > vInput.size())
        {
            errorMessage = "The APK central directory is damaged";
            return false;
        }
        entry.m_Name.assign(reinterpret_cast<const char*>(vInput.data() + centralOffset + 46), nameLength);
        std::replace(entry.m_Name.begin(), entry.m_Name.end(), '\\', '/');
        const auto renamed = renames.find(entry.m_Name);
        if (renamed != renames.end())
        {
            entry.m_Name = renamed->second;
        }
        centralOffset += 46 + static_cast<size_t>(nameLength) + extraLength + commentLength;
        if (addedNames.contains(entry.m_Name))
        {
            continue;
        }
        const size_t dataOffset =
            localOffset + 30 + Read16(vInput, localOffset + 26) + static_cast<size_t>(Read16(vInput, localOffset + 28));
        if (dataOffset + entry.m_CompressedSize > vInput.size())
        {
            errorMessage = "The APK entry " + entry.m_Name + " is damaged";
            return false;
        }
        entry.m_Offset = static_cast<std::uint32_t>(vOutput.size());
        WriteLocalHeader(vOutput, entry);
        vOutput.insert(vOutput.end(), vInput.begin() + static_cast<std::ptrdiff_t>(dataOffset),
                       vInput.begin() + static_cast<std::ptrdiff_t>(dataOffset + entry.m_CompressedSize));
        vWritten.push_back(std::move(entry));
    }
    vInput.clear();
    vInput.shrink_to_fit();

    for (const SApkEntry& source : vEntries)
    {
        std::vector<unsigned char> vData;
        if (!ReadFile(source.m_SourcePath, vData))
        {
            errorMessage = "Failed to read " + source.m_SourcePath.string();
            return false;
        }
        if (!FitsZip32(vData.size()) || !FitsZip32(vOutput.size()))
        {
            errorMessage = "The APK is larger than 4 GB, which is not supported";
            return false;
        }
        SZipEntry entry;
        entry.m_Name = source.m_Name;
        entry.m_Version = 10;
        entry.m_Crc = Crc32(vData);
        entry.m_CompressedSize = static_cast<std::uint32_t>(vData.size());
        entry.m_Size = entry.m_CompressedSize;
        entry.m_Offset = static_cast<std::uint32_t>(vOutput.size());
        WriteLocalHeader(vOutput, entry);
        vOutput.insert(vOutput.end(), vData.begin(), vData.end());
        vWritten.push_back(std::move(entry));
    }

    if (vWritten.size() > 0xffffu || !FitsZip32(vOutput.size()))
    {
        errorMessage = "The APK has too many files or is larger than 4 GB";
        return false;
    }
    const std::uint32_t directoryOffset = static_cast<std::uint32_t>(vOutput.size());
    for (const SZipEntry& entry : vWritten)
    {
        WriteCentralHeader(vOutput, entry);
    }
    const std::uint32_t directorySize = static_cast<std::uint32_t>(vOutput.size()) - directoryOffset;
    Write32(vOutput, END_SIGNATURE);
    Write16(vOutput, 0);
    Write16(vOutput, 0);
    Write16(vOutput, static_cast<std::uint16_t>(vWritten.size()));
    Write16(vOutput, static_cast<std::uint16_t>(vWritten.size()));
    Write32(vOutput, directorySize);
    Write32(vOutput, directoryOffset);
    Write16(vOutput, 0);

    std::ofstream output(outputPath, std::ios::binary | std::ios::trunc);
    output.write(reinterpret_cast<const char*>(vOutput.data()), static_cast<std::streamsize>(vOutput.size()));
    output.close();
    if (!output)
    {
        errorMessage = "Failed to write the APK " + outputPath.string();
        return false;
    }
    return true;
}
