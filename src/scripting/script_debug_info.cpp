#include "scripting/script_debug_info.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <utility>

#if defined(__GNUC__) || defined(__clang__)
#include <cxxabi.h>
#endif

namespace fs = std::filesystem;

namespace quark::script
{
    namespace
    {
        constexpr std::uint64_t FORM_BLOCK = 0x09;
        constexpr std::uint64_t FORM_DATA1 = 0x0b;
        constexpr std::uint64_t FORM_DATA2 = 0x05;
        constexpr std::uint64_t FORM_DATA4 = 0x06;
        constexpr std::uint64_t FORM_DATA8 = 0x07;
        constexpr std::uint64_t FORM_DATA16 = 0x1e;
        constexpr std::uint64_t FORM_STRING = 0x08;
        constexpr std::uint64_t FORM_STRP = 0x0e;
        constexpr std::uint64_t FORM_UDATA = 0x0f;
        constexpr std::uint64_t FORM_LINE_STRP = 0x1f;
        constexpr std::uint64_t CONTENT_PATH = 1;
        constexpr std::uint64_t CONTENT_DIRECTORY = 2;

        constexpr std::uint8_t OPCODE_EXTENDED = 0;
        constexpr std::uint8_t OPCODE_COPY = 1;
        constexpr std::uint8_t OPCODE_ADVANCE_PC = 2;
        constexpr std::uint8_t OPCODE_ADVANCE_LINE = 3;
        constexpr std::uint8_t OPCODE_SET_FILE = 4;
        constexpr std::uint8_t OPCODE_CONST_ADD_PC = 8;
        constexpr std::uint8_t OPCODE_FIXED_ADVANCE_PC = 9;
        constexpr std::uint8_t EXTENDED_END_SEQUENCE = 1;
        constexpr std::uint8_t EXTENDED_SET_ADDRESS = 2;

        constexpr size_t PE_SECTION_SIZE = 40;
        constexpr size_t PE_SYMBOL_SIZE = 18;
        constexpr size_t MAX_ENTRY_FORMATS = 16;
        constexpr size_t MAX_TABLE_ENTRIES = 1u << 20;

        class CByteReader
        {
        public:
            CByteReader(const std::uint8_t* pData, size_t size, size_t position = 0)
                : m_pData(pData), m_Size(size), m_Position(std::min(position, size)), m_Failed(position > size)
            {
            }

            template <typename TValue> TValue Read()
            {
                TValue value{};
                if (m_Size - m_Position < sizeof(TValue))
                {
                    m_Failed = true;
                    m_Position = m_Size;
                    return value;
                }
                std::memcpy(&value, m_pData + m_Position, sizeof(TValue));
                m_Position += sizeof(TValue);
                return value;
            }

            std::uint64_t ReadUleb()
            {
                std::uint64_t value = 0;
                int shift = 0;
                while (!m_Failed)
                {
                    const std::uint8_t byte = Read<std::uint8_t>();
                    if (shift < 64)
                    {
                        value |= static_cast<std::uint64_t>(byte & 0x7fu) << shift;
                    }
                    shift += 7;
                    if ((byte & 0x80u) == 0)
                    {
                        break;
                    }
                }
                return value;
            }

            std::int64_t ReadSleb()
            {
                std::uint64_t value = 0;
                int shift = 0;
                std::uint8_t byte = 0;
                do
                {
                    byte = Read<std::uint8_t>();
                    if (shift < 64)
                    {
                        value |= static_cast<std::uint64_t>(byte & 0x7fu) << shift;
                    }
                    shift += 7;
                }
                while (!m_Failed && (byte & 0x80u) != 0);
                if (shift < 64 && (byte & 0x40u) != 0)
                {
                    value |= ~std::uint64_t{ 0 } << shift;
                }
                return static_cast<std::int64_t>(value);
            }

            std::uint64_t ReadOffset(bool is64Bit)
            {
                return is64Bit ? Read<std::uint64_t>() : Read<std::uint32_t>();
            }

            std::string ReadString()
            {
                const std::uint8_t* pStart = m_pData + m_Position;
                const void* pEnd = std::memchr(pStart, 0, m_Size - m_Position);
                if (!pEnd)
                {
                    m_Failed = true;
                    m_Position = m_Size;
                    return {};
                }
                const size_t length = static_cast<size_t>(static_cast<const std::uint8_t*>(pEnd) - pStart);
                m_Position += length + 1;
                return std::string(reinterpret_cast<const char*>(pStart), length);
            }

            void Skip(std::uint64_t count)
            {
                if (count > m_Size - m_Position)
                {
                    m_Failed = true;
                    m_Position = m_Size;
                    return;
                }
                m_Position += static_cast<size_t>(count);
            }

            size_t GetPosition() const
            {
                return m_Position;
            }

            bool HasFailed() const
            {
                return m_Failed;
            }

        private:
            const std::uint8_t* m_pData = nullptr;
            size_t m_Size = 0;
            size_t m_Position = 0;
            bool m_Failed = false;
        };

        struct SLineEntry
        {
            std::string m_Path;
            std::uint64_t m_Directory = 0;
        };

        std::string ReadTableString(const std::uint8_t* pData, size_t size, std::uint64_t offset)
        {
            if (!pData || offset >= size)
            {
                return {};
            }
            CByteReader reader(pData, size, static_cast<size_t>(offset));
            return reader.ReadString();
        }

        std::string DemangleSymbol(const std::string& name)
        {
#if defined(__GNUC__) || defined(__clang__)
            int status = -1;
            char* pDemangled = abi::__cxa_demangle(name.c_str(), nullptr, nullptr, &status);
            if (pDemangled)
            {
                std::string result = status == 0 ? pDemangled : name;
                std::free(pDemangled);
                return result;
            }
#endif
            return name;
        }

        std::string SimplifyCoroutineName(const std::string& name)
        {
            const size_t frame = name.find(".Frame*)");
            const size_t arguments = name.find('(');
            return frame == std::string::npos || arguments > frame ? name : name.substr(0, arguments) + "()";
        }

        std::string ToLower(std::string text)
        {
            std::transform(text.begin(), text.end(), text.begin(),
                           [](unsigned char character)
                           {
                               return static_cast<char>(std::tolower(character));
                           });
            return text;
        }

        std::string JoinPath(const std::string& directory, const std::string& file)
        {
            const fs::path filePath(file);
            if (directory.empty() || filePath.is_absolute())
            {
                return filePath.lexically_normal().generic_string();
            }
            return (fs::path(directory) / filePath).lexically_normal().generic_string();
        }
    } // anonymous

    CScriptDebugInfo::CScriptDebugInfo(std::string imagePath, std::string fallbackPath, std::string sourceRoot)
        : m_ImagePath(std::move(imagePath)), m_FallbackPath(std::move(fallbackPath)),
          m_SourceRoot(ToLower(fs::path(sourceRoot).lexically_normal().generic_string()))
    {
        std::error_code error;
        m_FallbackTime = fs::last_write_time(m_FallbackPath, error);
    }

    bool CScriptDebugInfo::IsProjectFile(const std::string& file) const
    {
        return !m_SourceRoot.empty() && ToLower(file.substr(0, m_SourceRoot.size())) == m_SourceRoot;
    }

    bool CScriptDebugInfo::Resolve(std::uint64_t imageOffset, SScriptStackFrame& outFrame)
    {
        Load();
        std::uint64_t functionStart = imageOffset;
        const auto symbol = std::upper_bound(m_vSymbols.begin(), m_vSymbols.end(), imageOffset,
                                             [](std::uint64_t address, const SSymbol& candidate)
                                             {
                                                 return address < candidate.m_Address;
                                             });
        if (symbol != m_vSymbols.begin())
        {
            outFrame.m_Function = SimplifyCoroutineName(DemangleSymbol(std::prev(symbol)->m_Name));
            functionStart = std::prev(symbol)->m_Address;
        }
        const auto row = std::upper_bound(m_vRows.begin(), m_vRows.end(), imageOffset,
                                          [](std::uint64_t address, const SLineRow& candidate)
                                          {
                                              return address < candidate.m_Address;
                                          });
        if (row != m_vRows.begin())
        {
            auto match = std::prev(row);
            if (match->m_EndSequence || match->m_File >= m_vFiles.size())
            {
                return !outFrame.m_Function.empty();
            }
            for (auto caller = match; caller->m_Address >= functionStart && !caller->m_EndSequence; --caller)
            {
                if (caller->m_File < m_vFiles.size() && caller->m_Line > 0 && IsProjectFile(m_vFiles[caller->m_File]))
                {
                    match = caller;
                    break;
                }
                if (caller == m_vRows.begin())
                {
                    break;
                }
            }
            outFrame.m_File = m_vFiles[match->m_File];
            outFrame.m_Line = static_cast<int>(match->m_Line);
            outFrame.m_IsProjectCode = IsProjectFile(outFrame.m_File);
        }
        return !outFrame.m_Function.empty() || outFrame.m_Line > 0;
    }

    void CScriptDebugInfo::Load()
    {
        if (m_Loaded)
        {
            return;
        }
        m_Loaded = true;

        std::error_code error;
        fs::path path(m_ImagePath);
        if (!fs::is_regular_file(path, error))
        {
            path = m_FallbackPath;
            const fs::file_time_type writeTime = fs::last_write_time(path, error);
            if (error || writeTime != m_FallbackTime)
            {
                return;
            }
        }
        std::ifstream file(path, std::ios::binary);
        std::vector<std::uint8_t> vImage((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        SImage image;
        if (!LoadPe(vImage, image) && !LoadElf(vImage, image))
        {
            return;
        }
        ReadLinePrograms(image);
        std::stable_sort(m_vSymbols.begin(), m_vSymbols.end(),
                         [](const SSymbol& first, const SSymbol& second)
                         {
                             return first.m_Address < second.m_Address;
                         });
        std::stable_sort(m_vRows.begin(), m_vRows.end(),
                         [](const SLineRow& first, const SLineRow& second)
                         {
                             if (first.m_Address != second.m_Address)
                             {
                                 return first.m_Address < second.m_Address;
                             }
                             return first.m_EndSequence && !second.m_EndSequence;
                         });
    }

    bool CScriptDebugInfo::LoadPe(const std::vector<std::uint8_t>& vImage, SImage& outImage)
    {
        CByteReader header(vImage.data(), vImage.size());
        if (header.Read<std::uint16_t>() != 0x5a4d)
        {
            return false;
        }
        header.Skip(0x3a);
        const std::uint32_t peOffset = header.Read<std::uint32_t>();
        CByteReader reader(vImage.data(), vImage.size(), peOffset);
        if (reader.Read<std::uint32_t>() != 0x00004550)
        {
            return false;
        }
        reader.Skip(2);
        const std::uint16_t sectionCount = reader.Read<std::uint16_t>();
        reader.Skip(4);
        const std::uint32_t symbolOffset = reader.Read<std::uint32_t>();
        const std::uint32_t symbolCount = reader.Read<std::uint32_t>();
        const std::uint16_t optionalSize = reader.Read<std::uint16_t>();
        reader.Skip(2);
        const size_t optionalOffset = reader.GetPosition();
        if (reader.Read<std::uint16_t>() != 0x20b)
        {
            return false;
        }
        reader.Skip(22);
        outImage.m_Base = reader.Read<std::uint64_t>();
        if (reader.HasFailed())
        {
            return false;
        }

        const size_t stringTable = symbolOffset + static_cast<size_t>(symbolCount) * PE_SYMBOL_SIZE;
        std::vector<std::uint32_t> vSectionAddresses;
        for (std::uint16_t section = 0; section < sectionCount; ++section)
        {
            const size_t sectionOffset = optionalOffset + optionalSize + section * PE_SECTION_SIZE;
            CByteReader sectionReader(vImage.data(), vImage.size(), sectionOffset);
            char aName[9] = {};
            for (int i = 0; i < 8; ++i)
            {
                aName[i] = sectionReader.Read<char>();
            }
            const std::uint32_t virtualSize = sectionReader.Read<std::uint32_t>();
            vSectionAddresses.push_back(sectionReader.Read<std::uint32_t>());
            const std::uint32_t rawSize = sectionReader.Read<std::uint32_t>();
            const std::uint32_t rawOffset = sectionReader.Read<std::uint32_t>();
            if (sectionReader.HasFailed() || rawOffset > vImage.size() || rawSize > vImage.size() - rawOffset)
            {
                continue;
            }
            std::string name = aName;
            if (aName[0] == '/' && symbolOffset != 0)
            {
                name = ReadTableString(vImage.data(), vImage.size(),
                                       stringTable + static_cast<size_t>(std::strtoul(aName + 1, nullptr, 10)));
            }
            const SSection data = { vImage.data() + rawOffset, std::min(rawSize, virtualSize) };
            if (name == ".debug_line")
            {
                outImage.m_Line = data;
            }
            else if (name == ".debug_line_str")
            {
                outImage.m_LineStrings = data;
            }
            else if (name == ".debug_str")
            {
                outImage.m_Strings = data;
            }
        }

        for (std::uint32_t index = 0; symbolOffset != 0 && index < symbolCount; ++index)
        {
            const size_t entryOffset = symbolOffset + static_cast<size_t>(index) * PE_SYMBOL_SIZE;
            CByteReader symbolReader(vImage.data(), vImage.size(), entryOffset);
            char aName[9] = {};
            for (int i = 0; i < 8; ++i)
            {
                aName[i] = symbolReader.Read<char>();
            }
            const std::uint32_t value = symbolReader.Read<std::uint32_t>();
            const std::int16_t section = symbolReader.Read<std::int16_t>();
            const std::uint16_t type = symbolReader.Read<std::uint16_t>();
            symbolReader.Skip(1);
            index += symbolReader.Read<std::uint8_t>();
            constexpr std::uint16_t FUNCTION_TYPE = 0x20;
            if (symbolReader.HasFailed() || type != FUNCTION_TYPE || section <= 0 ||
                static_cast<size_t>(section) > vSectionAddresses.size())
            {
                continue;
            }
            std::string name = aName;
            std::uint32_t inlineMarker = 0;
            std::memcpy(&inlineMarker, aName, sizeof(inlineMarker));
            if (inlineMarker == 0)
            {
                std::uint32_t nameOffset = 0;
                std::memcpy(&nameOffset, aName + 4, sizeof(nameOffset));
                name = ReadTableString(vImage.data(), vImage.size(), stringTable + nameOffset);
            }
            m_vSymbols.push_back({ vSectionAddresses[static_cast<size_t>(section) - 1] + value, std::move(name) });
        }
        return true;
    }

    bool CScriptDebugInfo::LoadElf(const std::vector<std::uint8_t>& vImage, SImage& outImage)
    {
        CByteReader header(vImage.data(), vImage.size());
        const std::uint32_t magic = header.Read<std::uint32_t>();
        const std::uint8_t fileClass = header.Read<std::uint8_t>();
        const std::uint8_t encoding = header.Read<std::uint8_t>();
        if (magic != 0x464c457f || fileClass != 2 || encoding != 1)
        {
            return false;
        }
        header.Skip(34);
        const std::uint64_t sectionTable = header.Read<std::uint64_t>();
        header.Skip(10);
        const std::uint16_t sectionSize = header.Read<std::uint16_t>();
        const std::uint16_t sectionCount = header.Read<std::uint16_t>();
        const std::uint16_t nameSection = header.Read<std::uint16_t>();
        if (header.HasFailed() || nameSection >= sectionCount)
        {
            return false;
        }

        struct SElfSection
        {
            std::uint32_t m_Name = 0;
            std::uint32_t m_Type = 0;
            std::uint32_t m_Link = 0;
            SSection m_Data;
        };
        std::vector<SElfSection> vSections;
        for (std::uint16_t index = 0; index < sectionCount; ++index)
        {
            CByteReader reader(vImage.data(), vImage.size(),
                               static_cast<size_t>(sectionTable) + static_cast<size_t>(index) * sectionSize);
            SElfSection section;
            section.m_Name = reader.Read<std::uint32_t>();
            section.m_Type = reader.Read<std::uint32_t>();
            reader.Skip(16);
            const std::uint64_t offset = reader.Read<std::uint64_t>();
            const std::uint64_t size = reader.Read<std::uint64_t>();
            section.m_Link = reader.Read<std::uint32_t>();
            constexpr std::uint32_t NO_DATA = 8;
            if (!reader.HasFailed() && section.m_Type != NO_DATA && offset <= vImage.size() &&
                size <= vImage.size() - offset)
            {
                section.m_Data = { vImage.data() + offset, static_cast<size_t>(size) };
            }
            vSections.push_back(section);
        }

        const SSection names = vSections[nameSection].m_Data;
        const SElfSection* pSymbols = nullptr;
        for (const SElfSection& section : vSections)
        {
            const std::string name = ReadTableString(names.m_pData, names.m_Size, section.m_Name);
            if (name == ".debug_line")
            {
                outImage.m_Line = section.m_Data;
            }
            else if (name == ".debug_line_str")
            {
                outImage.m_LineStrings = section.m_Data;
            }
            else if (name == ".debug_str")
            {
                outImage.m_Strings = section.m_Data;
            }
            else if (name == ".symtab" || (name == ".dynsym" && !pSymbols))
            {
                pSymbols = &section;
            }
        }
        if (!pSymbols || pSymbols->m_Link >= vSections.size())
        {
            return true;
        }

        const SSection symbolNames = vSections[pSymbols->m_Link].m_Data;
        constexpr size_t ELF_SYMBOL_SIZE = 24;
        for (size_t offset = 0; offset + ELF_SYMBOL_SIZE <= pSymbols->m_Data.m_Size; offset += ELF_SYMBOL_SIZE)
        {
            CByteReader reader(pSymbols->m_Data.m_pData, pSymbols->m_Data.m_Size, offset);
            const std::uint32_t name = reader.Read<std::uint32_t>();
            const std::uint8_t info = reader.Read<std::uint8_t>();
            reader.Skip(1);
            const std::uint16_t section = reader.Read<std::uint16_t>();
            const std::uint64_t address = reader.Read<std::uint64_t>();
            constexpr std::uint8_t FUNCTION_TYPE = 2;
            if ((info & 0x0fu) == FUNCTION_TYPE && section != 0)
            {
                m_vSymbols.push_back({ address, ReadTableString(symbolNames.m_pData, symbolNames.m_Size, name) });
            }
        }
        return true;
    }

    void CScriptDebugInfo::ReadLinePrograms(const SImage& image)
    {
        size_t offset = 0;
        while (image.m_Line.m_pData && offset < image.m_Line.m_Size)
        {
            const size_t next = ReadLineProgram(image, offset);
            if (next <= offset)
            {
                return;
            }
            offset = next;
        }
    }

    size_t CScriptDebugInfo::ReadLineProgram(const SImage& image, size_t offset)
    {
        CByteReader unit(image.m_Line.m_pData, image.m_Line.m_Size, offset);
        std::uint64_t length = unit.Read<std::uint32_t>();
        const bool is64Bit = length == 0xffffffffu;
        if (is64Bit)
        {
            length = unit.Read<std::uint64_t>();
        }
        if (unit.HasFailed() || length == 0 || length > image.m_Line.m_Size - unit.GetPosition())
        {
            return 0;
        }
        const size_t unitEnd = unit.GetPosition() + static_cast<size_t>(length);
        CByteReader reader(image.m_Line.m_pData, unitEnd, unit.GetPosition());
        const std::uint16_t version = reader.Read<std::uint16_t>();
        if (version < 2 || version > 5)
        {
            return unitEnd;
        }
        if (version >= 5)
        {
            reader.Skip(2);
        }
        const std::uint64_t headerLength = reader.ReadOffset(is64Bit);
        const size_t programStart = reader.GetPosition() + static_cast<size_t>(headerLength);
        const std::uint8_t minInstructionLength = reader.Read<std::uint8_t>();
        if (version >= 4)
        {
            reader.Skip(1);
        }
        reader.Skip(1);
        const int lineBase = reader.Read<std::int8_t>();
        const std::uint8_t lineRange = reader.Read<std::uint8_t>();
        const std::uint8_t opcodeBase = reader.Read<std::uint8_t>();
        std::vector<std::uint8_t> vOperandCounts(1, 0);
        for (int opcode = 1; opcode < opcodeBase; ++opcode)
        {
            vOperandCounts.push_back(reader.Read<std::uint8_t>());
        }
        if (reader.HasFailed() || lineRange == 0 || opcodeBase == 0)
        {
            return unitEnd;
        }

        const auto readEntries = [&](std::vector<SLineEntry>& vEntries)
        {
            std::vector<std::pair<std::uint64_t, std::uint64_t>> vFormats;
            const std::uint8_t formatCount = reader.Read<std::uint8_t>();
            for (std::uint8_t index = 0; index < formatCount && vFormats.size() < MAX_ENTRY_FORMATS; ++index)
            {
                const std::uint64_t content = reader.ReadUleb();
                vFormats.push_back({ content, reader.ReadUleb() });
            }
            const std::uint64_t entryCount = reader.ReadUleb();
            for (std::uint64_t index = 0; index < entryCount && index < MAX_TABLE_ENTRIES && !reader.HasFailed();
                 ++index)
            {
                SLineEntry entry;
                for (const auto& [content, form] : vFormats)
                {
                    std::string text;
                    std::uint64_t number = 0;
                    switch (form)
                    {
                        case FORM_STRING:
                            text = reader.ReadString();
                            break;
                        case FORM_LINE_STRP:
                            text = ReadTableString(image.m_LineStrings.m_pData, image.m_LineStrings.m_Size,
                                                   reader.ReadOffset(is64Bit));
                            break;
                        case FORM_STRP:
                            text = ReadTableString(image.m_Strings.m_pData, image.m_Strings.m_Size,
                                                   reader.ReadOffset(is64Bit));
                            break;
                        case FORM_UDATA:
                            number = reader.ReadUleb();
                            break;
                        case FORM_DATA1:
                            number = reader.Read<std::uint8_t>();
                            break;
                        case FORM_DATA2:
                            number = reader.Read<std::uint16_t>();
                            break;
                        case FORM_DATA4:
                            number = reader.Read<std::uint32_t>();
                            break;
                        case FORM_DATA8:
                            number = reader.Read<std::uint64_t>();
                            break;
                        case FORM_DATA16:
                            reader.Skip(16);
                            break;
                        case FORM_BLOCK:
                            reader.Skip(reader.ReadUleb());
                            break;
                        default:
                            return false;
                    }
                    if (content == CONTENT_PATH)
                    {
                        entry.m_Path = std::move(text);
                    }
                    else if (content == CONTENT_DIRECTORY)
                    {
                        entry.m_Directory = number;
                    }
                }
                vEntries.push_back(std::move(entry));
            }
            return !reader.HasFailed();
        };

        std::vector<SLineEntry> vDirectories;
        std::vector<SLineEntry> vEntries;
        if (version >= 5)
        {
            if (!readEntries(vDirectories) || !readEntries(vEntries))
            {
                return unitEnd;
            }
        }
        else
        {
            vDirectories.push_back({});
            vEntries.push_back({});
            for (std::string directory = reader.ReadString(); !directory.empty(); directory = reader.ReadString())
            {
                vDirectories.push_back({ std::move(directory), 0 });
            }
            for (std::string file = reader.ReadString(); !file.empty(); file = reader.ReadString())
            {
                const std::uint64_t directory = reader.ReadUleb();
                reader.ReadUleb();
                reader.ReadUleb();
                vEntries.push_back({ std::move(file), directory });
            }
        }

        const std::uint32_t firstFile = static_cast<std::uint32_t>(m_vFiles.size());
        for (const SLineEntry& entry : vEntries)
        {
            const std::string directory =
                entry.m_Directory < vDirectories.size() ? vDirectories[entry.m_Directory].m_Path : std::string();
            m_vFiles.push_back(JoinPath(directory, entry.m_Path));
        }

        CByteReader program(image.m_Line.m_pData, unitEnd, programStart);
        SLineRow row;
        row.m_File = 1;
        row.m_Line = 1;
        bool isDiscarded = true;
        const auto emitRow = [&](bool endSequence)
        {
            if (!isDiscarded)
            {
                m_vRows.push_back({ row.m_Address - image.m_Base, firstFile + row.m_File, row.m_Line, endSequence });
            }
        };
        while (program.GetPosition() < unitEnd && !program.HasFailed())
        {
            const std::uint8_t opcode = program.Read<std::uint8_t>();
            if (opcode >= opcodeBase)
            {
                const int adjusted = opcode - opcodeBase;
                row.m_Address += static_cast<std::uint64_t>(adjusted / lineRange) * minInstructionLength;
                row.m_Line = static_cast<std::uint32_t>(static_cast<int>(row.m_Line) + lineBase + adjusted % lineRange);
                emitRow(false);
                continue;
            }
            switch (opcode)
            {
                case OPCODE_EXTENDED:
                {
                    const std::uint64_t size = program.ReadUleb();
                    if (size == 0)
                    {
                        break;
                    }
                    const std::uint8_t extended = program.Read<std::uint8_t>();
                    if (extended == EXTENDED_SET_ADDRESS && size == 9)
                    {
                        row.m_Address = program.Read<std::uint64_t>();
                        isDiscarded = row.m_Address <= image.m_Base;
                        break;
                    }
                    if (extended == EXTENDED_END_SEQUENCE)
                    {
                        emitRow(true);
                        row = {};
                        row.m_File = 1;
                        row.m_Line = 1;
                        isDiscarded = true;
                    }
                    program.Skip(size - 1);
                    break;
                }
                case OPCODE_COPY:
                    emitRow(false);
                    break;
                case OPCODE_ADVANCE_PC:
                    row.m_Address += program.ReadUleb() * minInstructionLength;
                    break;
                case OPCODE_ADVANCE_LINE:
                    row.m_Line = static_cast<std::uint32_t>(static_cast<std::int64_t>(row.m_Line) + program.ReadSleb());
                    break;
                case OPCODE_SET_FILE:
                    row.m_File = static_cast<std::uint32_t>(program.ReadUleb());
                    break;
                case OPCODE_CONST_ADD_PC:
                    row.m_Address += static_cast<std::uint64_t>((255 - opcodeBase) / lineRange) * minInstructionLength;
                    break;
                case OPCODE_FIXED_ADVANCE_PC:
                    row.m_Address += program.Read<std::uint16_t>();
                    break;
                default:
                    for (std::uint8_t operand = 0; operand < vOperandCounts[opcode]; ++operand)
                    {
                        program.ReadUleb();
                    }
                    break;
            }
        }
        return unitEnd;
    }

    CScriptStackTrace::CScriptStackTrace(std::shared_ptr<CScriptDebugInfo> pDebugInfo,
                                         std::vector<std::uint64_t> vOffsets)
        : m_pDebugInfo(std::move(pDebugInfo)), m_vOffsets(std::move(vOffsets))
    {
    }

    void CScriptStackTrace::SetCallSite(const std::string& file, int line)
    {
        m_CallSiteFile = std::filesystem::path(file).filename().string();
        m_CallSiteLine = line;
    }

    const std::vector<SScriptStackFrame>& CScriptStackTrace::GetFrames()
    {
        if (!m_Resolved)
        {
            m_Resolved = true;
            for (const std::uint64_t offset : m_vOffsets)
            {
                SScriptStackFrame frame;
                if (m_pDebugInfo && m_pDebugInfo->Resolve(offset, frame))
                {
                    m_vFrames.push_back(std::move(frame));
                }
            }
            const bool hasProjectCode = std::any_of(m_vFrames.begin(), m_vFrames.end(),
                                                    [](const SScriptStackFrame& frame)
                                                    {
                                                        return frame.m_IsProjectCode;
                                                    });
            if (hasProjectCode)
            {
                std::erase_if(m_vFrames,
                              [](const SScriptStackFrame& frame)
                              {
                                  return !frame.m_IsProjectCode;
                              });
            }
            if (m_CallSiteLine > 0 && !m_vFrames.empty() &&
                std::filesystem::path(m_vFrames.front().m_File).filename().string() == m_CallSiteFile)
            {
                m_vFrames.front().m_Line = m_CallSiteLine;
            }
            m_pDebugInfo.reset();
        }
        return m_vFrames;
    }

    std::string CScriptStackTrace::Format()
    {
        std::string text;
        for (const SScriptStackFrame& frame : GetFrames())
        {
            text += text.empty() ? "" : "\n";
            text += "  at " + (frame.m_Function.empty() ? std::string("<unknown>") : frame.m_Function);
            if (frame.m_Line > 0)
            {
                text += " (" + frame.m_File + ":" + std::to_string(frame.m_Line) + ")";
            }
        }
        return text;
    }
} // quark::script
