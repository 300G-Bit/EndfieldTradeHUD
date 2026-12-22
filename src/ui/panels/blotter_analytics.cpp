#include "ui/panels/ui_state.h"
#include "core/i18n.h"
#include "ui/theme/endfield_theme.h"
#include <cmath>

namespace Trade::Panels
{
    namespace
    {
        using Trade::FrameText;
        namespace I18n = Trade::I18n;

        f64 LookupTickForFillSymbol(const Trade::EngineState& eng, const SChar* instId)
        {
            const i32 idx = Trade::FindInstrumentIndex(&eng, instId);
            return (idx >= 0 && eng.Instruments[(u32)idx].TickSize > 0.0) ? eng.Instruments[(u32)idx].TickSize : 0.01;
        }

        void BuildAnalyticsMetricCard(const SChar* id, const SChar* label, const SChar* value, Color valueCol, Color borderAccent)
        {
            UI::BeginContainer(id, UI::ElementOptions{}
                                       .FlexGrow(1)
                                       .MinWidth(UI::SizePixels(132))
                                       .Padding(UI::Padding(5, 9))
                                       .Column()
                                       .Gap(2)
                                       .BackgroundColor(Endfield::PanelBg())
                                       .Border(UI::Border(1, 1, 1, 3))
                                       .BorderColor(borderAccent));
            {
                UI::Text(S("lbl"), FrameText(label),
                         UI::TextOptions{}
                             .Width(UI::SizeFill())
                             .FontSize(9)
                             .FontFamily(Endfield::FontForText(label, true))
                             .FontColor(Endfield::SteelText())
                             .TextWrap(UI::TextWrap::Wrap));
                UI::Text(S("val"), FrameText(value),
                         UI::TextOptions{}
                             .Width(UI::SizeFill())
                             .FontSize(11)
                             .Bold()
                             .TabularNums(true)
                             .FontFamily(Endfield::FontForText(value, true))
                             .FontColor(valueCol)
                             .TextWrap(UI::TextWrap::Wrap));
            }
            UI::EndContainer();
        }
    } // namespace

    // =========================================================================
    // Live Read-Only OKX Portfolio Body (Positions with ROE% & Assets with Weight%)
    // =========================================================================
    void BuildBlotterLiveBody(AppState* state)
    {
        const Trade::UiLang lang = state->Engine.Language;
        const Trade::OkxRealSnapshot& live = state->Engine.RealOkx;
        const Trade::InstrumentSpec& activeInst = Trade::ActiveInstrument(&state->Engine);

        if (!live.Synced)
        {
            UI::BeginContainer(S("live_empty_row"), UI::ElementOptions{}
                                                        .Width(UI::SizeFill())
                                                        .Padding(UI::Padding(6, 8))
                                                        .Row()
                                                        .AlignItems(UI::AlignItems::Center)
                                                        .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                        .Gap(10));
            {
                const SChar* hintTxt = I18n::EmptyLiveAccountHint(lang);
                UI::Text(S("live_hint"), FrameText(hintTxt),
                         UI::TextOptions{}
                             .FlexShrink(1)
                             .MinWidth(UI::SizePixels(0))
                             .FontSize(11)
                             .FontFamily(Endfield::FontForText(hintTxt, true))
                             .FontColor(Endfield::CyanText())
                             .TextWrap(UI::TextWrap::Wrap));
                if (UI::Button::Build(S("btn_blotter_open_live_settings"),
                                      FrameText(Trade::Tr(lang, S("前往配置 OKX"), S("Configure OKX"))),
                                      UI::Button::Options{}.FlexShrink(0).Small().Outline().KeyboardFocusable(false).Leading(
                                          UI::Button::Affix{}.Icon(Icons::Id::Settings)))
                        .Activated())
                {
                    DismissConfirmBand(state);
                    state->SimCapitalDraft = state->Engine.Prefs.SimInitialUsdt;
                    ResetNumberFieldState(state->SimCapitalField);
                    state->SettingsTab = 2;
                    state->SettingsOpen = true;
                }
            }
            UI::EndContainer();
            return;
        }

        if (state->BlotterTab == 0)
        {
            if (live.PositionCount == 0)
            {
                const SChar* emptyTxt = Trade::Tr(lang, S("[ 当前无实盘合约持仓 ]"), S("[ NO LIVE POSITIONS ]"));
                UI::Text(S("empty_live_pos"), FrameText(emptyTxt),
                         UI::TextOptions{}.FontSize(11).FontFamily(Endfield::FontForText(emptyTxt, true)).FontColor(Endfield::SteelText()));
            }
            i32 pendingFocusLiveInst = -1;
            for (u32 i = 0; i < live.PositionCount; i++)
            {
                const Trade::RealPositionItem& rp = live.Positions[i];
                const f64 lev = rp.Leverage > 0.0 ? rp.Leverage : 1.0;
                const f64 estMargin = (rp.AvgEntry > 0.0 && rp.Quantity > 0.0) ? ((rp.AvgEntry * rp.Quantity) / lev) : 0.0;
                const f64 roePct = estMargin > 1e-6 ? ((rp.UnrealizedPnl / estMargin) * 100.0) : 0.0;

                SChar rowId[32], focusId[32], line[200], upnl[32], upnlRoe[64];
                SStr_Format(rowId, S("live_pos_%u"), i);
                SStr_Format(focusId, S("focus_live_pos_%u"), i);
                I18n::FormatRealPositionRow(line, 200, lang, rp.InstId, rp.Side, rp.Leverage, rp.Quantity, rp.AvgEntry, rp.MarkPrice);
                Trade::FormatSignedUsdt(upnl, 32, rp.UnrealizedPnl);
                SStr_Format(upnlRoe, S("%s USDT (%s%.1f%%)"), upnl, roePct >= 0.0 ? S("+") : S(""), roePct);

                UI::BeginContainer(UI::CopyFrameText(rowId), UI::ElementOptions{}
                                                                 .Width(UI::SizeFill())
                                                                 .Padding(UI::Padding(5, 10))
                                                                 .Row()
                                                                 .AlignItems(UI::AlignItems::Center)
                                                                 .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                                 .Gap(8)
                                                                 .BackgroundColor(Endfield::PanelBg())
                                                                 .Border(UI::Border(1, 1, 1, 3))
                                                                 .BorderColor(Endfield::AccentBorder()));
                {
                    UI::Text(S("txt"), FrameText(line),
                             UI::TextOptions{}
                                 .FlexShrink(1)
                                 .MinWidth(UI::SizePixels(0))
                                 .FontSize(11)
                                 .TabularNums(true)
                                 .FontFamily(Endfield::FontForText(line, true))
                                 .FontColor(Endfield::BodyText())
                                 .TextWrap(UI::TextWrap::Wrap));

                    UI::BeginContainer(S("rhs"), UI::ElementOptions{}.FlexShrink(0).Row().AlignItems(UI::AlignItems::Center).Gap(6));
                    {
                        UI::Text(S("upl"), FrameText(upnlRoe),
                                 UI::TextOptions{}
                                     .FontSize(11)
                                     .Bold()
                                     .TabularNums(true)
                                     .FontFamily(Endfield::MonoFontFamily())
                                     .FontColor(rp.UnrealizedPnl >= 0.0 ? Endfield::PositiveText() : Endfield::NegativeText()));
                        const i32 rpIdx = Trade::FindInstrumentIndex(&state->Engine, rp.InstId);
                        if (rpIdx >= 0 && SStr_Compare(rp.InstId, activeInst.InstId) != 0)
                        {
                            if (BuildToolbarPill(UI::CopyFrameText(focusId), Trade::Tr(lang, S("定位"), S("FOCUS")), false, true, 20, 6, 9))
                            {
                                pendingFocusLiveInst = rpIdx;
                            }
                        }
                    }
                    UI::EndContainer();
                }
                UI::EndContainer();
            }
            if (pendingFocusLiveInst >= 0) SelectInstrumentByIndex(state, (u32)pendingFocusLiveInst);
            return;
        }

        if (live.BalanceCount == 0)
        {
            const SChar* emptyTxt = Trade::Tr(lang, S("[ 当前无实盘账户资产余额 ]"), S("[ NO LIVE ASSET BALANCES ]"));
            UI::Text(S("empty_live_assets"), FrameText(emptyTxt),
                     UI::TextOptions{}.FontSize(11).FontFamily(Endfield::FontForText(emptyTxt, true)).FontColor(Endfield::SteelText()));
            return;
        }

        f64 denomUsd = live.TotalValuationUsdt;
        if (denomUsd <= 1e-6)
        {
            denomUsd = 0.0;
            for (u32 k = 0; k < live.BalanceCount; k++)
            {
                if (live.Balances[k].UsdValue > 0.0) denomUsd += live.Balances[k].UsdValue;
            }
        }

        for (u32 i = 0; i < live.BalanceCount; i++)
        {
            const Trade::RealAssetItem& b = live.Balances[i];
            const f64 weightPct = (denomUsd > 1e-6 && b.UsdValue > 0.0) ? ((b.UsdValue / denomUsd) * 100.0) : 0.0;
            SChar rowId[32], line[200], usdTxt[48];
            SStr_Format(rowId, S("live_bal_%u"), i);
            I18n::FormatRealBalanceRow(line, 200, lang, b.Ccy, b.TotalBal, b.AvailBal, b.FrozenBal);
            SStr_Format(usdTxt, S("~%.2f USD (%.1f%%)"), b.UsdValue, weightPct);

            UI::BeginContainer(UI::CopyFrameText(rowId), UI::ElementOptions{}
                                                             .Width(UI::SizeFill())
                                                             .Padding(UI::Padding(5, 10))
                                                             .Row()
                                                             .AlignItems(UI::AlignItems::Center)
                                                             .JustifyContent(UI::JustifyContent::SpaceBetween)
                                                             .Gap(8)
                                                             .BackgroundColor(Endfield::PanelBg())
                                                             .Border(UI::Border(1, 1, 1, 3))
                                                             .BorderColor(Endfield::CyanBorder()));
            {
                UI::Text(S("txt"), FrameText(line),
                         UI::TextOptions{}
                             .FlexShrink(1)
                             .MinWidth(UI::SizePixels(0))
                             .FontSize(11)
                             .TabularNums(true)
                             .FontFamily(Endfield::FontForText(line, true))
                             .FontColor(Endfield::BodyText())
                             .TextWrap(UI::TextWrap::Wrap));
                UI::Text(S("usd"), FrameText(usdTxt),
                         UI::TextOptions{}
                             .FlexShrink(0)
                             .FontSize(11)
                             .TabularNums(true)
                             .FontFamily(Endfield::MonoFontFamily())
                             .FontColor(Endfield::CyanText()));
            }
            UI::EndContainer();
        }
    }

    // =========================================================================
    // 3rd Sim Blotter Tab: Fill & Funding / Liquidation History
    // =========================================================================
    void BuildBlotterFillsTab(AppState* state)
    {
        const Trade::UiLang lang = state->Engine.Language;
        const Trade::PaperLedger& ledger = Trade::ActiveLedger(&state->Engine);

        if (ledger.FillCount == 0)
        {
            const SChar* emptyTxt = I18n::EmptyFills(lang);
            UI::Text(S("empty_fills"), FrameText(emptyTxt),
                     UI::TextOptions{}.FontSize(11).FontFamily(Endfield::FontForText(emptyTxt, true)).FontColor(Endfield::SteelText()));
        }
        for (i32 i = (i32)ledger.FillCount - 1; i >= 0; i--)
        {
            const Trade::PaperOrder& f = ledger.FillHistory[i];
            const f64 fTick = LookupTickForFillSymbol(state->Engine, f.InstId);
            const bool hasRealizedPnl = (fabs(f.RealizedPnl) >= 1e-8);
            SChar rowId[32], line[220], qStr[24], pStr[28], pnlStr[28];
            SStr_Format(rowId, S("fill_row_%d"), i);
            Trade::FormatQty(qStr, 24, f.Quantity);
            Trade::FormatPrice(pStr, 28, f.FilledPrice, fTick);
            if (hasRealizedPnl)
                Trade::FormatSignedUsdt(pnlStr, 28, f.RealizedPnl);
            else
                SStr_Copy(pnlStr, S("--"));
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
                             .TabularNums(true)
                             .FontFamily(Endfield::FontForText(line, true))
                             .FontColor(Endfield::BodyText())
                             .TextWrap(UI::TextWrap::Wrap));
                const Color fillPnlCol =
                    !hasRealizedPnl ? Endfield::SteelText() : (f.RealizedPnl > 0.0 ? Endfield::PositiveText() : Endfield::NegativeText());
                UI::Text(S("pnl"), FrameText(pnlStr),
                         UI::TextOptions{}
                             .FlexShrink(0)
                             .FontSize(11)
                             .Bold(hasRealizedPnl)
                             .TabularNums(true)
                             .FontFamily(Endfield::MonoFontFamily())
                             .FontColor(fillPnlCol));
            }
            UI::EndContainer();
        }
    }

    // =========================================================================
    // 4th Sim Blotter Tab: Realized PnL, Drawdown, Funding & Per-Symbol Analytics
    // =========================================================================
    void BuildBlotterAnalyticsTab(AppState* state)
    {
        const Trade::UiLang lang = state->Engine.Language;
        const bool isZh = Trade::IsZh(lang);

        Trade::LedgerAnalytics a{};
        Trade::ComputeLedgerAnalytics(&state->Engine, &a);

        // 1. Summary KPI Grid (wraps cleanly across 1..2 rows at 1280x800 4-column mode with zero truncation)
        UI::BeginContainer(S("analytics_summary"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().FlexWrap(true).Gap(6));
        {
            SChar netStr[32], netVal[64];
            Trade::FormatSignedUsdt(netStr, 32, a.NetRealizedPnlUsdt);
            SStr_Format(netVal, S("%s (%s%.2f%%)"), netStr, a.TotalReturnPct >= 0.0 ? S("+") : S(""), a.TotalReturnPct);
            const Color netCol = fabs(a.NetRealizedPnlUsdt) < 1e-8
                                     ? Endfield::TitleText()
                                     : (a.NetRealizedPnlUsdt >= 0.0 ? Endfield::PositiveText() : Endfield::NegativeText());
            BuildAnalyticsMetricCard(S("an_net_pnl"), Trade::Tr(lang, S("累计已实现 (收益率)"), S("NET REALIZED (ROI)")), netVal, netCol,
                                     Endfield::AccentBorder());

            SChar wrVal[56];
            SStr_Format(wrVal, S("%.1f%% (%uW/%uL · %u)"), a.WinRatePct, a.WinningTrades, a.LosingTrades, a.ClosedTrades);
            BuildAnalyticsMetricCard(S("an_win_rate"), Trade::Tr(lang, S("平仓胜率"), S("WIN RATE")), wrVal,
                                     a.ClosedTrades == 0 ? Endfield::TitleText()
                                                         : (a.WinRatePct >= 50.0 ? Endfield::PositiveText() : Endfield::AccentText()),
                                     Endfield::CyanBorder());

            SChar pfVal[28];
            if (a.ClosedTrades == 0 || (a.WinningTrades == 0 && a.LosingTrades == 0))
                SStr_Copy(pfVal, S("--"));
            else if (a.LosingTrades == 0 || !std::isfinite(a.ProfitFactor) || a.ProfitFactor >= 999.0)
                SStr_Copy(pfVal, isZh ? S("∞ (零亏损)") : S("INF"));
            else
                SStr_Format(pfVal, S("%.2f"), a.ProfitFactor);
            BuildAnalyticsMetricCard(S("an_profit_factor"), Trade::Tr(lang, S("盈亏比"), S("PROFIT FACTOR")), pfVal,
                                     a.ProfitFactor >= 1.0 ? Endfield::PositiveText() : Endfield::TitleText(), Endfield::SubtleRingColor());

            SChar ddVal[28];
            const f64 ddAbs = fabs(a.MaxDrawdownPct);
            if (ddAbs > 1e-6)
                SStr_Format(ddVal, S("-%.2f%%"), ddAbs);
            else
                SStr_Copy(ddVal, S("0.00%"));
            BuildAnalyticsMetricCard(S("an_max_dd"), Trade::Tr(lang, S("最大回撤"), S("MAX DRAWDOWN")), ddVal,
                                     ddAbs >= 5.0 ? Endfield::NegativeText() : Endfield::TitleText(),
                                     ddAbs >= 5.0 ? Endfield::NegativeBorder() : Endfield::SubtleRingColor());

            SChar avgVal[48];
            SStr_Format(avgVal, S("+%.2f / -%.2f"), fabs(a.AvgWinUsdt), fabs(a.AvgLossUsdt));
            BuildAnalyticsMetricCard(S("an_avg_wl"), Trade::Tr(lang, S("均盈 / 均亏 (USDT)"), S("AVG WIN / LOSS")), avgVal,
                                     Endfield::BodyText(), Endfield::SubtleRingColor());

            SChar feeVal[36];
            SStr_Format(feeVal, S("%.2f USDT"), a.TotalFeesUsdt);
            BuildAnalyticsMetricCard(S("an_total_fees"), Trade::Tr(lang, S("累计手续费"), S("TOTAL FEES")), feeVal, Endfield::BodyText(),
                                     Endfield::SubtleRingColor());

            SChar fndSigned[28], fndVal[40];
            Trade::FormatSignedUsdt(fndSigned, 28, a.CumulativeFundingUsdt);
            SStr_Format(fndVal, S("%s USDT"), fndSigned);
            const Color fndCol = fabs(a.CumulativeFundingUsdt) < 1e-8
                                     ? Endfield::CyanText()
                                     : (a.CumulativeFundingUsdt >= 0.0 ? Endfield::PositiveText() : Endfield::NegativeText());
            BuildAnalyticsMetricCard(S("an_net_funding"), Trade::Tr(lang, S("累计资金费"), S("NET FUNDING")), fndVal, fndCol,
                                     Endfield::CyanBorder());
        }
        UI::EndContainer();

        // 2. Per-Symbol Performance Breakdown
        if (a.SymbolCount == 0)
        {
            const SChar* emptyTxt =
                Trade::Tr(lang, S("[ 暂无按标的汇总的已实现盈亏记录 ]"), S("[ NO PER-SYMBOL REALIZED PNL RECORDS YET ]"));
            UI::Text(S("empty_analytics_sym"), FrameText(emptyTxt),
                     UI::TextOptions{}
                         .FontSize(11)
                         .FontFamily(Endfield::FontForText(emptyTxt, true))
                         .FontColor(Endfield::SteelText())
                         .TextWrap(UI::TextWrap::Wrap));
            return;
        }

        const Trade::InstrumentSpec& activeInst = Trade::ActiveInstrument(&state->Engine);
        i32 pendingFocusInst = -1;
        for (u32 i = 0; i < a.SymbolCount; i++)
        {
            const Trade::SymbolPnlStat& sym = a.BySymbol[i];
            const f64 symWinRate = sym.TradeCount > 0 ? ((f64)sym.WinCount * 100.0 / (f64)sym.TradeCount) : 0.0;
            const bool posPnl = sym.RealizedPnlUsdt >= 0.0;
            const bool nonZeroPnl = fabs(sym.RealizedPnlUsdt) >= 1e-8;

            SChar rowId[32], focusId[32], lhsTxt[180], pnlBuf[28], rhsTxt[40];
            SStr_Format(rowId, S("analytics_sym_%u"), i);
            SStr_Format(focusId, S("focus_an_sym_%u"), i);
            if (isZh)
            {
                SStr_Format(lhsTxt, S("%s   成交 %u 笔  ·  胜率 %.1f%% (%u胜)  ·  手续费 %.2f USDT"), sym.InstId, sym.TradeCount,
                            symWinRate, sym.WinCount, sym.FeesUsdt);
            }
            else
            {
                SStr_Format(lhsTxt, S("%s   %u TRADES  ·  WIN %.1f%% (%uW)  ·  FEES %.2f USDT"), sym.InstId, sym.TradeCount, symWinRate,
                            sym.WinCount, sym.FeesUsdt);
            }
            Trade::FormatSignedUsdt(pnlBuf, 28, sym.RealizedPnlUsdt);
            SStr_Format(rhsTxt, S("%s USDT"), pnlBuf);

            UI::BeginContainer(UI::CopyFrameText(rowId),
                               UI::ElementOptions{}
                                   .Width(UI::SizeFill())
                                   .Padding(UI::Padding(4, 10))
                                   .Row()
                                   .AlignItems(UI::AlignItems::Center)
                                   .JustifyContent(UI::JustifyContent::SpaceBetween)
                                   .Gap(8)
                                   .BackgroundColor(Endfield::PanelBg())
                                   .Border(UI::Border(1, 1, 1, 3))
                                   .BorderColor(!nonZeroPnl ? Endfield::SubtleRingColor()
                                                            : (posPnl ? Endfield::PositiveBorder() : Endfield::NegativeBorder())));
            {
                UI::Text(S("txt"), FrameText(lhsTxt),
                         UI::TextOptions{}
                             .FlexShrink(1)
                             .MinWidth(UI::SizePixels(0))
                             .FontSize(11)
                             .TabularNums(true)
                             .FontFamily(Endfield::FontForText(lhsTxt, true))
                             .FontColor(Endfield::BodyText())
                             .TextWrap(UI::TextWrap::Wrap));

                UI::BeginContainer(S("rhs"), UI::ElementOptions{}.FlexShrink(0).Row().AlignItems(UI::AlignItems::Center).Gap(6));
                {
                    UI::Text(S("pnl"), FrameText(rhsTxt),
                             UI::TextOptions{}
                                 .FontSize(11)
                                 .Bold(nonZeroPnl)
                                 .TabularNums(true)
                                 .FontFamily(Endfield::MonoFontFamily())
                                 .FontColor(!nonZeroPnl ? Endfield::SteelText()
                                                        : (posPnl ? Endfield::PositiveText() : Endfield::NegativeText())));

                    const i32 symIdx = Trade::FindInstrumentIndex(&state->Engine, sym.InstId);
                    if (symIdx >= 0 && SStr_Compare(sym.InstId, activeInst.InstId) != 0)
                    {
                        if (BuildToolbarPill(UI::CopyFrameText(focusId), Trade::Tr(lang, S("定位"), S("FOCUS")), false, true, 20, 6, 9))
                        {
                            pendingFocusInst = symIdx;
                        }
                    }
                }
                UI::EndContainer();
            }
            UI::EndContainer();
        }
        if (pendingFocusInst >= 0) SelectInstrumentByIndex(state, (u32)pendingFocusInst);
    }
} // namespace Trade::Panels
