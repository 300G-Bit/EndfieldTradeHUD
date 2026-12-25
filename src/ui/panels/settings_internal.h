#pragma once
#include "ui/panels/ui_state.h"

namespace Trade::Panels::SettingsDetail
{
    void RenderSettingCardBg(UI::Element* el);
    void BuildSettingSectionHeader(const SChar* id, const SChar* title, const SChar* subtitle);

    // Begins a horizontal Argus-style setting card with icon badge + title + description on left, leaving right slot open for control(s).
    void BeginSettingRowCard(const SChar* id, Icons::Id icon, const SChar* title, const SChar* desc);
    void EndSettingRowCard();

    // Begins a stacked Argus-style setting card (header row with icon+title+desc, followed by custom vertical body).
    void BeginSettingBlockCard(const SChar* id, Icons::Id icon, const SChar* title, const SChar* desc);
    void EndSettingBlockCard();

    // Category panes implemented in settings_workspace.cpp & settings_okx.cpp
    void BuildSimSettingsPane(AppState* state, Trade::UiLang lang);
    void BuildChartSettingsPane(AppState* state, Trade::UiLang lang);
    void BuildOkxAccountSettingsPane(AppState* state, Trade::UiLang lang);
} // namespace Trade::Panels::SettingsDetail
