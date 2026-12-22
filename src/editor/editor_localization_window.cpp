#include "editor/editor_localization_window.h"

#include "editor/editor_component_widgets.h"
#include "engine/localization.h"
#include "language_manager.h"

#include "imgui.h"
#include "imgui_internal.h"

#include <algorithm>
#include <array>
#include <cfloat>
#include <cstdio>
#include <string>

#define lang CLanguageManager::Get()

namespace
{
    constexpr double RELOAD_INTERVAL = 1.0;
    constexpr float KEY_COLUMN_WIDTH = 200.0f;
    constexpr float VALUE_COLUMN_WIDTH = 240.0f;
    constexpr int MAX_CELL_LINES = 6;
    constexpr int MAX_LANGUAGES = 60;
    constexpr std::array<const char*, 24> A_COMMON_LANGUAGES = { "en", "ru", "uk",    "de", "fr", "es", "it", "pt-br",
                                                                 "pl", "cs", "tr",    "nl", "sv", "fi", "hu", "ro",
                                                                 "el", "zh", "zh-tw", "ja", "ko", "vi", "be", "kk" };

    std::string GetLanguageLabel(const std::string& language)
    {
        const std::string name = quark::CLocalization::GetLanguageName(language);
        return name.empty() ? language : name + " (" + language + ")";
    }
} // anonymous

void CLocalizationWindow::ShowKey(const std::string& key)
{
    m_Visible = true;
    m_FocusRequested = true;
    m_ScrollKey = key;
    std::snprintf(m_aSearch, sizeof(m_aSearch), "%s", key.c_str());
    if (!quark::CLocalization::Get().HasKey(key))
    {
        std::snprintf(m_aNewKey, sizeof(m_aNewKey), "%s", key.c_str());
    }
}

void CLocalizationWindow::Draw()
{
    if (ImGui::GetTime() >= m_NextReloadCheck)
    {
        m_NextReloadCheck = ImGui::GetTime() + RELOAD_INTERVAL;
        quark::CLocalization::Get().ReloadIfChanged();
    }
    if (!m_Visible)
    {
        return;
    }
    ImGui::SetNextWindowSize(ImVec2(820.0f, 420.0f), ImGuiCond_FirstUseEver);
    if (m_FocusRequested)
    {
        ImGui::SetNextWindowFocus();
        m_FocusRequested = false;
    }
    const std::string title = std::string(lang.Word("localization")) + "###LocalizationWindow";
    if (ImGui::Begin(title.c_str(), &m_Visible))
    {
        DrawToolbar();
        ImGui::Spacing();
        DrawTable();
        DrawRemovalPopup();
    }
    ImGui::End();
}

void CLocalizationWindow::DrawToolbar()
{
    quark::CLocalization& localization = quark::CLocalization::Get();
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    ImGui::SetNextItemWidth(180.0f);
    ImGui::InputTextWithHint("##LocalizationSearch", lang.Word("search_hint"), m_aSearch, sizeof(m_aSearch));

    ImGui::SameLine(0.0f, spacing * 2.0f);
    ImGui::BeginDisabled(localization.GetLanguages().empty());
    ImGui::SetNextItemWidth(200.0f);
    const bool submitted = ImGui::InputTextWithHint("##NewKey", lang.Word("new_key"), m_aNewKey, sizeof(m_aNewKey),
                                                    ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    const bool valid = m_aNewKey[0] != '\0' && !localization.HasKey(m_aNewKey);
    ImGui::BeginDisabled(!valid);
    const bool added = ImGui::Button(lang.Word("add_key"));
    ImGui::EndDisabled();
    if (valid && (submitted || added) && localization.AddKey(m_aNewKey))
    {
        localization.Save();
        m_aSearch[0] = '\0';
        m_ScrollKey = m_aNewKey;
        m_aNewKey[0] = '\0';
    }
    ImGui::EndDisabled();

    ImGui::SameLine(0.0f, spacing * 2.0f);
    if (ImGui::Button(lang.Word("add_language")))
    {
        ImGui::OpenPopup("##AddLanguage");
    }
    DrawAddLanguage();

    if (!localization.GetLanguages().empty())
    {
        ImGui::SameLine(0.0f, spacing * 2.0f);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(lang.Word("preview"));
        ImGui::SameLine();
        ImGui::SetNextItemWidth(180.0f);
        if (ImGui::BeginCombo("##PreviewLanguage", GetLanguageLabel(localization.GetLanguage()).c_str()))
        {
            const std::vector<std::string> vLanguages = localization.GetLanguages();
            for (const std::string& language : vLanguages)
            {
                if (ImGui::Selectable(GetLanguageLabel(language).c_str(), language == localization.GetLanguage()))
                {
                    localization.SetLanguage(language);
                }
            }
            ImGui::EndCombo();
        }
    }
}

void CLocalizationWindow::DrawAddLanguage()
{
    if (!ImGui::BeginPopup("##AddLanguage"))
    {
        return;
    }
    quark::CLocalization& localization = quark::CLocalization::Get();
    const auto add = [&localization](const std::string& language)
    {
        if (localization.AddLanguage(language))
        {
            localization.Save();
            ImGui::CloseCurrentPopup();
        }
    };
    ImGui::SetNextItemWidth(160.0f);
    if (ImGui::InputTextWithHint("##LanguageCode", lang.Word("language_code"), m_aNewLanguage, sizeof(m_aNewLanguage),
                                 ImGuiInputTextFlags_EnterReturnsTrue))
    {
        add(m_aNewLanguage);
        m_aNewLanguage[0] = '\0';
    }
    ImGui::SameLine();
    if (ImGui::Button(lang.Word("add")))
    {
        add(m_aNewLanguage);
        m_aNewLanguage[0] = '\0';
    }
    ImGui::Separator();
    if (ImGui::BeginChild("##CommonLanguages", ImVec2(230.0f, 260.0f)))
    {
        for (const char* pLanguage : A_COMMON_LANGUAGES)
        {
            const std::vector<std::string>& vLanguages = localization.GetLanguages();
            const bool exists = std::find(vLanguages.begin(), vLanguages.end(), pLanguage) != vLanguages.end();
            if (!exists && ImGui::Selectable(GetLanguageLabel(pLanguage).c_str()))
            {
                add(pLanguage);
            }
        }
    }
    ImGui::EndChild();
    ImGui::EndPopup();
}

void CLocalizationWindow::DrawTable()
{
    const quark::CLocalization& localization = quark::CLocalization::Get();
    const int languageCount = static_cast<int>(localization.GetLanguages().size());
    if (languageCount == 0)
    {
        ImGui::TextDisabled("%s", lang.Word("localization_empty"));
        return;
    }
    constexpr ImGuiTableFlags TABLE_FLAGS = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
        ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY;
    if (!ImGui::BeginTable("##LocalizationTable", std::min(languageCount, MAX_LANGUAGES) + 1, TABLE_FLAGS))
    {
        return;
    }
    DrawHeader();
    for (const size_t entryIndex : FilterEntries())
    {
        ImGui::PushID(static_cast<int>(entryIndex));
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        DrawKeyCell(entryIndex);
        for (int i = 0; i < std::min(languageCount, MAX_LANGUAGES); ++i)
        {
            if (ImGui::TableNextColumn())
            {
                DrawValueCell(entryIndex, static_cast<size_t>(i));
            }
        }
        ImGui::PopID();
    }
    ImGui::EndTable();
}

void CLocalizationWindow::DrawHeader()
{
    const std::vector<std::string>& vLanguages = quark::CLocalization::Get().GetLanguages();
    const size_t languageCount = std::min(vLanguages.size(), static_cast<size_t>(MAX_LANGUAGES));
    ImGui::TableSetupScrollFreeze(1, 1);
    ImGui::TableSetupColumn(lang.Word("key"), ImGuiTableColumnFlags_WidthFixed, KEY_COLUMN_WIDTH);
    for (size_t i = 0; i < languageCount; ++i)
    {
        ImGui::TableSetupColumn(vLanguages[i].c_str(), ImGuiTableColumnFlags_WidthFixed, VALUE_COLUMN_WIDTH);
    }
    ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
    ImGui::TableNextColumn();
    ImGui::TableHeader(lang.Word("key"));
    for (size_t i = 0; i < languageCount; ++i)
    {
        if (!ImGui::TableNextColumn())
        {
            continue;
        }
        ImGui::PushID(static_cast<int>(i));
        ImGui::TableHeader(GetLanguageLabel(vLanguages[i]).c_str());
        if (ImGui::BeginPopupContextItem("##LanguageMenu"))
        {
            if (ImGui::MenuItem(lang.Word("delete")))
            {
                m_Removal = ERemoval::LANGUAGE;
                m_RemovalIndex = i;
            }
            ImGui::EndPopup();
        }
        ImGui::PopID();
    }
}

void CLocalizationWindow::DrawKeyCell(size_t entryIndex)
{
    quark::CLocalization& localization = quark::CLocalization::Get();
    const std::string& key = localization.GetEntries()[entryIndex].m_Key;
    char aKey[256] = {};
    std::snprintf(aKey, sizeof(aKey), "%s", key.c_str());
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (key == m_ScrollKey)
    {
        ImGui::SetScrollHereY();
        m_ScrollKey.clear();
    }
    ImGui::InputText("##Key", aKey, sizeof(aKey), ImGuiInputTextFlags_NoUndoRedo);
    if (ImGui::IsItemDeactivatedAfterEdit() && localization.RenameKey(entryIndex, aKey))
    {
        localization.Save();
    }
    if (ImGui::BeginPopupContextItem("##KeyMenu"))
    {
        if (ImGui::MenuItem(lang.Word("copy")))
        {
            ImGui::SetClipboardText(key.c_str());
        }
        if (ImGui::MenuItem(lang.Word("delete")))
        {
            m_Removal = ERemoval::KEY;
            m_RemovalIndex = entryIndex;
        }
        ImGui::EndPopup();
    }
}

void CLocalizationWindow::DrawValueCell(size_t entryIndex, size_t languageIndex)
{
    quark::CLocalization& localization = quark::CLocalization::Get();
    const std::string& value = localization.GetEntries()[entryIndex].m_vValues[languageIndex];
    char aValue[4096] = {};
    std::snprintf(aValue, sizeof(aValue), "%s", value.c_str());
    const bool untranslated = value.empty();
    ImGui::PushID(static_cast<int>(languageIndex));
    if (untranslated)
    {
        ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.36f, 0.27f, 0.14f, 0.55f));
    }
    if (ImGui::InputTextMultiline("##Value", aValue, sizeof(aValue), ImVec2(-FLT_MIN, GetCellHeight(value))))
    {
        localization.SetValue(entryIndex, languageIndex, aValue);
    }
    if (untranslated)
    {
        ImGui::PopStyleColor();
    }
    if (ImGui::IsItemDeactivatedAfterEdit())
    {
        localization.Save();
    }
    ImGui::PopID();
}

void CLocalizationWindow::DrawRemovalPopup()
{
    constexpr const char* POPUP_ID = "###LocalizationRemoval";
    const std::string title = std::string(lang.Word("delete")) + POPUP_ID;
    if (m_Removal != ERemoval::NONE && !ImGui::IsPopupOpen(title.c_str()))
    {
        ImGui::OpenPopup(title.c_str());
    }
    if (!ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        return;
    }
    quark::CLocalization& localization = quark::CLocalization::Get();
    const bool removesKey = m_Removal == ERemoval::KEY;
    const size_t count = removesKey ? localization.GetEntries().size() : localization.GetLanguages().size();
    bool close = m_Removal == ERemoval::NONE || m_RemovalIndex >= count;
    if (!close)
    {
        const std::string name = removesKey ? localization.GetEntries()[m_RemovalIndex].m_Key
                                            : GetLanguageLabel(localization.GetLanguages()[m_RemovalIndex]);
        ImGui::Text(lang.Word("delete_project_ask"), name.c_str());
        ImGui::Spacing();
        if (ImGui::Button(lang.Word("delete")))
        {
            if (removesKey)
            {
                localization.RemoveKey(m_RemovalIndex);
            }
            else
            {
                localization.RemoveLanguage(m_RemovalIndex);
            }
            localization.Save();
            close = true;
        }
        ImGui::SameLine();
        close = ImGui::Button(lang.Word("cancel")) || close;
    }
    if (close)
    {
        m_Removal = ERemoval::NONE;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

std::vector<size_t> CLocalizationWindow::FilterEntries() const
{
    const std::vector<quark::SLocalizationEntry>& vEntries = quark::CLocalization::Get().GetEntries();
    const std::string needle = component_widgets::ToLowerAscii(m_aSearch);
    std::vector<size_t> vIndices;
    for (size_t i = 0; i < vEntries.size(); ++i)
    {
        const auto contains = [&needle](const std::string& text)
        {
            return component_widgets::ToLowerAscii(text).find(needle) != std::string::npos;
        };
        if (needle.empty() || contains(vEntries[i].m_Key) ||
            std::any_of(vEntries[i].m_vValues.begin(), vEntries[i].m_vValues.end(), contains))
        {
            vIndices.push_back(i);
        }
    }
    return vIndices;
}

float CLocalizationWindow::GetCellHeight(const std::string& text)
{
    const int lineCount = 1 + static_cast<int>(std::count(text.begin(), text.end(), '\n'));
    return ImGui::GetTextLineHeight() * static_cast<float>(std::min(lineCount, MAX_CELL_LINES)) +
        ImGui::GetStyle().FramePadding.y * 2.0f;
}
