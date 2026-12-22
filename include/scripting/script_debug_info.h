#ifndef __SCRIPTING_SCRIPT_DEBUG_INFO_H__
#define __SCRIPTING_SCRIPT_DEBUG_INFO_H__

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace quark::script
{
    struct SScriptStackFrame
    {
        std::string m_Function;
        std::string m_File;
        int m_Line = 0;
        bool m_IsProjectCode = false;
    };

    class CScriptDebugInfo
    {
    public:
        CScriptDebugInfo(std::string imagePath, std::string fallbackPath, std::string sourceRoot);

        bool Resolve(std::uint64_t imageOffset, SScriptStackFrame& outFrame);

    private:
        struct SLineRow
        {
            std::uint64_t m_Address = 0;
            std::uint32_t m_File = 0;
            std::uint32_t m_Line = 0;
            bool m_EndSequence = false;
        };

        struct SSymbol
        {
            std::uint64_t m_Address = 0;
            std::string m_Name;
        };

        struct SSection
        {
            const std::uint8_t* m_pData = nullptr;
            size_t m_Size = 0;
        };

        struct SImage
        {
            std::uint64_t m_Base = 0;
            SSection m_Line;
            SSection m_LineStrings;
            SSection m_Strings;
        };

        bool IsProjectFile(const std::string& file) const;
        void Load();
        bool LoadPe(const std::vector<std::uint8_t>& vImage, SImage& outImage);
        bool LoadElf(const std::vector<std::uint8_t>& vImage, SImage& outImage);
        void ReadLinePrograms(const SImage& image);
        size_t ReadLineProgram(const SImage& image, size_t offset);

        std::string m_ImagePath;
        std::string m_FallbackPath;
        std::string m_SourceRoot;
        std::filesystem::file_time_type m_FallbackTime{};
        bool m_Loaded = false;
        std::vector<SLineRow> m_vRows;
        std::vector<SSymbol> m_vSymbols;
        std::vector<std::string> m_vFiles;
    };

    class CScriptStackTrace
    {
    public:
        CScriptStackTrace(std::shared_ptr<CScriptDebugInfo> pDebugInfo, std::vector<std::uint64_t> vOffsets);

        void SetCallSite(const std::string& file, int line);
        const std::vector<SScriptStackFrame>& GetFrames();
        std::string Format();

    private:
        std::shared_ptr<CScriptDebugInfo> m_pDebugInfo;
        std::vector<std::uint64_t> m_vOffsets;
        std::vector<SScriptStackFrame> m_vFrames;
        std::string m_CallSiteFile;
        int m_CallSiteLine = 0;
        bool m_Resolved = false;
    };
} // quark::script

#endif // __SCRIPTING_SCRIPT_DEBUG_INFO_H__
