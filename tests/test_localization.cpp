#include "component.h"
#include "engine/localization.h"
#include "test_harness.h"

#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <string>

namespace
{
    constexpr const char* TABLE = "\xEF\xBB\xBFkey,en,ru,pt_BR\r\n"
                                  "menu.play,Play,Играть,Jogar\r\n"
                                  "menu.quit,Quit,,Sair\r\n"
                                  "hud.score,\"Score: {0}, \"\"best\"\" {1}\",\"Счёт: {0}\nрекорд {1}\",\r\n"
                                  "\r\n"
                                  "short,Only\r\n";
} // anonymous

TEST(Localization, ReadsQuotesNewlinesAndShortRows)
{
    quark::CLocalization table;
    table.Parse(TABLE);
    CHECK(table.GetLanguages().size() == 3);
    CHECK(table.GetLanguages()[2] == "pt-br");
    CHECK(table.GetEntries().size() == 4);
    CHECK(table.GetLanguage() == "en");
    CHECK(*table.Find("hud.score") == "Score: {0}, \"best\" {1}");
    CHECK(table.SetLanguage("ru"));
    CHECK(*table.Find("hud.score") == "Счёт: {0}\nрекорд {1}");
    CHECK(*table.Find("short") == "Only");
    CHECK(table.Find("missing") == nullptr);
}

TEST(Localization, MissingTranslationFallsBackToFirstLanguage)
{
    quark::CLocalization table;
    table.Parse(TABLE);
    CHECK(table.SetLanguage("ru"));
    CHECK(*table.Find("menu.play") == "Играть");
    CHECK(*table.Find("menu.quit") == "Quit");
}

TEST(Localization, LanguageMatchesByRegion)
{
    quark::CLocalization table;
    table.Parse(TABLE);
    CHECK(table.SetLanguage("ru_RU.UTF-8"));
    CHECK(table.GetLanguage() == "ru");
    CHECK(table.SetLanguage("pt"));
    CHECK(table.GetLanguage() == "pt-br");
    CHECK(!table.SetLanguage("de"));
    CHECK(!table.SetLanguage(""));
    CHECK(table.GetLanguage() == "pt-br");
}

TEST(Localization, CsvRoundTripKeepsEveryValue)
{
    quark::CLocalization table;
    table.Parse(TABLE);
    CHECK(table.AddKey("odd"));
    table.SetValue(4, 0, " padded, \"quoted\"\nline ");
    quark::CLocalization copy;
    copy.Parse(table.ToCsv());
    CHECK(copy.GetLanguages() == table.GetLanguages());
    CHECK(copy.GetEntries().size() == table.GetEntries().size());
    for (size_t i = 0; i < copy.GetEntries().size(); ++i)
    {
        CHECK(copy.GetEntries()[i].m_Key == table.GetEntries()[i].m_Key);
        CHECK(copy.GetEntries()[i].m_vValues == table.GetEntries()[i].m_vValues);
    }
}

TEST(Localization, ReadsSemicolonTables)
{
    quark::CLocalization table;
    table.Parse("key;en;de\ngreeting;Hello, you;Hallo");
    CHECK(table.GetLanguages().size() == 2);
    CHECK(*table.Find("greeting") == "Hello, you");
    quark::CLocalization copy;
    copy.Parse(table.ToCsv());
    CHECK(*copy.Find("greeting") == "Hello, you");
}

TEST(Localization, EditsKeysAndLanguages)
{
    quark::CLocalization table;
    CHECK(table.AddLanguage("en"));
    CHECK(table.AddLanguage("DE"));
    CHECK(!table.AddLanguage("de"));
    CHECK(table.AddKey("a"));
    CHECK(table.AddKey("b"));
    CHECK(!table.AddKey("a"));
    CHECK(!table.AddKey(""));
    table.SetValue(1, 1, "zwei");
    CHECK(!table.RenameKey(1, "a"));
    CHECK(table.RenameKey(1, "c"));
    CHECK(table.SetLanguage("de"));
    table.RemoveLanguage(0);
    CHECK(table.GetLanguage() == "de");
    CHECK(*table.Find("c") == "zwei");
    table.RemoveKey(0);
    CHECK(!table.HasKey("a"));
    CHECK(*table.Find("c") == "zwei");
    table.RemoveLanguage(0);
    CHECK(table.GetLanguage().empty());
    CHECK(table.Find("c") == nullptr);
}

TEST(Localization, FormatsArguments)
{
    CHECK(quark::CLocalization::Format("{0} of {1}", { "3", "5" }) == "3 of 5");
    CHECK(quark::CLocalization::Format("{1}{0}{1}", { "a", "b" }) == "bab");
    CHECK(quark::CLocalization::Format("{2} {x} { 0} {0", { "a" }) == "{2} {x} { 0} {0");
    CHECK(quark::CLocalization::Format("{0}", { "{0}" }) == "{0}");
    CHECK(quark::CLocalization::Format("{99999999999999999999}", { "a" }) == "{99999999999999999999}");
}

TEST(Localization, SavesAndReloadsTheProjectTable)
{
    const std::filesystem::path root = std::filesystem::temp_directory_path() / "quark_localization_test";
    std::filesystem::remove_all(root);
    quark::CLocalization table;
    table.Load(root.string());
    CHECK(table.GetLanguages().empty());
    CHECK(table.AddLanguage("en"));
    CHECK(table.AddKey("hello"));
    table.SetValue(0, 0, "Hello");
    CHECK(table.Save());
    CHECK(!table.ReloadIfChanged());
    CHECK(!std::filesystem::exists(root / "resources" / "localization.csv.tmp"));

    quark::CLocalization other;
    other.Load(root.string());
    CHECK(*other.Find("hello") == "Hello");
    std::filesystem::remove_all(root);
}

TEST(Localization, TextComponentShowsTheTranslation)
{
    quark::CLocalization& table = quark::CLocalization::Get();
    table.Parse(TABLE);
    CHECK(table.SetLanguage("ru"));
    CTextComponent text;
    text.m_Text = "Play now";
    CHECK(text.GetDisplayText() == "Play now");
    text.m_LocalizationKey = "menu.play";
    CHECK(text.GetDisplayText() == "Играть");
    text.m_LocalizationKey = "hud.score";
    text.m_vLocalizationArguments = { "7", "9" };
    CHECK(text.GetDisplayText() == "Счёт: 7\nрекорд 9");
    text.m_LocalizationKey = "missing";
    CHECK(text.GetDisplayText() == "Play now");

    nlohmann::json json;
    text.Serialize(json);
    CTextComponent restored;
    restored.Deserialize(json);
    CHECK(restored.m_LocalizationKey == "missing");
    table.Unload();
}
