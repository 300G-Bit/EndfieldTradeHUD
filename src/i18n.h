#pragma once
#include "trade_types.h"

namespace Trade
{
    inline constexpr const SChar* Tr(UiLang lang, const SChar* zh, const SChar* en) noexcept
    {
        return lang == UiLang::ZhCN ? zh : en;
    }

    inline constexpr bool IsZh(UiLang lang) noexcept
    {
        return lang == UiLang::ZhCN;
    }

    namespace I18n
    {
        using Trade::IsZh;
        using Trade::Tr;

        // =====================================================================
        // 1. Top Industrial AppBar
        // =====================================================================
        inline constexpr const SChar* BrandTitle(UiLang lang) noexcept
        {
            return Tr(lang, S("终末地 // 量化模拟终端"), S("ENDFIELD // TRADE HUD"));
        }

        inline constexpr const SChar* SimGuardBadge(UiLang lang) noexcept
        {
            return Tr(lang, S("纯本地模拟 // 零实盘写入"), S("SIM-ONLY // ZERO LIVE WRITE"));
        }

        inline constexpr const SChar* LedgerMirror(UiLang lang) noexcept
        {
            return Tr(lang, S("01 / OKX 实盘镜像"), S("01 / OKX MIRROR"));
        }

        inline constexpr const SChar* LedgerSandbox(UiLang lang) noexcept
        {
            return Tr(lang, S("02 / 100K 独立沙盒"), S("02 / SANDBOX 100K"));
        }

        inline constexpr const SChar* SyncOkxBtn(UiLang lang, bool syncing) noexcept
        {
            return syncing
                ? Tr(lang, S("同步 OKX 中..."), S("SYNCING OKX..."))
                : Tr(lang, S("同步 OKX"), S("SYNC OKX CLI"));
        }

        inline constexpr const SChar* CloneMirrorBtn(UiLang lang) noexcept
        {
            return Tr(lang, S("克隆 -> 镜像"), S("CLONE -> MIRROR"));
        }

        inline constexpr const SChar* ResetSandboxBtn(UiLang lang) noexcept
        {
            return Tr(lang, S("重置 100K"), S("RESET 100K"));
        }

        inline constexpr const SChar* AiConfigBtn(UiLang lang) noexcept
        {
            return Tr(lang, S("AI 配置"), S("AI CONFIG"));
        }

        inline constexpr const SChar* ThemeToggleBtn(UiLang lang, bool isDark) noexcept
        {
            return isDark
                ? Tr(lang, S("纸白"), S("PAPER"))
                : Tr(lang, S("墨黑"), S("INK"));
        }

        inline constexpr const SChar* LangToggleBtn(UiLang lang) noexcept
        {
            return Tr(lang, S("中 / EN"), S("EN / 中"));
        }

        inline constexpr const SChar* LangSwitchTarget(UiLang lang) noexcept
        {
            return Tr(lang, S("EN"), S("中文"));
        }

        inline constexpr const SChar* QuantMirrorNote(UiLang lang) noexcept
        {
            return Tr(lang, S("量化引擎 // 实盘镜像账本"), S("QUANT // MIRROR LEDGER"));
        }

        inline constexpr const SChar* QuantSandboxNote(UiLang lang) noexcept
        {
            return Tr(lang, S("量化引擎 // 100K 独立沙盒"), S("QUANT // SANDBOX LEDGER"));
        }

        // =====================================================================
        // 2. Top KPI Telemetry StatPlates
        // Note: keep stat_equity primary value as "%.2f USDT" for test assertions!
        // =====================================================================
        inline constexpr const SChar* KpiEquityTitle(UiLang lang) noexcept
        {
            return Tr(lang, S("01 // 账户净值"), S("01 // NET EQUITY"));
        }

        inline void FormatKpiEquitySub(SChar* out, u32 cap, UiLang lang, const SChar* ledgerName, f64 initUsdt, f64 deltaPct)
        {
            const SChar* sign = deltaPct >= 0.0 ? S("+") : S("");
            if (IsZh(lang))
                SStr_Format(out, cap, S("%s  //  初始 %.0f (%s%.2f%%)"), ledgerName, initUsdt, sign, deltaPct);
            else
                SStr_Format(out, cap, S("%s  //  INIT %.0f (%s%.2f%%)"), ledgerName, initUsdt, sign, deltaPct);
        }

        inline constexpr const SChar* KpiCashTitle(UiLang lang) noexcept
        {
            return Tr(lang, S("02 // 可用资金与保证金"), S("02 // FREE CASH & MARGIN"));
        }

        inline void FormatKpiCashSub(SChar* out, u32 cap, UiLang lang, f64 utilPct, u32 openOrderCount)
        {
            if (IsZh(lang))
                SStr_Format(out, cap, S("资金占用 %.1f%%  |  挂单 %u"), utilPct, openOrderCount);
            else
                SStr_Format(out, cap, S("ALLOCATED %.1f%%  |  OPEN %u"), utilPct, openOrderCount);
        }

        inline constexpr const SChar* KpiUpnlTitle(UiLang lang) noexcept
        {
            return Tr(lang, S("03 // 浮动盈亏"), S("03 // UNREALIZED PNL"));
        }

        inline void FormatKpiUpnlSub(SChar* out, u32 cap, UiLang lang, u32 positionCount)
        {
            if (IsZh(lang))
                SStr_Format(out, cap, S("当前持仓: %u  |  逐笔盯市"), positionCount);
            else
                SStr_Format(out, cap, S("ACTIVE POSITIONS: %u  |  MARK-TO-MKT"), positionCount);
        }

        inline constexpr const SChar* KpiRpnlTitle(UiLang lang) noexcept
        {
            return Tr(lang, S("04 // 已实现盈亏与费用"), S("04 // REALIZED PNL & FEES"));
        }

        inline void FormatKpiRpnlSub(SChar* out, u32 cap, UiLang lang, f64 winRatePct, u32 wins, u32 closed, f64 feesUsdt)
        {
            if (IsZh(lang))
                SStr_Format(out, cap, S("胜率 %.0f%% (%u/%u)  |  手续费 %.2f"), winRatePct, wins, closed, feesUsdt);
            else
                SStr_Format(out, cap, S("WIN %.0f%% (%u/%u)  |  FEES %.2f"), winRatePct, wins, closed, feesUsdt);
        }

        // =====================================================================
        // 3. Left Rail: Watchlist & Read-Only OKX Bridge Status
        // =====================================================================
        inline constexpr const SChar* WatchLead(UiLang lang) noexcept
        {
            return Tr(lang, S("// 行情 / 数据源"), S("// MARKET / FEED"));
        }

        inline constexpr const SChar* WatchTitle(UiLang lang) noexcept
        {
            return Tr(lang, S("自选标的"), S("WATCHLIST"));
        }

        inline void FormatWatchCount(SChar* out, u32 cap, UiLang lang, u32 count)
        {
            if (IsZh(lang))
                SStr_Format(out, cap, S("%u 标的"), count);
            else
                SStr_Format(out, cap, S("%u SYM"), count);
        }

        inline constexpr const SChar* WatchFilterAll(UiLang lang) noexcept
        {
            return Tr(lang, S("全部"), S("ALL"));
        }

        inline constexpr const SChar* WatchFilterSwap(UiLang lang) noexcept
        {
            return Tr(lang, S("永续"), S("SWAP"));
        }

        inline constexpr const SChar* WatchFilterSpot(UiLang lang) noexcept
        {
            return Tr(lang, S("现货"), S("SPOT"));
        }

        inline constexpr const SChar* InstPerpOrSpot(UiLang lang, InstType type) noexcept
        {
            return type == InstType::Swap
                ? Tr(lang, S("永续"), S("PERP"))
                : Tr(lang, S("现货"), S("SPOT"));
        }

        inline constexpr const SChar* InstSwapOrSpot(UiLang lang, InstType type) noexcept
        {
            return type == InstType::Swap
                ? Tr(lang, S("永续"), S("SWAP"))
                : Tr(lang, S("现货"), S("SPOT"));
        }

        inline constexpr const SChar* OkxStatusHeader(UiLang lang, bool synced) noexcept
        {
            return synced
                ? Tr(lang, S("OKX CLI // 实盘只读"), S("OKX CLI // LIVE READ-ONLY"))
                : Tr(lang, S("OKX CLI // 本地种子行情"), S("OKX CLI // LOCAL SEED"));
        }

        inline void FormatOkxNetLine(SChar* out, u32 cap, UiLang lang, f64 netUsdt, u32 balCount)
        {
            if (IsZh(lang))
                SStr_Format(out, cap, S("实盘净值: %.2f USDT (%u)"), netUsdt, balCount);
            else
                SStr_Format(out, cap, S("REAL NET: %.2f USDT (%u)"), netUsdt, balCount);
        }

        // =====================================================================
        // 4. Chart Toolbar (6 Modes + Overlays)
        // =====================================================================
        inline constexpr const SChar* ChartModeName(UiLang lang, u32 modeIndex) noexcept
        {
            switch (modeIndex)
            {
            case 0:  return Tr(lang, S("蜡烛"),   S("CNDL"));
            case 1:  return Tr(lang, S("空心"),   S("HLLW"));
            case 2:  return Tr(lang, S("平均K"),  S("HA"));
            case 3:  return Tr(lang, S("美国线"), S("OHLC"));
            case 4:  return Tr(lang, S("面积"),   S("AREA"));
            case 5:  return Tr(lang, S("基准"),   S("BASE"));
            default: return Tr(lang, S("蜡烛"),   S("CNDL"));
            }
        }

        inline constexpr const SChar* ChartOverlayEma(UiLang lang) noexcept
        {
            return Tr(lang, S("均线"), S("EMA"));
        }

        inline constexpr const SChar* ChartOverlayBoll(UiLang lang) noexcept
        {
            return Tr(lang, S("布林"), S("BOLL"));
        }

        inline constexpr const SChar* ChartOverlayPat(UiLang lang) noexcept
        {
            return Tr(lang, S("形态"), S("PAT"));
        }

        inline constexpr const SChar* ChartModeGroup(UiLang lang) noexcept
        {
            return Tr(lang, S("图形"), S("MODE"));
        }

        inline constexpr const SChar* ChartIndGroup(UiLang lang) noexcept
        {
            return Tr(lang, S("指标"), S("IND"));
        }

        inline constexpr const SChar* ChartTfGroup(UiLang lang) noexcept
        {
            return Tr(lang, S("周期"), S("TF"));
        }

        // =====================================================================
        // 5. OrderBook Panel Labels
        // =====================================================================
        inline constexpr const SChar* OrderBookLead(UiLang lang) noexcept
        {
            return Tr(lang, S("// 盘口 / 深度"), S("// DEPTH / L2"));
        }

        inline constexpr const SChar* OrderBookTitle(UiLang lang) noexcept
        {
            return Tr(lang, S("盘口深度"), S("ORDER BOOK"));
        }

        inline constexpr const SChar* OrderBookPriceCol(UiLang lang) noexcept
        {
            return Tr(lang, S("价格 (USDT)"), S("PRICE (USDT)"));
        }

        inline constexpr const SChar* OrderBookSizeCol(UiLang lang) noexcept
        {
            return Tr(lang, S("数量 / 深度"), S("SIZE / DEPTH"));
        }

        inline constexpr const SChar* OrderBookSpread(UiLang lang) noexcept
        {
            return Tr(lang, S("点差"), S("SPREAD"));
        }

        inline constexpr const SChar* OrderBookImbalance(UiLang lang) noexcept
        {
            return Tr(lang, S("盘口失衡"), S("OBI"));
        }

        // =====================================================================
        // 6. Blotter Tabs, Empty States & Row Labels
        // =====================================================================
        inline void FormatTabPositions(SChar* out, u32 cap, UiLang lang, u32 count)
        {
            if (IsZh(lang))
                SStr_Format(out, cap, S("模拟持仓 (%u)"), count);
            else
                SStr_Format(out, cap, S("POSITIONS (%u)"), count);
        }

        inline void FormatTabOrders(SChar* out, u32 cap, UiLang lang, u32 count)
        {
            if (IsZh(lang))
                SStr_Format(out, cap, S("当前挂单 (%u)"), count);
            else
                SStr_Format(out, cap, S("OPEN ORDERS (%u)"), count);
        }

        inline void FormatTabFills(SChar* out, u32 cap, UiLang lang, u32 count)
        {
            if (IsZh(lang))
                SStr_Format(out, cap, S("成交记录 (%u)"), count);
            else
                SStr_Format(out, cap, S("SIM FILLS (%u)"), count);
        }

        inline void FormatTabRealOkx(SChar* out, u32 cap, UiLang lang, u32 count)
        {
            if (IsZh(lang))
                SStr_Format(out, cap, S("OKX 实盘资产 (%u)"), count);
            else
                SStr_Format(out, cap, S("OKX REAL ASSETS (%u)"), count);
        }

        inline constexpr const SChar* EmptyPositions(UiLang lang) noexcept
        {
            return Tr(lang,
                S("[ 暂无活跃模拟持仓 // 可使用右侧委托单或 AI 策略卡开仓 ]"),
                S("[ NO ACTIVE SIMULATED POSITIONS // USE TICKET OR AI CARDS TO OPEN ]"));
        }

        inline constexpr const SChar* EmptyOrders(UiLang lang) noexcept
        {
            return Tr(lang,
                S("[ 暂无挂单中的限价委托 ]"),
                S("[ NO RESTING LIMIT ORDERS ]"));
        }

        inline constexpr const SChar* EmptyFills(UiLang lang) noexcept
        {
            return Tr(lang,
                S("[ 暂无模拟成交记录 ]"),
                S("[ NO SIMULATED FILLS YET ]"));
        }

        inline constexpr const SChar* EmptyRealOkxHint(UiLang lang) noexcept
        {
            return Tr(lang,
                S("[ 点击顶部 `同步 OKX` 获取实盘账户只读快照 ]"),
                S("[ CLICK `SYNC OKX CLI` ABOVE TO FETCH READ-ONLY LIVE ACCOUNT SNAPSHOT ]"));
        }

        inline constexpr const SChar* PosDirLabel(UiLang lang, InstType type, bool isLong) noexcept
        {
            if (type == InstType::Spot)
                return Tr(lang, S("现货"), S("SPOT"));
            return isLong
                ? Tr(lang, S("做多"), S("LONG"))
                : Tr(lang, S("做空"), S("SHORT"));
        }

        inline constexpr const SChar* SideLabel(UiLang lang, OrderSide side) noexcept
        {
            return side == OrderSide::Buy
                ? Tr(lang, S("买入"), S("BUY"))
                : Tr(lang, S("卖出"), S("SELL"));
        }

        inline constexpr const SChar* OrdTypeShort(UiLang lang, OrderType ordType) noexcept
        {
            return ordType == OrderType::Market
                ? Tr(lang, S("市价"), S("MKT"))
                : Tr(lang, S("限价"), S("LMT"));
        }

        inline constexpr const SChar* OrdTypeFull(UiLang lang, OrderType ordType) noexcept
        {
            return ordType == OrderType::Market
                ? Tr(lang, S("市价"), S("MARKET"))
                : Tr(lang, S("限价"), S("LIMIT"));
        }

        inline constexpr const SChar* OrderSourceLabel(UiLang lang, OrderSource src) noexcept
        {
            if (src == OrderSource::AiCopilot) return S("AI");
            if (src == OrderSource::TpSl) return Tr(lang, S("止盈止损"), S("TP/SL"));
            return Tr(lang, S("手动"), S("MANUAL"));
        }

        inline constexpr const SChar* MirrorSuffix(UiLang lang) noexcept
        {
            return Tr(lang, S("  [镜像]"), S("  [MIRROR]"));
        }

        inline constexpr const SChar* MktCloseBtn(UiLang lang) noexcept
        {
            return Tr(lang, S("市价平仓"), S("MKT CLOSE"));
        }

        inline constexpr const SChar* CancelOrderBtn(UiLang lang) noexcept
        {
            return Tr(lang, S("撤单"), S("CANCEL"));
        }

        inline void FormatPositionRowInfo(SChar* out, u32 cap, UiLang lang, const SChar* instId,
            InstType type, bool isLong, f64 leverage, const SChar* qtyStr, const SChar* entryStr,
            const SChar* markStr, const SChar* liqStr, bool isMirrored)
        {
            const SChar* dir = PosDirLabel(lang, type, isLong);
            const SChar* mir = isMirrored ? MirrorSuffix(lang) : S("");
            if (IsZh(lang))
            {
                SStr_Format(out, cap, S("%s  [%s %.0fx]   数量 %s   均价 %s   标记 %s   强平 %s%s"),
                    instId, dir, leverage, qtyStr, entryStr, markStr, liqStr, mir);
            }
            else
            {
                SStr_Format(out, cap, S("%s  [%s %.0fx]   QTY %s   ENTRY %s   MARK %s   LIQ %s%s"),
                    instId, dir, leverage, qtyStr, entryStr, markStr, liqStr, mir);
            }
        }

        inline void FormatOpenOrderRow(SChar* out, u32 cap, UiLang lang, u64 orderId, const SChar* instId,
            OrderSide side, const SChar* qtyStr, const SChar* pxStr, f64 leverage)
        {
            if (IsZh(lang))
            {
                SStr_Format(out, cap, S("#%llu  %s  限价%s  数量 %s @ %s USDT  (%.0fx)"),
                    (unsigned long long)orderId, instId, SideLabel(lang, side), qtyStr, pxStr, leverage);
            }
            else
            {
                SStr_Format(out, cap, S("#%llu  %s  LIMIT %s  QTY %s @ %s USDT  (%.0fx)"),
                    (unsigned long long)orderId, instId, SideLabel(lang, side), qtyStr, pxStr, leverage);
            }
        }

        inline void FormatFillRow(SChar* out, u32 cap, UiLang lang, u64 orderId, OrderSource src,
            const SChar* instId, OrderSide side, const SChar* qtyStr, const SChar* pxStr, f64 feeUsdt)
        {
            if (IsZh(lang))
            {
                SStr_Format(out, cap, S("#%llu [%s]  %s  %s %s @ %s USDT   手续费 %.3f"),
                    (unsigned long long)orderId, OrderSourceLabel(lang, src), instId, SideLabel(lang, side), qtyStr, pxStr, feeUsdt);
            }
            else
            {
                SStr_Format(out, cap, S("#%llu [%s]  %s  %s %s @ %s USDT   FEE %.3f"),
                    (unsigned long long)orderId, OrderSourceLabel(lang, src), instId, SideLabel(lang, side), qtyStr, pxStr, feeUsdt);
            }
        }

        inline void FormatRealBalanceRow(SChar* out, u32 cap, UiLang lang, const SChar* ccy, f64 total, f64 avail, f64 frozen)
        {
            if (IsZh(lang))
                SStr_Format(out, cap, S("[现货/资金]  %s   总额 %.6f   可用 %.6f   冻结 %.6f"), ccy, total, avail, frozen);
            else
                SStr_Format(out, cap, S("[SPOT/FUNDING]  %s   TOTAL %.6f   AVAIL %.6f   FROZEN %.6f"), ccy, total, avail, frozen);
        }

        inline void FormatRealPositionRow(SChar* out, u32 cap, UiLang lang, const SChar* instId,
            PosSide side, f64 leverage, f64 qty, f64 avgEntry, f64 markPx)
        {
            const SChar* dir = PosDirLabel(lang, InstType::Swap, side == PosSide::Long);
            if (IsZh(lang))
                SStr_Format(out, cap, S("[实盘永续]  %s  %s %.0fx   数量 %.4f   均价 %.2f   标记 %.2f"), instId, dir, leverage, qty, avgEntry, markPx);
            else
                SStr_Format(out, cap, S("[REAL SWAP]  %s  %s %.0fx   QTY %.4f   AVG %.2f   MARK %.2f"), instId, dir, leverage, qty, avgEntry, markPx);
        }

        // =====================================================================
        // 7. Right Rail: Simulated Order Ticket
        // =====================================================================
        inline constexpr const SChar* TicketLead(UiLang lang) noexcept
        {
            return Tr(lang, S("// 交易执行 / 本地模拟"), S("// EXECUTION / LOCAL SIM"));
        }

        inline constexpr const SChar* TicketTitle(UiLang lang) noexcept
        {
            return Tr(lang, S("模拟委托单"), S("ORDER TICKET"));
        }

        inline constexpr const SChar* TicketBuyBtn(UiLang lang, InstType type) noexcept
        {
            return type == InstType::Swap
                ? Tr(lang, S("买入 / 做多"), S("BUY / LONG"))
                : Tr(lang, S("买入现货"), S("BUY SPOT"));
        }

        inline constexpr const SChar* TicketSellBtn(UiLang lang, InstType type) noexcept
        {
            return type == InstType::Swap
                ? Tr(lang, S("卖出 / 做空"), S("SELL / SHORT"))
                : Tr(lang, S("卖出现货"), S("SELL SPOT"));
        }

        inline constexpr const SChar* TicketMarketBtn(UiLang lang) noexcept
        {
            return Tr(lang, S("市价"), S("MARKET"));
        }

        inline constexpr const SChar* TicketLimitBtn(UiLang lang) noexcept
        {
            return Tr(lang, S("限价"), S("LIMIT"));
        }

        inline constexpr const SChar* TicketLimitPxLabel(UiLang lang) noexcept
        {
            return Tr(lang, S("委托限价"), S("LIMIT PX"));
        }

        inline void FormatTicketSizeLabel(SChar* out, u32 cap, UiLang lang, const SChar* baseCcy)
        {
            if (IsZh(lang))
                SStr_Format(out, cap, S("数量 (%s)"), baseCcy);
            else
                SStr_Format(out, cap, S("SIZE (%s)"), baseCcy);
        }

        inline constexpr const SChar* TicketMaxBtn(UiLang lang) noexcept
        {
            return Tr(lang, S("满仓"), S("MAX"));
        }

        inline constexpr const SChar* TicketTpLabel(UiLang lang) noexcept
        {
            return Tr(lang, S("止盈价 (0=关闭)"), S("TAKE PROFIT (0=OFF)"));
        }

        inline constexpr const SChar* TicketSlLabel(UiLang lang) noexcept
        {
            return Tr(lang, S("止损价 (0=关闭)"), S("STOP LOSS (0=OFF)"));
        }

        inline constexpr const SChar* TicketConfirmBandChk(UiLang lang) noexcept
        {
            return Tr(lang, S("二次确认横幅"), S("Confirm band"));
        }

        inline void FormatEstMargin(SChar* out, u32 cap, UiLang lang, f64 estMargin)
        {
            if (IsZh(lang))
                SStr_Format(out, cap, S("预估保证金: %.2f USDT"), estMargin);
            else
                SStr_Format(out, cap, S("EST MARGIN: %.2f USDT"), estMargin);
        }

        inline void FormatSubmitOrderBtn(SChar* out, u32 cap, UiLang lang, OrderSide side, OrderType ordType)
        {
            if (IsZh(lang))
                SStr_Format(out, cap, S("提交模拟%s // %s"), SideLabel(lang, side), OrdTypeShort(lang, ordType));
            else
                SStr_Format(out, cap, S("SUBMIT SIM %s // %s"), SideLabel(lang, side), OrdTypeShort(lang, ordType));
        }

        // =====================================================================
        // 8. Right Rail: AI Tactical Copilot
        // =====================================================================
        inline constexpr const SChar* AiLead(UiLang lang) noexcept
        {
            return Tr(lang, S("// AI / 战术投研顾问"), S("// AI / TACTICAL ADVISOR"));
        }

        inline constexpr const SChar* AiTitle(UiLang lang) noexcept
        {
            return Tr(lang, S("AI 战术副驾"), S("AI COPILOT"));
        }

        inline constexpr const SChar* AiProtocolTag(UiLang lang, AiProtocol proto) noexcept
        {
            if (proto == AiProtocol::GeminiNative) return S("GEMINI");
            if (proto == AiProtocol::OpenAiCompatible) return S("OPENAI");
            return Tr(lang, S("本地量化"), S("QUANT"));
        }

        inline constexpr const SChar* AiPromptPlaceholder(UiLang lang) noexcept
        {
            return Tr(lang,
                S("输入战术需求（如：对冲 ETH 现货，1% 风险）..."),
                S("Ask AI (e.g. hedge spot ETH, 1% risk)..."));
        }

        inline constexpr const SChar* AiAnalyzeBtn(UiLang lang, bool busy) noexcept
        {
            if (busy) return S("...");
            return Tr(lang, S("战术分析"), S("ANALYZE"));
        }

        inline void FormatAiConfidence(SChar* out, u32 cap, UiLang lang, u32 confidencePct)
        {
            if (IsZh(lang))
                SStr_Format(out, cap, S("置信度 %u%%"), confidencePct);
            else
                SStr_Format(out, cap, S("CONF %u%%"), confidencePct);
        }

        inline void FormatAiSignalParams(SChar* out, u32 cap, UiLang lang, OrderSide side, OrderType ordType,
            const SChar* qtyStr, const SChar* entryStr, f64 leverage, const SChar* tpStr, const SChar* slStr)
        {
            if (IsZh(lang))
            {
                SStr_Format(out, cap, S("%s %s  数量 %s @ %s  (%.0fx)  止盈 %s  止损 %s"),
                    SideLabel(lang, side), OrdTypeShort(lang, ordType), qtyStr, entryStr, leverage, tpStr, slStr);
            }
            else
            {
                SStr_Format(out, cap, S("%s %s  QTY %s @ %s  (%.0fx)  TP %s  SL %s"),
                    SideLabel(lang, side), OrdTypeShort(lang, ordType), qtyStr, entryStr, leverage, tpStr, slStr);
            }
        }

        inline constexpr const SChar* AiFillTicketBtn(UiLang lang) noexcept
        {
            return Tr(lang, S("填入委托"), S("FILL TICKET"));
        }

        inline constexpr const SChar* AiSimExecuteBtn(UiLang lang) noexcept
        {
            return Tr(lang, S("模拟执行"), S("SIM EXECUTE"));
        }

        // =====================================================================
        // 9. Endfield ConfirmBand Overlay
        // =====================================================================
        inline void FormatConfirmTitle(SChar* out, u32 cap, UiLang lang, const SChar* instId, const SChar* ledgerName)
        {
            if (IsZh(lang))
                SStr_Format(out, cap, S("// 确认模拟委托  —  %s  [%s]"), instId, ledgerName);
            else
                SStr_Format(out, cap, S("// CONFIRM SIMULATED ORDER  —  %s  [%s]"), instId, ledgerName);
        }

        inline void FormatConfirmDesc(SChar* out, u32 cap, UiLang lang, OrderSide side, OrderType ordType,
            const SChar* qtyStr, const SChar* pxStr, f64 leverage, f64 estMargin, f64 estFee)
        {
            if (IsZh(lang))
            {
                SStr_Format(out, cap,
                    S("%s %s   数量 %s @ %s USDT   杠杆 %.0fx   预估保证金 %.2f USDT   手续费 ~%.3f USDT   [零实盘账户影响]"),
                    SideLabel(lang, side), OrdTypeFull(lang, ordType), qtyStr, pxStr, leverage, estMargin, estFee);
            }
            else
            {
                SStr_Format(out, cap,
                    S("%s %s   QTY %s @ %s USDT   LEV %.0fx   EST MARGIN %.2f USDT   FEE ~%.3f USDT   [ZERO REAL-ACCOUNT IMPACT]"),
                    SideLabel(lang, side), OrdTypeFull(lang, ordType), qtyStr, pxStr, leverage, estMargin, estFee);
            }
        }

        inline constexpr const SChar* ConfirmCancelBtn(UiLang lang) noexcept
        {
            return Tr(lang, S("ESC // 取消"), S("ESC // CANCEL"));
        }

        inline constexpr const SChar* ConfirmAcceptBtn(UiLang lang) noexcept
        {
            return Tr(lang, S("确认模拟执行"), S("CONFIRM SIM EXECUTION"));
        }

        // =====================================================================
        // 10. AI Config Modal
        // =====================================================================
        inline constexpr const SChar* AiModalTitle(UiLang lang) noexcept
        {
            return Tr(lang,
                S("AI 战术副驾 // 协议与端点配置"),
                S("AI TACTICAL COPILOT // PROTOCOL & ENDPOINT"));
        }

        inline constexpr const SChar* AiModalProtoLabel(UiLang lang) noexcept
        {
            return Tr(lang, S("接口协议"), S("PROTOCOL"));
        }

        inline constexpr const SChar* AiModalProtoOpenAi(UiLang lang) noexcept
        {
            return Tr(lang, S("OpenAI 兼容"), S("OPENAI COMPAT"));
        }

        inline constexpr const SChar* AiModalProtoGemini(UiLang lang) noexcept
        {
            return Tr(lang, S("Gemini 原生"), S("GEMINI API"));
        }

        inline constexpr const SChar* AiModalProtoLocalQuant(UiLang lang) noexcept
        {
            return Tr(lang, S("纯本地量化"), S("LOCAL QUANT"));
        }

        inline constexpr const SChar* AiModalBaseUrlLabel(UiLang lang) noexcept
        {
            return Tr(lang, S("接口地址 (BASE URL)"), S("BASE URL"));
        }

        inline constexpr const SChar* AiModalModelLabel(UiLang lang) noexcept
        {
            return Tr(lang, S("模型名称 (MODEL)"), S("MODEL NAME"));
        }

        inline constexpr const SChar* AiModalApiKeyLabel(UiLang lang) noexcept
        {
            return Tr(lang, S("API 密钥（本地端点可留空）"), S("API KEY (OPTIONAL FOR LOCAL ENDPOINTS)"));
        }

        inline constexpr const SChar* AiModalCancelBtn(UiLang lang) noexcept
        {
            return Tr(lang, S("取消"), S("CANCEL"));
        }

        inline constexpr const SChar* AiModalSaveBtn(UiLang lang) noexcept
        {
            return Tr(lang, S("保存配置"), S("SAVE CONFIG"));
        }

        // =====================================================================
        // 11. v3 Main Overlays, Multi-Pane Sub-Charts, Zoom & Expand Controls
        // =====================================================================
        inline constexpr const SChar* ChartOverlayMa(UiLang lang) noexcept
        {
            (void)lang;
            return S("MA");
        }

        inline constexpr const SChar* ChartOverlayVwap(UiLang lang) noexcept
        {
            (void)lang;
            return S("VWAP");
        }

        inline constexpr const SChar* ChartOverlaySar(UiLang lang) noexcept
        {
            (void)lang;
            return S("SAR");
        }

        inline constexpr const SChar* OverlayEmaTag(UiLang lang) noexcept
        {
            (void)lang;
            return S("EMA");
        }

        inline constexpr const SChar* SubChartGroup(UiLang lang) noexcept
        {
            return Tr(lang, S("副图"), S("SUB"));
        }

        inline constexpr const SChar* SubChartVol(UiLang lang) noexcept
        {
            return Tr(lang, S("成交量"), S("VOL"));
        }

        inline constexpr const SChar* SubChartMacd(UiLang lang) noexcept
        {
            (void)lang;
            return S("MACD");
        }

        inline constexpr const SChar* SubChartRsi(UiLang lang) noexcept
        {
            (void)lang;
            return S("RSI");
        }

        inline constexpr const SChar* SubChartKdj(UiLang lang) noexcept
        {
            (void)lang;
            return S("KDJ");
        }

        inline constexpr const SChar* SubChartAtr(UiLang lang) noexcept
        {
            (void)lang;
            return S("ATR");
        }

        inline constexpr const SChar* ZoomOutBtn() noexcept
        {
            return S("-");
        }

        inline constexpr const SChar* ZoomInBtn() noexcept
        {
            return S("+");
        }

        inline constexpr const SChar* ZoomResetBtn(UiLang lang) noexcept
        {
            return Tr(lang, S("重置"), S("RST"));
        }

        inline void FormatZoomBarCount(SChar* out, u32 cap, UiLang lang, u32 visibleBars)
        {
            if (IsZh(lang))
                SStr_Format(out, cap, S("%u根"), visibleBars);
            else
                SStr_Format(out, cap, S("%uB"), visibleBars);
        }

        inline constexpr const SChar* ChartExpandBtn(UiLang lang, bool maximized) noexcept
        {
            return maximized
                ? Tr(lang, S("还原"), S("RESTORE"))
                : Tr(lang, S("扩大"), S("MAX"));
        }

        inline constexpr const SChar* HistoryLoadingPill(UiLang lang) noexcept
        {
            return Tr(lang, S("◄ 加载历史K线..."), S("◄ LOADING HISTORY..."));
        }

        // =====================================================================
        // 12. v3 Live Stream Badge & Rich 24h / Derivatives Telemetry
        // =====================================================================
        inline constexpr const SChar* StreamModePill(UiLang lang, StreamMode mode) noexcept
        {
            if (mode == StreamMode::WebSocketLive)
                return Tr(lang, S("WS 实时"), S("WS LIVE"));
            if (mode == StreamMode::RestPolling)
                return Tr(lang, S("REST 轮询"), S("REST POLL"));
            return Tr(lang, S("模拟流"), S("SIM FEED"));
        }

        inline constexpr const SChar* TelemetryHigh24h(UiLang lang) noexcept
        {
            return Tr(lang, S("24h高"), S("24H HIGH"));
        }

        inline constexpr const SChar* TelemetryLow24h(UiLang lang) noexcept
        {
            return Tr(lang, S("24h低"), S("24H LOW"));
        }

        inline constexpr const SChar* TelemetryVolBase24h(UiLang lang) noexcept
        {
            return Tr(lang, S("24h量"), S("24H VOL"));
        }

        inline constexpr const SChar* TelemetryVolUsd24h(UiLang lang) noexcept
        {
            return Tr(lang, S("24h额"), S("24H TURN"));
        }

        inline constexpr const SChar* TelemetryFunding(UiLang lang) noexcept
        {
            return Tr(lang, S("资金费率"), S("FUNDING"));
        }

        inline constexpr const SChar* TelemetryCountdown(UiLang lang) noexcept
        {
            return Tr(lang, S("倒计时"), S("NEXT"));
        }

        inline constexpr const SChar* TelemetryOpenInterest(UiLang lang) noexcept
        {
            return Tr(lang, S("持仓量 OI"), S("OI"));
        }

        inline constexpr const SChar* TelemetryMarkIndex(UiLang lang) noexcept
        {
            return Tr(lang, S("标记/指数"), S("MARK/IDX"));
        }

        inline void FormatCompactAmount(SChar* out, u32 cap, f64 val)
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

        inline void FormatCompactUsd(SChar* out, u32 cap, f64 usd)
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

        inline void FormatFundingRateAndCountdown(SChar* out, u32 cap, f64 fundingRate, u64 nextFundingMs, u64 nowMs)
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

        // =====================================================================
        // 13. v3 Watchlist Favorites, Search & Catalog Add Modal
        // =====================================================================
        inline constexpr const SChar* WatchFilterFav(UiLang lang) noexcept
        {
            return Tr(lang, S("★ 自选"), S("★ FAV"));
        }

        inline constexpr const SChar* WatchAddBtn(UiLang lang) noexcept
        {
            return Tr(lang, S("+ 添加"), S("+ ADD"));
        }

        inline constexpr const SChar* WatchSearchPlaceholder(UiLang lang) noexcept
        {
            return Tr(lang,
                S("搜索标的 (DOGE / PEPE / SUI)..."),
                S("Search symbol (DOGE / PEPE / SUI)..."));
        }

        inline constexpr const SChar* WatchAddModalTitle(UiLang lang) noexcept
        {
            return Tr(lang,
                S("添加交易标的 // OKX 永续与现货目录"),
                S("ADD INSTRUMENT // OKX SWAP & SPOT CATALOG"));
        }

        inline constexpr const SChar* WatchStarGlyph(bool isFavorite) noexcept
        {
            return isFavorite ? S("★") : S("☆");
        }

        inline constexpr const SChar* WatchRemoveBtn(UiLang lang) noexcept
        {
            return Tr(lang, S("移除"), S("DEL"));
        }

        inline constexpr const SChar* WatchAddedBadge(UiLang lang) noexcept
        {
            return Tr(lang, S("已添加"), S("ADDED"));
        }

        inline constexpr const SChar* WatchAddActionBtn(UiLang lang) noexcept
        {
            return Tr(lang, S("+ 自选"), S("+ WATCH"));
        }

        inline constexpr const SChar* WatchEmptyFavHint(UiLang lang) noexcept
        {
            return Tr(lang,
                S("[ 暂无星标自选 // 点击 ☆ 或 `+ 添加` 收藏标的 ]"),
                S("[ NO FAVORITES // CLICK ☆ OR `+ ADD` TO STAR SYMBOLS ]"));
        }

        // =====================================================================
        // 14. v3 Chart-Direct Order Entry Card (Right-Click / Space) & Handles
        // =====================================================================
        inline constexpr const SChar* ChartOrderCardTitle(UiLang lang) noexcept
        {
            return Tr(lang, S("图上开单 (右键/空格)"), S("CHART ORDER (R-CLICK / SPACE)"));
        }

        inline constexpr const SChar* ChartOrderHintTag(UiLang lang) noexcept
        {
            return Tr(lang, S("右键/空格 图上开单"), S("R-CLICK / SPACE ORDER"));
        }

        inline constexpr const SChar* ChartOrderBuyLong(UiLang lang, InstType type) noexcept
        {
            return type == InstType::Swap
                ? Tr(lang, S("做多/买入"), S("LONG / BUY"))
                : Tr(lang, S("买入现货"), S("BUY SPOT"));
        }

        inline constexpr const SChar* ChartOrderSellShort(UiLang lang, InstType type) noexcept
        {
            return type == InstType::Swap
                ? Tr(lang, S("做空/卖出"), S("SHORT / SELL"))
                : Tr(lang, S("卖出现货"), S("SELL SPOT"));
        }

        inline constexpr const SChar* ChartOrderLimit(UiLang lang) noexcept
        {
            return Tr(lang, S("限价"), S("LIMIT"));
        }

        inline constexpr const SChar* ChartOrderMarket(UiLang lang) noexcept
        {
            return Tr(lang, S("市价"), S("MARKET"));
        }

        inline constexpr const SChar* ChartOrderPrice(UiLang lang) noexcept
        {
            return Tr(lang, S("价格"), S("PRICE"));
        }

        inline constexpr const SChar* ChartOrderQty(UiLang lang) noexcept
        {
            return Tr(lang, S("数量"), S("QTY"));
        }

        inline constexpr const SChar* ChartOrderTp(UiLang lang) noexcept
        {
            return Tr(lang, S("止盈 TP"), S("TP"));
        }

        inline constexpr const SChar* ChartOrderSl(UiLang lang) noexcept
        {
            return Tr(lang, S("止损 SL"), S("SL"));
        }

        inline constexpr const SChar* ChartOrderRr(UiLang lang) noexcept
        {
            return Tr(lang, S("盈亏比 R:R"), S("R:R"));
        }

        inline constexpr const SChar* ChartOrderSubmit(UiLang lang) noexcept
        {
            return Tr(lang, S("确认下单"), S("PLACE ORDER"));
        }

        inline constexpr const SChar* ChartOrderCancel(UiLang lang) noexcept
        {
            return Tr(lang, S("取消"), S("CANCEL"));
        }

        inline void FormatChartDraftHandle(SChar* out, u32 cap, UiLang lang, OrderSide side, OrderType ordType, const SChar* pxStr)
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

        inline void FormatChartRrSummary(SChar* out, u32 cap, UiLang lang, f64 tpPnlUsdt, f64 slRiskUsdt, f64 rrRatio)
        {
            if (IsZh(lang))
                SStr_Format(out, cap, S("盈亏比 1:%.2f  |  止盈 +%.2f / 止损 -%.2f USDT"), rrRatio, tpPnlUsdt, slRiskUsdt);
            else
                SStr_Format(out, cap, S("R:R 1:%.2f  |  TP +%.2f / SL -%.2f USDT"), rrRatio, tpPnlUsdt, slRiskUsdt);
        }
    }
}
