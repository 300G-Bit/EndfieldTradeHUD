#include "loopui/loopui.h"
#include "core/i18n.h"
#include "engine/paper_engine.h"
#include "services/indicator_satellite.h"
#include "services/okx/okx_bridge.h"
#include "services/window_placement.h"
#include "ui/theme/obsidian_theme.h"
#include "ui/chart/chart_canvas.h"
#include "ui/panels/ui_state.h"
#include <cstring>

namespace App
{
    namespace
    {
        Trade::Panels::AppState* g = nullptr;
        Trade::Panels::SatelliteWindowState* g_sat = nullptr;
        Trade::Panels::AppState* g_satDeck = nullptr;
    } // namespace

    void Configure(Host::Config& config)
    {
        config.AppName = S("ObsidianDraft");
#if !defined(NDEBUG)
        config.Automation = Host::AutomationMode::Launch;
#endif
        Trade::Satellite::ConfigureIfSatellite(config);
    }

    void Initialize(SArena* permanentArena, SArena* frameArena, const SChar* appDataDirectory)
    {
        (void)frameArena;
        UI::Theme::Set(UI::Theme::Dark, Obsidian::DarkThemeDefinition(), false);
        UI::Theme::Set(UI::Theme::Light, Obsidian::LightThemeDefinition(), false);
        SChar exeDir[FileSystem::MaxPathLength] = {};
        Trade::Bridge::GetExecutableDirectory(exeDir, FileSystem::MaxPathLength);
        Obsidian::RegisterFonts(permanentArena, exeDir);

        if (Trade::Satellite::IsDeckSatelliteProcess())
        {
            g_satDeck = SArena_Push<Trade::Panels::AppState>(permanentArena);
            memset(g_satDeck, 0, sizeof(*g_satDeck));
            g_satDeck->ActiveRangeFrac = 0.5f;
            g_satDeck->SatMagneticSnap = true;
            g_satDeck->SatObservedSelectedInst = UINT32_MAX;
            Trade::Charts::InitViewState(&g_satDeck->ChartView);
            Trade::Panels::InitAppWidgetStates(g_satDeck);
            Trade::Satellite::InitializeClient(permanentArena, &g_satDeck->SatellitePlacement);
            i32 minW = 280, minH = 240;
            Trade::Satellite::GetSatelliteMinSize(&minW, &minH);
            Trade::WindowPlacement::ApplySaved(g_satDeck->SatellitePlacement, minW, minH);
            return;
        }

        if (Trade::Satellite::IsSatelliteProcess())
        {
            g_sat = SArena_Push<Trade::Panels::SatelliteWindowState>(permanentArena);
            memset(g_sat, 0, sizeof(*g_sat));
            Trade::Charts::InitViewState(&g_sat->ChartView);
            g_sat->ChartView.ShowCrosshair = true;
            Trade::Satellite::InitializeClient(permanentArena, &g_sat->Placement);
            Trade::WindowPlacement::ApplySaved(g_sat->Placement, 360, 160);
            return;
        }

        g = SArena_Push<Trade::Panels::AppState>(permanentArena);
        memset(g, 0, sizeof(*g));
        Trade::InitializeEngine(&g->Engine, appDataDirectory, UI::IsAutomated());
        Trade::WindowPlacement::ApplySaved(g->Engine.Prefs.Window);
        Obsidian::SetLightChartPaperWell(g->Engine.Prefs.LightChartPaperWell);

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
        g->ChartView.RulerModeActive = false;
        if (g->Engine.Prefs.PrimaryChartMode < (u8)Trade::Charts::ChartMode::Count)
        {
            const auto savedMode = (Trade::Charts::ChartMode)g->Engine.Prefs.PrimaryChartMode;
            g->ChartView.Mode = savedMode;
            g->ChartView.PrevMode = savedMode;
            g->ChartView.ActiveMode = savedMode;
            g->ChartView.ModeBlendT = 1.0f;
        }
        Trade::Panels::SyncChartSubIndicatorsFromPrefs(g);
        Obsidian::SetTypographyConfig(g->ChartView.UseChinese, g->Engine.Prefs.UseBundledFonts);

        g->SimCapitalDraft = g->Engine.Prefs.SimInitialUsdt;
        g->TicketSide = Trade::OrderSide::Buy;
        g->TicketType = Trade::OrderType::Market;
        g->TicketTif = Trade::TimeInForce::GTC;
        g->TicketTriggerBasis = Trade::TriggerPriceBasis::Last;
        g->TicketTpSlBasis = g->Engine.Prefs.DefaultTpSlBasis;
        g->TicketLeverage = 3.0;
        g->TicketUsdtDraft = 1000.0;
        g->TicketBoundInst = UINT32_MAX;
        g->ChartUsdtDraft = 1000.0;
        g->ActiveRangeFrac = 0.5f;
        g->ActiveStreamMode = Trade::StreamMode::OfflineSim;
        g->ScrambleInstIdx = g->Engine.SelectedInstrument;

        Trade::Panels::InitAppWidgetStates(g);

        Trade::Panels::SyncTicketToInstrument(g, g->Engine.SelectedInstrument);
        Trade::Bridge::Initialize(permanentArena, &g->Engine);
        Trade::Satellite::InitializeMaster(permanentArena, &g->Engine);
        Trade::Satellite::RestoreSavedDetachedWindows(&g->Engine);
        Trade::Panels::SyncChartSubIndicatorsFromPrefs(g);
        g->LastFlushedToastSeq = g->Engine.ToastWriteSeq;
    }

    void Begin()
    {
        if (Trade::Satellite::IsDeckSatelliteProcess())
        {
            Trade::Panels::SyncSatelliteDeckBeginFrame(g_satDeck);
            return;
        }

        if (Trade::Satellite::IsSatelliteProcess())
        {
            Trade::Panels::SyncSatelliteBeginFrame(g_sat);
            return;
        }

        if (!g) return;
        Trade::WindowPlacement::TrackLive(&g->Engine.Prefs.Window);
        Trade::Panels::HandleGlobalChartShortcuts(g);
        Trade::Bridge::Tick(&g->Engine, UI::GetFrameTimeUs());
        if (Trade::Charts::NeedsMoreHistory(&g->Engine, &g->ChartView))
        {
            Trade::Bridge::RequestMoreHistory(&g->Engine, g->Engine.SelectedInstrument);
        }
        Trade::Panels::SyncMasterSatellitesBeginFrame(g);
        Trade::Panels::FlushEngineToast(g);
        const bool isZh = Trade::IsZh(g->Engine.Language);
        g->ChartView.UseChinese = isZh;
        Obsidian::SetTypographyConfig(isZh, g->Engine.Prefs.UseBundledFonts);
        Obsidian::SetLightChartPaperWell(g->Engine.Prefs.LightChartPaperWell);
        g->FrameStartLedgerRev = g->Engine.SimLedger.TableRevision;
        g->FrameStartSelectedInst = g->Engine.SelectedInstrument;
        g->FrameStartSelectedBar = g->Engine.SelectedBarIndex;
        g->FrameStartToastSeq = g->Engine.ToastWriteSeq;
        g->FrameStartMode = g->Engine.Mode;
    }

    void Build()
    {
        if (Trade::Satellite::IsDeckSatelliteProcess())
        {
            Trade::Panels::BuildSatelliteDeckWindow(g_satDeck);
            return;
        }

        if (Trade::Satellite::IsSatelliteProcess())
        {
            if (!g_sat) return;
            Obsidian::SetLightChartPaperWell(g_sat->Snapshot.LightPaperWell);
            Trade::Panels::BuildSatelliteIndicatorWindow(g_sat);
            return;
        }

        if (!g) return;

        Trade::Panels::BuildTopAppBar(g);

        UI::BeginContainer(S("hud_root"), UI::ElementOptions{}
                                              .Width(UI::SizeFill())
                                              .Height(UI::SizeFill())
                                              .Column()
                                              .Gap(0)
                                              .Padding(UI::Padding((u16)UI::AppBar::Height(), 0, 0, 0))
                                              .Overflow(UI::Overflow::Hidden));
        {
            const f32 pageT = Obsidian::Motion::SampleEntrance(0xA99B0001ull, g->SettingsOpen ? 2ull : 1ull, 165.0f, true);
            if (g->SettingsOpen)
            {
                UI::Element& pageWrap =
                    UI::BeginContainer(S("settings_motion_wrap"),
                                       UI::ElementOptions{}.Width(UI::SizeFill()).FlexGrow(1).MinHeight(UI::SizePixels(0)).Column());
                Obsidian::Motion::ApplySlideEntrance(pageWrap, pageT, 5.0f);
                Trade::Panels::BuildSettingsPage(g);
                UI::EndContainer();
            }
            else
            {
                UI::Element& wsWrap =
                    UI::BeginContainer(S("workspace_motion_wrap"),
                                       UI::ElementOptions{}.Width(UI::SizeFill()).FlexGrow(1).MinHeight(UI::SizePixels(0)).Column());
                Obsidian::Motion::ApplySlideEntrance(wsWrap, pageT, 4.0f);
                Trade::Panels::BuildTelemetryStrip(g);

                UI::BeginContainer(S("workspace"),
                                   UI::ElementOptions{}.Width(UI::SizeFill()).FlexGrow(1).MinHeight(UI::SizePixels(0)).Row().Gap(0));
                {
                    Trade::Panels::BuildCenterStage(g);
                    const f32 railT = Obsidian::Motion::SampleState(0x2A11D002ull, g->Engine.Prefs.ShowRightOrderRail ? 1.0f : 0.0f, 185.0f,
                                                                    Obsidian::Motion::Curve::EaseMove);
                    if (g->Engine.Prefs.ShowRightOrderRail || railT > 0.005f)
                    {
                        if (Obsidian::Motion::IsInstant() || railT >= 0.998f)
                        {
                            Trade::Panels::BuildRightRail(g);
                        }
                        else
                        {
                            const u16 clipW = (u16)(268.0f * railT + 0.5f);
                            UI::Element& railClip = UI::BeginContainer(S("right_rail_clip"), UI::ElementOptions{}
                                                                                                 .FlexShrink(0)
                                                                                                 .Width(UI::SizePixels(clipW))
                                                                                                 .Height(UI::SizeFill())
                                                                                                 .Overflow(UI::Overflow::Hidden));
                            Obsidian::Motion::ApplySlideEntrance(railClip, railT, 0.0f, 12.0f, 0.0f);
                            Trade::Panels::BuildRightRail(g);
                            UI::EndContainer();
                        }
                    }
                }
                UI::EndContainer();
                UI::EndContainer();
            }
        }
        UI::EndContainer();

        Trade::Panels::BuildConfirmBandOverlay(g);
        Trade::Panels::BuildCommandPaletteOverlay(g);
        Trade::Panels::BuildDeckDragPreviewOverlay(g);
        Trade::Panels::FlushEngineToast(g);
        Trade::Panels::BuildToastHost(g);
    }

    void End()
    {
        if (!g || Trade::Satellite::IsSatelliteProcess()) return;
        const bool stateMutated = (g->Engine.SimLedger.TableRevision != g->FrameStartLedgerRev) ||
                                  (g->Engine.SelectedInstrument != g->FrameStartSelectedInst) ||
                                  (g->Engine.SelectedBarIndex != g->FrameStartSelectedBar) || (g->Engine.Mode != g->FrameStartMode);
        const bool toastMutated = (g->Engine.ToastWriteSeq != g->FrameStartToastSeq);
        if (stateMutated || toastMutated) Trade::Panels::SyncMasterSatellitesEndFrame(g);
        if (stateMutated) UI::RequestNextFrame(UI::FrameReason::Input);
    }

    void Shutdown()
    {
        if (Trade::Satellite::IsDeckSatelliteProcess())
        {
            if (g_satDeck)
            {
                i32 minW = 280, minH = 240;
                Trade::Satellite::GetSatelliteMinSize(&minW, &minH);
                Trade::WindowPlacement::CaptureOnShutdown(&g_satDeck->SatellitePlacement, minW, minH);
                Trade::Satellite::ShutdownClient(g_satDeck->SatellitePlacement, true);
                Trade::Panels::ReleaseAppWidgetStates(g_satDeck);
            }
            return;
        }

        if (Trade::Satellite::IsSatelliteProcess())
        {
            if (g_sat)
            {
                Trade::WindowPlacement::CaptureOnShutdown(&g_sat->Placement, 360, 160);
                Trade::Satellite::ShutdownClient(g_sat->Placement, g_sat->RedockRequested);
            }
            return;
        }

        Trade::Bridge::Shutdown();
        if (!g) return;

        Trade::Satellite::ShutdownMaster(&g->Engine);
        Trade::WindowPlacement::CaptureOnShutdown(&g->Engine.Prefs.Window);
        Trade::SaveEngineState(&g->Engine);
        Trade::Panels::ReleaseAppWidgetStates(g);
    }
} // namespace App
