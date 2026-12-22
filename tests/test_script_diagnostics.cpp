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
