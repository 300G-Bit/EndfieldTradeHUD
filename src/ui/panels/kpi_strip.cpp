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
    // 2. Top KPI Telemetry Strip (4 Endfield StatPlates + Sparkline)
    // =========================================================================
    void BuildTelemetryStrip(AppState* state)
    {
        const Trade::UiLang lang = state->Engine.Language;
        const Trade::PaperLedger& ledger = Trade::ActiveLedger(&state->Engine);

        UI::BeginContainer(S("kpi_strip"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().Gap(8).AlignItems(UI::AlignItems::Center));
        {
            // 1. Net Equity (val formatted strictly as "%.2f USDT" for test harness assertion)
            SChar eqVal[40], eqSub[80];
            SStr_Format(eqVal, S("%.2f USDT"), ledger.TotalEquityUsdt);
            const f64 deltaEq = ledger.TotalEquityUsdt - ledger.InitialEquityUsdt;
            const f64 deltaPct = ledger.InitialEquityUsdt > 0.0 ? (deltaEq / ledger.InitialEquityUsdt) * 100.0 : 0.0;
            I18n::FormatKpiEquitySub(eqSub, 80, lang, ledger.Name, ledger.InitialEquityUsdt, deltaPct);
            Endfield::BuildStatPlate(S("stat_equity"), I18n::KpiEquityTitle(lang), eqVal, Endfield::AccentInk(), eqSub,
                                     deltaEq >= 0.0 ? Endfield::PositiveInk() : Endfield::NegativeInk(), true);

            // 2. Available Cash & Margin Utilization
            SChar cashVal[40], cashSub[80];
            SStr_Format(cashVal, S("%.2f USDT"), ledger.CashUsdt);
            const f64 utilPct =
                ledger.TotalEquityUsdt > 0.0 ? ((ledger.TotalMarginUsed + ledger.TotalSpotValue) / ledger.TotalEquityUsdt) * 100.0 : 0.0;
            I18n::FormatKpiCashSub(cashSub, 80, lang, utilPct, ledger.OpenOrderCount);
            Endfield::BuildStatPlate(S("stat_cash"), I18n::KpiCashTitle(lang), cashVal, Endfield::TitleText(), cashSub,
                                     Endfield::SteelText(), false);

            // 3. Unrealized PnL
            SChar upnlVal[40], upnlSub[80];
            Trade::FormatSignedUsdt(upnlVal, 40, ledger.TotalUnrealizedPnl);
            SStr_Append(upnlVal, S(" USDT"));
            I18n::FormatKpiUpnlSub(upnlSub, 80, lang, ledger.PositionCount);
            Endfield::BuildStatPlate(S("stat_upnl"), I18n::KpiUpnlTitle(lang), upnlVal,
                                     ledger.TotalUnrealizedPnl >= 0.0 ? Endfield::PositiveInk() : Endfield::NegativeInk(), upnlSub,
                                     Endfield::SteelText(), false);

            // 4. Realized PnL & Win Rate
            SChar rpnlVal[40], rpnlSub[80];
            Trade::FormatSignedUsdt(rpnlVal, 40, ledger.RealizedPnlUsdt);
            SStr_Append(rpnlVal, S(" USDT"));
            const f64 winRate = ledger.ClosedTrades > 0 ? ((f64)ledger.WinningTrades / (f64)ledger.ClosedTrades) * 100.0 : 0.0;
            I18n::FormatKpiRpnlSub(rpnlSub, 80, lang, winRate, ledger.WinningTrades, ledger.ClosedTrades, ledger.TotalFeesUsdt);
            Endfield::BuildStatPlate(S("stat_rpnl"), I18n::KpiRpnlTitle(lang), rpnlVal,
                                     ledger.RealizedPnlUsdt >= 0.0 ? Endfield::PositiveInk() : Endfield::NegativeInk(), rpnlSub,
                                     Endfield::SteelText(), false);

            // 5. Endfield Dual-Trace Equity Telemetry Graph
            Trade::Charts::BuildEquitySparkline(S("equity_spark"), ledger);
        }
        UI::EndContainer();
    }
} // namespace Trade::Panels
