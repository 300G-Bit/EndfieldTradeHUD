#include "core/i18n_internal.h"

namespace Trade::I18n
{
    // =========================================================================
    // KPI Telemetry Sub-Labels
    // =========================================================================
    void FormatKpiEquitySub(SChar* out, u32 cap, UiLang lang, const SChar* ledgerName, f64 initUsdt, f64 deltaPct)
    {
        const SChar* sign = deltaPct >= 0.0 ? S("+") : S("");
        if (IsZh(lang))
            SStr_Format(out, cap, S("%s  //  初始 %.0f (%s%.2f%%)"), ledgerName, initUsdt, sign, deltaPct);
        else
            SStr_Format(out, cap, S("%s  //  INIT %.0f (%s%.2f%%)"), ledgerName, initUsdt, sign, deltaPct);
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

    void FormatOkxNetLine(SChar* out, u32 cap, UiLang lang, f64 netUsdt, u32 balCount)
    {
        if (IsZh(lang))
            SStr_Format(out, cap, S("实盘净值: %.2f USDT (%u)"), netUsdt, balCount);
        else
            SStr_Format(out, cap, S("REAL NET: %.2f USDT (%u)"), netUsdt, balCount);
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

    void FormatTabRealOkx(SChar* out, u32 cap, UiLang lang, u32 count)
    {
        if (IsZh(lang))
            SStr_Format(out, cap, S("OKX 实盘资产 (%u)"), count);
        else
            SStr_Format(out, cap, S("OKX REAL ASSETS (%u)"), count);
    }

    void FormatPositionRowInfo(SChar* out, u32 cap, UiLang lang, const SChar* instId, InstType type, bool isLong, f64 leverage,
                               const SChar* qtyStr, const SChar* entryStr, const SChar* markStr, const SChar* liqStr, bool isMirrored)
    {
        const SChar* dir = PosDirLabel(lang, type, isLong);
        const SChar* mir = isMirrored ? MirrorSuffix(lang) : S("");
        if (IsZh(lang))
        {
            SStr_Format(out, cap, S("%s  [%s %.0fx]   数量 %s   均价 %s   标记 %s   强平 %s%s"), instId, dir, leverage, qtyStr, entryStr,
                        markStr, liqStr, mir);
        }
        else
        {
            SStr_Format(out, cap, S("%s  [%s %.0fx]   QTY %s   ENTRY %s   MARK %s   LIQ %s%s"), instId, dir, leverage, qtyStr, entryStr,
                        markStr, liqStr, mir);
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
        const SChar* dir = PosDirLabel(lang, InstType::Swap, side == PosSide::Long);
        if (IsZh(lang))
            SStr_Format(out, cap, S("[实盘永续]  %s  %s %.0fx   数量 %.4f   均价 %.2f   标记 %.2f"), instId, dir, leverage, qty, avgEntry,
                        markPx);
        else
            SStr_Format(out, cap, S("[REAL SWAP]  %s  %s %.0fx   QTY %.4f   AVG %.2f   MARK %.2f"), instId, dir, leverage, qty, avgEntry,
                        markPx);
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

    void FormatSubmitOrderBtn(SChar* out, u32 cap, UiLang lang, OrderSide side, OrderType ordType)
    {
        if (IsZh(lang))
            SStr_Format(out, cap, S("提交模拟%s // %s"), SideLabel(lang, side), OrdTypeShort(lang, ordType));
        else
            SStr_Format(out, cap, S("SUBMIT SIM %s // %s"), SideLabel(lang, side), OrdTypeShort(lang, ordType));
    }

    void FormatAiConfidence(SChar* out, u32 cap, UiLang lang, u32 confidencePct)
    {
        if (IsZh(lang))
            SStr_Format(out, cap, S("置信度 %u%%"), confidencePct);
        else
            SStr_Format(out, cap, S("CONF %u%%"), confidencePct);
    }

    void FormatAiSignalParams(SChar* out, u32 cap, UiLang lang, OrderSide side, OrderType ordType, const SChar* qtyStr,
                              const SChar* entryStr, f64 leverage, const SChar* tpStr, const SChar* slStr)
    {
        if (IsZh(lang))
        {
            SStr_Format(out, cap, S("%s %s  数量 %s @ %s  (%.0fx)  止盈 %s  止损 %s"), SideLabel(lang, side), OrdTypeShort(lang, ordType),
                        qtyStr, entryStr, leverage, tpStr, slStr);
        }
        else
        {
            SStr_Format(out, cap, S("%s %s  QTY %s @ %s  (%.0fx)  TP %s  SL %s"), SideLabel(lang, side), OrdTypeShort(lang, ordType),
                        qtyStr, entryStr, leverage, tpStr, slStr);
        }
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
        const f64 av = val < 0.0 ? -val : val;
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
        const f64 av = usd < 0.0 ? -usd : usd;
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
        const f64 pct = fundingRate * 100.0;
        const SChar* sign = pct >= 0.0 ? S("+") : S("");
        if (nextFundingMs > nowMs && nowMs > 0)
        {
            const u64 remSec = (nextFundingMs - nowMs) / 1000ull;
            const u32 hh = (u32)((remSec / 3600ull) % 99ull);
            const u32 mm = (u32)((remSec % 3600ull) / 60ull);
            const u32 ss = (u32)(remSec % 60ull);
            SStr_Format(out, cap, S("%s%.4f%% (%02u:%02u:%02u)"), sign, pct, hh, mm, ss);
        }
        else
        {
            SStr_Format(out, cap, S("%s%.4f%%"), sign, pct);
        }
    }

    void FormatChartDraftHandle(SChar* out, u32 cap, UiLang lang, OrderSide side, OrderType ordType, const SChar* pxStr)
    {
        if (IsZh(lang))
        {
            const SChar* dir = side == OrderSide::Buy ? S("做多") : S("做空");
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
