#include "core/i18n_internal.h"

namespace Trade::I18n
{
    // =========================================================================
    // KPI Telemetry Sub-Labels
    // =========================================================================
    void FormatKpiEquitySub(SChar* out, u32 cap, UiLang lang, const SChar* ledgerName, f64 initUsdt, f64 deltaPct)
    {
        const f64 cleanInit = std::isfinite(initUsdt) ? initUsdt : 0.0;
        const f64 cleanPct = (std::isfinite(deltaPct) && std::fabs(deltaPct) >= 0.005) ? deltaPct : 0.0;
        const SChar* sign = cleanPct >= 0.0 ? S("+") : S("");
        if (IsZh(lang))
            SStr_Format(out, cap, S("%s  //  初始 %.0f (%s%.2f%%)"), ledgerName, cleanInit, sign, cleanPct);
        else
            SStr_Format(out, cap, S("%s  //  INIT %.0f (%s%.2f%%)"), ledgerName, cleanInit, sign, cleanPct);
    }

    void FormatKpiCashSub(SChar* out, u32 cap, UiLang lang, f64 utilPct, u32 openOrderCount)
    {
        if (IsZh(lang))
            SStr_Format(out, cap, S("资金占用 %.1f%%  |  挂单 %u"), utilPct, openOrderCount);
        else
            SStr_Format(out, cap, S("ALLOCATED %.1f%%  |  OPEN %u"), utilPct, openOrderCount);
    }

    void FormatKpiUpnlSub(SChar* out, u32 cap, UiLang lang, u32 positionCount)
    {
        if (IsZh(lang))
            SStr_Format(out, cap, S("当前持仓: %u  |  逐笔盯市"), positionCount);
        else
            SStr_Format(out, cap, S("ACTIVE POSITIONS: %u  |  MARK-TO-MKT"), positionCount);
    }

    void FormatKpiRpnlSub(SChar* out, u32 cap, UiLang lang, f64 winRatePct, u32 wins, u32 closed, f64 feesUsdt)
    {
        if (IsZh(lang))
            SStr_Format(out, cap, S("胜率 %.0f%% (%u/%u)  |  手续费 %.2f"), winRatePct, wins, closed, feesUsdt);
        else
            SStr_Format(out, cap, S("WIN %.0f%% (%u/%u)  |  FEES %.2f"), winRatePct, wins, closed, feesUsdt);
    }

    // =========================================================================
    // Watchlist & Read-Only OKX Bridge
    // =========================================================================
    void FormatWatchCount(SChar* out, u32 cap, UiLang lang, u32 count)
    {
        if (IsZh(lang))
            SStr_Format(out, cap, S("%u 标的"), count);
        else
            SStr_Format(out, cap, S("%u SYM"), count);
    }

    // =========================================================================
    // Blotter Tabs & Rows
    // =========================================================================
    void FormatTabPositions(SChar* out, u32 cap, UiLang lang, u32 count)
    {
        if (IsZh(lang))
            SStr_Format(out, cap, S("模拟持仓 (%u)"), count);
        else
            SStr_Format(out, cap, S("POSITIONS (%u)"), count);
    }

    void FormatTabOrders(SChar* out, u32 cap, UiLang lang, u32 count)
    {
        if (IsZh(lang))
            SStr_Format(out, cap, S("当前挂单 (%u)"), count);
        else
            SStr_Format(out, cap, S("OPEN ORDERS (%u)"), count);
    }

    void FormatTabFills(SChar* out, u32 cap, UiLang lang, u32 count)
    {
        if (IsZh(lang))
            SStr_Format(out, cap, S("成交记录 (%u)"), count);
        else
            SStr_Format(out, cap, S("SIM FILLS (%u)"), count);
    }

    void FormatTabLivePositions(SChar* out, u32 cap, UiLang lang, u32 count)
    {
        if (IsZh(lang))
            SStr_Format(out, cap, S("实盘持仓 (%u)"), count);
        else
            SStr_Format(out, cap, S("LIVE POSITIONS (%u)"), count);
    }

    void FormatTabLiveAssets(SChar* out, u32 cap, UiLang lang, u32 count)
    {
        if (IsZh(lang))
            SStr_Format(out, cap, S("实盘资产 (%u)"), count);
        else
            SStr_Format(out, cap, S("LIVE ASSETS (%u)"), count);
    }

    void FormatPositionRowInfo(SChar* out, u32 cap, UiLang lang, const SChar* instId, InstType type, bool isLong, f64 leverage,
                               const SChar* qtyStr, const SChar* entryStr, const SChar* markStr, const SChar* liqStr)
    {
        const SChar* dir = PosDirLabel(lang, type, isLong);
        if (IsZh(lang))
        {
            SStr_Format(out, cap, S("%s  [%s %.0fx]   数量 %s   均价 %s   标记 %s   强平 %s"), instId, dir, leverage, qtyStr, entryStr,
                        markStr, liqStr);
        }
        else
        {
            SStr_Format(out, cap, S("%s  [%s %.0fx]   QTY %s   ENTRY %s   MARK %s   LIQ %s"), instId, dir, leverage, qtyStr, entryStr,
                        markStr, liqStr);
        }
    }

    void FormatOpenOrderRow(SChar* out, u32 cap, UiLang lang, u64 orderId, const SChar* instId, OrderSide side, const SChar* qtyStr,
                            const SChar* pxStr, f64 leverage)
    {
        if (IsZh(lang))
        {
            SStr_Format(out, cap, S("#%llu  %s  限价%s  数量 %s @ %s USDT  (%.0fx)"), (unsigned long long)orderId, instId,
                        SideLabel(lang, side), qtyStr, pxStr, leverage);
        }
        else
        {
            SStr_Format(out, cap, S("#%llu  %s  LIMIT %s  QTY %s @ %s USDT  (%.0fx)"), (unsigned long long)orderId, instId,
                        SideLabel(lang, side), qtyStr, pxStr, leverage);
        }
    }

    void FormatFillRow(SChar* out, u32 cap, UiLang lang, u64 orderId, OrderSource src, const SChar* instId, OrderSide side,
                       const SChar* qtyStr, const SChar* pxStr, f64 feeUsdt)
    {
        if (IsZh(lang))
        {
            SStr_Format(out, cap, S("#%llu [%s]  %s  %s %s @ %s USDT   手续费 %.3f"), (unsigned long long)orderId,
                        OrderSourceLabel(lang, src), instId, SideLabel(lang, side), qtyStr, pxStr, feeUsdt);
        }
        else
        {
            SStr_Format(out, cap, S("#%llu [%s]  %s  %s %s @ %s USDT   FEE %.3f"), (unsigned long long)orderId, OrderSourceLabel(lang, src),
                        instId, SideLabel(lang, side), qtyStr, pxStr, feeUsdt);
        }
    }

    void FormatRealBalanceRow(SChar* out, u32 cap, UiLang lang, const SChar* ccy, f64 total, f64 avail, f64 frozen)
    {
        if (IsZh(lang))
            SStr_Format(out, cap, S("[现货/资金]  %s   总额 %.6f   可用 %.6f   冻结 %.6f"), ccy, total, avail, frozen);
        else
            SStr_Format(out, cap, S("[SPOT/FUNDING]  %s   TOTAL %.6f   AVAIL %.6f   FROZEN %.6f"), ccy, total, avail, frozen);
    }

    void FormatRealPositionRow(SChar* out, u32 cap, UiLang lang, const SChar* instId, PosSide side, f64 leverage, f64 qty, f64 avgEntry,
                               f64 markPx)
    {
        SChar qtyBuf[32], entryBuf[32], markBuf[32];
        FormatQty(qtyBuf, 32, qty);
        FormatPrice(entryBuf, 32, avgEntry, 0.0);
        FormatPrice(markBuf, 32, markPx, 0.0);
        const f64 cleanLev = std::isfinite(leverage) ? leverage : 1.0;
        const SChar* dir = PosDirLabel(lang, InstType::Swap, side == PosSide::Long);
        if (IsZh(lang))
            SStr_Format(out, cap, S("[实盘永续]  %s  %s %.0fx   数量 %s   均价 %s   标记 %s"), instId, dir, cleanLev, qtyBuf, entryBuf,
                        markBuf);
        else
            SStr_Format(out, cap, S("[REAL SWAP]  %s  %s %.0fx   QTY %s   AVG %s   MARK %s"), instId, dir, cleanLev, qtyBuf, entryBuf,
                        markBuf);
    }

    // =========================================================================
    // Order Ticket, AI Copilot & ConfirmBand
    // =========================================================================
    void FormatTicketSizeLabel(SChar* out, u32 cap, UiLang lang, const SChar* baseCcy)
    {
        if (IsZh(lang))
            SStr_Format(out, cap, S("数量 (%s)"), baseCcy);
        else
            SStr_Format(out, cap, S("SIZE (%s)"), baseCcy);
    }

    void FormatEstMargin(SChar* out, u32 cap, UiLang lang, f64 estMargin)
    {
        if (IsZh(lang))
            SStr_Format(out, cap, S("预估保证金: %.2f USDT"), estMargin);
        else
            SStr_Format(out, cap, S("EST MARGIN: %.2f USDT"), estMargin);
    }

    void FormatSubmitOrderBtn(SChar* out, u32 cap, UiLang lang, OrderSide side, OrderType ordType, TradingMode mode)
    {
        if (mode == TradingMode::Live)
        {
            if (IsZh(lang))
                SStr_Format(out, cap, S("实盘%s // %s（只读阶段）"), SideLabel(lang, side), OrdTypeShort(lang, ordType));
            else
                SStr_Format(out, cap, S("LIVE %s // %s (READ-ONLY)"), SideLabel(lang, side), OrdTypeShort(lang, ordType));
            return;
        }
        if (IsZh(lang))
            SStr_Format(out, cap, S("提交模拟%s // %s"), SideLabel(lang, side), OrdTypeShort(lang, ordType));
        else
            SStr_Format(out, cap, S("SUBMIT SIM %s // %s"), SideLabel(lang, side), OrdTypeShort(lang, ordType));
    }

    void FormatConfirmTitle(SChar* out, u32 cap, UiLang lang, const SChar* instId, const SChar* ledgerName)
    {
        if (IsZh(lang))
            SStr_Format(out, cap, S("// 确认模拟委托  —  %s  [%s]"), instId, ledgerName);
        else
            SStr_Format(out, cap, S("// CONFIRM SIMULATED ORDER  —  %s  [%s]"), instId, ledgerName);
    }

    void FormatConfirmDesc(SChar* out, u32 cap, UiLang lang, OrderSide side, OrderType ordType, const SChar* qtyStr, const SChar* pxStr,
                           f64 leverage, f64 estMargin, f64 estFee)
    {
        if (IsZh(lang))
        {
            SStr_Format(out, cap, S("%s %s   数量 %s @ %s USDT   杠杆 %.0fx   预估保证金 %.2f USDT   手续费 ~%.3f USDT   [零实盘账户影响]"),
                        SideLabel(lang, side), OrdTypeFull(lang, ordType), qtyStr, pxStr, leverage, estMargin, estFee);
        }
        else
        {
            SStr_Format(out, cap,
                        S("%s %s   QTY %s @ %s USDT   LEV %.0fx   EST MARGIN %.2f USDT   FEE ~%.3f USDT   [ZERO REAL-ACCOUNT IMPACT]"),
                        SideLabel(lang, side), OrdTypeFull(lang, ordType), qtyStr, pxStr, leverage, estMargin, estFee);
        }
    }

    // =========================================================================
    // Chart Zoom, Telemetry & Chart-Direct Order Entry
    // =========================================================================
    void FormatZoomBarCount(SChar* out, u32 cap, UiLang lang, u32 visibleBars)
    {
        if (IsZh(lang))
            SStr_Format(out, cap, S("%u根"), visibleBars);
        else
            SStr_Format(out, cap, S("%uB"), visibleBars);
    }

    void FormatCompactAmount(SChar* out, u32 cap, f64 val)
    {
        if (!out || cap == 0) return;
        if (!std::isfinite(val))
        {
            SStr_Copy(out, cap, S("--"));
            return;
        }
        const f64 av = std::fabs(val);
        if (av < 0.005) val = 0.0;
        if (av >= 1000000000.0)
            SStr_Format(out, cap, S("%.2fB"), val / 1000000000.0);
        else if (av >= 1000000.0)
            SStr_Format(out, cap, S("%.2fM"), val / 1000000.0);
        else if (av >= 1000.0)
            SStr_Format(out, cap, S("%.1fK"), val / 1000.0);
        else
            SStr_Format(out, cap, S("%.2f"), val);
    }

    void FormatCompactUsd(SChar* out, u32 cap, f64 usd)
    {
        if (!out || cap == 0) return;
        if (!std::isfinite(usd))
        {
            SStr_Copy(out, cap, S("--"));
            return;
        }
        const f64 av = std::fabs(usd);
        if (av < 0.005) usd = 0.0;
        if (av >= 1000000000.0)
            SStr_Format(out, cap, S("$%.2fB"), usd / 1000000000.0);
        else if (av >= 1000000.0)
            SStr_Format(out, cap, S("$%.1fM"), usd / 1000000.0);
        else if (av >= 1000.0)
            SStr_Format(out, cap, S("$%.1fK"), usd / 1000.0);
        else
            SStr_Format(out, cap, S("$%.2f"), usd);
    }

    void FormatFundingRateAndCountdown(SChar* out, u32 cap, f64 fundingRate, u64 nextFundingMs, u64 nowMs)
    {
        if (!out || cap == 0) return;
        if (!std::isfinite(fundingRate))
        {
            SStr_Copy(out, cap, S("--"));
            return;
        }

        constexpr u64 c_minValidEpochMs = 1000000000000ull; // 2001-09-09 UTC (rejects relative uptime ms)
        constexpr u64 c_maxCountdownSec = 99ull * 3600ull + 59ull * 60ull + 59ull;

        f64 pct = fundingRate * 100.0;
        if (pct > -0.00005 && pct < 0.00005) pct = 0.0;
        const SChar* sign = pct >= 0.0 ? S("+") : S("");

        if (nowMs >= c_minValidEpochMs && nextFundingMs > nowMs)
        {
            const u64 remSec = (nextFundingMs - nowMs) / 1000ull;
            if (remSec <= c_maxCountdownSec)
            {
                const u32 hh = (u32)(remSec / 3600ull);
                const u32 mm = (u32)((remSec % 3600ull) / 60ull);
                const u32 ss = (u32)(remSec % 60ull);
                SStr_Format(out, cap, S("%s%.4f%% (%02u:%02u:%02u)"), sign, pct, hh, mm, ss);
                return;
            }
        }
        SStr_Format(out, cap, S("%s%.4f%%"), sign, pct);
    }

    void FormatChartDraftHandle(SChar* out, u32 cap, UiLang lang, OrderSide side, OrderType ordType, const SChar* pxStr, InstType instType)
    {
        if (IsZh(lang))
        {
            const SChar* dir = (instType == InstType::Spot) ? SideLabel(lang, side) : (side == OrderSide::Buy ? S("做多") : S("做空"));
            SStr_Format(out, cap, S("[⇅ %s%s @ %s]"), OrdTypeFull(lang, ordType), dir, pxStr);
        }
        else
        {
            SStr_Format(out, cap, S("[⇅ %s %s @ %s]"), OrdTypeFull(lang, ordType), SideLabel(lang, side), pxStr);
        }
    }

    void FormatChartRrSummary(SChar* out, u32 cap, UiLang lang, f64 tpPnlUsdt, f64 slRiskUsdt, f64 rrRatio)
    {
        if (IsZh(lang))
            SStr_Format(out, cap, S("盈亏比 1:%.2f  |  止盈 +%.2f / 止损 -%.2f USDT"), rrRatio, tpPnlUsdt, slRiskUsdt);
        else
            SStr_Format(out, cap, S("R:R 1:%.2f  |  TP +%.2f / SL -%.2f USDT"), rrRatio, tpPnlUsdt, slRiskUsdt);
    }
} // namespace Trade::I18n
