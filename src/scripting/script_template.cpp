#include "scripting/script_template.h"

#include <cctype>
#include <fstream>
#include <system_error>

namespace fs = std::filesystem;

namespace quark::script
{
    std::string CScriptTemplate::MakeClassName(const std::string& name)
    {
        std::string className;
        for (const char character : name)
        {
            const unsigned char code = static_cast<unsigned char>(character);
            if (code < 128 && (std::isalnum(code) != 0 || character == '_'))
            {
                className += character;
            }
        }
        if (!className.empty() && std::isdigit(static_cast<unsigned char>(className.front())) != 0)
        {
            className.insert(0, "Script");
        }
        return className;
    }

    bool CScriptTemplate::Create(const fs::path& directory, const std::string& name, std::string& errorMessage)
    {
        const std::string className = MakeClassName(name);
        if (className.empty())
        {
            errorMessage = "A script name must have Latin letters or digits: '" + name + "'";
            return false;
        }
        const fs::path headerPath = directory / (className + ".hpp");
        const fs::path sourcePath = directory / (className + ".cpp");
        std::error_code ec;
        if (fs::exists(headerPath, ec) || fs::exists(sourcePath, ec))
        {
            errorMessage = "The script '" + className + "' already exists in this folder";
            return false;
        }

        std::string guard = "__";
        for (const char character : className)
        {
            guard += static_cast<char>(std::toupper(static_cast<unsigned char>(character)));
        }
        guard += "_HPP__";

        std::ofstream header(headerPath);
        header << "#ifndef " << guard << "\n";
        header << "#define " << guard << "\n\n";
        header << "#include \"QuarkEngine/SDK.h\"\n\n";
        header << "class " << className << " : public IScript\n";
        header << "{\n";
        header << "public:\n";
        header << "    void OnStart() override;\n";
        header << "    void OnUpdate(float deltaTime) override;\n";
        header << "};\n\n";
        header << "#endif // " << guard << "\n";
        header.close();

        std::ofstream source(sourcePath);
        source << "#include \"" << className << ".hpp\"\n\n";
        source << "void " << className << "::OnStart()\n";
        source << "{\n";
        source << "}\n\n";
        source << "void " << className << "::OnUpdate(float deltaTime)\n";
        source << "{\n";
        source << "}\n\n";
        source << "REGISTER_SCRIPT(" << className << ")\n";
        source.close();
        if (header.fail() || source.fail())
        {
            errorMessage = "Failed to write the script files in " + directory.string();
            return false;
        }
        return true;
    }
} // quark::script
