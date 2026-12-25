#include "ui/panels/ui_state.h"
#include "core/i18n.h"
#include "ui/theme/obsidian_theme.h"
#include <cmath>
#include <time.h>

namespace Trade::Panels
{
    namespace
    {
        using Trade::FrameText;
        namespace I18n = Trade::I18n;

        struct RibbonSparkSnapshot
        {
            bool Valid = false;
            u32 Count = 0;
            f64 InitialEq = 0.0;
            f64 CurrentEq = 0.0;
            const f64* Equity = nullptr;
            const f64* Baseline = nullptr;
        };

        RibbonSparkSnapshot g_ribbonSpark = {};

        void RenderRibbonSparkline(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            const i32 w = r.Right - r.Left;
            const i32 h = r.Bottom - r.Top;
            if (w < 32 || h < 12) return;

            const bool dark = Obsidian::IsDark();
            Renderer::FillRect(r, dark ? Obsidian::Tokens::ChartWellDark : Obsidian::Tokens::LightField);
            Renderer::DrawRect(r, Obsidian::RingColor(), 1);

            if (!g_ribbonSpark.Valid || g_ribbonSpark.Count < 2 || !g_ribbonSpark.Equity) return;
            const u32 n = g_ribbonSpark.Count;

            f64 lo = g_ribbonSpark.Equity[0];
            f64 hi = g_ribbonSpark.Equity[0];
            for (u32 i = 0; i < n; i++)
            {
                if (g_ribbonSpark.Equity[i] < lo) lo = g_ribbonSpark.Equity[i];
                if (g_ribbonSpark.Equity[i] > hi) hi = g_ribbonSpark.Equity[i];
                if (g_ribbonSpark.Baseline)
                {
                    if (g_ribbonSpark.Baseline[i] < lo) lo = g_ribbonSpark.Baseline[i];
                    if (g_ribbonSpark.Baseline[i] > hi) hi = g_ribbonSpark.Baseline[i];
                }
            }
            const f64 pad = (hi - lo) * 0.20 > 5.0 ? (hi - lo) * 0.20 : 5.0;
            lo -= pad;
            hi += pad;
            const f64 span = (hi - lo) > 1e-6 ? (hi - lo) : 1.0;

            auto mapX = [&](u32 idx) -> f32 { return (f32)(r.Left + 3) + (f32)(w - 6) * ((f32)idx / (f32)(n - 1)); };
            auto mapY = [&](f64 val) -> f32
            {
                const f32 norm = (f32)((val - lo) / span);
                return (f32)(r.Bottom - 2) - (f32)(h - 4) * norm;
            };

            if (g_ribbonSpark.Baseline)
            {
                Renderer::PathBuilder basePb(UI::GetArena(), n + 2);
                for (u32 i = 0; i < n; i++)
                {
                    const f32 px = mapX(i);
                    const f32 py = mapY(g_ribbonSpark.Baseline[i]);
                    if (i == 0)
                        basePb.MoveTo(px, py);
                    else
                        basePb.LineTo(px, py);
                }
                Renderer::DrawPath(basePb.View(), Renderer::PathStyle{}.Stroke(Obsidian::CyanInk().WithOpacity(0.50f), 1.0f));
            }

            Renderer::PathBuilder eqPb(UI::GetArena(), n + 2);
            for (u32 i = 0; i < n; i++)
            {
                const f32 px = mapX(i);
                const f32 py = mapY(g_ribbonSpark.Equity[i]);
                if (i == 0)
                    eqPb.MoveTo(px, py);
                else
                    eqPb.LineTo(px, py);
            }
            const bool up = g_ribbonSpark.CurrentEq >= g_ribbonSpark.InitialEq - 0.01;
            const Color traceCol = up ? (dark ? Obsidian::Tokens::Yellow : Obsidian::Tokens::LightPlateInk) : Obsidian::NegativeInk();
            Renderer::DrawPath(eqPb.View(), Renderer::PathStyle{}.Stroke(traceCol, 1.45f).Join(Renderer::PathStrokeJoin::Round));
            Renderer::FillEllipse(mapX(n - 1), mapY(g_ribbonSpark.Equity[n - 1]), 2.0f, 2.0f, traceCol);
        }

        void RenderYellowLeadSpine(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            Renderer::FillRect(r, Obsidian::Tokens::Yellow);
            if (!Obsidian::IsDark())
            {
                Renderer::DrawRect({r.Left - 1, r.Top - 1, r.Right + 1, r.Bottom + 1}, Obsidian::Tokens::NearBlack, 1);
            }
        }

        void BuildRibbonDivider(const SChar* id)
        {
            UI::MakeElement(id, UI::ElementOptions{}
                                    .FlexShrink(0)
                                    .Width(UI::SizePixels(1))
                                    .Height(UI::SizePixels(12))
                                    .Margin(UI::Margin(0, 6))
                                    .BackgroundColor(Obsidian::CadLineColor()));
        }

        void BuildRibbonCell(const SChar* id, const SChar* label, const SChar* valueText, Color valueColor, const SChar* extraTag = nullptr,
                             Color extraColor = Color(0, 0, 0, 0), bool leadSpine = false)
        {
            UI::BeginContainer(
                id, UI::ElementOptions{}.FlexShrink(1).MinWidth(UI::SizePixels(0)).Row().AlignItems(UI::AlignItems::Center).Gap(5));
            {
                if (leadSpine)
                {
                    UI::MakeElement(S("spn"), UI::ElementOptions{}
                                                  .FlexShrink(0)
                                                  .Width(UI::SizePixels(3))
                                                  .Height(UI::SizePixels(12))
                                                  .RenderForeground(RenderYellowLeadSpine));
                }

                UI::Text(S("lbl"), FrameText(label),
                         UI::TextOptions{}
                             .FlexShrink(0)
                             .FontSize(Obsidian::HasCjk(label) ? 11 : 10)
                             .FontFamily(Obsidian::FontForText(label, true))
                             .FontColor(Obsidian::SteelText())
                             .TextWrap(UI::TextWrap::NoWrap));

                UI::Text(S("val"), FrameText(valueText),
                         UI::TextOptions{}
                             .FlexShrink(0)
                             .FontSize(11)
                             .FontWeight(Renderer::FontWeight::Medium)
                             .TabularNums(true)
                             .FontFamily(Obsidian::FontForText(valueText, true))
                             .FontColor(valueColor)
                             .TextWrap(UI::TextWrap::NoWrap));

                if (extraTag && extraTag[0] != u'\0')
                {
                    UI::Text(S("sub"), FrameText(extraTag),
                             UI::TextOptions{}
                                 .FlexShrink(1)
                                 .MinWidth(UI::SizePixels(0))
                                 .FontSize(Obsidian::HasCjk(extraTag) ? 11 : 10)
                                 .TabularNums(true)
                                 .FontFamily(Obsidian::FontForText(extraTag, true))
                                 .FontColor(extraColor)
                                 .TextWrap(UI::TextWrap::NoWrap)
                                 .TextOverflow(Renderer::TextOverflow::Ellipsis));
                }
            }
            UI::EndContainer();
        }
    } // namespace

    // =========================================================================
    // Compact 26px Single-Row Flush CAD Telemetry Ribbon (+8px Vertical Reclaim)
    // =========================================================================
    void BuildTelemetryStrip(AppState* state)
    {
        const Trade::UiLang lang = state->Engine.Language;
        const bool isLive = (state->Engine.Mode == Trade::TradingMode::Live);
        const i32 winW = UI::GetWindowSize().Width;
        const bool anyDetached = state->Engine.Prefs.HasAnyDetachedWindow();
        u32 detachedDeckCount = 0;
        for (u32 d = 0; d < Trade::MaxDeckModules; d++)
            if (state->Engine.Prefs.IsDeckDetached(d)) detachedDeckCount++;
        const i32 dockReserve = (i32)detachedDeckCount * 64 + (anyDetached ? 76 : 0);
        const bool showSubMeta = (winW - dockReserve >= 1140);

        UI::BeginContainer(S("kpi_strip"), UI::ElementOptions{}
                                               .Width(UI::SizeFill())
                                               .Height(UI::SizePixels(26))
                                               .FlexShrink(0)
                                               .Row()
                                               .AlignItems(UI::AlignItems::Center)
                                               .JustifyContent(UI::JustifyContent::SpaceBetween)
                                               .Padding(UI::Padding(0, 8))
                                               .Gap(6)
                                               .BackgroundColor(Obsidian::WellBg())
                                               .Border(UI::Border(0, 0, 1, 0))
                                               .BorderColor(Obsidian::CadLineColor()));
        {
            UI::BeginContainer(S("kpi_lhs"),
                               UI::ElementOptions{}.FlexShrink(1).MinWidth(UI::SizePixels(0)).Row().AlignItems(UI::AlignItems::Center));
            {
                if (isLive)
                {
                    const Trade::OkxRealSnapshot& live = state->Engine.RealOkx;
                    SChar netVal[40], netTag[40], trdVal[40], fndVal[40], posVal[40], ageBuf[40];

                    SStr_Format(netVal, S("%.2f USDT"), live.TotalValuationUsdt);
                    if (Trade::IsZh(lang))
                        SStr_Format(netTag, S("(%u 资产)"), live.BalanceCount);
                    else
                        SStr_Format(netTag, S("(%u ASSETS)"), live.BalanceCount);
                    BuildRibbonCell(S("stat_equity"), I18n::KpiLiveNetTitle(lang), netVal, Obsidian::AccentText(),
                                    showSubMeta ? netTag : nullptr, live.Synced ? Obsidian::PositiveText() : Obsidian::SteelText(), true);

                    BuildRibbonDivider(S("ksep_1"));

                    SStr_Format(trdVal, S("%.2f USDT"), live.TradingEquityUsdt);
                    BuildRibbonCell(S("stat_cash"), I18n::KpiLiveTradeTitle(lang), trdVal, Obsidian::TitleText());

                    BuildRibbonDivider(S("ksep_2"));

                    SStr_Format(fndVal, S("%.2f USDT"), live.FundingTotalUsdt);
                    BuildRibbonCell(S("stat_upnl"), I18n::KpiLiveFundTitle(lang), fndVal, Obsidian::CyanText());

                    BuildRibbonDivider(S("ksep_3"));

                    SStr_Copy(posVal, live.Synced ? Trade::Tr(lang, S("已连接 (只读)"), S("CONNECTED"))
                                                  : Trade::Tr(lang, S("未连接"), S("DISCONNECTED")));
                    const u64 nowSec = NowSeconds();
                    if (live.LastSyncEpochSec == 0)
                    {
                        SStr_Copy(ageBuf, Trade::Tr(lang, S("待同步"), S("UNSYNCED")));
                    }
                    else
                    {
                        const u64 ageSec = (nowSec >= live.LastSyncEpochSec) ? (nowSec - live.LastSyncEpochSec) : 0;
                        if (ageSec < 60)
                            SStr_Format(ageBuf, Trade::IsZh(lang) ? S("(%llus前)") : S("(%llus)"), (unsigned long long)ageSec);
                        else
                            SStr_Format(ageBuf, Trade::IsZh(lang) ? S("(%llum前)") : S("(%llum)"), (unsigned long long)(ageSec / 60));
                    }
                    BuildRibbonCell(S("stat_rpnl"), I18n::KpiLivePosTitle(lang), posVal,
                                    live.Synced ? Obsidian::PositiveText() : Obsidian::SteelText(), showSubMeta ? ageBuf : nullptr,
                                    Obsidian::SteelText());
                }
                else
                {
                    const Trade::PaperLedger& ledger = Trade::ActiveLedger(&state->Engine);

                    // 1. Net Equity (val strictly "%.2f USDT" for test harness assertion)
                    SChar eqVal[40], eqPct[28];
                    SStr_Format(eqVal, S("%.2f USDT"), ledger.TotalEquityUsdt);
                    const f64 deltaEq = ledger.TotalEquityUsdt - ledger.InitialEquityUsdt;
                    const f64 deltaPct = ledger.InitialEquityUsdt > 0.0 ? (deltaEq / ledger.InitialEquityUsdt) * 100.0 : 0.0;
                    SStr_Format(eqPct, S("(%s%.2f%%)"), deltaPct >= 0.0 ? S("+") : S(""), deltaPct);
                    BuildRibbonCell(S("stat_equity"), I18n::KpiEquityTitle(lang), eqVal, Obsidian::AccentText(),
                                    showSubMeta ? eqPct : nullptr, deltaEq >= 0.0 ? Obsidian::PositiveText() : Obsidian::NegativeText(),
                                    true);

                    BuildRibbonDivider(S("ksep_1"));

                    // 2. Available Cash & Margin Utilization
                    SChar cashVal[40], utilTag[32];
                    SStr_Format(cashVal, S("%.2f USDT"), ledger.CashUsdt);
                    const f64 utilPct = ledger.TotalEquityUsdt > 0.0
                                            ? ((ledger.TotalMarginUsed + ledger.TotalSpotValue) / ledger.TotalEquityUsdt) * 100.0
                                            : 0.0;
                    SStr_Format(utilTag, Trade::IsZh(lang) ? S("(占%.1f%%)") : S("(%.1f%%)"), utilPct);
                    BuildRibbonCell(S("stat_cash"), I18n::KpiCashTitle(lang), cashVal, Obsidian::TitleText(),
                                    showSubMeta ? utilTag : nullptr, Obsidian::SteelText());

                    BuildRibbonDivider(S("ksep_2"));

                    // 3. Unrealized PnL
                    SChar upnlVal[40];
                    Trade::FormatSignedUsdt(upnlVal, 40, ledger.TotalUnrealizedPnl);
                    SStr_Append(upnlVal, S(" USDT"));
                    BuildRibbonCell(S("stat_upnl"), I18n::KpiUpnlTitle(lang), upnlVal,
                                    ledger.TotalUnrealizedPnl >= 0.0 ? Obsidian::PositiveText() : Obsidian::NegativeText());

                    BuildRibbonDivider(S("ksep_3"));

                    // 4. Realized PnL & Win Rate
                    SChar rpnlVal[40], wrTag[32];
                    Trade::FormatSignedUsdt(rpnlVal, 40, ledger.RealizedPnlUsdt);
                    SStr_Append(rpnlVal, S(" USDT"));
                    const f64 winRate = ledger.ClosedTrades > 0 ? ((f64)ledger.WinningTrades / (f64)ledger.ClosedTrades) * 100.0 : 0.0;
                    SStr_Format(wrTag, Trade::IsZh(lang) ? S("(胜%.0f%%)") : S("(W%.0f%%)"), winRate);
                    BuildRibbonCell(S("stat_rpnl"), I18n::KpiRpnlTitle(lang), rpnlVal,
                                    ledger.RealizedPnlUsdt >= 0.0 ? Obsidian::PositiveText() : Obsidian::NegativeText(),
                                    showSubMeta ? wrTag : nullptr, Obsidian::SteelText());
                }
            }
            UI::EndContainer();

            UI::BeginContainer(S("kpi_rhs"), UI::ElementOptions{}.FlexShrink(0).Row().AlignItems(UI::AlignItems::Center).Gap(5));
            {
                if (!isLive && (winW - dockReserve >= 1060))
                {
                    const Trade::PaperLedger& ledger = Trade::ActiveLedger(&state->Engine);
                    const u32 n = ledger.CurveCount <= Trade::MaxEquitySamples ? ledger.CurveCount : Trade::MaxEquitySamples;
                    SArena* frameArena = UI::GetArena();
                    g_ribbonSpark.Valid = (n >= 2);
                    g_ribbonSpark.Count = n;
                    g_ribbonSpark.InitialEq = ledger.InitialEquityUsdt;
                    g_ribbonSpark.CurrentEq = ledger.TotalEquityUsdt;
                    g_ribbonSpark.Equity = n > 0 ? SArena_PushCopy<f64>(frameArena, ledger.EquityCurve, n) : nullptr;
                    g_ribbonSpark.Baseline = n > 0 ? SArena_PushCopy<f64>(frameArena, ledger.BaselineCurve, n) : nullptr;

                    UI::MakeElement(
                        S("equity_spark"),
                        UI::ElementOptions{}.Width(UI::SizePixels(96)).Height(UI::SizePixels(18)).RenderBackground(RenderRibbonSparkline));
                }

                static constexpr const SChar* kDeckDockIds[Trade::MaxDeckModules] = {
                    S("btn_dock_deck_watchlist"),
                    S("btn_dock_deck_blotter"),
                    S("btn_dock_deck_orderbook"),
                };
                for (u32 d = 0; d < Trade::MaxDeckModules; d++)
                {
                    if (!state->Engine.Prefs.IsDeckDetached(d)) continue;
                    SChar dockLbl[32];
                    SStr_Format(dockLbl, 32, S("%s↗"), I18n::DeckModuleShortName(lang, d));
                    if (BuildToolbarPill(kDeckDockIds[d], dockLbl, true, true, 19, 6, 9))
                    {
                        DockDeckModule(state, (Trade::DeckModuleId)d);
                    }
                }

                if (anyDetached)
                {
                    if (BuildToolbarPill(S("btn_dock_all_indicators"), I18n::DockAllIndicatorsBtn(lang), true, false, 19, 7, 9))
                    {
                        DockAllDetachedWindows(state);
                    }
                }
            }
            UI::EndContainer();
        }
        UI::EndContainer();
    }

    namespace
    {
        constexpr u64 c_minValidEpochMs = 1000000000000ull; // 2001-09-09 UTC (rejects relative uptime ms)
        constexpr u64 c_maxFundingCountdownMs = (99ull * 3600ull + 59ull * 60ull + 59ull) * 1000ull;

        struct RangeBarElement : UI::ElementResult
        {
            static constexpr const SChar* TypeName = S("rangeBar");
            struct Data
            {
                f32 Frac = 0.5f;
            };
            static Json::Value CaptureData(const Data&, SArena* arena) { return Json::MakeObject(arena, 0); }
        };

        u64 ResolveFundingCountdownNowMs(AppState* state, u32 instIdx)
        {
            const Trade::EngineState& eng = state->Engine;
            if (UI::IsAutomated()) return eng.LastMarketUpdateMs;

            const time_t utcSec = time(nullptr);
            if (utcSec <= 0) return eng.LastMarketUpdateMs;
            const u64 wallNowMs = (u64)utcSec * 1000ull;

            if (instIdx < eng.InstrumentCount)
            {
                const u64 refExchangeMs = eng.Books[instIdx].UpdatedMs;
                if (refExchangeMs >= c_minValidEpochMs)
                {
                    const i64 currentEstMs = (i64)wallNowMs + (state->ClockOffsetLatched ? state->ClockOffsetMs : 0);
                    const i64 driftFromRefMs = (i64)refExchangeMs - currentEstMs;
                    if (!state->ClockOffsetLatched || driftFromRefMs > 45000 || driftFromRefMs < -45000)
                    {
                        const i64 diffMs = (i64)refExchangeMs - (i64)wallNowMs;
                        state->ClockOffsetMs = (diffMs > 30000 || diffMs < -30000) ? ((diffMs / 1000) * 1000) : 0;
                        state->ClockOffsetLatched = true;
                        state->LastFundingNowMs = 0;
                    }
                }
            }

            const i64 adjusted = (i64)wallNowMs + state->ClockOffsetMs;
            u64 nowMs = adjusted > 0 ? (u64)adjusted : wallNowMs;

            if (state->LastFundingNowMs > 0 && nowMs < state->LastFundingNowMs && (state->LastFundingNowMs - nowMs) <= 60000ull)
            {
                nowMs = state->LastFundingNowMs;
            }
            else
            {
                state->LastFundingNowMs = nowMs;
            }
            return nowMs;
        }

        void RenderIntradayRangeBarBg(UI::Element* el)
        {
            const Rect32 r = el->Geometry.BorderRect;
            const i32 w = r.Right - r.Left;
            const i32 h = r.Bottom - r.Top;
            if (w <= 6 || h <= 2) return;

            const bool dark = Obsidian::IsDark();
            Renderer::FillRect({r.Left, r.Top + h / 2 - 1, r.Right, r.Top + h / 2 + 2}, Obsidian::RingColor());

            const f32 rawFrac = el->DataAs<RangeBarElement>().Frac;
            const f32 t = rawFrac < 0.0f ? 0.0f : (rawFrac > 1.0f ? 1.0f : rawFrac);
            const i32 fillW = (i32)roundf((f32)w * t);
            if (fillW > 0)
            {
                const Color fillCol = t >= 0.5f ? Obsidian::PositiveBorder() : Obsidian::CyanBorder();
                Renderer::FillRect({r.Left, r.Top + h / 2 - 1, r.Left + fillW, r.Top + h / 2 + 2}, fillCol);
            }
            const i32 pipX = r.Left + (fillW < 2 ? 2 : (fillW > w - 3 ? w - 3 : fillW));
            Renderer::FillRect({pipX - 1, r.Top, pipX + 2, r.Bottom}, dark ? Obsidian::Tokens::Yellow : Obsidian::Tokens::NearBlack);
        }

        void BuildCompactTelePair(const SChar* id, const SChar* label, const SChar* value, Color valCol, bool alignEnd = false)
        {
            UI::BeginContainer(id, UI::ElementOptions{}
                                       .FlexShrink(1)
                                       .MinWidth(UI::SizePixels(0))
                                       .Row()
                                       .AlignItems(UI::AlignItems::Center)
                                       .JustifyContent(alignEnd ? UI::JustifyContent::End : UI::JustifyContent::Start)
                                       .Gap(4));
            {
                UI::Text(S("l"), FrameText(label),
                         UI::TextOptions{}
                             .FlexShrink(0)
                             .FontSize(Obsidian::HasCjk(label) ? 11 : 10)
                             .FontFamily(Obsidian::FontForText(label, true))
                             .FontColor(Obsidian::SteelText())
                             .TextWrap(UI::TextWrap::NoWrap));
                UI::Text(S("v"), FrameText(value),
                         UI::TextOptions{}
                             .FlexShrink(1)
                             .MinWidth(UI::SizePixels(0))
                             .FontSize(10)
                             .FontWeight(Renderer::FontWeight::Medium)
                             .TabularNums(true)
                             .FontFamily(Obsidian::MonoFontFamily())
                             .FontColor(valCol)
                             .TextWrap(UI::TextWrap::NoWrap)
                             .TextOverflow(Renderer::TextOverflow::Ellipsis));
            }
            UI::EndContainer();
        }
    } // namespace

    // Ultra-compact 2..3-row 24h Market Telemetry Footer below OrderBook (zero truncation at 296px..336px)
    void BuildOrderBookTelemetryCard(AppState* state, u32 instIdx, const Trade::InstrumentSpec& spec)
    {
        const Trade::UiLang lang = state->Engine.Language;
        const f64 span24 = spec.High24h - spec.Low24h;
        state->ActiveRangeFrac = span24 > 1e-12 ? (f32)((spec.LastPrice - spec.Low24h) / span24) : 0.5f;

        UI::BeginContainer(S("mkt_telemetry_card"), UI::ElementOptions{}
                                                        .FlexShrink(0)
                                                        .Width(UI::SizeFill())
                                                        .Padding(UI::Padding(4, 7))
                                                        .Column()
                                                        .Gap(2)
                                                        .BackgroundColor(Obsidian::WellBg())
                                                        .Border(UI::Border(1, 0, 0, 0))
                                                        .BorderColor(Obsidian::CadLineColor()));
        {
            SChar hiStr[28], loStr[28];
            Trade::FormatPrice(hiStr, 28, spec.High24h, spec.TickSize);
            Trade::FormatPrice(loStr, 28, spec.Low24h, spec.TickSize);

            UI::BeginContainer(S("tm_hl"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().AlignItems(UI::AlignItems::Center).Gap(5));
            {
                const SChar* loTag = Trade::Tr(lang, S("24H"), S("24H"));
                UI::Text(S("lo_l"), FrameText(loTag),
                         UI::TextOptions{}
                             .FlexShrink(0)
                             .FontSize(10)
                             .FontFamily(Obsidian::MonoFontFamily())
                             .FontColor(Obsidian::SteelText())
                             .TextWrap(UI::TextWrap::NoWrap));
                UI::Text(S("lo_v"), FrameText(loStr),
                         UI::TextOptions{}
                             .FlexShrink(0)
                             .FontSize(10)
                             .FontWeight(Renderer::FontWeight::Medium)
                             .TabularNums(true)
                             .FontFamily(Obsidian::MonoFontFamily())
                             .FontColor(Obsidian::NegativeText())
                             .TextWrap(UI::TextWrap::NoWrap));

                UI::Element& rbEl = UI::MakeElement<RangeBarElement>(S("range_bar"), UI::ElementOptions{}
                                                                                         .FlexGrow(1)
                                                                                         .MinWidth(UI::SizePixels(28))
                                                                                         .Height(UI::SizePixels(5))
                                                                                         .RenderForeground(RenderIntradayRangeBarBg));
                rbEl.DataAs<RangeBarElement>().Frac = state->ActiveRangeFrac;

                UI::Text(S("hi_v"), FrameText(hiStr),
                         UI::TextOptions{}
                             .FlexShrink(0)
                             .FontSize(10)
                             .FontWeight(Renderer::FontWeight::Medium)
                             .TabularNums(true)
                             .FontFamily(Obsidian::MonoFontFamily())
                             .FontColor(Obsidian::PositiveText())
                             .TextWrap(UI::TextWrap::NoWrap));
            }
            UI::EndContainer();

            SChar vuStr[24], mkStr[28];
            I18n::FormatCompactUsd(vuStr, 24, spec.VolUsd24h);
            Trade::FormatPrice(mkStr, 28, spec.MarkPrice > 0.0 ? spec.MarkPrice : spec.LastPrice, spec.TickSize);
            UI::BeginContainer(S("tm_vm"), UI::ElementOptions{}
                                               .Width(UI::SizeFill())
                                               .Row()
                                               .AlignItems(UI::AlignItems::Center)
                                               .JustifyContent(UI::JustifyContent::SpaceBetween)
                                               .Gap(8));
            {
                BuildCompactTelePair(S("tm_vol"), Trade::Tr(lang, S("成交额"), S("VOL")), vuStr, Obsidian::TitleText(), false);
                BuildCompactTelePair(S("tm_mark"), Trade::Tr(lang, S("标记"), S("MARK")), mkStr, Obsidian::BodyText(), true);
            }
            UI::EndContainer();

            if (spec.Type == Trade::InstType::Swap)
            {
                const u64 fundingNowMs = ResolveFundingCountdownNowMs(state, instIdx);
                SChar fundStr[48], oiStr[28];
                I18n::FormatFundingRateAndCountdown(fundStr, 48, spec.FundingRate, spec.NextFundingTimeMs, fundingNowMs);
                I18n::FormatCompactUsd(oiStr, 28, spec.OpenInterestUsd);
                const Color fundCol = (spec.FundingRate > -0.0000005) ? Obsidian::AccentText() : Obsidian::CyanText();

                UI::BeginContainer(S("tm_fo"), UI::ElementOptions{}
                                                   .Width(UI::SizeFill())
                                                   .Row()
                                                   .AlignItems(UI::AlignItems::Center)
                                                   .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                   .Gap(8));
                {
                    BuildCompactTelePair(S("tm_funding"), Trade::Tr(lang, S("费率"), S("FUND")), fundStr, fundCol, false);
                    BuildCompactTelePair(S("tm_oi"), Trade::Tr(lang, S("持仓"), S("OI")), oiStr, Obsidian::TitleText(), true);
                }
                UI::EndContainer();

                if (!UI::IsAutomated() && fundingNowMs >= c_minValidEpochMs && spec.NextFundingTimeMs > fundingNowMs &&
                    (spec.NextFundingTimeMs - fundingNowMs) <= c_maxFundingCountdownMs)
                {
                    const Time::DateTime localDt = Time::GetLocalDateTime();
                    const u64 msUntilNextSec = (u64)(1000u - (u32)(localDt.Milliseconds % 1000u)) + 25ull;
                    UI::RequestFrameAfter(msUntilNextSec * 1000ull);
                }
            }
        }
        UI::EndContainer();
    }
} // namespace Trade::Panels
