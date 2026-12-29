#include "test_harness.h"

#include "scripting/script_build_diagnostics.h"

#include <string>
#include <vector>

TEST(ScriptDiagnostics, ParsesGccErrorsAndWarnings)
{
    const std::string output = "[1/3] Building CXX object CMakeFiles/GameScripts.dir/Player.cpp.obj\n"
                               "FAILED: CMakeFiles/GameScripts.dir/Player.cpp.obj\n"
                               "C:/game/Player.cpp: In member function 'virtual void Player::OnUpdate(float)':\n"
                               "C:/game/Player.cpp:12:5: error: 'm_Sped' was not declared in this scope\n"
                               "   12 |     m_Sped = 1;\n"
                               "      |     ^~~~~~\n"
                               "C:/game/Enemy.cpp:7:9: warning: unused variable 'x' [-Wunused-variable]\n"
                               "ninja: build stopped: subcommand failed.\n";
    const auto vDiagnostics = quark::script::CScriptBuildDiagnostics::Parse(output);
    CHECK(vDiagnostics.size() == 2);
    CHECK(quark::script::CScriptBuildDiagnostics::HasErrors(vDiagnostics));
    CHECK(vDiagnostics[0].m_IsError && vDiagnostics[0].m_File == "C:/game/Player.cpp" && vDiagnostics[0].m_Line == 12);
    CHECK(vDiagnostics[0].m_Message.find("m_Sped") != std::string::npos);
    CHECK(!vDiagnostics[1].m_IsError && vDiagnostics[1].m_Line == 7);
}

TEST(ScriptDiagnostics, ParsesMsvcAndLinkerErrors)
{
    const std::string output = "C:\\game\\Player.cpp(31,9): error C2065: 'speed': undeclared identifier\n"
                               "ld.exe: Player.cpp.obj:Player.cpp:(.text+0x1f): undefined reference to `Helper()'\n";
    const auto vDiagnostics = quark::script::CScriptBuildDiagnostics::Parse(output);
    CHECK(vDiagnostics.size() == 2);
    CHECK(vDiagnostics[0].m_Line == 31);
    CHECK(vDiagnostics[1].m_IsError && vDiagnostics[1].m_Message.find("Helper()") != std::string::npos);
    CHECK(quark::script::CScriptBuildDiagnostics::Parse("ninja: no work to do.\n").empty());
}

TEST(ScriptDiagnostics, SummarizesTheRealReason)
{
    using quark::script::CScriptBuildDiagnostics;
    CHECK(CScriptBuildDiagnostics::Summarize("-- Configuring done (0.1s)\nCMake Error:\n"
                                             "  ninja: error: failed recompaction: Permission denied\n\n\n"
                                             "-- Generating done (0.0s)\n") ==
          "CMake Error: ninja: error: failed recompaction: Permission denied");
    CHECK(CScriptBuildDiagnostics::Summarize("CMake Error at CMakeLists.txt:5 (add_library):\n"
                                             "  Cannot find source file:\n\n    C:/game/Player.cpp\n\n"
                                             "-- Configuring incomplete, errors occurred!\n") ==
          "CMake Error at CMakeLists.txt:5 (add_library): Cannot find source file: C:/game/Player.cpp");
    CHECK(CScriptBuildDiagnostics::Summarize("[1/2] Linking CXX shared library GameScripts.dll\n"
                                             "ld.exe: cannot find -lfoo: No such file or directory\n"
                                             "collect2.exe: error: ld returned 1 exit status\n"
                                             "ninja: build stopped: subcommand failed.\n") ==
          "ld.exe: cannot find -lfoo: No such file or directory");
    CHECK(CScriptBuildDiagnostics::Summarize("Failed to build game scripts: -- Configuring done (0.2s)\n"
                                             "C:/game/Player.cpp:12:5: error: 'm_Sped' was not declared\n"
                                             "   12 |     m_Sped = 1;\n") ==
          "Player.cpp:12: error: 'm_Sped' was not declared");
}

TEST(ScriptDiagnostics, SummarizesOutputWithoutErrorLines)
{
    using quark::script::CScriptBuildDiagnostics;
    CHECK(CScriptBuildDiagnostics::Summarize("The engine release is missing shader: lit") ==
          "The engine release is missing shader: lit");
    CHECK(CScriptBuildDiagnostics::Summarize("-- Configuring done (0.1s)\nAccess is denied.\n"
                                             "ninja: build stopped: subcommand failed.\n") == "Access is denied.");
    CHECK(CScriptBuildDiagnostics::Summarize("-- Configuring done (0.1s)\n") == "-- Configuring done (0.1s)");
    CHECK(CScriptBuildDiagnostics::Summarize("").empty());
}
