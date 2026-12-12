#include "loopui/loopui.h"
#include "endfield_theme.h"
#include "paper_engine.h"
#include "okx_bridge.h"
#include "chart_canvas.h"
#include "ai_copilot.h"
#include "i18n.h"
#include <cmath>

namespace App
{
    namespace
    {
        using Trade::FrameText;
        namespace I18n = Trade::I18n;

        struct AppState
        {
            Trade::EngineState Engine;
            Trade::Charts::ViewState ChartView;

            // Watchlist & Blotter UI state
            i32 WatchFilter; // 0=ALL, 1=FAV, 2=SWAP, 3=SPOT
            bool WatchAddOpen;
            i32 BlotterTab;  // 0=POSITIONS, 1=OPEN ORDERS, 2=SIM FILLS, 3=OKX REAL ASSETS

            // Right-rail Order Ticket state
            Trade::OrderSide TicketSide;
            Trade::OrderType TicketType;
            f64 TicketPrice;
            f64 TicketQty;
            f64 TicketLeverage;
            f64 TicketTp;
            f64 TicketSl;
            bool TicketReduceOnly;
            bool UseConfirmBand;
            u32 TicketBoundInst;

            // Chart-direct floating order card sync revision
            u32 SyncedDraftRevision;

            // Intraday 24h range normalized position [0..1] for telemetry gauge callback
            f32 ActiveRangeFrac;

            // Stateful LoopUI controls (pooled via MakeState / ReleaseState)
            UI::NumberField::State* PriceField;
            UI::NumberField::State* QtyField;
            UI::NumberField::State* TpField;
            UI::NumberField::State* SlField;

            UI::NumberField::State* ChartPriceField;
            UI::NumberField::State* ChartQtyField;
            UI::NumberField::State* ChartTpField;
            UI::NumberField::State* ChartSlField;

            UI::TextInput::State* WatchSearchInput;
            UI::TextInput::State* AiPromptInput;
            UI::TextInput::State* AiBaseUrlInput;
            UI::TextInput::State* AiModelInput;
            UI::TextInput::State* AiApiKeyInput;

            UI::Modal::State* AiConfigModal;
            UI::Toast::State* Toasts;
        };

        AppState* g = nullptr;

        u64 NowSeconds()
        {
            return UI::GetFrameTimeUs() / 1000000ull;
        }

        u8 PriceDecimalsForTick(f64 tick)
        {
            if (tick >= 0.01) return 2;
            if (tick >= 0.001) return 3;
            if (tick >= 0.0001) return 4;
            if (tick >= 0.00001) return 5;
            return 6;
        }

        u8 QtyDecimalsForLot(f64 lot)
        {
            if (lot >= 1.0) return 0;
            if (lot >= 0.1) return 1;
            if (lot >= 0.01) return 2;
            if (lot >= 0.001) return 3;
            return 4;
        }

        bool ContainsSubstringIgnoreCase(const SChar* haystack, const SChar* needle)
        {
            if (!needle || needle[0] == u'\0') return true;
            if (!haystack || haystack[0] == u'\0') return false;
            for (u32 i = 0; haystack[i] != u'\0'; i++)
            {
                u32 j = 0;
                while (needle[j] != u'\0' && haystack[i + j] != u'\0')
                {
                    u32 hc = (u32)haystack[i + j];
                    u32 nc = (u32)needle[j];
                    if (hc >= u'A' && hc <= u'Z') hc += (u'a' - u'A');
                    if (nc >= u'A' && nc <= u'Z') nc += (u'a' - u'A');
                    if (hc != nc) break;
                    j++;
                }
                if (needle[j] == u'\0') return true;
            }
            return false;
        }

        bool IsAnyTextEntryFocused()
        {
            const UI::KeyboardFocusInfo focus = UI::GetKeyboardFocus();
            if (focus.State != UI::KeyboardFocusState::Active || !focus.TargetID.IsValid()) return false;
            return UI::GetElement(focus.TargetID) != nullptr;
        }

        void HandleGlobalChartShortcuts()
        {
            if (g->Engine.Confirm.Active || UI::Modal::IsOpen(g->AiConfigModal)) return;
            if (IsAnyTextEntryFocused()) return;

            constexpr u16 c_blockMods = ::Input::Modifier::Control | ::Input::Modifier::Alt | ::Input::Modifier::Super;
            bool escTriggered = false;
            bool spaceTriggered = false;
            for (UI::Event* evt = nullptr; UI::NextEvent(&evt);)
            {
                if ((evt->Modifiers & c_blockMods) != 0) continue;
                const bool isEscKey = (evt->Kind == UI::EventKind::Key || evt->Kind == UI::EventKind::Action)
                    && evt->KeyPhase == ::Input::KeyPhase::Press
                    && evt->Key == ::Input::Keys::Escape;
                if (isEscKey)
                {
                    if (g->ChartView.Draft.Active || g->WatchAddOpen || g->ChartView.ChartMaximized)
                    {
                        escTriggered = true;
                        UI::ConsumeEvent(evt);
                    }
                    continue;
                }

                const bool isSpaceKeyOrAction = (evt->Kind == UI::EventKind::Key || evt->Kind == UI::EventKind::Action)
                    && evt->KeyPhase == ::Input::KeyPhase::Press
                    && (evt->Key == ::Input::Keys::Space || evt->Key == ::Input::Keys::Character(u' '));
                const bool isSpaceText = (evt->Kind == UI::EventKind::Text && evt->CodePoint == u' ');
                if (isSpaceKeyOrAction || isSpaceText)
                {
                    if (isSpaceKeyOrAction || isSpaceText) spaceTriggered = true;
                    UI::ConsumeEvent(evt);
                }
            }

            if (escTriggered)
            {
                if (g->ChartView.Draft.Active)
                    Trade::Charts::DismissChartOrder(&g->ChartView);
                else if (g->WatchAddOpen)
                    g->WatchAddOpen = false;
                else if (g->ChartView.ChartMaximized)
                    g->ChartView.ChartMaximized = false;
                UI::RequestNextFrame(UI::FrameReason::Input);
            }

            if (spaceTriggered)
            {
                Trade::Charts::OpenChartOrderFromSpaceKey(&g->Engine, &g->ChartView);
                UI::ClearKeyboardFocus();
                UI::RequestNextFrame(UI::FrameReason::Input);
            }
        }

        void SyncTicketToInstrument(u32 instIdx)
        {
            if (instIdx >= g->Engine.InstrumentCount) return;
            const Trade::InstrumentSpec& spec = g->Engine.Instruments[instIdx];
            g->TicketBoundInst = instIdx;
            g->TicketPrice = spec.LastPrice;
            const f64 rawQty = 1000.0 / (spec.LastPrice > 0.0 ? spec.LastPrice : 100.0);
            g->TicketQty = Trade::SnapQtyToLot(rawQty, spec.LotSize);
            if (spec.Type == Trade::InstType::Spot)
                g->TicketLeverage = 1.0;
            else if (g->TicketLeverage < 1.0)
                g->TicketLeverage = 3.0;
            g->TicketTp = 0.0;
            g->TicketSl = 0.0;
        }

        f64 ComputePercentOrderQty(const Trade::InstrumentSpec& spec, Trade::OrderSide side, f64 refPrice, f64 leverage, f64 fraction)
        {
            if (refPrice <= 0.0) return spec.LotSize > 0.0 ? spec.LotSize : 0.001;
            const Trade::PaperLedger& ledger = Trade::ActiveLedger(&g->Engine);

            if (spec.Type == Trade::InstType::Spot && side == Trade::OrderSide::Sell)
            {
                f64 held = 0.0;
                for (u32 i = 0; i < ledger.PositionCount; i++)
                {
                    if (ledger.Positions[i].Type == Trade::InstType::Spot
                        && SStr_Compare(ledger.Positions[i].InstId, spec.InstId) == 0)
                        held += ledger.Positions[i].Quantity;
                }
                const f64 lot = spec.LotSize > 0.0 ? spec.LotSize : 0.0001;
                f64 q = floor((held * fraction) / lot) * lot;
                if (q < lot && held >= lot) q = lot;
                return q > 0.0 ? q : lot;
            }

            const f64 lev = spec.Type == Trade::InstType::Spot ? 1.0 : (leverage > 1.0 ? leverage : 1.0);
            const f64 usableUsdt = (ledger.CashUsdt > 0.0 ? ledger.CashUsdt : 0.0) * fraction * 0.9975;
            const f64 lot = spec.LotSize > 0.0 ? spec.LotSize : 0.001;
            f64 qty = floor(((usableUsdt * lev) / refPrice) / lot) * lot;
            if (qty < lot) qty = lot;
            return qty;
        }

        void ApplyQuickPercentSize(f64 fraction)
        {
            const Trade::InstrumentSpec& spec = Trade::ActiveInstrument(&g->Engine);
            const f64 px = (g->TicketType == Trade::OrderType::Limit && g->TicketPrice > 0.0)
                ? g->TicketPrice
                : spec.LastPrice;
            if (px <= 0.0) return;
            g->TicketQty = ComputePercentOrderQty(spec, g->TicketSide, px, g->TicketLeverage, fraction);
        }

        void LoadAiSignalIntoTicket(const Trade::AiSignalCard& sig)
        {
            const i32 idx = Trade::FindInstrumentIndex(&g->Engine, sig.InstId);
            if (idx >= 0)
            {
                g->Engine.SelectedInstrument = (u32)idx;
                g->TicketBoundInst = (u32)idx;
            }
            g->TicketSide = sig.Side;
            g->TicketType = sig.OrdType;
            g->TicketPrice = sig.EntryPrice;
            g->TicketQty = sig.Quantity;
            g->TicketLeverage = sig.Type == Trade::InstType::Spot ? 1.0 : sig.Leverage;
            g->TicketTp = sig.TpPrice;
            g->TicketSl = sig.SlPrice;
            g->TicketReduceOnly = false;
        }

        void FlushEngineToast()
        {
            if (g->Engine.PendingToastKind == 0) return;
            UI::Toast::Kind kind = UI::Toast::Kind::Info;
            if (g->Engine.PendingToastKind == 2) kind = UI::Toast::Kind::Success;
            else if (g->Engine.PendingToastKind == 3) kind = UI::Toast::Kind::Warning;
            else if (g->Engine.PendingToastKind == 4) kind = UI::Toast::Kind::Danger;

            UI::Toast::Clear(g->Toasts);
            UI::Toast::Show(g->Toasts, {
                .Title = FrameText(g->Engine.LastToastTitle),
                .Message = FrameText(g->Engine.LastToastMsg),
                .Kind = kind,
                .DurationMs = 2200
            });
            g->Engine.PendingToastKind = 0;
        }

        void RenderTriStripLogo(UI::Element* el)
        {
            Endfield::DrawTriStrip(el->Geometry.BorderRect);
        }

        void RenderFloatingOrderCardBg(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            const bool dark = Endfield::IsDark();
            const Color top = dark ? Color(0x1F, 0x22, 0x28, 248) : Color(0xFC, 0xFC, 0xF9, 250);
            const Color bot = dark ? Color(0x16, 0x18, 0x1D, 250) : Color(0xF0, 0xF0, 0xEA, 252);
            const Color ring = dark ? Endfield::Tokens::Yellow.WithOpacity(0.55f) : Color(0x8E8012);
            Endfield::DrawChamferPlate(r, top, bot, ring, 9.0f, !dark);
            if (r.Right - r.Left > 64)
            {
                Renderer::FillRect({ r.Left + 1, r.Top, r.Left + 52, r.Top + 2 }, Endfield::Tokens::Yellow);
            }
        }

        void RenderIntradayRangeBarBg(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            const i32 w = r.Right - r.Left;
            const i32 h = r.Bottom - r.Top;
            if (w <= 6 || h <= 2) return;

            const bool dark = Endfield::IsDark();
            const Color track = dark ? Color(0x282B32) : Color(0xD2D1C9);
            Renderer::FillRect({ r.Left, r.Top + h / 2 - 1, r.Right, r.Top + h / 2 + 2 }, track);

            const f32 t = g->ActiveRangeFrac < 0.0f ? 0.0f : (g->ActiveRangeFrac > 1.0f ? 1.0f : g->ActiveRangeFrac);
            const i32 fillW = (i32)roundf((f32)w * t);
            if (fillW > 0)
            {
                const Color fillCol = t >= 0.5f ? Endfield::PositiveInk() : Endfield::Tokens::Cyan;
                Renderer::FillRect({ r.Left, r.Top + h / 2 - 1, r.Left + fillW, r.Top + h / 2 + 2 }, fillCol);
            }
            const i32 pipX = r.Left + (fillW < 1 ? 1 : (fillW > w - 2 ? w - 2 : fillW));
            Renderer::FillRect({ pipX - 1, r.Top, pipX + 2, r.Bottom }, dark ? Endfield::Tokens::Yellow : Endfield::Tokens::NearBlack);
        }

        void RenderStreamStatusDot(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            const f32 cx = (f32)(r.Left + r.Right) * 0.5f;
            const f32 cy = (f32)(r.Top + r.Bottom) * 0.5f;
            Color dotCol = Endfield::SteelText();
            if (g->Engine.MarketStreamMode == Trade::StreamMode::WebSocketLive)
                dotCol = Endfield::Tokens::Green;
            else if (g->Engine.MarketStreamMode == Trade::StreamMode::RestPolling)
                dotCol = Endfield::Tokens::Cyan;
            Renderer::FillEllipse(cx, cy, 3.2f, 3.2f, dotCol);
        }

        // Tactile Endfield × taste-skill chamfered pill button (Signal Yellow bottom bar for mode/tab, Cyan for overlay)
        bool BuildToolbarPill(const SChar* id, const SChar* label, bool active, bool overlayAccent = false, u16 heightPx = 22, u16 padX = 7, u8 fontSize = 11)
        {
            UI::ElementRenderFn bgFn = Endfield::RenderToolbarPillBg;
            Color textCol = Endfield::SecondaryText();
            if (active)
            {
                bgFn = overlayAccent ? Endfield::RenderActiveOverlayBtnBg : Endfield::RenderActiveModeBtnBg;
                textCol = overlayAccent ? Endfield::CyanInk() : Endfield::TitleText();
            }

            UI::BeginButton(id, UI::ButtonOptions{}
                .FlexShrink(0)
                .Height(UI::SizePixels(heightPx))
                .Padding(UI::Padding(0, padX))
                .JustifyContent(UI::JustifyContent::Center)
                .AlignItems(UI::AlignItems::Center)
                .KeyboardFocusable(false)
                .PixelSnapping(false)
                .SuppressInteractionOverlays()
                .RenderBackground(bgFn));
            {
                UI::TextOptions txtOpts{};
                txtOpts.FontSize(fontSize)
                    .FontFamily(Endfield::FontForText(label, false))
                    .FontColor(textCol)
                    .TextWrap(UI::TextWrap::NoWrap);
                if (active) txtOpts.Bold();
                UI::Text(S("lbl"), FrameText(label), txtOpts);
            }
            return UI::EndButton().Activated();
        }

        // =====================================================================
        // 1. Top Industrial AppBar
        // =====================================================================
        void BuildTopAppBar()
        {
            const Trade::UiLang lang = g->Engine.Language;

            UI::BeginAppBar(S("app_bar"), UI::AppBarOptions{}
                .BackgroundColor(Endfield::AppBarBg())
                .Border(UI::Border(0, 0, 1, 0))
                .BorderColor(Endfield::RingColor()));
            {
                UI::BeginContainer(S("bar_inner"), UI::ElementOptions{}
                    .Width(UI::SizeFill())
                    .Height(UI::SizeFill())
                    .Row()
                    .AlignItems(UI::AlignItems::Center)
                    .Gap(6)
                    .Padding(UI::Padding(0, 10)));
                {
                    // Signature Endfield 3-band hardware strip + localized brand title
                    UI::MakeElement(S("tri_strip"), UI::ElementOptions{}
                        .Width(UI::SizePixels(5))
                        .Height(UI::SizePixels(18))
                        .RenderForeground(RenderTriStripLogo));

                    const SChar* brandTxt = I18n::BrandTitle(lang);
                    UI::Text(S("brand"), FrameText(brandTxt),
                        UI::TextOptions{}
                            .FontSize(13)
                            .Bold()
                            .FontFamily(Endfield::FontForText(brandTxt, false))
                            .FontColor(Endfield::TitleText())
                            .TextWrap(UI::TextWrap::NoWrap));

                    UI::Badge(S("paper_guard"), FrameText(I18n::SimGuardBadge(lang)),
                        UI::BadgeOptions{}.Small().Accent());

                    // Dual Ledger Switcher: 01 MIRROR vs 02 SANDBOX
                    const bool isMirror = g->Engine.ActiveLedger == Trade::LedgerKind::Mirror;
                    if (BuildToolbarPill(S("btn_ledger_mirror"), I18n::LedgerMirror(lang), isMirror, false, 24, 9, 11))
                    {
                        g->Engine.ActiveLedger = Trade::LedgerKind::Mirror;
                        Trade::Ai::RunLocalQuantAnalysis(&g->Engine, I18n::QuantMirrorNote(lang));
                        Trade::SaveEngineState(&g->Engine);
                    }
                    if (BuildToolbarPill(S("btn_ledger_sandbox"), I18n::LedgerSandbox(lang), !isMirror, false, 24, 9, 11))
                    {
                        g->Engine.ActiveLedger = Trade::LedgerKind::Sandbox;
                        Trade::Ai::RunLocalQuantAnalysis(&g->Engine, I18n::QuantSandboxNote(lang));
                        Trade::SaveEngineState(&g->Engine);
                    }

                    // Spacer drag area
                    UI::Element& dragSpacer = UI::MakeElement(S("drag_spacer"),
                        UI::ElementOptions{}.FlexGrow(1).MinWidth(UI::SizePixels(6)).Height(UI::SizeFill()));
                    UI::AppBarDragArea(dragSpacer.ID);

                    // OKX Read-Only Sync & Ledger Actions
                    const bool syncing = Trade::Bridge::IsOkxSyncInFlight();
                    if (UI::Button(S("btn_sync_okx"),
                            FrameText(I18n::SyncOkxBtn(lang, syncing)),
                            UI::ButtonOptions{}.Small().Outline().KeyboardFocusable(false).Leading(UI::ButtonAffix{}.Icon(Icons::Id::Sync)).Disabled(syncing)).Activated())
                    {
                        Trade::Bridge::RequestOkxCliReadOnlySync(&g->Engine, false);
                    }

                    if (UI::Button(S("btn_clone_mirror"), FrameText(I18n::CloneMirrorBtn(lang)),
                            UI::ButtonOptions{}.Small().Secondary().KeyboardFocusable(false).Disabled(syncing)).Activated())
                    {
                        if (g->Engine.RealOkx.Synced)
                            Trade::CloneRealAccountToMirror(&g->Engine, NowSeconds());
                        else
                            Trade::Bridge::RequestOkxCliReadOnlySync(&g->Engine, true);
                        g->Engine.ActiveLedger = Trade::LedgerKind::Mirror;
                    }

                    if (!isMirror)
                    {
                        if (UI::Button(S("btn_reset_sandbox"), FrameText(I18n::ResetSandboxBtn(lang)),
                                UI::ButtonOptions{}.Small().Ghost().KeyboardFocusable(false)).Activated())
                        {
                            Trade::ResetSandboxLedger(&g->Engine, 100000.0, NowSeconds());
                        }
                    }

                    // AI Config Modal trigger
                    if (UI::Button(S("btn_ai_settings"), FrameText(I18n::AiConfigBtn(lang)),
                            UI::ButtonOptions{}.Small().Outline().KeyboardFocusable(false).Leading(UI::ButtonAffix{}.Icon(Icons::Id::Settings))).Activated())
                    {
                        UI::TextInput::SetText(g->AiBaseUrlInput, g->Engine.AiCfg.BaseUrl, SStr_Length(g->Engine.AiCfg.BaseUrl));
                        UI::TextInput::SetText(g->AiModelInput, g->Engine.AiCfg.ModelName, SStr_Length(g->Engine.AiCfg.ModelName));
                        UI::TextInput::SetText(g->AiApiKeyInput, g->Engine.AiCfg.ApiKey, SStr_Length(g->Engine.AiCfg.ApiKey));
                        UI::Modal::Open(g->AiConfigModal);
                    }

                    // Ink Dark <-> Mineral Paper Theme Toggle
                    if (UI::Button(S("btn_toggle_theme"),
                            FrameText(I18n::ThemeToggleBtn(lang, Endfield::IsDark())),
                            UI::ButtonOptions{}.Small().Ghost().KeyboardFocusable(false).Leading(UI::ButtonAffix{}.Icon(Icons::Id::Brightness))).Activated())
                    {
                        UI::Settings::SetThemeMode(Endfield::IsDark()
                            ? UI::Settings::ThemeMode::Light
                            : UI::Settings::ThemeMode::Dark);
                    }

                    // Bilingual Chinese (简体中文) <-> English (EN) Toggle
                    if (BuildToolbarPill(S("btn_toggle_lang"), I18n::LangToggleBtn(lang), false, false, 24, 8, 11))
                    {
                        Trade::ToggleLanguage(&g->Engine);
                        g->ChartView.UseChinese = Trade::IsZh(g->Engine.Language);
                        Endfield::SetLanguageTypography(g->ChartView.UseChinese);
                        Trade::Ai::RunLocalQuantAnalysis(&g->Engine);
                        Trade::SaveEngineState(&g->Engine);
                    }
                }
                UI::EndContainer();

                UI::AppBarPlatformControls();
            }
            UI::EndAppBar();
        }

        // =====================================================================
        // 2. Top KPI Telemetry Strip (4 Endfield StatPlates + Sparkline)
        // =====================================================================
        void BuildTelemetryStrip()
        {
            const Trade::UiLang lang = g->Engine.Language;
            const Trade::PaperLedger& ledger = Trade::ActiveLedger(&g->Engine);

            UI::BeginContainer(S("kpi_strip"), UI::ElementOptions{}
                .Width(UI::SizeFill())
                .Row()
                .Gap(8)
                .AlignItems(UI::AlignItems::Center));
            {
                // 1. Net Equity (val formatted strictly as "%.2f USDT" for test harness assertion)
                SChar eqVal[40], eqSub[80];
                SStr_Format(eqVal, S("%.2f USDT"), ledger.TotalEquityUsdt);
                const f64 deltaEq = ledger.TotalEquityUsdt - ledger.InitialEquityUsdt;
                const f64 deltaPct = ledger.InitialEquityUsdt > 0.0 ? (deltaEq / ledger.InitialEquityUsdt) * 100.0 : 0.0;
                I18n::FormatKpiEquitySub(eqSub, 80, lang, ledger.Name, ledger.InitialEquityUsdt, deltaPct);
                Endfield::BuildStatPlate(S("stat_equity"), I18n::KpiEquityTitle(lang), eqVal,
                    Endfield::AccentInk(), eqSub, deltaEq >= 0.0 ? Endfield::PositiveInk() : Endfield::NegativeInk(), true);

                // 2. Available Cash & Margin Utilization
                SChar cashVal[40], cashSub[80];
                SStr_Format(cashVal, S("%.2f USDT"), ledger.CashUsdt);
                const f64 utilPct = ledger.TotalEquityUsdt > 0.0
                    ? ((ledger.TotalMarginUsed + ledger.TotalSpotValue) / ledger.TotalEquityUsdt) * 100.0
                    : 0.0;
                I18n::FormatKpiCashSub(cashSub, 80, lang, utilPct, ledger.OpenOrderCount);
                Endfield::BuildStatPlate(S("stat_cash"), I18n::KpiCashTitle(lang), cashVal,
                    Endfield::TitleText(), cashSub, Endfield::SteelText(), false);

                // 3. Unrealized PnL
                SChar upnlVal[40], upnlSub[80];
                Trade::FormatSignedUsdt(upnlVal, 40, ledger.TotalUnrealizedPnl);
                SStr_Append(upnlVal, S(" USDT"));
                I18n::FormatKpiUpnlSub(upnlSub, 80, lang, ledger.PositionCount);
                Endfield::BuildStatPlate(S("stat_upnl"), I18n::KpiUpnlTitle(lang), upnlVal,
                    ledger.TotalUnrealizedPnl >= 0.0 ? Endfield::PositiveInk() : Endfield::NegativeInk(),
                    upnlSub, Endfield::SteelText(), false);

                // 4. Realized PnL & Win Rate
                SChar rpnlVal[40], rpnlSub[80];
                Trade::FormatSignedUsdt(rpnlVal, 40, ledger.RealizedPnlUsdt);
                SStr_Append(rpnlVal, S(" USDT"));
                const f64 winRate = ledger.ClosedTrades > 0
                    ? ((f64)ledger.WinningTrades / (f64)ledger.ClosedTrades) * 100.0
                    : 0.0;
                I18n::FormatKpiRpnlSub(rpnlSub, 80, lang, winRate, ledger.WinningTrades, ledger.ClosedTrades, ledger.TotalFeesUsdt);
                Endfield::BuildStatPlate(S("stat_rpnl"), I18n::KpiRpnlTitle(lang), rpnlVal,
                    ledger.RealizedPnlUsdt >= 0.0 ? Endfield::PositiveInk() : Endfield::NegativeInk(),
                    rpnlSub, Endfield::SteelText(), false);

                // 5. Endfield Dual-Trace Equity Telemetry Graph
                Trade::Charts::BuildEquitySparkline(S("equity_spark"), ledger);
            }
            UI::EndContainer();
        }

        // =====================================================================
        // 3. Left Rail: True Custom Watchlist (Favorites, Catalog Search/Add) + OKX Status
        // =====================================================================
        void BuildLeftWatchlistRail()
        {
            const Trade::UiLang lang = g->Engine.Language;

            u32 activeWatchCount = 0;
            for (u32 i = 0; i < g->Engine.InstrumentCount; i++)
            {
                if (g->Engine.Instruments[i].InWatchlist) activeWatchCount++;
            }

            UI::BeginContainer(S("left_rail"), UI::ElementOptions{}
                .Width(UI::SizePixels(238))
                .Height(UI::SizeFill())
                .Column()
                .Gap(6)
                .Padding(UI::Padding(9))
                .PixelSnapping(false)
                .RenderBackground(Endfield::RenderDarkChamferPanel));
            {
                SChar cntBuf[24];
                I18n::FormatWatchCount(cntBuf, 24, lang, activeWatchCount);
                Endfield::BuildSectionHeader(S("hdr_watch"), I18n::WatchLead(lang), I18n::WatchTitle(lang), S("OKX V5"), cntBuf);

                // Filter tabs: wf_all | wf_fav | wf_swap | wf_spot + btn_watch_add
                UI::BeginContainer(S("watch_filter_row"), UI::ElementOptions{}
                    .Width(UI::SizeFill())
                    .Row()
                    .FlexWrap(true)
                    .AlignItems(UI::AlignItems::Center)
                    .Gap(3));
                {
                    if (BuildToolbarPill(S("wf_all"), I18n::WatchFilterAll(lang), g->WatchFilter == 0, false, 21, 5, 10))
                        g->WatchFilter = 0;
                    if (BuildToolbarPill(S("wf_fav"), I18n::WatchFilterFav(lang), g->WatchFilter == 1, false, 21, 5, 10))
                        g->WatchFilter = 1;
                    if (BuildToolbarPill(S("wf_swap"), I18n::WatchFilterSwap(lang), g->WatchFilter == 2, false, 21, 5, 10))
                        g->WatchFilter = 2;
                    if (BuildToolbarPill(S("wf_spot"), I18n::WatchFilterSpot(lang), g->WatchFilter == 3, false, 21, 5, 10))
                        g->WatchFilter = 3;

                    UI::MakeElement(S("wf_sp"), UI::ElementOptions{}.FlexGrow(1).MinWidth(UI::SizePixels(1)).Height(UI::SizePixels(1)));

                    if (BuildToolbarPill(S("btn_watch_add"), I18n::WatchAddBtn(lang), g->WatchAddOpen, true, 21, 6, 10))
                    {
                        g->WatchAddOpen = !g->WatchAddOpen;
                        if (g->WatchAddOpen)
                            UI::TextInput::RequestFocus(g->WatchSearchInput, true);
                        else
                            UI::ClearKeyboardFocus();
                    }
                }
                UI::EndContainer();

                // Inline OKX Catalog Search & Add Drawer
                if (g->WatchAddOpen)
                {
                    UI::BeginContainer(S("watch_add_drawer"), UI::ElementOptions{}
                        .Width(UI::SizeFill())
                        .Padding(UI::Padding(6))
                        .Column()
                        .Gap(4)
                        .BackgroundColor(Endfield::WellBg())
                        .Border(UI::Border(1, 1, 1, 2))
                        .BorderColor(Endfield::Tokens::Cyan));
                    {
                        const UI::TextInput::Result sRes = UI::TextInput::Build(S("watch_search_input"), g->WatchSearchInput,
                            UI::TextInput::Options{}.Small().Width(UI::SizeFill()).Placeholder(I18n::WatchSearchPlaceholder(lang)));

                        const SString qStr = UI::TextInput::Text(g->WatchSearchInput);
                        const SChar* query = qStr.Data ? qStr.Data->Base : S("");

                        if (sRes.Submitted && query[0] != u'\0')
                        {
                            const i32 addedByEnter = Trade::AddSymbolByIdToWatchlist(&g->Engine, query, true, true);
                            if (addedByEnter >= 0)
                            {
                                g->WatchAddOpen = false;
                                g->ChartView.PanBars = 0;
                                Trade::Charts::DismissChartOrder(&g->ChartView);
                                SyncTicketToInstrument((u32)addedByEnter);
                                Trade::Ai::RunLocalQuantAnalysis(&g->Engine);
                                Trade::Bridge::RequestMarketRefresh(&g->Engine, true);
                                UI::TextInput::Clear(g->WatchSearchInput);
                                UI::ClearKeyboardFocus();
                            }
                        }

                        UI::BeginContainer(S("watch_cat_list"), UI::ElementOptions{}
                            .Width(UI::SizeFill())
                            .MaxHeight(UI::SizePixels(156))
                            .Column()
                            .Gap(3)
                            .Overflow(UI::Overflow::Auto));
                        {
                            i32 pendingAddCat = -1;
                            u32 shown = 0;
                            // Pass 0: unadded matches first so `+ 自选` buttons appear immediately at top; Pass 1: already-added matches
                            for (u32 pass = 0; pass < 2 && shown < 14; pass++)
                            {
                                for (u32 cIdx = 0; cIdx < g->Engine.CatalogCount && shown < 14; cIdx++)
                                {
                                    const Trade::CatalogInstrument& cat = g->Engine.Catalog[cIdx];
                                    if (query[0] != u'\0'
                                        && !ContainsSubstringIgnoreCase(cat.InstId, query)
                                        && !ContainsSubstringIgnoreCase(cat.BaseCcy, query))
                                    {
                                        continue;
                                    }

                                    const i32 existingIdx = Trade::FindInstrumentIndex(&g->Engine, cat.InstId);
                                    const bool alreadyIn = (existingIdx >= 0 && g->Engine.Instruments[(u32)existingIdx].InWatchlist);
                                    if ((pass == 0 && alreadyIn) || (pass == 1 && !alreadyIn)) continue;

                                    shown++;
                                    SChar rowId[28], btnId[28], pxStr[28];
                                    SStr_Format(rowId, S("cat_row_%u"), cIdx);
                                    SStr_Format(btnId, S("add_cat_%u"), cIdx);
                                    Trade::FormatPrice(pxStr, 28, cat.LastPrice, cat.TickSize);

                                    UI::BeginContainer(UI::CopyFrameText(rowId), UI::ElementOptions{}
                                        .Width(UI::SizeFill())
                                        .Padding(UI::Padding(3, 5))
                                        .Row()
                                        .AlignItems(UI::AlignItems::Center)
                                        .JustifyContent(UI::JustifyContent::SpaceBetween)
                                        .Gap(4)
                                        .BackgroundColor(Endfield::PanelBg())
                                        .Border(UI::Border(1))
                                        .BorderColor(Endfield::SubtleRingColor()));
                                    {
                                        UI::BeginContainer(S("lhs"), UI::ElementOptions{}.FlexShrink(1).MinWidth(UI::SizePixels(0)).Column().Gap(1));
                                        {
                                            UI::Text(S("id"), FrameText(cat.InstId),
                                                UI::TextOptions{}
                                                    .FontSize(10)
                                                    .Bold()
                                                    .FontFamily(Endfield::DisplayFontFamily())
                                                    .FontColor(Endfield::TitleText())
                                                    .TextWrap(UI::TextWrap::NoWrap)
                                                    .TextOverflow(Renderer::TextOverflow::Ellipsis));
                                            UI::Text(S("px"), FrameText(pxStr),
                                                UI::TextOptions{}
                                                    .FontSize(9)
                                                    .FontFamily(Endfield::MonoFontFamily())
                                                    .FontColor(Endfield::SteelText())
                                                    .TextWrap(UI::TextWrap::NoWrap));
                                        }
                                        UI::EndContainer();

                                        if (alreadyIn)
                                        {
                                            const SChar* addedTxt = I18n::WatchAddedBadge(lang);
                                            UI::Text(S("added"), FrameText(addedTxt),
                                                UI::TextOptions{}
                                                    .FlexShrink(0)
                                                    .FontSize(9)
                                                    .FontFamily(Endfield::FontForText(addedTxt, true))
                                                    .FontColor(Endfield::PositiveInk()));
                                        }
                                        else if (BuildToolbarPill(UI::CopyFrameText(btnId), I18n::WatchAddActionBtn(lang), false, true, 20, 6, 9))
                                        {
                                            pendingAddCat = (i32)cIdx;
                                        }
                                    }
                                    UI::EndContainer();
                                }
                            }

                            if (pendingAddCat >= 0)
                            {
                                const i32 addedIdx = Trade::AddCatalogInstrumentToWatchlist(&g->Engine, (u32)pendingAddCat, true, true);
                                if (addedIdx >= 0)
                                {
                                    g->WatchAddOpen = false;
                                    g->ChartView.PanBars = 0;
                                    Trade::Charts::DismissChartOrder(&g->ChartView);
                                    SyncTicketToInstrument((u32)addedIdx);
                                    Trade::Ai::RunLocalQuantAnalysis(&g->Engine);
                                    Trade::Bridge::RequestMarketRefresh(&g->Engine, true);
                                    UI::TextInput::Clear(g->WatchSearchInput);
                                    UI::ClearKeyboardFocus();
                                }
                            }
                        }
                        UI::EndContainer();
                    }
                    UI::EndContainer();
                }

                // Active Watchlist Instrument Rows
                UI::BeginContainer(S("watch_list"), UI::ElementOptions{}
                    .Width(UI::SizeFill())
                    .FlexGrow(1)
                    .MinHeight(UI::SizePixels(0))
                    .Column()
                    .Gap(4)
                    .Overflow(UI::Overflow::Auto));
                {
                    i32 pendingStarInst = -1;
                    i32 pendingRemoveInst = -1;
                    i32 pendingSelectInst = -1;
                    u32 visibleRows = 0;

                    for (u32 i = 0; i < g->Engine.InstrumentCount; i++)
                    {
                        const Trade::InstrumentSpec& s = g->Engine.Instruments[i];
                        if (!s.InWatchlist) continue;
                        if (g->WatchFilter == 1 && !s.IsFavorite) continue;
                        if (g->WatchFilter == 2 && s.Type != Trade::InstType::Swap) continue;
                        if (g->WatchFilter == 3 && s.Type != Trade::InstType::Spot) continue;

                        visibleRows++;
                        const bool active = (i == g->Engine.SelectedInstrument);
                        SChar itemId[32], starId[32], rmId[32], pxTxt[28], chgTxt[24];
                        SStr_Format(itemId, S("inst_%u"), i);
                        SStr_Format(starId, S("star_inst_%u"), i);
                        SStr_Format(rmId, S("rm_inst_%u"), i);
                        Trade::FormatPrice(pxTxt, 28, s.LastPrice, s.TickSize);
                        SStr_Format(chgTxt, S("%s%.2f%%"), s.Change24hPct >= 0.0 ? S("+") : S(""), s.Change24hPct);

                        bool starClicked = false;
                        bool rmClicked = false;

                        UI::BeginContainer(UI::CopyFrameText(itemId), UI::ElementOptions{}
                            .Width(UI::SizeFill())
                            .Padding(UI::Padding(5, 8, 5, 10))
                            .Column()
                            .Gap(2)
                            .Hoverable()
                            .Clickable()
                            .PixelSnapping(false)
                            .SuppressInteractionOverlays()
                            .RenderBackground(active ? Endfield::RenderWatchlistActiveRowBg : Endfield::RenderWatchlistRowBg));
                        {
                            UI::BeginContainer(S("r1"), UI::ElementOptions{}
                                .Width(UI::SizeFill())
                                .Row()
                                .JustifyContent(UI::JustifyContent::SpaceBetween)
                                .AlignItems(UI::AlignItems::Center)
                                .Gap(4));
                            {
                                UI::BeginContainer(S("lhs"), UI::ElementOptions{}
                                    .FlexShrink(1)
                                    .MinWidth(UI::SizePixels(0))
                                    .Row()
                                    .AlignItems(UI::AlignItems::Center)
                                    .Gap(4));
                                {
                                    UI::BeginButton(UI::CopyFrameText(starId), UI::ButtonOptions{}
                                        .Width(UI::SizePixels(18))
                                        .Height(UI::SizePixels(18))
                                        .Padding(UI::Padding(0))
                                        .Border(UI::Border(0))
                                        .BackgroundColor(Color(0, 0, 0, 0))
                                        .JustifyContent(UI::JustifyContent::Center)
                                        .AlignItems(UI::AlignItems::Center)
                                        .KeyboardFocusable(false)
                                        .SuppressKeyboardFocusRing());
                                    {
                                        const SChar* starGlyph = I18n::WatchStarGlyph(s.IsFavorite);
                                        UI::Text(S("s"), FrameText(starGlyph),
                                            UI::TextOptions{}
                                                .FontSize(11)
                                                .FontFamily(Endfield::CjkFontFamily())
                                                .FontColor(s.IsFavorite ? Endfield::AccentInk() : Endfield::SteelText()));
                                    }
                                    if (UI::EndButton().Activated()) starClicked = true;

                                    UI::Text(S("sym"), FrameText(s.InstId),
                                        UI::TextOptions{}
                                            .FlexShrink(1)
                                            .MinWidth(UI::SizePixels(0))
                                            .FontSize(11)
                                            .Bold()
                                            .FontFamily(Endfield::DisplayFontFamily())
                                            .FontColor(active ? Endfield::TitleText() : Endfield::BodyText())
                                            .TextWrap(UI::TextWrap::NoWrap)
                                            .TextOverflow(Renderer::TextOverflow::Ellipsis));
                                }
                                UI::EndContainer();

                                UI::BeginContainer(S("rhs"), UI::ElementOptions{}.FlexShrink(0).Row().AlignItems(UI::AlignItems::Center).Gap(4));
                                {
                                    UI::Text(S("chg"), FrameText(chgTxt),
                                        UI::TextOptions{}
                                            .FontSize(10)
                                            .FontFamily(Endfield::MonoFontFamily())
                                            .FontColor(s.Change24hPct >= 0.0 ? Endfield::PositiveInk() : Endfield::NegativeInk()));

                                    if (activeWatchCount > 1)
                                    {
                                        UI::BeginButton(UI::CopyFrameText(rmId), UI::ButtonOptions{}
                                            .Width(UI::SizeFit())
                                            .MinWidth(UI::SizePixels(18))
                                            .Height(UI::SizePixels(18))
                                            .Padding(UI::Padding(0, 2))
                                            .Border(UI::Border(0))
                                            .BackgroundColor(Color(0, 0, 0, 0))
                                            .JustifyContent(UI::JustifyContent::Center)
                                            .AlignItems(UI::AlignItems::Center)
                                            .KeyboardFocusable(false)
                                            .SuppressKeyboardFocusRing());
                                        {
                                            UI::Text(S("x"), FrameText(S("×")),
                                                UI::TextOptions{}
                                                    .FontSize(11)
                                                    .FontFamily(Endfield::DisplayFontFamily())
                                                    .FontColor(Endfield::SteelText())
                                                    .TextWrap(UI::TextWrap::NoWrap));
                                        }
                                        if (UI::EndButton().Activated()) rmClicked = true;
                                    }
                                }
                                UI::EndContainer();
                            }
                            UI::EndContainer();

                            UI::BeginContainer(S("r2"), UI::ElementOptions{}
                                .Width(UI::SizeFill())
                                .Row()
                                .JustifyContent(UI::JustifyContent::SpaceBetween)
                                .AlignItems(UI::AlignItems::Center));
                            {
                                const SChar* tpLbl = I18n::InstPerpOrSpot(lang, s.Type);
                                UI::Text(S("tp"), FrameText(tpLbl),
                                    UI::TextOptions{}
                                        .FontSize(10)
                                        .FontFamily(Endfield::FontForText(tpLbl, true))
                                        .FontColor(active ? Endfield::AccentInk() : Endfield::SteelText()));
                                UI::Text(S("px"), FrameText(pxTxt),
                                    UI::TextOptions{}
                                        .FontSize(11)
                                        .Bold()
                                        .FontFamily(Endfield::MonoFontFamily())
                                        .FontColor(Endfield::BodyText()));
                            }
                            UI::EndContainer();
                        }
                        const UI::ElementResult rowRes = UI::EndContainer();

                        if (starClicked)
                            pendingStarInst = (i32)i;
                        else if (rmClicked)
                            pendingRemoveInst = (i32)i;
                        else if (rowRes.Activated() && g->Engine.SelectedInstrument != i)
                            pendingSelectInst = (i32)i;
                    }

                    if (visibleRows == 0 && g->WatchFilter == 1)
                    {
                        const SChar* emptyFav = I18n::WatchEmptyFavHint(lang);
                        UI::Text(S("empty_fav"), FrameText(emptyFav),
                            UI::TextOptions{}
                                .Width(UI::SizeFill())
                                .FontSize(10)
                                .FontFamily(Endfield::FontForText(emptyFav, true))
                                .FontColor(Endfield::SteelText())
                                .TextWrap(UI::TextWrap::Wrap));
                    }

                    if (pendingStarInst >= 0)
                    {
                        Trade::ToggleFavoriteInstrument(&g->Engine, (u32)pendingStarInst);
                    }
                    if (pendingRemoveInst >= 0)
                    {
                        const u32 prevSel = g->Engine.SelectedInstrument;
                        if (Trade::RemoveInstrumentFromWatchlist(&g->Engine, (u32)pendingRemoveInst)
                            && g->Engine.SelectedInstrument != prevSel)
                        {
                            g->ChartView.PanBars = 0;
                            Trade::Charts::DismissChartOrder(&g->ChartView);
                            SyncTicketToInstrument(g->Engine.SelectedInstrument);
                            Trade::Ai::RunLocalQuantAnalysis(&g->Engine);
                        }
                    }
                    if (pendingSelectInst >= 0)
                    {
                        g->Engine.SelectedInstrument = (u32)pendingSelectInst;
                        g->ChartView.PanBars = 0;
                        Trade::Charts::DismissChartOrder(&g->ChartView);
                        SyncTicketToInstrument((u32)pendingSelectInst);
                        Trade::Ai::RunLocalQuantAnalysis(&g->Engine);
                    }
                }
                UI::EndContainer();

                // Read-Only OKX Account Bridge Status Box
                UI::BeginContainer(S("okx_status_box"), UI::ElementOptions{}
                    .Width(UI::SizeFill())
                    .Padding(UI::Padding(6, 8, 6, 10))
                    .Column()
                    .Gap(3)
                    .BackgroundColor(Endfield::WellBg())
                    .Border(UI::Border(1, 1, 1, 3))
                    .BorderColor(g->Engine.RealOkx.Synced ? Endfield::Tokens::Green : Endfield::Tokens::Cyan));
                {
                    const SChar* hdrTxt = I18n::OkxStatusHeader(lang, g->Engine.RealOkx.Synced);
                    UI::Text(S("st_hdr"), FrameText(hdrTxt),
                        UI::TextOptions{}
                            .FontSize(10)
                            .Bold()
                            .FontFamily(Endfield::FontForText(hdrTxt, true))
                            .FontColor(g->Engine.RealOkx.Synced ? Endfield::PositiveInk() : Endfield::CyanInk())
                            .TextWrap(UI::TextWrap::NoWrap)
                            .TextOverflow(Renderer::TextOverflow::Ellipsis));

                    SChar valLine[80];
                    I18n::FormatOkxNetLine(valLine, 80, lang, g->Engine.RealOkx.TotalValuationUsdt, g->Engine.RealOkx.BalanceCount);
                    UI::Text(S("st_val"), FrameText(valLine),
                        UI::TextOptions{}
                            .FontSize(10)
                            .FontFamily(Endfield::FontForText(valLine, true))
                            .FontColor(Endfield::BodyText())
                            .TextWrap(UI::TextWrap::NoWrap)
                            .TextOverflow(Renderer::TextOverflow::Ellipsis));
                }
                UI::EndContainer();
            }
            UI::EndContainer();
        }

        // =====================================================================
        // 4. Center Column: Extended Telemetry + Chart + Inline Chart Order Card + Blotter
        // =====================================================================
        void BuildFloatingChartOrderCard()
        {
            Trade::Charts::ChartDraftOrder& draft = g->ChartView.Draft;
            if (!draft.Active) return;

            const Trade::UiLang lang = g->Engine.Language;
            const Trade::InstrumentSpec& spec = Trade::ActiveInstrument(&g->Engine);
            const u8 pxDec = PriceDecimalsForTick(spec.TickSize);
            const u8 qtyDec = QtyDecimalsForLot(spec.LotSize);

            if (draft.Revision != g->SyncedDraftRevision)
            {
                g->SyncedDraftRevision = draft.Revision;
                if (UI::NumberField::IsFocused(g->ChartPriceField)
                    || UI::NumberField::IsFocused(g->ChartQtyField)
                    || UI::NumberField::IsFocused(g->ChartTpField)
                    || UI::NumberField::IsFocused(g->ChartSlField))
                {
                    UI::ClearKeyboardFocus();
                }
            }

            UI::BeginContainer(S("chart_ord_card"), UI::ElementOptions{}
                .Position(UI::Position::Absolute)
                .Inset(UI::Inset(24, 66, UI::InsetAuto, UI::InsetAuto))
                .Layer(UI::Layer::Overlay)
                .Width(UI::SizePixels(262))
                .Padding(UI::Padding(8, 10))
                .Column()
                .Gap(4)
                .Hoverable()
                .Clickable()
                .PixelSnapping(false)
                .RenderBackground(RenderFloatingOrderCardBg));
            {
                // Header row + close button
                UI::BeginContainer(S("co_hdr"), UI::ElementOptions{}
                    .Width(UI::SizeFill())
                    .Row()
                    .AlignItems(UI::AlignItems::Center)
                    .JustifyContent(UI::JustifyContent::SpaceBetween)
                    .Gap(4));
                {
                    const SChar* ttl = I18n::ChartOrderCardTitle(lang);
                    UI::Text(S("ttl"), FrameText(ttl),
                        UI::TextOptions{}
                            .FlexShrink(1)
                            .MinWidth(UI::SizePixels(0))
                            .FontSize(10)
                            .Bold()
                            .FontFamily(Endfield::FontForText(ttl, false))
                            .FontColor(Endfield::AccentInk())
                            .TextWrap(UI::TextWrap::NoWrap)
                            .TextOverflow(Renderer::TextOverflow::Ellipsis));

                    if (BuildToolbarPill(S("chart_ord_close"), S("×"), false, false, 18, 6, 11))
                    {
                        Trade::Charts::DismissChartOrder(&g->ChartView);
                    }
                }
                UI::EndContainer();

                // Side selector: chart_ord_buy / chart_ord_sell
                UI::BeginContainer(S("co_side"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().Gap(4));
                {
                    const bool isBuy = (draft.Side == Trade::OrderSide::Buy);
                    if (UI::Button(S("chart_ord_buy"),
                            FrameText(I18n::ChartOrderBuyLong(lang, spec.Type)),
                            isBuy ? UI::ButtonOptions{}.Small().FlexGrow(1).Primary().KeyboardFocusable(false)
                                  : UI::ButtonOptions{}.Small().FlexGrow(1).Secondary().KeyboardFocusable(false)).Activated())
                    {
                        draft.Side = Trade::OrderSide::Buy;
                        g->SyncedDraftRevision = ++draft.Revision;
                    }
                    if (UI::Button(S("chart_ord_sell"),
                            FrameText(I18n::ChartOrderSellShort(lang, spec.Type)),
                            !isBuy ? UI::ButtonOptions{}.Small().FlexGrow(1).Danger().KeyboardFocusable(false)
                                   : UI::ButtonOptions{}.Small().FlexGrow(1).Secondary().KeyboardFocusable(false)).Activated())
                    {
                        draft.Side = Trade::OrderSide::Sell;
                        g->SyncedDraftRevision = ++draft.Revision;
                    }
                }
                UI::EndContainer();

                // Order Type (chart_ord_limit / chart_ord_mkt) + SWAP Leverage pills
                UI::BeginContainer(S("co_type"), UI::ElementOptions{}
                    .Width(UI::SizeFill())
                    .Row()
                    .AlignItems(UI::AlignItems::Center)
                    .Gap(3));
                {
                    const bool isLim = (draft.Type == Trade::OrderType::Limit);
                    if (BuildToolbarPill(S("chart_ord_limit"), I18n::ChartOrderLimit(lang), isLim, false, 20, 6, 10))
                    {
                        draft.Type = Trade::OrderType::Limit;
                        if (draft.Price <= 0.0) draft.Price = Trade::SnapPriceToTick(spec.LastPrice, spec.TickSize);
                        g->SyncedDraftRevision = ++draft.Revision;
                    }
                    if (BuildToolbarPill(S("chart_ord_mkt"), I18n::ChartOrderMarket(lang), !isLim, false, 20, 6, 10))
                    {
                        draft.Type = Trade::OrderType::Market;
                        g->SyncedDraftRevision = ++draft.Revision;
                    }

                    if (spec.Type == Trade::InstType::Swap)
                    {
                        UI::MakeElement(S("sp"), UI::ElementOptions{}.FlexGrow(1).MinWidth(UI::SizePixels(1)).Height(UI::SizePixels(1)));
                        constexpr f64 c_levs[] = { 1.0, 3.0, 5.0, 10.0, 20.0 };
                        for (u32 li = 0; li < 5; li++)
                        {
                            SChar lid[20], llbl[10];
                            SStr_Format(lid, S("chart_lev_%u"), li);
                            SStr_Format(llbl, S("%.0fx"), c_levs[li]);
                            const bool sel = fabs(draft.Leverage - c_levs[li]) < 0.1;
                            if (BuildToolbarPill(UI::CopyFrameText(lid), llbl, sel, true, 19, 4, 9))
                            {
                                draft.Leverage = c_levs[li];
                                g->SyncedDraftRevision = ++draft.Revision;
                            }
                        }
                    }
                }
                UI::EndContainer();

                // Price field (when Limit)
                if (draft.Type == Trade::OrderType::Limit)
                {
                    UI::BeginContainer(S("co_px_row"), UI::ElementOptions{}
                        .Width(UI::SizeFill())
                        .Row()
                        .AlignItems(UI::AlignItems::Center)
                        .JustifyContent(UI::JustifyContent::SpaceBetween)
                        .Gap(4));
                    {
                        const SChar* pxLbl = I18n::ChartOrderPrice(lang);
                        UI::Text(S("l"), FrameText(pxLbl),
                            UI::TextOptions{}.FontSize(10).FontFamily(Endfield::FontForText(pxLbl, true)).FontColor(Endfield::SteelText()));
                        const UI::NumberField::Result pr = UI::NumberField::Build(S("chart_ord_px"), g->ChartPriceField, draft.Price,
                            UI::NumberField::Options{}.Small().Min(0.0).Step(spec.TickSize).Decimals(pxDec).Width(UI::SizePixels(178)));
                        if (pr.Changed)
                        {
                            draft.Price = Trade::SnapPriceToTick(pr.Value, spec.TickSize);
                            g->SyncedDraftRevision = ++draft.Revision;
                        }
                    }
                    UI::EndContainer();
                }

                // Quantity field + quick % pills (25% / 50% / 100%)
                UI::BeginContainer(S("co_qty_row"), UI::ElementOptions{}
                    .Width(UI::SizeFill())
                    .Row()
                    .AlignItems(UI::AlignItems::Center)
                    .JustifyContent(UI::JustifyContent::SpaceBetween)
                    .Gap(4));
                {
                    const SChar* qLbl = I18n::ChartOrderQty(lang);
                    UI::Text(S("l"), FrameText(qLbl),
                        UI::TextOptions{}.FontSize(10).FontFamily(Endfield::FontForText(qLbl, true)).FontColor(Endfield::SteelText()));
                    const UI::NumberField::Result qr = UI::NumberField::Build(S("chart_ord_qty"), g->ChartQtyField, draft.Quantity,
                        UI::NumberField::Options{}.Small().Min(0.0).Step(spec.LotSize).Decimals(qtyDec).Width(UI::SizePixels(178)));
                    if (qr.Changed)
                    {
                        draft.Quantity = Trade::SnapQtyToLot(qr.Value, spec.LotSize);
                        g->SyncedDraftRevision = ++draft.Revision;
                    }
                }
                UI::EndContainer();

                const f64 refPx = (draft.Type == Trade::OrderType::Limit && draft.Price > 0.0) ? draft.Price : spec.LastPrice;

                UI::BeginContainer(S("co_pct_row"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().Gap(4));
                {
                    if (BuildToolbarPill(S("chart_ord_pct_25"), S("25%"), false, false, 19, 8, 9))
                    {
                        draft.Quantity = ComputePercentOrderQty(spec, draft.Side, refPx, draft.Leverage, 0.25);
                        g->SyncedDraftRevision = ++draft.Revision;
                    }
                    if (BuildToolbarPill(S("chart_ord_pct_50"), S("50%"), false, false, 19, 8, 9))
                    {
                        draft.Quantity = ComputePercentOrderQty(spec, draft.Side, refPx, draft.Leverage, 0.50);
                        g->SyncedDraftRevision = ++draft.Revision;
                    }
                    if (BuildToolbarPill(S("chart_ord_pct_100"), I18n::TicketMaxBtn(lang), false, false, 19, 8, 9))
                    {
                        draft.Quantity = ComputePercentOrderQty(spec, draft.Side, refPx, draft.Leverage, 0.98);
                        g->SyncedDraftRevision = ++draft.Revision;
                    }
                    if (BuildToolbarPill(S("chart_ord_tp_preset"), S("+TP"), draft.TpPrice > 0.0, true, 19, 6, 9))
                    {
                        if (draft.TpPrice > 0.0) draft.TpPrice = 0.0;
                        else draft.TpPrice = Trade::SnapPriceToTick(refPx * (draft.Side == Trade::OrderSide::Buy ? 1.02 : 0.98), spec.TickSize);
                        g->SyncedDraftRevision = ++draft.Revision;
                    }
                    if (BuildToolbarPill(S("chart_ord_sl_preset"), S("+SL"), draft.SlPrice > 0.0, true, 19, 6, 9))
                    {
                        if (draft.SlPrice > 0.0) draft.SlPrice = 0.0;
                        else draft.SlPrice = Trade::SnapPriceToTick(refPx * (draft.Side == Trade::OrderSide::Buy ? 0.99 : 1.01), spec.TickSize);
                        g->SyncedDraftRevision = ++draft.Revision;
                    }
                }
                UI::EndContainer();

                // Full-width TP & SL rows (178px NumberFields so 6-8 digit prices like 96161.00 / 0.000018 never clip)
                UI::BeginContainer(S("co_tp_row"), UI::ElementOptions{}
                    .Width(UI::SizeFill())
                    .Row()
                    .AlignItems(UI::AlignItems::Center)
                    .JustifyContent(UI::JustifyContent::SpaceBetween)
                    .Gap(4));
                {
                    const SChar* tpLbl = I18n::ChartOrderTp(lang);
                    UI::Text(S("l"), FrameText(tpLbl),
                        UI::TextOptions{}.FontSize(10).FontFamily(Endfield::FontForText(tpLbl, true)).FontColor(Endfield::PositiveInk()));
                    const UI::NumberField::Result tr = UI::NumberField::Build(S("chart_ord_tp"), g->ChartTpField, draft.TpPrice,
                        UI::NumberField::Options{}.Small().Min(0.0).Step(spec.TickSize * 10.0).Decimals(pxDec).Width(UI::SizePixels(178)));
                    if (tr.Changed)
                    {
                        draft.TpPrice = tr.Value > 0.0 ? Trade::SnapPriceToTick(tr.Value, spec.TickSize) : 0.0;
                        g->SyncedDraftRevision = ++draft.Revision;
                    }
                }
                UI::EndContainer();

                UI::BeginContainer(S("co_sl_row"), UI::ElementOptions{}
                    .Width(UI::SizeFill())
                    .Row()
                    .AlignItems(UI::AlignItems::Center)
                    .JustifyContent(UI::JustifyContent::SpaceBetween)
                    .Gap(4));
                {
                    const SChar* slLbl = I18n::ChartOrderSl(lang);
                    UI::Text(S("l"), FrameText(slLbl),
                        UI::TextOptions{}.FontSize(10).FontFamily(Endfield::FontForText(slLbl, true)).FontColor(Endfield::NegativeInk()));
                    const UI::NumberField::Result sr = UI::NumberField::Build(S("chart_ord_sl"), g->ChartSlField, draft.SlPrice,
                        UI::NumberField::Options{}.Small().Min(0.0).Step(spec.TickSize * 10.0).Decimals(pxDec).Width(UI::SizePixels(178)));
                    if (sr.Changed)
                    {
                        draft.SlPrice = sr.Value > 0.0 ? Trade::SnapPriceToTick(sr.Value, spec.TickSize) : 0.0;
                        g->SyncedDraftRevision = ++draft.Revision;
                    }
                }
                UI::EndContainer();

                // Live R:R or Est Margin telemetry line
                SChar rrLine[112];
                if (draft.TpPrice > 0.0 && draft.SlPrice > 0.0 && refPx > 0.0)
                {
                    const f64 dir = draft.Side == Trade::OrderSide::Buy ? 1.0 : -1.0;
                    const f64 tpDist = (draft.TpPrice - refPx) * dir;
                    const f64 slDist = (refPx - draft.SlPrice) * dir;
                    const f64 tpUsdt = (tpDist > 0.0 ? tpDist : 0.0) * draft.Quantity;
                    const f64 slUsdt = (slDist > 0.0 ? slDist : 0.0) * draft.Quantity;
                    const f64 rr = slUsdt > 1e-6 ? (tpUsdt / slUsdt) : 0.0;
                    I18n::FormatChartRrSummary(rrLine, 112, lang, tpUsdt, slUsdt, rr);
                }
                else
                {
                    const f64 lev = spec.Type == Trade::InstType::Spot ? 1.0 : (draft.Leverage > 1.0 ? draft.Leverage : 1.0);
                    I18n::FormatEstMargin(rrLine, 112, lang, (refPx * draft.Quantity) / lev);
                }
                UI::Text(S("co_rr"), FrameText(rrLine),
                    UI::TextOptions{}
                        .Width(UI::SizeFill())
                        .FontSize(9)
                        .FontFamily(Endfield::FontForText(rrLine, true))
                        .FontColor(Endfield::AccentInk())
                        .TextWrap(UI::TextWrap::NoWrap)
                        .TextOverflow(Renderer::TextOverflow::Ellipsis));

                // Cancel & Signal-Yellow Submit buttons
                UI::BeginContainer(S("co_acts"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().Gap(6));
                {
                    if (UI::Button(S("chart_ord_cancel"), FrameText(I18n::ChartOrderCancel(lang)),
                            UI::ButtonOptions{}.Small().Secondary().KeyboardFocusable(false)).Activated())
                    {
                        Trade::Charts::DismissChartOrder(&g->ChartView);
                    }

                    UI::BeginButton(S("chart_ord_submit"), UI::ButtonOptions{}
                        .FlexGrow(1)
                        .Height(UI::SizePixels(28))
                        .JustifyContent(UI::JustifyContent::Center)
                        .AlignItems(UI::AlignItems::Center)
                        .KeyboardFocusable(false)
                        .PixelSnapping(false)
                        .SuppressInteractionOverlays()
                        .RenderBackground(Endfield::RenderPrimaryYellowBtnBg));
                    {
                        const SChar* subTxt = I18n::ChartOrderSubmit(lang);
                        UI::Text(S("lbl"), FrameText(subTxt),
                            UI::TextOptions{}
                                .FontSize(11)
                                .Bold()
                                .FontFamily(Endfield::FontForText(subTxt, false))
                                .FontColor(Endfield::Tokens::NearBlack));
                    }
                    if (UI::EndButton().Activated())
                    {
                        const f64 lev = spec.Type == Trade::InstType::Spot ? 1.0 : draft.Leverage;
                        const bool ok = Trade::ExecuteOrderNow(&g->Engine, g->Engine.SelectedInstrument,
                            draft.Side, draft.Type, draft.Price, draft.Quantity,
                            lev, draft.TpPrice, draft.SlPrice, false,
                            Trade::OrderSource::Manual, NowSeconds());
                        if (ok)
                        {
                            Trade::Charts::DismissChartOrder(&g->ChartView);
                        }
                    }
                }
                UI::EndContainer();
            }
            UI::EndContainer();
        }

        void BuildBlotterPanel()
        {
            const Trade::UiLang lang = g->Engine.Language;
            const Trade::PaperLedger& ledger = Trade::ActiveLedger(&g->Engine);

            UI::BeginContainer(S("blotter_panel"), UI::ElementOptions{}
                .Width(UI::SizeFill())
                .Height(UI::SizePixels(206))
                .Column()
                .Gap(5)
                .Padding(UI::Padding(8, 10))
                .PixelSnapping(false)
                .RenderBackground(Endfield::RenderDarkChamferPanel));
            {
                // Sleek tactile tab bar row (<3% focal Signal Yellow underline on active tab)
                UI::BeginContainer(S("blotter_tabs"), UI::ElementOptions{}
                    .Width(UI::SizeFill())
                    .Row()
                    .AlignItems(UI::AlignItems::Center)
                    .Gap(5));
                {
                    SChar t0[40], t1[40], t2[40], t3[48];
                    I18n::FormatTabPositions(t0, 40, lang, ledger.PositionCount);
                    I18n::FormatTabOrders(t1, 40, lang, ledger.OpenOrderCount);
                    I18n::FormatTabFills(t2, 40, lang, ledger.FillCount);
                    I18n::FormatTabRealOkx(t3, 48, lang, g->Engine.RealOkx.BalanceCount + g->Engine.RealOkx.PositionCount);

                    if (BuildToolbarPill(S("tab_positions"), t0, g->BlotterTab == 0, false, 24, 10, 11))
                        g->BlotterTab = 0;
                    if (BuildToolbarPill(S("tab_orders"), t1, g->BlotterTab == 1, false, 24, 10, 11))
                        g->BlotterTab = 1;
                    if (BuildToolbarPill(S("tab_fills"), t2, g->BlotterTab == 2, false, 24, 10, 11))
                        g->BlotterTab = 2;
                    if (BuildToolbarPill(S("tab_real_okx"), t3, g->BlotterTab == 3, false, 24, 10, 11))
                        g->BlotterTab = 3;

                    UI::MakeElement(S("sp"), UI::ElementOptions{}.FlexGrow(1).MinWidth(UI::SizePixels(4)).Height(UI::SizePixels(1)));
                    UI::Text(S("blotter_note"), FrameText(g->Engine.RealOkx.StatusNote),
                        UI::TextOptions{}
                            .FlexShrink(1)
                            .MinWidth(UI::SizePixels(0))
                            .FontSize(10)
                            .FontFamily(Endfield::FontForText(g->Engine.RealOkx.StatusNote, true))
                            .FontColor(Endfield::SteelText())
                            .TextWrap(UI::TextWrap::NoWrap)
                            .TextOverflow(Renderer::TextOverflow::Ellipsis));
                }
                UI::EndContainer();

                // Scrollable tabular content
                UI::BeginContainer(S("blotter_body"), UI::ElementOptions{}
                    .Width(UI::SizeFill())
                    .FlexGrow(1)
                    .MinHeight(UI::SizePixels(0))
                    .Column()
                    .Gap(4)
                    .Padding(UI::Padding(5))
                    .BackgroundColor(Endfield::WellBg())
                    .Border(UI::Border(1))
                    .BorderColor(Endfield::RingColor())
                    .Overflow(UI::Overflow::Auto));
                {
                    if (g->BlotterTab == 0)
                    {
                        if (ledger.PositionCount == 0)
                        {
                            const SChar* emptyTxt = I18n::EmptyPositions(lang);
                            UI::Text(S("empty_pos"), FrameText(emptyTxt),
                                UI::TextOptions{}
                                    .FontSize(11)
                                    .FontFamily(Endfield::FontForText(emptyTxt, true))
                                    .FontColor(Endfield::SteelText()));
                        }
                        u64 pendingClosePosId = 0;
                        for (u32 i = 0; i < ledger.PositionCount; i++)
                        {
                            const Trade::PaperPosition p = ledger.Positions[i];
                            const bool isLong = (p.Type == Trade::InstType::Spot || p.Side == Trade::PosSide::Long);
                            SChar rowId[32], closeId[32], infoLine[220], pnlLine[80];
                            SStr_Format(rowId, S("pos_row_%u"), i);
                            SStr_Format(closeId, S("close_pos_%u"), i);

                            SChar qStr[24], eStr[24], mStr[24], lStr[24];
                            Trade::FormatQty(qStr, 24, p.Quantity);
                            Trade::FormatPrice(eStr, 24, p.AvgEntry);
                            Trade::FormatPrice(mStr, 24, p.MarkPrice);
                            Trade::FormatPrice(lStr, 24, p.EstLiqPrice);

                            I18n::FormatPositionRowInfo(infoLine, 220, lang, p.InstId, p.Type, isLong,
                                p.Leverage, qStr, eStr, mStr, p.EstLiqPrice > 0.0 ? lStr : S("--"), p.RealBaseQty > 0.0);

                            SChar upnlTxt[28];
                            Trade::FormatSignedUsdt(upnlTxt, 28, p.UnrealizedPnl);
                            SStr_Format(pnlLine, S("%s USDT (%s%.1f%%)"),
                                upnlTxt, p.UnrealizedRoePct >= 0.0 ? S("+") : S(""), p.UnrealizedRoePct);

                            UI::BeginContainer(UI::CopyFrameText(rowId), UI::ElementOptions{}
                                .Width(UI::SizeFill())
                                .Padding(UI::Padding(5, 10))
                                .Row()
                                .AlignItems(UI::AlignItems::Center)
                                .JustifyContent(UI::JustifyContent::SpaceBetween)
                                .Gap(8)
                                .BackgroundColor(Endfield::PanelBg())
                                .Border(UI::Border(1, 1, 1, 3))
                                .BorderColor(isLong ? Endfield::Tokens::Green : Endfield::Tokens::Red));
                            {
                                UI::Text(S("info"), FrameText(infoLine),
                                    UI::TextOptions{}
                                        .FlexShrink(1)
                                        .MinWidth(UI::SizePixels(0))
                                        .FontSize(11)
                                        .FontFamily(Endfield::FontForText(infoLine, true))
                                        .FontColor(Endfield::BodyText())
                                        .TextWrap(UI::TextWrap::NoWrap)
                                        .TextOverflow(Renderer::TextOverflow::Ellipsis));

                                UI::BeginContainer(S("rhs"), UI::ElementOptions{}.FlexShrink(0).Row().AlignItems(UI::AlignItems::Center).Gap(8));
                                {
                                    UI::Text(S("pnl"), FrameText(pnlLine),
                                        UI::TextOptions{}
                                            .FontSize(11)
                                            .Bold()
                                            .FontFamily(Endfield::MonoFontFamily())
                                            .FontColor(p.UnrealizedPnl >= 0.0 ? Endfield::PositiveInk() : Endfield::NegativeInk()));
                                    if (UI::Button(UI::CopyFrameText(closeId), FrameText(I18n::MktCloseBtn(lang)),
                                            UI::ButtonOptions{}.Small().Danger().KeyboardFocusable(false)).Activated())
                                    {
                                        pendingClosePosId = p.Id;
                                    }
                                }
                                UI::EndContainer();
                            }
                            UI::EndContainer();
                        }
                        if (pendingClosePosId != 0)
                            Trade::CloseSimPositionMarket(&g->Engine, pendingClosePosId, NowSeconds());
                    }
                    else if (g->BlotterTab == 1)
                    {
                        if (ledger.OpenOrderCount == 0)
                        {
                            const SChar* emptyTxt = I18n::EmptyOrders(lang);
                            UI::Text(S("empty_ord"), FrameText(emptyTxt),
                                UI::TextOptions{}
                                    .FontSize(11)
                                    .FontFamily(Endfield::FontForText(emptyTxt, true))
                                    .FontColor(Endfield::SteelText()));
                        }
                        u64 pendingCancelOrdId = 0;
                        for (u32 i = 0; i < ledger.OpenOrderCount; i++)
                        {
                            const Trade::PaperOrder o = ledger.OpenOrders[i];
                            SChar rowId[32], canId[32], line[200], qStr[24], pStr[24];
                            SStr_Format(rowId, S("ord_row_%u"), i);
                            SStr_Format(canId, S("cancel_ord_%u"), i);
                            Trade::FormatQty(qStr, 24, o.Quantity);
                            Trade::FormatPrice(pStr, 24, o.Price);
                            I18n::FormatOpenOrderRow(line, 200, lang, o.OrderId, o.InstId, o.Side, qStr, pStr, o.Leverage);

                            UI::BeginContainer(UI::CopyFrameText(rowId), UI::ElementOptions{}
                                .Width(UI::SizeFill())
                                .Padding(UI::Padding(5, 10))
                                .Row()
                                .AlignItems(UI::AlignItems::Center)
                                .JustifyContent(UI::JustifyContent::SpaceBetween)
                                .Gap(8)
                                .BackgroundColor(Endfield::PanelBg())
                                .Border(UI::Border(1, 1, 1, 3))
                                .BorderColor(Endfield::Tokens::Yellow));
                            {
                                UI::Text(S("txt"), FrameText(line),
                                    UI::TextOptions{}
                                        .FlexShrink(1)
                                        .MinWidth(UI::SizePixels(0))
                                        .FontSize(11)
                                        .FontFamily(Endfield::FontForText(line, true))
                                        .FontColor(Endfield::BodyText())
                                        .TextWrap(UI::TextWrap::NoWrap)
                                        .TextOverflow(Renderer::TextOverflow::Ellipsis));
                                if (UI::Button(UI::CopyFrameText(canId), FrameText(I18n::CancelOrderBtn(lang)),
                                        UI::ButtonOptions{}.Small().Secondary().KeyboardFocusable(false)).Activated())
                                {
                                    pendingCancelOrdId = o.OrderId;
                                }
                            }
                            UI::EndContainer();
                        }
                        if (pendingCancelOrdId != 0)
                            Trade::CancelSimOrder(&g->Engine, pendingCancelOrdId);
                    }
                    else if (g->BlotterTab == 2)
                    {
                        if (ledger.FillCount == 0)
                        {
                            const SChar* emptyTxt = I18n::EmptyFills(lang);
                            UI::Text(S("empty_fills"), FrameText(emptyTxt),
                                UI::TextOptions{}
                                    .FontSize(11)
                                    .FontFamily(Endfield::FontForText(emptyTxt, true))
                                    .FontColor(Endfield::SteelText()));
                        }
                        for (i32 i = (i32)ledger.FillCount - 1; i >= 0; i--)
                        {
                            const Trade::PaperOrder& f = ledger.FillHistory[i];
                            SChar rowId[32], line[220], qStr[24], pStr[24], pnlStr[28];
                            SStr_Format(rowId, S("fill_row_%d"), i);
                            Trade::FormatQty(qStr, 24, f.Quantity);
                            Trade::FormatPrice(pStr, 24, f.FilledPrice);
                            Trade::FormatSignedUsdt(pnlStr, 28, f.RealizedPnl);
                            I18n::FormatFillRow(line, 220, lang, f.OrderId, f.Source, f.InstId, f.Side, qStr, pStr, f.FeeUsdt);

                            UI::BeginContainer(UI::CopyFrameText(rowId), UI::ElementOptions{}
                                .Width(UI::SizeFill())
                                .Padding(UI::Padding(5, 10))
                                .Row()
                                .AlignItems(UI::AlignItems::Center)
                                .JustifyContent(UI::JustifyContent::SpaceBetween)
                                .Gap(8)
                                .BackgroundColor(Endfield::PanelBg())
                                .Border(UI::Border(1))
                                .BorderColor(Endfield::SubtleRingColor()));
                            {
                                UI::Text(S("txt"), FrameText(line),
                                    UI::TextOptions{}
                                        .FlexShrink(1)
                                        .MinWidth(UI::SizePixels(0))
                                        .FontSize(11)
                                        .FontFamily(Endfield::FontForText(line, true))
                                        .FontColor(Endfield::BodyText())
                                        .TextWrap(UI::TextWrap::NoWrap)
                                        .TextOverflow(Renderer::TextOverflow::Ellipsis));
                                UI::Text(S("pnl"), FrameText(pnlStr),
                                    UI::TextOptions{}
                                        .FlexShrink(0)
                                        .FontSize(11)
                                        .Bold()
                                        .FontFamily(Endfield::MonoFontFamily())
                                        .FontColor(f.RealizedPnl >= 0.0 ? Endfield::PositiveInk() : Endfield::NegativeInk()));
                            }
                            UI::EndContainer();
                        }
                    }
                    else // Tab 3: OKX Real Read-Only Assets & Positions
                    {
                        const Trade::OkxRealSnapshot& real = g->Engine.RealOkx;
                        if (!real.Synced)
                        {
                            const SChar* hintTxt = I18n::EmptyRealOkxHint(lang);
                            UI::Text(S("real_hint"), FrameText(hintTxt),
                                UI::TextOptions{}
                                    .FontSize(11)
                                    .FontFamily(Endfield::FontForText(hintTxt, true))
                                    .FontColor(Endfield::CyanInk()));
                        }
                        for (u32 i = 0; i < real.BalanceCount; i++)
                        {
                            const Trade::RealAssetItem& b = real.Balances[i];
                            SChar rowId[32], line[200];
                            SStr_Format(rowId, S("real_bal_%u"), i);
                            I18n::FormatRealBalanceRow(line, 200, lang, b.Ccy, b.TotalBal, b.AvailBal, b.FrozenBal);

                            UI::BeginContainer(UI::CopyFrameText(rowId), UI::ElementOptions{}
                                .Width(UI::SizeFill())
                                .Padding(UI::Padding(5, 10))
                                .Row()
                                .AlignItems(UI::AlignItems::Center)
                                .JustifyContent(UI::JustifyContent::SpaceBetween)
                                .Gap(8)
                                .BackgroundColor(Endfield::PanelBg())
                                .Border(UI::Border(1, 1, 1, 3))
                                .BorderColor(Endfield::Tokens::Cyan));
                            {
                                UI::Text(S("txt"), FrameText(line),
                                    UI::TextOptions{}
                                        .FlexShrink(1)
                                        .MinWidth(UI::SizePixels(0))
                                        .FontSize(11)
                                        .FontFamily(Endfield::FontForText(line, true))
                                        .FontColor(Endfield::BodyText())
                                        .TextWrap(UI::TextWrap::NoWrap)
                                        .TextOverflow(Renderer::TextOverflow::Ellipsis));
                                SChar usdTxt[32];
                                SStr_Format(usdTxt, S("~%.2f USD"), b.UsdValue);
                                UI::Text(S("usd"), FrameText(usdTxt),
                                    UI::TextOptions{}
                                        .FlexShrink(0)
                                        .FontSize(11)
                                        .FontFamily(Endfield::MonoFontFamily())
                                        .FontColor(Endfield::CyanInk()));
                            }
                            UI::EndContainer();
                        }
                        for (u32 i = 0; i < real.PositionCount; i++)
                        {
                            const Trade::RealPositionItem& rp = real.Positions[i];
                            SChar rowId[32], line[200], upnl[32];
                            SStr_Format(rowId, S("real_pos_%u"), i);
                            I18n::FormatRealPositionRow(line, 200, lang, rp.InstId, rp.Side, rp.Leverage, rp.Quantity, rp.AvgEntry, rp.MarkPrice);
                            Trade::FormatSignedUsdt(upnl, 32, rp.UnrealizedPnl);

                            UI::BeginContainer(UI::CopyFrameText(rowId), UI::ElementOptions{}
                                .Width(UI::SizeFill())
                                .Padding(UI::Padding(5, 10))
                                .Row()
                                .AlignItems(UI::AlignItems::Center)
                                .JustifyContent(UI::JustifyContent::SpaceBetween)
                                .Gap(8)
                                .BackgroundColor(Endfield::PanelBg())
                                .Border(UI::Border(1, 1, 1, 3))
                                .BorderColor(Endfield::Tokens::Yellow));
                            {
                                UI::Text(S("txt"), FrameText(line),
                                    UI::TextOptions{}
                                        .FlexShrink(1)
                                        .MinWidth(UI::SizePixels(0))
                                        .FontSize(11)
                                        .FontFamily(Endfield::FontForText(line, true))
                                        .FontColor(Endfield::BodyText())
                                        .TextWrap(UI::TextWrap::NoWrap)
                                        .TextOverflow(Renderer::TextOverflow::Ellipsis));
                                UI::Text(S("upl"), FrameText(upnl),
                                    UI::TextOptions{}
                                        .FlexShrink(0)
                                        .FontSize(11)
                                        .Bold()
                                        .FontFamily(Endfield::MonoFontFamily())
                                        .FontColor(rp.UnrealizedPnl >= 0.0 ? Endfield::PositiveInk() : Endfield::NegativeInk()));
                            }
                            UI::EndContainer();
                        }
                    }
                }
                UI::EndContainer();
            }
            UI::EndContainer();
        }

        void BuildTelemetryCell(const SChar* id, const SChar* label, const SChar* value, Color valCol)
        {
            UI::BeginContainer(id, UI::ElementOptions{}
                .Row()
                .AlignItems(UI::AlignItems::Center)
                .Gap(4));
            {
                UI::Text(S("l"), FrameText(label),
                    UI::TextOptions{}
                        .FontSize(9)
                        .FontFamily(Endfield::FontForText(label, true))
                        .FontColor(Endfield::SteelText())
                        .TextWrap(UI::TextWrap::NoWrap));
                UI::Text(S("v"), FrameText(value),
                    UI::TextOptions{}
                        .FontSize(10)
                        .FontFamily(Endfield::MonoFontFamily())
                        .FontColor(valCol)
                        .TextWrap(UI::TextWrap::NoWrap));
            }
            UI::EndContainer();
        }

        void BuildCenterStage()
        {
            const Trade::UiLang lang = g->Engine.Language;
            const u32 instIdx = g->Engine.SelectedInstrument < g->Engine.InstrumentCount ? g->Engine.SelectedInstrument : 0;
            const Trade::InstrumentSpec& spec = g->Engine.Instruments[instIdx];
            const u32 totalBars = g->Engine.CandleCounts[instIdx];

            UI::BeginContainer(S("center_stage"), UI::ElementOptions{}
                .FlexGrow(1)
                .MinWidth(UI::SizePixels(0))
                .Height(UI::SizeFill())
                .Column()
                .Gap(8));
            {
                // Upper Market Stage: Extended Header + Multi-Pane K-Line Stage + OrderBook Depth Pane
                UI::BeginContainer(S("market_upper"), UI::ElementOptions{}
                    .Width(UI::SizeFill())
                    .FlexGrow(1)
                    .MinHeight(UI::SizePixels(0))
                    .Row()
                    .Gap(8)
                    .Padding(UI::Padding(8, 10))
                    .PixelSnapping(false)
                    .RenderBackground(Endfield::RenderDarkChamferPanel));
                {
                    UI::BeginContainer(S("chart_col"), UI::ElementOptions{}
                        .FlexGrow(1)
                        .MinWidth(UI::SizePixels(0))
                        .Height(UI::SizeFill())
                        .Column()
                        .Gap(4));
                    {
                        // Row 1: Symbol + Perp/Spot Tag + Stream Pill + Live Price & 24h % (Left) | Timeframes + Refresh (Right)
                        UI::BeginContainer(S("sym_bar"), UI::ElementOptions{}
                            .Width(UI::SizeFill())
                            .Row()
                            .FlexWrap(true)
                            .AlignItems(UI::AlignItems::Center)
                            .JustifyContent(UI::JustifyContent::SpaceBetween)
                            .Gap(4, 6));
                        {
                            UI::BeginContainer(S("sym_lhs"), UI::ElementOptions{}
                                .FlexShrink(1)
                                .MinWidth(UI::SizePixels(0))
                                .Row()
                                .AlignItems(UI::AlignItems::Center)
                                .Gap(6));
                            {
                                UI::Text(S("sym_name"), FrameText(spec.InstId),
                                    UI::TextOptions{}
                                        .FontSize(15)
                                        .Bold()
                                        .FontFamily(Endfield::DisplayFontFamily())
                                        .FontColor(Endfield::TitleText())
                                        .TextWrap(UI::TextWrap::NoWrap));

                                const SChar* instTag = I18n::InstPerpOrSpot(lang, spec.Type);
                                UI::BeginContainer(S("sym_type_pill"), UI::ElementOptions{}
                                    .Padding(UI::Padding(1, 5))
                                    .BackgroundColor(Endfield::WellBg())
                                    .Border(UI::Border(1))
                                    .BorderColor(Endfield::SubtleRingColor()));
                                {
                                    UI::Text(S("t"), FrameText(instTag),
                                        UI::TextOptions{}
                                            .FontSize(9)
                                            .Bold()
                                            .FontFamily(Endfield::FontForText(instTag, true))
                                            .FontColor(Endfield::AccentInk())
                                            .TextWrap(UI::TextWrap::NoWrap));
                                }
                                UI::EndContainer();

                                // Live WebSocket / REST / Sim Stream Mode Pill
                                const SChar* streamLbl = I18n::StreamModePill(lang, g->Engine.MarketStreamMode);
                                const Color streamInk = g->Engine.MarketStreamMode == Trade::StreamMode::WebSocketLive
                                    ? Endfield::PositiveInk()
                                    : (g->Engine.MarketStreamMode == Trade::StreamMode::RestPolling ? Endfield::CyanInk() : Endfield::SteelText());

                                UI::BeginContainer(S("stream_mode_pill"), UI::ElementOptions{}
                                    .Padding(UI::Padding(1, 6))
                                    .Row()
                                    .AlignItems(UI::AlignItems::Center)
                                    .Gap(4)
                                    .BackgroundColor(Endfield::WellBg())
                                    .Border(UI::Border(1))
                                    .BorderColor(Endfield::SubtleRingColor()));
                                {
                                    UI::MakeElement(S("dot"), UI::ElementOptions{}
                                        .Width(UI::SizePixels(7))
                                        .Height(UI::SizePixels(7))
                                        .PixelSnapping(false)
                                        .RenderForeground(RenderStreamStatusDot));
                                    UI::Text(S("lbl"), FrameText(streamLbl),
                                        UI::TextOptions{}
                                            .FontSize(9)
                                            .Bold()
                                            .FontFamily(Endfield::FontForText(streamLbl, true))
                                            .FontColor(streamInk)
                                            .TextWrap(UI::TextWrap::NoWrap));
                                }
                                UI::EndContainer();

                                SChar pxStr[32], chgStr[24];
                                Trade::FormatPrice(pxStr, 32, spec.LastPrice, spec.TickSize);
                                SStr_Format(chgStr, S("%s%.2f%%"), spec.Change24hPct >= 0.0 ? S("+") : S(""), spec.Change24hPct);

                                UI::Text(S("sym_px"), FrameText(pxStr),
                                    UI::TextOptions{}
                                        .FontSize(15)
                                        .Bold()
                                        .FontFamily(Endfield::MonoFontFamily())
                                        .FontColor(spec.Change24hPct >= 0.0 ? Endfield::PositiveInk() : Endfield::NegativeInk())
                                        .TextWrap(UI::TextWrap::NoWrap));

                                UI::Text(S("sym_meta"), FrameText(chgStr),
                                    UI::TextOptions{}
                                        .FlexShrink(1)
                                        .MinWidth(UI::SizePixels(0))
                                        .FontSize(11)
                                        .Bold()
                                        .FontFamily(Endfield::MonoFontFamily())
                                        .FontColor(spec.Change24hPct >= 0.0 ? Endfield::PositiveInk() : Endfield::NegativeInk())
                                        .TextWrap(UI::TextWrap::NoWrap)
                                        .TextOverflow(Renderer::TextOverflow::Ellipsis));
                            }
                            UI::EndContainer();

                            // Timeframe Strip + Market Refresh
                            UI::BeginContainer(S("tf_row"), UI::ElementOptions{}.FlexShrink(0).Row().AlignItems(UI::AlignItems::Center).Gap(3));
                            {
                                for (u32 b = 0; b < 6; b++)
                                {
                                    SChar bid[16];
                                    SStr_Format(bid, S("bar_%u"), b);
                                    const bool sel = (g->Engine.SelectedBarIndex == b);
                                    if (BuildToolbarPill(UI::CopyFrameText(bid), Trade::BarIntervalName(b), sel, false, 21, 5, 10))
                                    {
                                        g->Engine.SelectedBarIndex = b;
                                        Trade::Bridge::RequestMarketRefresh(&g->Engine, true);
                                    }
                                }
                                if (UI::IconButton(S("btn_refresh_mkt"), Icons::Id::Refresh,
                                        UI::ButtonOptions{}.Small().Ghost().KeyboardFocusable(false)).Activated())
                                {
                                    Trade::Bridge::RequestMarketRefresh(&g->Engine, true);
                                }
                            }
                            UI::EndContainer();
                        }
                        UI::EndContainer();

                        // Row 2: Rich Intraday 24h High/Low Range + Volume/Turnover + Mark/Index + Funding/Countdown/OI Strip
                        const f64 span24 = spec.High24h - spec.Low24h;
                        g->ActiveRangeFrac = span24 > 1e-12 ? (f32)((spec.LastPrice - spec.Low24h) / span24) : 0.5f;

                        UI::BeginContainer(S("mkt_telemetry_strip"), UI::ElementOptions{}
                            .Width(UI::SizeFill())
                            .Padding(UI::Padding(3, 8))
                            .Row()
                            .FlexWrap(true)
                            .AlignItems(UI::AlignItems::Center)
                            .Gap(3, 10)
                            .BackgroundColor(Endfield::WellBg())
                            .Border(UI::Border(1))
                            .BorderColor(Endfield::SubtleRingColor()));
                        {
                            SChar hiStr[28], loStr[28], hlCombo[64];
                            Trade::FormatPrice(hiStr, 28, spec.High24h, spec.TickSize);
                            Trade::FormatPrice(loStr, 28, spec.Low24h, spec.TickSize);
                            SStr_Format(hlCombo, S("%s / %s"), hiStr, loStr);

                            UI::BeginContainer(S("tm_hl"), UI::ElementOptions{}.Row().AlignItems(UI::AlignItems::Center).Gap(4));
                            {
                                const SChar* hlLbl = Trade::Tr(lang, S("24h高/低"), S("24H H/L"));
                                UI::Text(S("l"), FrameText(hlLbl),
                                    UI::TextOptions{}.FlexShrink(0).FontSize(9).FontFamily(Endfield::FontForText(hlLbl, true)).FontColor(Endfield::SteelText()).TextWrap(UI::TextWrap::NoWrap));
                                UI::Text(S("v"), FrameText(hlCombo),
                                    UI::TextOptions{}.FlexShrink(0).FontSize(10).FontFamily(Endfield::MonoFontFamily()).FontColor(Endfield::BodyText()).TextWrap(UI::TextWrap::NoWrap));
                                UI::MakeElement(S("range_bar"), UI::ElementOptions{}
                                    .FlexShrink(0)
                                    .Width(UI::SizePixels(30))
                                    .Height(UI::SizePixels(7))
                                    .PixelSnapping(false)
                                    .RenderForeground(RenderIntradayRangeBarBg));
                            }
                            UI::EndContainer();

                            SChar vbStr[24], vuStr[24], volCombo[64];
                            I18n::FormatCompactAmount(vbStr, 24, spec.VolBase24h);
                            I18n::FormatCompactUsd(vuStr, 24, spec.VolUsd24h);
                            SStr_Format(volCombo, S("%s %s · %s"), vbStr, spec.BaseCcy, vuStr);
                            BuildTelemetryCell(S("tm_vol"), I18n::TelemetryVolUsd24h(lang), volCombo, Endfield::BodyText());

                            SChar mkStr[28], ixStr[28], miCombo[64];
                            Trade::FormatPrice(mkStr, 28, spec.MarkPrice > 0.0 ? spec.MarkPrice : spec.LastPrice, spec.TickSize);
                            Trade::FormatPrice(ixStr, 28, spec.IndexPrice > 0.0 ? spec.IndexPrice : spec.LastPrice, spec.TickSize);
                            SStr_Format(miCombo, S("%s / %s"), mkStr, ixStr);
                            BuildTelemetryCell(S("tm_mark"), I18n::TelemetryMarkIndex(lang), miCombo, Endfield::SecondaryText());

                            if (spec.Type == Trade::InstType::Swap)
                            {
                                SChar fundStr[48];
                                I18n::FormatFundingRateAndCountdown(fundStr, 48, spec.FundingRate, spec.NextFundingTimeMs, g->Engine.LastMarketUpdateMs);
                                BuildTelemetryCell(S("tm_funding"), I18n::TelemetryFunding(lang), fundStr,
                                    spec.FundingRate >= 0.0 ? Endfield::AccentInk() : Endfield::CyanInk());

                                SChar oiStr[28];
                                I18n::FormatCompactUsd(oiStr, 28, spec.OpenInterestUsd);
                                BuildTelemetryCell(S("tm_oi"), I18n::TelemetryOpenInterest(lang), oiStr, Endfield::BodyText());
                            }
                        }
                        UI::EndContainer();

                        // Row 3: Two-Band Chart Toolbar — Modes & Main Overlays + Sub-Charts, Zoom & Expand
                        UI::BeginContainer(S("chart_toolbar"), UI::ElementOptions{}
                            .Width(UI::SizeFill())
                            .Column()
                            .Gap(3));
                        {
                            // Band A: 6 Chart Modes + 6 Main-Chart Overlays
                            UI::BeginContainer(S("ct_row_main"), UI::ElementOptions{}
                                .Width(UI::SizeFill())
                                .Row()
                                .FlexWrap(true)
                                .AlignItems(UI::AlignItems::Center)
                                .Gap(3));
                            {
                                for (u32 m = 0; m < (u32)Trade::Charts::ChartMode::Count; m++)
                                {
                                    SChar mid[16];
                                    SStr_Format(mid, S("mode_%u"), m);
                                    const auto modeVal = (Trade::Charts::ChartMode)m;
                                    const bool activeMode = (g->ChartView.Mode == modeVal);
                                    if (BuildToolbarPill(UI::CopyFrameText(mid), I18n::ChartModeName(lang, m), activeMode, false, 20, 6, 10))
                                    {
                                        g->ChartView.Mode = modeVal;
                                    }
                                }

                                UI::MakeElement(S("tb_sep_1"), UI::ElementOptions{}
                                    .Width(UI::SizePixels(1))
                                    .Height(UI::SizePixels(13))
                                    .Margin(UI::Margin(0, 2))
                                    .BackgroundColor(Endfield::SubtleRingColor()));

                                if (BuildToolbarPill(S("btn_toggle_ema"), I18n::ChartOverlayEma(lang), g->ChartView.ShowEma, true, 20, 6, 10))
                                    g->ChartView.ShowEma = !g->ChartView.ShowEma;

                                if (BuildToolbarPill(S("btn_toggle_ma"), I18n::ChartOverlayMa(lang), g->ChartView.ShowMa, true, 20, 6, 10))
                                    g->ChartView.ShowMa = !g->ChartView.ShowMa;

                                if (BuildToolbarPill(S("btn_toggle_boll"), I18n::ChartOverlayBoll(lang), g->ChartView.ShowBollinger, true, 20, 6, 10))
                                    g->ChartView.ShowBollinger = !g->ChartView.ShowBollinger;

                                if (BuildToolbarPill(S("btn_toggle_vwap"), I18n::ChartOverlayVwap(lang), g->ChartView.ShowVwap, true, 20, 6, 10))
                                    g->ChartView.ShowVwap = !g->ChartView.ShowVwap;

                                if (BuildToolbarPill(S("btn_toggle_sar"), I18n::ChartOverlaySar(lang), g->ChartView.ShowSar, true, 20, 6, 10))
                                    g->ChartView.ShowSar = !g->ChartView.ShowSar;

                                if (BuildToolbarPill(S("btn_toggle_pat"), I18n::ChartOverlayPat(lang), g->ChartView.ShowPatterns, true, 20, 6, 10))
                                    g->ChartView.ShowPatterns = !g->ChartView.ShowPatterns;
                            }
                            UI::EndContainer();

                            // Band B: 5 Sub-Charts (VOL/MACD/RSI/KDJ/ATR) + Chart-Direct Hint | Zoom (- / 64B / +) + Maximize (扩大/还原)
                            UI::BeginContainer(S("ct_row_sub"), UI::ElementOptions{}
                                .Width(UI::SizeFill())
                                .Row()
                                .AlignItems(UI::AlignItems::Center)
                                .JustifyContent(UI::JustifyContent::SpaceBetween)
                                .Gap(4));
                            {
                                UI::BeginContainer(S("sub_lhs"), UI::ElementOptions{}
                                    .FlexShrink(1)
                                    .MinWidth(UI::SizePixels(0))
                                    .Row()
                                    .AlignItems(UI::AlignItems::Center)
                                    .Gap(3));
                                {
                                    const SChar* subGrp = I18n::SubChartGroup(lang);
                                    UI::Text(S("sub_lbl"), FrameText(subGrp),
                                        UI::TextOptions{}
                                            .FlexShrink(0)
                                            .FontSize(9)
                                            .FontFamily(Endfield::FontForText(subGrp, true))
                                            .FontColor(Endfield::SteelText())
                                            .TextWrap(UI::TextWrap::NoWrap)
                                            .Margin(UI::Margin(0, 2, 0, 0)));

                                    if (BuildToolbarPill(S("btn_sub_vol"), I18n::SubChartVol(lang), g->ChartView.SubVol, true, 20, 6, 10))
                                        g->ChartView.SubVol = !g->ChartView.SubVol;
                                    if (BuildToolbarPill(S("btn_sub_macd"), I18n::SubChartMacd(lang), g->ChartView.SubMacd, true, 20, 6, 10))
                                        g->ChartView.SubMacd = !g->ChartView.SubMacd;
                                    if (BuildToolbarPill(S("btn_sub_rsi"), I18n::SubChartRsi(lang), g->ChartView.SubRsi, true, 20, 6, 10))
                                        g->ChartView.SubRsi = !g->ChartView.SubRsi;
                                    if (BuildToolbarPill(S("btn_sub_kdj"), I18n::SubChartKdj(lang), g->ChartView.SubKdj, true, 20, 6, 10))
                                        g->ChartView.SubKdj = !g->ChartView.SubKdj;
                                    if (BuildToolbarPill(S("btn_sub_atr"), I18n::SubChartAtr(lang), g->ChartView.SubAtr, true, 20, 6, 10))
                                        g->ChartView.SubAtr = !g->ChartView.SubAtr;

                                    const SChar* ordHint = I18n::ChartOrderHintTag(lang);
                                    UI::Text(S("ord_hint"), FrameText(ordHint),
                                        UI::TextOptions{}
                                            .FlexShrink(1)
                                            .MinWidth(UI::SizePixels(0))
                                            .Margin(UI::Margin(0, 0, 0, 4))
                                            .FontSize(9)
                                            .FontFamily(Endfield::FontForText(ordHint, true))
                                            .FontColor(Endfield::SteelText())
                                            .TextWrap(UI::TextWrap::NoWrap)
                                            .TextOverflow(Renderer::TextOverflow::Ellipsis));
                                }
                                UI::EndContainer();

                                UI::BeginContainer(S("zoom_rhs"), UI::ElementOptions{}
                                    .FlexShrink(0)
                                    .Row()
                                    .AlignItems(UI::AlignItems::Center)
                                    .Gap(3));
                                {
                                    if (BuildToolbarPill(S("btn_zoom_out"), I18n::ZoomOutBtn(), false, false, 20, 6, 11))
                                        Trade::Charts::ZoomChart(&g->ChartView, 1.35f, totalBars);

                                    SChar zoomCnt[20];
                                    I18n::FormatZoomBarCount(zoomCnt, 20, lang, g->ChartView.VisibleBars);
                                    if (BuildToolbarPill(S("btn_zoom_reset"), zoomCnt, false, false, 20, 6, 9))
                                        Trade::Charts::ResetChartViewport(&g->ChartView);

                                    if (BuildToolbarPill(S("btn_zoom_in"), I18n::ZoomInBtn(), false, false, 20, 6, 11))
                                        Trade::Charts::ZoomChart(&g->ChartView, 0.74f, totalBars);

                                    UI::MakeElement(S("tb_sep_2"), UI::ElementOptions{}
                                        .Width(UI::SizePixels(1))
                                        .Height(UI::SizePixels(13))
                                        .Margin(UI::Margin(0, 2))
                                        .BackgroundColor(Endfield::SubtleRingColor()));

                                    if (BuildToolbarPill(S("btn_chart_expand"),
                                            I18n::ChartExpandBtn(lang, g->ChartView.ChartMaximized),
                                            g->ChartView.ChartMaximized, false, 20, 7, 10))
                                    {
                                        g->ChartView.ChartMaximized = !g->ChartView.ChartMaximized;
                                    }
                                }
                                UI::EndContainer();
                            }
                            UI::EndContainer();
                        }
                        UI::EndContainer();

                        // Chart Stage Container (hosts kline_canvas + absolute floating chart_ord_card)
                        UI::BeginContainer(S("chart_stage"), UI::ElementOptions{}
                            .Width(UI::SizeFill())
                            .FlexGrow(1)
                            .MinHeight(UI::SizePixels(0))
                            .Column());
                        {
                            Trade::Charts::BuildCandlestickCanvas(S("kline_canvas"), &g->Engine, &g->ChartView);
                            BuildFloatingChartOrderCard();
                        }
                        UI::EndContainer();
                    }
                    UI::EndContainer();

                    // Right inside Center: Visual OrderBook Depth Ladder (bilingual)
                    const f64 pickedBookPx = Trade::Charts::BuildOrderBookPanel(S("orderbook_panel"), &g->Engine, g->ChartView.UseChinese);
                    if (pickedBookPx > 0.0)
                    {
                        g->TicketType = Trade::OrderType::Limit;
                        g->TicketPrice = pickedBookPx;
                    }
                }
                UI::EndContainer();

                // Lower Blotter Stage (hidden when ChartMaximized is active so main K-line covers both sub-charts & blotter!)
                if (!g->ChartView.ChartMaximized)
                {
                    BuildBlotterPanel();
                }
            }
            UI::EndContainer();
        }

        // =====================================================================
        // 5. Right Rail: Simulated Order Ticket + AI Tactical Copilot
        // =====================================================================
        void BuildOrderTicketSection()
        {
            if (g->TicketBoundInst != g->Engine.SelectedInstrument)
                SyncTicketToInstrument(g->Engine.SelectedInstrument);

            const Trade::UiLang lang = g->Engine.Language;
            const Trade::InstrumentSpec& spec = Trade::ActiveInstrument(&g->Engine);
            const u8 pxDecimals = PriceDecimalsForTick(spec.TickSize);
            const u8 qtyDecimals = QtyDecimalsForLot(spec.LotSize);

            UI::BeginContainer(S("ticket_panel"), UI::ElementOptions{}
                .Width(UI::SizeFill())
                .Column()
                .Gap(5)
                .Padding(UI::Padding(10))
                .PixelSnapping(false)
                .RenderBackground(Endfield::RenderDarkChamferPanel));
            {
                Endfield::BuildSectionHeader(S("hdr_ticket"), I18n::TicketLead(lang), I18n::TicketTitle(lang),
                    spec.InstId, I18n::InstSwapOrSpot(lang, spec.Type));

                // BUY / SELL direction buttons
                UI::BeginContainer(S("side_row"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().Gap(6));
                {
                    const bool isBuy = g->TicketSide == Trade::OrderSide::Buy;
                    if (UI::Button(S("btn_side_buy"),
                            FrameText(I18n::TicketBuyBtn(lang, spec.Type)),
                            isBuy ? UI::ButtonOptions{}.Small().FlexGrow(1).Primary().KeyboardFocusable(false)
                                  : UI::ButtonOptions{}.Small().FlexGrow(1).Secondary().KeyboardFocusable(false)).Activated())
                        g->TicketSide = Trade::OrderSide::Buy;

                    if (UI::Button(S("btn_side_sell"),
                            FrameText(I18n::TicketSellBtn(lang, spec.Type)),
                            !isBuy ? UI::ButtonOptions{}.Small().FlexGrow(1).Danger().KeyboardFocusable(false)
                                   : UI::ButtonOptions{}.Small().FlexGrow(1).Secondary().KeyboardFocusable(false)).Activated())
                        g->TicketSide = Trade::OrderSide::Sell;
                }
                UI::EndContainer();

                // MARKET / LIMIT + Leverage row
                UI::BeginContainer(S("type_row"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().AlignItems(UI::AlignItems::Center).Gap(4));
                {
                    const bool isMkt = g->TicketType == Trade::OrderType::Market;
                    if (BuildToolbarPill(S("btn_type_market"), I18n::TicketMarketBtn(lang), isMkt, false, 23, 8, 10))
                        g->TicketType = Trade::OrderType::Market;

                    if (BuildToolbarPill(S("btn_type_limit"), I18n::TicketLimitBtn(lang), !isMkt, false, 23, 8, 10))
                    {
                        g->TicketType = Trade::OrderType::Limit;
                        if (g->TicketPrice <= 0.0) g->TicketPrice = spec.LastPrice;
                    }

                    if (spec.Type == Trade::InstType::Swap)
                    {
                        UI::MakeElement(S("sp"), UI::ElementOptions{}.FlexGrow(1).MinWidth(UI::SizePixels(2)).Height(UI::SizePixels(1)));
                        constexpr f64 c_levs[] = { 1.0, 3.0, 5.0, 10.0, 20.0 };
                        for (u32 li = 0; li < 5; li++)
                        {
                            SChar lid[16], llbl[12];
                            SStr_Format(lid, S("lev_%u"), li);
                            SStr_Format(llbl, S("%.0fx"), c_levs[li]);
                            const bool sel = fabs(g->TicketLeverage - c_levs[li]) < 0.1;
                            if (BuildToolbarPill(UI::CopyFrameText(lid), llbl, sel, true, 22, 6, 10))
                                g->TicketLeverage = c_levs[li];
                        }
                    }
                }
                UI::EndContainer();

                // Price (Limit) & Quantity fields
                if (g->TicketType == Trade::OrderType::Limit)
                {
                    UI::BeginContainer(S("px_row"), UI::ElementOptions{}
                        .Width(UI::SizeFill())
                        .Row()
                        .AlignItems(UI::AlignItems::Center)
                        .JustifyContent(UI::JustifyContent::SpaceBetween)
                        .Gap(6));
                    {
                        const SChar* pxLbl = I18n::TicketLimitPxLabel(lang);
                        UI::Text(S("lbl"), FrameText(pxLbl),
                            UI::TextOptions{}
                                .FontSize(10)
                                .FontFamily(Endfield::FontForText(pxLbl, true))
                                .FontColor(Endfield::SteelText()));
                        const UI::NumberField::Result pr = UI::NumberField::Build(S("ticket_price"), g->PriceField, g->TicketPrice,
                            UI::NumberField::Options{}.Small().Min(0.0).Step(spec.TickSize).Decimals(pxDecimals).Width(UI::SizePixels(188)));
                        if (pr.Changed) g->TicketPrice = pr.Value;
                    }
                    UI::EndContainer();
                }

                UI::BeginContainer(S("qty_row"), UI::ElementOptions{}
                    .Width(UI::SizeFill())
                    .Row()
                    .AlignItems(UI::AlignItems::Center)
                    .JustifyContent(UI::JustifyContent::SpaceBetween)
                    .Gap(6));
                {
                    SChar qLbl[32];
                    I18n::FormatTicketSizeLabel(qLbl, 32, lang, spec.BaseCcy);
                    UI::Text(S("lbl"), FrameText(qLbl),
                        UI::TextOptions{}
                            .FontSize(10)
                            .FontFamily(Endfield::FontForText(qLbl, true))
                            .FontColor(Endfield::SteelText()));
                    const UI::NumberField::Result qr = UI::NumberField::Build(S("ticket_qty"), g->QtyField, g->TicketQty,
                        UI::NumberField::Options{}.Small().Min(0.0).Step(spec.LotSize).Decimals(qtyDecimals).Width(UI::SizePixels(188)));
                    if (qr.Changed) g->TicketQty = qr.Value;
                }
                UI::EndContainer();

                // Quick % sizing strip
                UI::BeginContainer(S("pct_row"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().Gap(4));
                {
                    if (UI::Button(S("qty_25"), FrameText(S("25%")), UI::ButtonOptions{}.Small().FlexGrow(1).Ghost().KeyboardFocusable(false)).Activated()) ApplyQuickPercentSize(0.25);
                    if (UI::Button(S("qty_50"), FrameText(S("50%")), UI::ButtonOptions{}.Small().FlexGrow(1).Ghost().KeyboardFocusable(false)).Activated()) ApplyQuickPercentSize(0.50);
                    if (UI::Button(S("qty_75"), FrameText(S("75%")), UI::ButtonOptions{}.Small().FlexGrow(1).Ghost().KeyboardFocusable(false)).Activated()) ApplyQuickPercentSize(0.75);
                    if (UI::Button(S("qty_100"), FrameText(I18n::TicketMaxBtn(lang)), UI::ButtonOptions{}.Small().FlexGrow(1).Ghost().KeyboardFocusable(false)).Activated()) ApplyQuickPercentSize(0.98);
                }
                UI::EndContainer();

                // TP / SL row
                UI::BeginContainer(S("tpsl_row"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().Gap(6));
                {
                    UI::BeginContainer(S("tp_c"), UI::ElementOptions{}.FlexGrow(1).Column().Gap(2));
                    {
                        const SChar* tpLbl = I18n::TicketTpLabel(lang);
                        UI::Text(S("l"), FrameText(tpLbl),
                            UI::TextOptions{}
                                .FontSize(9)
                                .FontFamily(Endfield::FontForText(tpLbl, true))
                                .FontColor(Endfield::SteelText()));
                        const UI::NumberField::Result tr = UI::NumberField::Build(S("ticket_tp"), g->TpField, g->TicketTp,
                            UI::NumberField::Options{}.Small().Min(0.0).Step(spec.TickSize * 10.0).Decimals(pxDecimals).Width(UI::SizeFill()));
                        if (tr.Changed) g->TicketTp = tr.Value;
                    }
                    UI::EndContainer();

                    UI::BeginContainer(S("sl_c"), UI::ElementOptions{}.FlexGrow(1).Column().Gap(2));
                    {
                        const SChar* slLbl = I18n::TicketSlLabel(lang);
                        UI::Text(S("l"), FrameText(slLbl),
                            UI::TextOptions{}
                                .FontSize(9)
                                .FontFamily(Endfield::FontForText(slLbl, true))
                                .FontColor(Endfield::SteelText()));
                        const UI::NumberField::Result sr = UI::NumberField::Build(S("ticket_sl"), g->SlField, g->TicketSl,
                            UI::NumberField::Options{}.Small().Min(0.0).Step(spec.TickSize * 10.0).Decimals(pxDecimals).Width(UI::SizeFill()));
                        if (sr.Changed) g->TicketSl = sr.Value;
                    }
                    UI::EndContainer();
                }
                UI::EndContainer();

                // Estimated Margin & Confirm toggle
                const f64 refPx = (g->TicketType == Trade::OrderType::Limit && g->TicketPrice > 0.0) ? g->TicketPrice : spec.LastPrice;
                const f64 lev = spec.Type == Trade::InstType::Spot ? 1.0 : g->TicketLeverage;
                const f64 estMargin = (refPx * g->TicketQty) / (lev > 0.0 ? lev : 1.0);
                SChar estTxt[64];
                I18n::FormatEstMargin(estTxt, 64, lang, estMargin);

                UI::BeginContainer(S("opt_row"), UI::ElementOptions{}
                    .Width(UI::SizeFill())
                    .Row()
                    .AlignItems(UI::AlignItems::Center)
                    .JustifyContent(UI::JustifyContent::SpaceBetween)
                    .Gap(6));
                {
                    if (UI::Checkbox(S("chk_confirm_band"), g->UseConfirmBand, FrameText(I18n::TicketConfirmBandChk(lang)),
                            UI::CheckboxOptions{}.KeyboardFocusable(false)).Toggled)
                        g->UseConfirmBand = !g->UseConfirmBand;
                    UI::Text(S("est"), FrameText(estTxt),
                        UI::TextOptions{}
                            .FontSize(10)
                            .FontFamily(Endfield::FontForText(estTxt, true))
                            .FontColor(Endfield::AccentInk())
                            .TextWrap(UI::TextWrap::NoWrap));
                }
                UI::EndContainer();

                // Endfield Signature Chamfered Primary Submit Button (Focal Signal Yellow CTA)
                SChar submitLbl[64];
                I18n::FormatSubmitOrderBtn(submitLbl, 64, lang, g->TicketSide, g->TicketType);

                UI::BeginButton(S("btn_submit_order"), UI::ButtonOptions{}
                    .Width(UI::SizeFill())
                    .Height(UI::SizePixels(34))
                    .JustifyContent(UI::JustifyContent::Center)
                    .AlignItems(UI::AlignItems::Center)
                    .KeyboardFocusable(false)
                    .PixelSnapping(false)
                    .SuppressInteractionOverlays()
                    .RenderBackground(Endfield::RenderPrimaryYellowBtnBg));
                {
                    UI::Text(S("lbl"), FrameText(submitLbl),
                        UI::TextOptions{}
                            .FontSize(12)
                            .Bold()
                            .FontFamily(Endfield::FontForText(submitLbl, false))
                            .FontColor(Endfield::Tokens::NearBlack));
                }
                if (UI::EndButton().Activated())
                {
                    Trade::StageOrSubmitOrder(&g->Engine, g->Engine.SelectedInstrument,
                        g->TicketSide, g->TicketType, g->TicketPrice, g->TicketQty,
                        g->TicketLeverage, g->TicketTp, g->TicketSl, g->TicketReduceOnly,
                        Trade::OrderSource::Manual, g->UseConfirmBand, NowSeconds());
                }
            }
            UI::EndContainer();
        }

        void BuildAiCopilotSection()
        {
            const Trade::UiLang lang = g->Engine.Language;
            const Trade::AiCopilotState& ai = g->Engine.AiState;
            const SChar* protoTag = I18n::AiProtocolTag(lang, g->Engine.AiCfg.Protocol);

            UI::BeginContainer(S("ai_panel"), UI::ElementOptions{}
                .Width(UI::SizeFill())
                .FlexGrow(1)
                .MinHeight(UI::SizePixels(0))
                .Column()
                .Gap(6)
                .Padding(UI::Padding(10))
                .PixelSnapping(false)
                .RenderBackground(Endfield::RenderDarkChamferPanel));
            {
                Endfield::BuildSectionHeader(S("hdr_ai"), I18n::AiLead(lang), I18n::AiTitle(lang),
                    ai.LastSourceLabel, protoTag);

                // Custom prompt + Analyze button
                UI::BeginContainer(S("ai_input_row"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().Gap(5));
                {
                    UI::TextInput::Build(S("ai_prompt"), g->AiPromptInput,
                        UI::TextInput::Options{}.Small().FlexGrow(1).Placeholder(I18n::AiPromptPlaceholder(lang)));

                    if (UI::Button(S("btn_ai_analyze"),
                            FrameText(I18n::AiAnalyzeBtn(lang, ai.Busy)),
                            UI::ButtonOptions{}.Small().Primary().KeyboardFocusable(false).Disabled(ai.Busy)).Activated())
                    {
                        const SString pStr = UI::TextInput::Text(g->AiPromptInput);
                        Trade::Ai::RequestAnalysis(&g->Engine, pStr.Data ? pStr.Data->Base : S(""));
                    }
                }
                UI::EndContainer();

                // Scrollable Briefing + Endfield Mineral Strategy Cards
                UI::BeginContainer(S("ai_scroll"), UI::ElementOptions{}
                    .Width(UI::SizeFill())
                    .FlexGrow(1)
                    .MinHeight(UI::SizePixels(0))
                    .Column()
                    .Gap(6)
                    .Overflow(UI::Overflow::Auto));
                {
                    // Regime & summary box
                    UI::BeginContainer(S("ai_brief"), UI::ElementOptions{}
                        .Width(UI::SizeFill())
                        .Padding(UI::Padding(5, 8, 5, 10))
                        .Column()
                        .Gap(3)
                        .BackgroundColor(Endfield::WellBg())
                        .Border(UI::Border(1, 1, 1, 3))
                        .BorderColor(Endfield::Tokens::Cyan));
                    {
                        UI::Text(S("reg"), FrameText(ai.MarketRegime),
                            UI::TextOptions{}
                                .FontSize(10)
                                .Bold()
                                .FontFamily(Endfield::FontForText(ai.MarketRegime, true))
                                .FontColor(Endfield::CyanInk()));
                        UI::Text(S("sum"), FrameText(ai.Summary),
                            UI::TextOptions{}
                                .Width(UI::SizeFill())
                                .FontSize(10)
                                .FontFamily(Endfield::FontForText(ai.Summary, false))
                                .FontColor(Endfield::BodyText())
                                .TextWrap(UI::TextWrap::Wrap));
                    }
                    UI::EndContainer();

                    // Endfield Mineral Action Cards (#E6E7E2 -> #C7C8C3 with #121212 ink)
                    for (u32 i = 0; i < ai.SignalCount; i++)
                    {
                        const Trade::AiSignalCard& sigCard = ai.Signals[i];
                        if (!sigCard.Valid) continue;

                        SChar cardId[24], fillId[24], execId[24];
                        SStr_Format(cardId, S("ai_card_%u"), i);
                        SStr_Format(fillId, S("ai_fill_%u"), i);
                        SStr_Format(execId, S("ai_exec_%u"), i);

                        UI::BeginContainer(UI::CopyFrameText(cardId), UI::ElementOptions{}
                            .Width(UI::SizeFill())
                            .Padding(UI::Padding(8, 10, 8, 12))
                            .Column()
                            .Gap(4)
                            .Hoverable()
                            .PixelSnapping(false)
                            .RenderBackground(Endfield::RenderMineralCardBg));
                        {
                            // Micro-tag header row
                            UI::BeginContainer(S("top"), UI::ElementOptions{}
                                .Width(UI::SizeFill())
                                .Row()
                                .JustifyContent(UI::JustifyContent::SpaceBetween)
                                .AlignItems(UI::AlignItems::Center)
                                .Gap(6));
                            {
                                UI::Text(S("ttl"), FrameText(sigCard.Title),
                                    UI::TextOptions{}
                                        .FlexShrink(1)
                                        .MinWidth(UI::SizePixels(0))
                                        .FontSize(12)
                                        .Bold()
                                        .FontFamily(Endfield::FontForText(sigCard.Title, false))
                                        .FontColor(Endfield::Tokens::PlateInk)
                                        .TextWrap(UI::TextWrap::NoWrap)
                                        .TextOverflow(Renderer::TextOverflow::Ellipsis));

                                SChar confBadge[32];
                                I18n::FormatAiConfidence(confBadge, 32, lang, sigCard.ConfidencePct);
                                UI::BeginContainer(S("tag"), UI::ElementOptions{}
                                    .FlexShrink(0)
                                    .Padding(UI::Padding(2, 6))
                                    .BackgroundColor(Endfield::Tokens::MicroTagBg));
                                {
                                    UI::Text(S("t"), FrameText(confBadge),
                                        UI::TextOptions{}
                                            .FontSize(9)
                                            .Bold()
                                            .FontFamily(Endfield::FontForText(confBadge, true))
                                            .FontColor(Endfield::Tokens::Yellow));
                                }
                                UI::EndContainer();
                            }
                            UI::EndContainer();

                            // Parameters line
                            SChar eStr[24], qStr[24], tpStr[24], slStr[24], metaLine[192];
                            Trade::FormatPrice(eStr, 24, sigCard.EntryPrice);
                            Trade::FormatQty(qStr, 24, sigCard.Quantity);
                            Trade::FormatPrice(tpStr, 24, sigCard.TpPrice);
                            Trade::FormatPrice(slStr, 24, sigCard.SlPrice);
                            I18n::FormatAiSignalParams(metaLine, 192, lang, sigCard.Side, sigCard.OrdType,
                                qStr, eStr, sigCard.Leverage, tpStr, slStr);

                            UI::Text(S("params"), FrameText(metaLine),
                                UI::TextOptions{}
                                    .Width(UI::SizeFill())
                                    .FontSize(10)
                                    .Bold()
                                    .FontFamily(Endfield::FontForText(metaLine, true))
                                    .FontColor(sigCard.Side == Trade::OrderSide::Buy ? Endfield::Tokens::GreenInkLight : Endfield::Tokens::RedInkLight)
                                    .TextWrap(UI::TextWrap::Wrap));

                            UI::Text(S("rat"), FrameText(sigCard.Rationale),
                                UI::TextOptions{}
                                    .Width(UI::SizeFill())
                                    .FontSize(11)
                                    .FontFamily(Endfield::FontForText(sigCard.Rationale, false))
                                    .FontColor(Endfield::Tokens::PlateInk)
                                    .TextWrap(UI::TextWrap::Wrap));

                            UI::Text(S("rsk"), FrameText(sigCard.RiskNote),
                                UI::TextOptions{}
                                    .Width(UI::SizeFill())
                                    .FontSize(10)
                                    .FontFamily(Endfield::FontForText(sigCard.RiskNote, false))
                                    .FontColor(Endfield::Tokens::PlateSub)
                                    .TextWrap(UI::TextWrap::Wrap));

                            // Action strip
                            UI::BeginContainer(S("acts"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().Gap(6).Margin(UI::Margin(2, 0, 0, 0)));
                            {
                                if (UI::Button(UI::CopyFrameText(fillId), FrameText(I18n::AiFillTicketBtn(lang)),
                                        UI::ButtonOptions{}.Small().FlexGrow(1).Secondary().KeyboardFocusable(false)).Activated())
                                {
                                    LoadAiSignalIntoTicket(sigCard);
                                }
                                if (UI::Button(UI::CopyFrameText(execId), FrameText(I18n::AiSimExecuteBtn(lang)),
                                        UI::ButtonOptions{}.Small().FlexGrow(1).Primary().KeyboardFocusable(false)).Activated())
                                {
                                    LoadAiSignalIntoTicket(sigCard);
                                    const i32 idx = Trade::FindInstrumentIndex(&g->Engine, sigCard.InstId);
                                    if (idx >= 0)
                                    {
                                        Trade::StageOrSubmitOrder(&g->Engine, (u32)idx,
                                            sigCard.Side, sigCard.OrdType, sigCard.EntryPrice, sigCard.Quantity,
                                            sigCard.Leverage, sigCard.TpPrice, sigCard.SlPrice, false,
                                            Trade::OrderSource::AiCopilot, g->UseConfirmBand, NowSeconds());
                                    }
                                }
                            }
                            UI::EndContainer();
                        }
                        UI::EndContainer();
                    }
                }
                UI::EndContainer();
            }
            UI::EndContainer();
        }

        void BuildRightRail()
        {
            UI::BeginContainer(S("right_rail"), UI::ElementOptions{}
                .Width(UI::SizePixels(334))
                .Height(UI::SizeFill())
                .Column()
                .Gap(8));
            {
                BuildOrderTicketSection();
                BuildAiCopilotSection();
            }
            UI::EndContainer();
        }

        // =====================================================================
        // 6. Overlays: Endfield ConfirmBand + AI Config Modal + Toasts
        // =====================================================================
        void BuildConfirmBandOverlay()
        {
            if (!g->Engine.Confirm.Active) return;

            if (UI::CancelPressed())
            {
                g->Engine.Confirm.Active = false;
                return;
            }

            const Trade::UiLang lang = g->Engine.Language;
            const Trade::PendingConfirmOrder c = g->Engine.Confirm;

            UI::BeginFloatingLayer(UI::Layer::Modal);
            UI::BeginContainer(S("confirm_scrim"), UI::ElementOptions{}
                .Position(UI::Position::Absolute)
                .Inset(UI::Inset(0))
                .Width(UI::SizeFill())
                .Height(UI::SizeFill())
                .JustifyContent(UI::JustifyContent::Center)
                .AlignItems(UI::AlignItems::Center)
                .BackgroundColor(Color(0, 0, 0, 155)));
            {
                UI::BeginContainer(S("confirm_band"), UI::ElementOptions{}
                    .Width(UI::SizeFill())
                    .Padding(UI::Padding(18, 48))
                    .Row()
                    .AlignItems(UI::AlignItems::Center)
                    .JustifyContent(UI::JustifyContent::SpaceBetween)
                    .Gap(24)
                    .PixelSnapping(false)
                    .RenderBackground(Endfield::RenderConfirmBandBg));
                {
                    UI::BeginContainer(S("cb_text"), UI::ElementOptions{}.FlexShrink(1).MinWidth(UI::SizePixels(0)).Column().Gap(4));
                    {
                        SChar title[160];
                        I18n::FormatConfirmTitle(title, 160, lang, c.InstId, Trade::ActiveLedger(&g->Engine).Name);
                        UI::Text(S("t"), FrameText(title),
                            UI::TextOptions{}
                                .FontSize(15)
                                .Bold()
                                .FontFamily(Endfield::FontForText(title, false))
                                .FontColor(Endfield::Tokens::Yellow));

                        SChar qStr[24], pStr[24], desc[256];
                        Trade::FormatQty(qStr, 24, c.Quantity);
                        Trade::FormatPrice(pStr, 24, c.Price);
                        I18n::FormatConfirmDesc(desc, 256, lang, c.Side, c.OrdType, qStr, pStr, c.Leverage, c.EstMargin, c.EstFee);
                        UI::Text(S("d"), FrameText(desc),
                            UI::TextOptions{}
                                .Width(UI::SizeFill())
                                .FontSize(12)
                                .FontFamily(Endfield::FontForText(desc, true))
                                .FontColor(Color(0xE8E8E2))
                                .TextWrap(UI::TextWrap::Wrap));
                    }
                    UI::EndContainer();

                    UI::BeginContainer(S("cb_btns"), UI::ElementOptions{}.FlexShrink(0).Row().Gap(10));
                    {
                        if (UI::Button(S("btn_confirm_cancel"), FrameText(I18n::ConfirmCancelBtn(lang)),
                                UI::ButtonOptions{}.Secondary()).Activated())
                        {
                            g->Engine.Confirm.Active = false;
                        }
                        if (UI::Button(S("btn_confirm_accept"), FrameText(I18n::ConfirmAcceptBtn(lang)),
                                UI::ButtonOptions{}.Primary()).Activated())
                        {
                            g->Engine.Confirm.Active = false;
                            const i32 idx = Trade::FindInstrumentIndex(&g->Engine, c.InstId);
                            if (idx >= 0)
                            {
                                Trade::ExecuteOrderNow(&g->Engine, (u32)idx,
                                    c.Side, c.OrdType, c.Price, c.Quantity,
                                    c.Leverage, c.TpPrice, c.SlPrice, c.ReduceOnly,
                                    c.Source, NowSeconds());
                            }
                        }
                    }
                    UI::EndContainer();
                }
                UI::EndContainer();
            }
            UI::EndContainer();
            UI::EndFloatingLayer();
        }

        void BuildAiConfigModal()
        {
            if (!UI::Modal::IsOpen(g->AiConfigModal)) return;

            const Trade::UiLang lang = g->Engine.Language;

            if (UI::Modal::Begin(S("ai_config_modal"), g->AiConfigModal,
                    UI::Modal::Options{}.Title(I18n::AiModalTitle(lang)).Width(UI::SizePixels(480))))
            {
                UI::BeginContainer(S("cfg_body"), UI::ElementOptions{}.Width(UI::SizeFill()).Column().Gap(10));
                {
                    const SChar* pLbl = I18n::AiModalProtoLabel(lang);
                    UI::Text(S("p_lbl"), FrameText(pLbl),
                        UI::TextOptions{}.FontSize(10).FontFamily(Endfield::FontForText(pLbl, true)).FontColor(Endfield::SteelText()));

                    UI::SegmentedButtonItem protos[3] = {
                        { FrameText(I18n::AiModalProtoOpenAi(lang)) },
                        { FrameText(I18n::AiModalProtoGemini(lang)) },
                        { FrameText(I18n::AiModalProtoLocalQuant(lang)) }
                    };
                    const i32 picked = UI::SegmentedButton(S("ai_proto_seg"), protos, 3, (i32)g->Engine.AiCfg.Protocol,
                        UI::SegmentedButtonOptions{}.Small().Width(UI::SizeFill())).ClickedIndex;
                    if (picked >= 0 && picked != (i32)g->Engine.AiCfg.Protocol)
                    {
                        g->Engine.AiCfg.Protocol = (Trade::AiProtocol)picked;
                        if (picked == 1)
                        {
                            UI::TextInput::SetText(g->AiBaseUrlInput, S("https://generativelanguage.googleapis.com/v1beta"), 48);
                            UI::TextInput::SetText(g->AiModelInput, S("gemini-2.5-flash"), 16);
                        }
                        else if (picked == 0)
                        {
                            UI::TextInput::SetText(g->AiBaseUrlInput, S("https://api.openai.com/v1"), 25);
                            UI::TextInput::SetText(g->AiModelInput, S("gpt-4o-mini"), 11);
                        }
                    }

                    const SChar* uLbl = I18n::AiModalBaseUrlLabel(lang);
                    UI::Text(S("u_lbl"), FrameText(uLbl),
                        UI::TextOptions{}.FontSize(10).FontFamily(Endfield::FontForText(uLbl, true)).FontColor(Endfield::SteelText()));
                    UI::TextInput::Build(S("ai_cfg_url"), g->AiBaseUrlInput,
                        UI::TextInput::Options{}.Small().Width(UI::SizeFill()).Placeholder(S("https://api.openai.com/v1")));

                    const SChar* mLbl = I18n::AiModalModelLabel(lang);
                    UI::Text(S("m_lbl"), FrameText(mLbl),
                        UI::TextOptions{}.FontSize(10).FontFamily(Endfield::FontForText(mLbl, true)).FontColor(Endfield::SteelText()));
                    UI::TextInput::Build(S("ai_cfg_model"), g->AiModelInput,
                        UI::TextInput::Options{}.Small().Width(UI::SizeFill()).Placeholder(S("gpt-4o-mini / gemini-2.5-flash")));

                    const SChar* kLbl = I18n::AiModalApiKeyLabel(lang);
                    UI::Text(S("k_lbl"), FrameText(kLbl),
                        UI::TextOptions{}.FontSize(10).FontFamily(Endfield::FontForText(kLbl, true)).FontColor(Endfield::SteelText()));
                    UI::TextInput::Build(S("ai_cfg_key"), g->AiApiKeyInput,
                        UI::TextInput::Options{}.Small().Width(UI::SizeFill()).Password().Revealable().Placeholder(S("sk-... / AIza...")));
                }
                UI::EndContainer();

                UI::Modal::BeginFooter(g->AiConfigModal);
                {
                    if (UI::Button(S("btn_ai_cfg_cancel"), FrameText(I18n::AiModalCancelBtn(lang)), UI::ButtonOptions{}.Secondary()).Activated())
                    {
                        UI::Modal::Close(g->AiConfigModal);
                    }
                    if (UI::Button(S("btn_ai_cfg_save"), FrameText(I18n::AiModalSaveBtn(lang)), UI::ButtonOptions{}.Primary()).Activated())
                    {
                        const SString uStr = UI::TextInput::Text(g->AiBaseUrlInput);
                        const SString mStr = UI::TextInput::Text(g->AiModelInput);
                        const SString kStr = UI::TextInput::Text(g->AiApiKeyInput);
                        SStr_Copy(g->Engine.AiCfg.BaseUrl, uStr.Data ? uStr.Data->Base : S(""));
                        SStr_Copy(g->Engine.AiCfg.ModelName, mStr.Data ? mStr.Data->Base : S(""));
                        SStr_Copy(g->Engine.AiCfg.ApiKey, kStr.Data ? kStr.Data->Base : S(""));
                        Trade::SaveEngineState(&g->Engine);
                        UI::Modal::Close(g->AiConfigModal);
                    }
                }
                UI::Modal::EndFooter(g->AiConfigModal);
            }
            UI::Modal::End(g->AiConfigModal);
        }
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

        g = SArena_Push<AppState>(permanentArena);
        Trade::InitializeEngine(&g->Engine, appDataDirectory);
        Trade::Charts::InitViewState(&g->ChartView);
        g->ChartView.UseChinese = Trade::IsZh(g->Engine.Language);
        Endfield::SetLanguageTypography(g->ChartView.UseChinese);

        g->WatchFilter = 0;
        g->WatchAddOpen = false;
        g->BlotterTab = 0;
        g->TicketSide = Trade::OrderSide::Buy;
        g->TicketType = Trade::OrderType::Market;
        g->TicketLeverage = 3.0;
        g->UseConfirmBand = true;
        g->TicketBoundInst = UINT32_MAX;
        g->SyncedDraftRevision = 0;
        g->ActiveRangeFrac = 0.5f;
        SyncTicketToInstrument(g->Engine.SelectedInstrument);

        g->PriceField = UI::NumberField::MakeState();
        g->QtyField = UI::NumberField::MakeState();
        g->TpField = UI::NumberField::MakeState();
        g->SlField = UI::NumberField::MakeState();

        g->ChartPriceField = UI::NumberField::MakeState();
        g->ChartQtyField = UI::NumberField::MakeState();
        g->ChartTpField = UI::NumberField::MakeState();
        g->ChartSlField = UI::NumberField::MakeState();

        g->WatchSearchInput = UI::TextInput::MakeState(128);
        g->AiPromptInput = UI::TextInput::MakeState(256);
        g->AiBaseUrlInput = UI::TextInput::MakeState(256);
        g->AiModelInput = UI::TextInput::MakeState(128);
        g->AiApiKeyInput = UI::TextInput::MakeState(256);

        g->AiConfigModal = UI::Modal::MakeState();
        g->Toasts = UI::Toast::MakeState(8);

        Trade::Ai::Initialize(permanentArena, &g->Engine);
        Trade::Bridge::Initialize(permanentArena, &g->Engine);
    }

    void Begin()
    {
        HandleGlobalChartShortcuts();
        Trade::Bridge::Tick(&g->Engine, UI::GetFrameTimeUs());
        if (Trade::Charts::NeedsMoreHistory(&g->Engine, &g->ChartView))
        {
            Trade::Bridge::RequestMoreHistory(&g->Engine, g->Engine.SelectedInstrument);
        }
        FlushEngineToast();
    }

    void Build()
    {
        const bool isZh = Trade::IsZh(g->Engine.Language);
        g->ChartView.UseChinese = isZh;
        Endfield::SetLanguageTypography(isZh);

        BuildTopAppBar();

        const u16 pad = 10;
        UI::BeginContainer(S("hud_root"), UI::ElementOptions{}
            .Width(UI::SizeFill())
            .Height(UI::SizeFill())
            .Column()
            .Gap(8)
            .Padding(UI::Padding((u16)(UI::AppBarHeight() + pad), pad, pad, pad))
            .Overflow(UI::Overflow::Hidden));
        {
            BuildTelemetryStrip();

            UI::BeginContainer(S("workspace"), UI::ElementOptions{}
                .Width(UI::SizeFill())
                .FlexGrow(1)
                .MinHeight(UI::SizePixels(0))
                .Row()
                .Gap(8));
            {
                BuildLeftWatchlistRail();
                BuildCenterStage();
                BuildRightRail();
            }
            UI::EndContainer();
        }
        UI::EndContainer();

        BuildConfirmBandOverlay();
        BuildAiConfigModal();
        UI::Toast::Build(S("toast_host"), g->Toasts,
            UI::Toast::Options{}
                .Corner(UI::Toast::Corner::BottomLeft)
                .Width(UI::SizePixels(236))
                .WindowMargins(Edges(14, 14, 16, 256)));
    }

    void End() {}

    void Shutdown()
    {
        Trade::Bridge::Shutdown();
        Trade::Ai::Shutdown();

        UI::NumberField::ReleaseState(g->PriceField);
        UI::NumberField::ReleaseState(g->QtyField);
        UI::NumberField::ReleaseState(g->TpField);
        UI::NumberField::ReleaseState(g->SlField);

        UI::NumberField::ReleaseState(g->ChartPriceField);
        UI::NumberField::ReleaseState(g->ChartQtyField);
        UI::NumberField::ReleaseState(g->ChartTpField);
        UI::NumberField::ReleaseState(g->ChartSlField);

        UI::TextInput::ReleaseState(g->WatchSearchInput);
        UI::TextInput::ReleaseState(g->AiPromptInput);
        UI::TextInput::ReleaseState(g->AiBaseUrlInput);
        UI::TextInput::ReleaseState(g->AiModelInput);
        UI::TextInput::ReleaseState(g->AiApiKeyInput);

        UI::Modal::ReleaseState(g->AiConfigModal);
        UI::Toast::ReleaseState(g->Toasts);
    }
}
