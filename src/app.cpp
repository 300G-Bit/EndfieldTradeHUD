#include "loopui/loopui.h"
#include "core/i18n.h"
#include "engine/paper_engine.h"
#include "services/okx/okx_bridge.h"
#include "ui/theme/endfield_theme.h"
#include "ui/chart/chart_canvas.h"
#include "ui/panels/ui_state.h"

namespace App
{
    namespace
    {
        Trade::Panels::AppState* g = nullptr;
    }

    void Configure(Host::Config& config)
    {
        config.AppName = S("EndfieldTradeHUD");
        config.Themes.DarkOverride = &Endfield::DarkThemeDefinition();
        config.Themes.LightOverride = &Endfield::LightThemeDefinition();
    }

    void Initialize(SArena* permanentArena, SArena* frameArena, const SChar* appDataDirectory)
    {
        (void)frameArena;
        Endfield::RegisterFonts(permanentArena);

        g = SArena_Push<Trade::Panels::AppState>(permanentArena);
        Trade::InitializeEngine(&g->Engine, appDataDirectory);
        Trade::Charts::InitViewState(&g->ChartView);
        g->ChartView.UseChinese = Trade::IsZh(g->Engine.Language);
        g->ChartView.ShowExtremes = g->Engine.Prefs.ShowExtremes;
        Endfield::SetLanguageTypography(g->ChartView.UseChinese);

        g->WatchFilter = 0;
        g->CatalogFilter = 0;
        g->WatchAddOpen = false;
        g->SettingsOpen = false;
        g->BlotterTab = 0;
        g->SettingsTab = 0;
        g->SimCapitalDraft = g->Engine.Prefs.SimInitialUsdt;
        g->TicketSide = Trade::OrderSide::Buy;
        g->TicketType = Trade::OrderType::Market;
        g->TicketLeverage = 3.0;
        g->TicketBoundInst = UINT32_MAX;
        g->SyncedDraftRevision = 0;
        g->ActiveRangeFrac = 0.5f;
        Trade::Panels::SyncTicketToInstrument(g, g->Engine.SelectedInstrument);

        g->PriceField = UI::NumberField::MakeState();
        g->QtyField = UI::NumberField::MakeState();
        g->TpField = UI::NumberField::MakeState();
        g->SlField = UI::NumberField::MakeState();

        g->ChartPriceField = UI::NumberField::MakeState();
        g->ChartQtyField = UI::NumberField::MakeState();
        g->ChartTpField = UI::NumberField::MakeState();
        g->ChartSlField = UI::NumberField::MakeState();

        g->SimCapitalField = UI::NumberField::MakeState();
        g->WatchSearchInput = UI::TextInput::MakeState(128);
        g->ApiKeyInput = UI::TextInput::MakeState(128);
        g->ApiSecretInput = UI::TextInput::MakeState(128);
        g->ApiPassphraseInput = UI::TextInput::MakeState(128);

        g->Toasts = UI::Toast::MakeState(8);

        Trade::Bridge::Initialize(permanentArena, &g->Engine);
    }

    void Begin()
    {
        Trade::Panels::HandleGlobalChartShortcuts(g);
        Trade::Bridge::Tick(&g->Engine, UI::GetFrameTimeUs());
        if (Trade::Charts::NeedsMoreHistory(&g->Engine, &g->ChartView))
        {
            Trade::Bridge::RequestMoreHistory(&g->Engine, g->Engine.SelectedInstrument);
        }
        Trade::Panels::FlushEngineToast(g);
    }

    void Build()
    {
        const bool isZh = Trade::IsZh(g->Engine.Language);
        g->ChartView.UseChinese = isZh;
        Endfield::SetLanguageTypography(isZh);

        Trade::Panels::BuildTopAppBar(g);

        const u16 pad = 10;
        UI::BeginContainer(S("hud_root"), UI::ElementOptions{}
                                              .Width(UI::SizeFill())
                                              .Height(UI::SizeFill())
                                              .Column()
                                              .Gap(8)
                                              .Padding(UI::Padding((u16)(UI::AppBar::Height() + pad), pad, pad, pad))
                                              .Overflow(UI::Overflow::Hidden));
        {
            if (g->SettingsOpen)
            {
                Trade::Panels::BuildSettingsPage(g);
            }
            else
            {
                Trade::Panels::BuildTelemetryStrip(g);

                UI::BeginContainer(S("workspace"),
                                   UI::ElementOptions{}.Width(UI::SizeFill()).FlexGrow(1).MinHeight(UI::SizePixels(0)).Row().Gap(8));
                {
                    Trade::Panels::BuildLeftWatchlistRail(g);
                    Trade::Panels::BuildCenterStage(g);
                    if (g->Engine.Prefs.ShowRightOrderRail)
                    {
                        Trade::Panels::BuildRightRail(g);
                    }
                }
                UI::EndContainer();
            }
        }
        UI::EndContainer();

        if (!g->SettingsOpen) Trade::Panels::BuildConfirmBandOverlay(g);
        Trade::Panels::BuildToastHost(g);
    }

    void End()
    {
    }

    void Shutdown()
    {
        Trade::Bridge::Shutdown();

        if (!g) return;

        UI::NumberField::ReleaseState(g->PriceField);
        UI::NumberField::ReleaseState(g->QtyField);
        UI::NumberField::ReleaseState(g->TpField);
        UI::NumberField::ReleaseState(g->SlField);

        UI::NumberField::ReleaseState(g->ChartPriceField);
        UI::NumberField::ReleaseState(g->ChartQtyField);
        UI::NumberField::ReleaseState(g->ChartTpField);
        UI::NumberField::ReleaseState(g->ChartSlField);

        UI::NumberField::ReleaseState(g->SimCapitalField);
        UI::TextInput::ReleaseState(g->WatchSearchInput);
        UI::TextInput::ReleaseState(g->ApiKeyInput);
        UI::TextInput::ReleaseState(g->ApiSecretInput);
        UI::TextInput::ReleaseState(g->ApiPassphraseInput);

        UI::Toast::ReleaseState(g->Toasts);
    }
} // namespace App
