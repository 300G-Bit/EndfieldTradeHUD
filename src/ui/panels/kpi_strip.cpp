#include "ui/panels/ui_state.h"
#include "core/i18n.h"
#include "ui/theme/endfield_theme.h"
#include "ui/chart/chart_canvas.h"

namespace Trade::Panels
{
    namespace
    {
        namespace I18n = Trade::I18n;
    }

    // =========================================================================
    // 2. Compact Top KPI Telemetry Strip (4 StatPlates + Equity Sparkline)
    // =========================================================================
    void BuildTelemetryStrip(AppState* state)
    {
        const Trade::UiLang lang = state->Engine.Language;
        const bool isLive = (state->Engine.Mode == Trade::TradingMode::Live);

        UI::BeginContainer(S("kpi_strip"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().Gap(8).AlignItems(UI::AlignItems::Center));
        {
            if (isLive)
            {
                const Trade::OkxRealSnapshot& live = state->Engine.RealOkx;
                SChar netVal[40], netSub[80], trdVal[40], trdSub[80], fndVal[40], fndSub[80], posVal[40], posSub[80];

                SStr_Format(netVal, S("%.2f USDT"), live.TotalValuationUsdt);
                if (Trade::IsZh(lang))
                    SStr_Format(netSub, S("OKX 实盘只读  //  资产 %u 项"), live.BalanceCount);
                else
                    SStr_Format(netSub, S("OKX READ-ONLY  //  %u ASSETS"), live.BalanceCount);
                Endfield::BuildStatPlate(S("stat_equity"), I18n::KpiLiveNetTitle(lang), netVal, Endfield::AccentText(), netSub,
                                         live.Synced ? Endfield::PositiveText() : Endfield::SteelText(), true);

                SStr_Format(trdVal, S("%.2f USDT"), live.TradingEquityUsdt);
                const f64 spM = live.SpotMakerFee * 10000.0;
                const f64 spT = live.SpotTakerFee * 10000.0;
                const f64 swM = live.SwapMakerFee * 10000.0;
                const f64 swT = live.SwapTakerFee * 10000.0;
                if (Trade::IsZh(lang))
                    SStr_Format(trdSub, S("费率 现%.1f/%.1f · 约%.1f/%.1f bp"), spM, spT, swM, swT);
                else
                    SStr_Format(trdSub, S("FEE SP %.1f/%.1f · SW %.1f/%.1f bps"), spM, spT, swM, swT);
                Endfield::BuildStatPlate(S("stat_cash"), I18n::KpiLiveTradeTitle(lang), trdVal, Endfield::TitleText(), trdSub,
                                         Endfield::SteelText(), false);

                SStr_Format(fndVal, S("%.2f USDT"), live.FundingTotalUsdt);
                SStr_Copy(fndSub, Trade::Tr(lang, S("资金账户与理财余额"), S("FUNDING ACCOUNT BALANCE")));
                Endfield::BuildStatPlate(S("stat_upnl"), I18n::KpiLiveFundTitle(lang), fndVal, Endfield::CyanText(), fndSub,
                                         Endfield::SteelText(), false);

                SStr_Copy(posVal, live.Synced ? Trade::Tr(lang, S("已连接 (只读)"), S("CONNECTED"))
                                              : Trade::Tr(lang, S("未连接"), S("DISCONNECTED")));
                const u64 nowSec = NowSeconds();
                SChar ageBuf[40];
                if (live.LastSyncEpochSec == 0)
                {
                    SStr_Copy(ageBuf, Trade::Tr(lang, S("待同步"), S("NOT SYNCED")));
                }
                else
                {
                    const u64 ageSec = (nowSec >= live.LastSyncEpochSec) ? (nowSec - live.LastSyncEpochSec) : 0;
                    if (ageSec < 60)
                        SStr_Format(ageBuf, Trade::IsZh(lang) ? S("同步于 %llus 前") : S("SYNCED %llus AGO"), (unsigned long long)ageSec);
                    else
                        SStr_Format(ageBuf, Trade::IsZh(lang) ? S("同步于 %llum 前") : S("SYNCED %llum AGO"),
                                    (unsigned long long)(ageSec / 60));
                }
                if (Trade::IsZh(lang))
                    SStr_Format(posSub, S("实盘持仓 %u  |  %s"), live.PositionCount, ageBuf);
                else
                    SStr_Format(posSub, S("POS %u  |  %s"), live.PositionCount, ageBuf);
                Endfield::BuildStatPlate(S("stat_rpnl"), I18n::KpiLivePosTitle(lang), posVal,
                                         live.Synced ? Endfield::PositiveText() : Endfield::SteelText(), posSub, Endfield::SteelText(),
                                         false);
            }
            else
            {
                const Trade::PaperLedger& ledger = Trade::ActiveLedger(&state->Engine);

                // 1. Net Equity (val formatted strictly as "%.2f USDT" for test harness assertion)
                SChar eqVal[40], eqSub[80];
                SStr_Format(eqVal, S("%.2f USDT"), ledger.TotalEquityUsdt);
                const f64 deltaEq = ledger.TotalEquityUsdt - ledger.InitialEquityUsdt;
                const f64 deltaPct = ledger.InitialEquityUsdt > 0.0 ? (deltaEq / ledger.InitialEquityUsdt) * 100.0 : 0.0;
                I18n::FormatKpiEquitySub(eqSub, 80, lang, ledger.Name, ledger.InitialEquityUsdt, deltaPct);
                Endfield::BuildStatPlate(S("stat_equity"), I18n::KpiEquityTitle(lang), eqVal, Endfield::AccentText(), eqSub,
                                         deltaEq >= 0.0 ? Endfield::PositiveText() : Endfield::NegativeText(), true);

                // 2. Available Cash & Margin Utilization
                SChar cashVal[40], cashSub[80];
                SStr_Format(cashVal, S("%.2f USDT"), ledger.CashUsdt);
                const f64 utilPct = ledger.TotalEquityUsdt > 0.0
                                        ? ((ledger.TotalMarginUsed + ledger.TotalSpotValue) / ledger.TotalEquityUsdt) * 100.0
                                        : 0.0;
                I18n::FormatKpiCashSub(cashSub, 80, lang, utilPct, ledger.OpenOrderCount);
                Endfield::BuildStatPlate(S("stat_cash"), I18n::KpiCashTitle(lang), cashVal, Endfield::TitleText(), cashSub,
                                         Endfield::SteelText(), false);

                // 3. Unrealized PnL
                SChar upnlVal[40], upnlSub[80];
                Trade::FormatSignedUsdt(upnlVal, 40, ledger.TotalUnrealizedPnl);
                SStr_Append(upnlVal, S(" USDT"));
                I18n::FormatKpiUpnlSub(upnlSub, 80, lang, ledger.PositionCount);
                Endfield::BuildStatPlate(S("stat_upnl"), I18n::KpiUpnlTitle(lang), upnlVal,
                                         ledger.TotalUnrealizedPnl >= 0.0 ? Endfield::PositiveText() : Endfield::NegativeText(), upnlSub,
                                         Endfield::SteelText(), false);

                // 4. Realized PnL & Win Rate
                SChar rpnlVal[40], rpnlSub[80];
                Trade::FormatSignedUsdt(rpnlVal, 40, ledger.RealizedPnlUsdt);
                SStr_Append(rpnlVal, S(" USDT"));
                const f64 winRate = ledger.ClosedTrades > 0 ? ((f64)ledger.WinningTrades / (f64)ledger.ClosedTrades) * 100.0 : 0.0;
                I18n::FormatKpiRpnlSub(rpnlSub, 80, lang, winRate, ledger.WinningTrades, ledger.ClosedTrades, ledger.TotalFeesUsdt);
                Endfield::BuildStatPlate(S("stat_rpnl"), I18n::KpiRpnlTitle(lang), rpnlVal,
                                         ledger.RealizedPnlUsdt >= 0.0 ? Endfield::PositiveText() : Endfield::NegativeText(), rpnlSub,
                                         Endfield::SteelText(), false);

                // 5. Compact Dual-Trace Equity Telemetry Sparkline
                Trade::Charts::BuildEquitySparkline(S("equity_spark"), ledger);
            }
        }
        UI::EndContainer();
    }
} // namespace Trade::Panels
