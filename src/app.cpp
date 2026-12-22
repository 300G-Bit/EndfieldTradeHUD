#include "loopui/loopui.h"
#include "core/i18n.h"
#include "engine/paper_engine.h"
#include "services/okx/okx_bridge.h"
#include "services/window_placement.h"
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
#if !defined(NDEBUG)
        config.Automation = Host::AutomationMode::Launch;
#endif
    }

    void Initialize(SArena* permanentArena, SArena* frameArena, const SChar* appDataDirectory)
    {
        (void)frameArena;
        UI::Theme::Set(UI::Theme::Dark, Endfield::DarkThemeDefinition(), false);
        UI::Theme::Set(UI::Theme::Light, Endfield::LightThemeDefinition(), false);
        SChar exeDir[FileSystem::MaxPathLength] = {};
        Trade::Bridge::GetExecutableDirectory(exeDir, FileSystem::MaxPathLength);
        Endfield::RegisterFonts(permanentArena, exeDir);

        g = SArena_Push<Trade::Panels::AppState>(permanentArena);
        Trade::InitializeEngine(&g->Engine, appDataDirectory, UI::IsAutomated());
        Trade::WindowPlacement::ApplySaved(g->Engine.Prefs.Window);
        Trade::Charts::InitViewState(&g->ChartView);
        g->ChartView.UseChinese = Trade::IsZh(g->Engine.Language);
        g->ChartView.ShowExtremes = g->Engine.Prefs.ShowExtremes;
        g->ChartView.ShowPositionLines = g->Engine.Prefs.ShowPositionLines;
        g->ChartView.ShowCrosshair = g->Engine.Prefs.ShowCrosshair;
        g->ChartView.ShowFillMarkers = g->Engine.Prefs.ShowFillMarkers;
        g->ChartView.ShowEma = g->Engine.Prefs.ShowEma;
        g->ChartView.ShowMa = g->Engine.Prefs.ShowMa;
        g->ChartView.ShowBollinger = g->Engine.Prefs.ShowBoll;
        g->ChartView.ShowVwap = g->Engine.Prefs.ShowVwap;
        g->ChartView.ShowSar = g->Engine.Prefs.ShowSar;
        g->ChartView.SubVol = g->Engine.Prefs.ShowSubVol;
        g->ChartView.SubMacd = g->Engine.Prefs.ShowSubMacd;
        g->ChartView.SubRsi = g->Engine.Prefs.ShowSubRsi;
        g->ChartView.SubKdj = g->Engine.Prefs.ShowSubKdj;
        g->ChartView.SubAtr = g->Engine.Prefs.ShowSubAtr;
        g->ChartView.RulerModeActive = false;
        if (g->Engine.Prefs.PrimaryChartMode < (u8)Trade::Charts::ChartMode::Count)
        {
            const auto savedMode = (Trade::Charts::ChartMode)g->Engine.Prefs.PrimaryChartMode;
            g->ChartView.Mode = savedMode;
            g->ChartView.PrevMode = savedMode;
            g->ChartView.ActiveMode = savedMode;
            g->ChartView.ModeBlendT = 1.0f;
        }
        Endfield::SetLanguageTypography(g->ChartView.UseChinese);

        g->WatchFilter = 0;
        g->WatchSortMode = 0;
        g->CatalogFilter = 0;
        g->WatchAddOpen = false;
        g->CmdPaletteOpen = false;
        g->CmdPaletteSelected = 0;
        g->CmdPaletteQueryRev = 0;
        g->CmdPaletteScopeId = {};
        g->ConfirmFocusPushed = false;
        g->ConfirmFocusScopeId = {};
        g->SettingsOpen = false;
        g->BlotterTab = 0;
        g->SettingsTab = 0;
        g->SimCapitalDraft = g->Engine.Prefs.SimInitialUsdt;
        g->TicketSide = Trade::OrderSide::Buy;
        g->TicketType = Trade::OrderType::Market;
        g->TicketLeverage = 3.0;
        g->TicketReduceOnly = false;
        g->TicketPostOnly = false;
        g->TicketQtyInUsdt = false;
        g->TicketNeedsInitialPrice = false;
        g->TicketUsdtDraft = 1000.0;
        g->TicketBoundInst = UINT32_MAX;
        g->SyncedDraftRevision = 0;
        g->ChartPostOnly = false;
        g->ChartDraftWasActive = false;
        g->ChartQtyInUsdt = false;
        g->ChartUsdtDraft = 1000.0;
        g->EditingTpSlPosId = 0;
        g->BlotterTpDraft = 0.0;
        g->BlotterSlDraft = 0.0;
        g->EditingAmendOrderId = 0;
        g->BlotterAmendPxDraft = 0.0;
        g->ActiveRangeFrac = 0.5f;
        g->ActiveStreamMode = Trade::StreamMode::OfflineSim;
        g->LastFundingNowMs = 0;
        g->ClockOffsetMs = 0;
        g->ClockOffsetLatched = false;
        g->CatalogCacheValid = false;
        g->CmdPaletteCacheValid = false;

        g->PriceField = UI::NumberField::MakeState();
        g->QtyField = UI::NumberField::MakeState();
        g->TpField = UI::NumberField::MakeState();
        g->SlField = UI::NumberField::MakeState();

        g->ChartPriceField = UI::NumberField::MakeState();
        g->ChartQtyField = UI::NumberField::MakeState();
        g->ChartTpField = UI::NumberField::MakeState();
        g->ChartSlField = UI::NumberField::MakeState();

        g->BlotterTpField = UI::NumberField::MakeState();
        g->BlotterSlField = UI::NumberField::MakeState();
        g->BlotterAmendPxField = UI::NumberField::MakeState();

        g->SimCapitalField = UI::NumberField::MakeState();
        g->WatchSearchInput = UI::TextInput::MakeState(128);
        g->ApiKeyInput = UI::TextInput::MakeState(128);
        g->ApiSecretInput = UI::TextInput::MakeState(128);
        g->ApiPassphraseInput = UI::TextInput::MakeState(128);
        g->CmdPaletteInput = UI::TextInput::MakeState(128);
        g->CatalogListView = UI::ListView::MakeState();
        g->CmdPaletteListView = UI::ListView::MakeState();

        g->Toasts = UI::Toast::MakeState(8);

        Trade::Panels::SyncTicketToInstrument(g, g->Engine.SelectedInstrument);
        Trade::Bridge::Initialize(permanentArena, &g->Engine);
    }

    void Begin()
    {
        Trade::WindowPlacement::TrackLive(&g->Engine.Prefs.Window);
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

        Trade::Panels::BuildConfirmBandOverlay(g);
        Trade::Panels::BuildCommandPaletteOverlay(g);
        Trade::Panels::BuildToastHost(g);
    }

    void End()
    {
    }

    void Shutdown()
    {
        Trade::Bridge::Shutdown();

        if (!g) return;

        Trade::WindowPlacement::CaptureOnShutdown(&g->Engine.Prefs.Window);
        Trade::SaveEngineState(&g->Engine);

        UI::NumberField::ReleaseState(g->PriceField);
        UI::NumberField::ReleaseState(g->QtyField);
        UI::NumberField::ReleaseState(g->TpField);
        UI::NumberField::ReleaseState(g->SlField);

        UI::NumberField::ReleaseState(g->ChartPriceField);
        UI::NumberField::ReleaseState(g->ChartQtyField);
        UI::NumberField::ReleaseState(g->ChartTpField);
        UI::NumberField::ReleaseState(g->ChartSlField);

        UI::NumberField::ReleaseState(g->BlotterTpField);
        UI::NumberField::ReleaseState(g->BlotterSlField);
        UI::NumberField::ReleaseState(g->BlotterAmendPxField);

        UI::NumberField::ReleaseState(g->SimCapitalField);
        UI::TextInput::ReleaseState(g->WatchSearchInput);
        UI::TextInput::ReleaseState(g->ApiKeyInput);
        UI::TextInput::ReleaseState(g->ApiSecretInput);
        UI::TextInput::ReleaseState(g->ApiPassphraseInput);
        UI::TextInput::ReleaseState(g->CmdPaletteInput);
        UI::ListView::ReleaseState(g->CatalogListView);
        UI::ListView::ReleaseState(g->CmdPaletteListView);

        UI::Toast::ReleaseState(g->Toasts);
    }
} // namespace App
