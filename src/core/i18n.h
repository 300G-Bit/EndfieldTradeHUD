#pragma once
#include "core/trade_types.h"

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

        // 1. Top Industrial AppBar
        const SChar* BrandTitle(UiLang lang) noexcept;
        const SChar* SimGuardBadge(UiLang lang) noexcept;
        const SChar* LedgerMirror(UiLang lang) noexcept;
        const SChar* LedgerSandbox(UiLang lang) noexcept;
        const SChar* SyncOkxBtn(UiLang lang, bool syncing) noexcept;
        const SChar* CloneMirrorBtn(UiLang lang) noexcept;
        const SChar* ResetSandboxBtn(UiLang lang) noexcept;
        const SChar* AiConfigBtn(UiLang lang) noexcept;
        const SChar* ThemeToggleBtn(UiLang lang, bool isDark) noexcept;
        const SChar* LangToggleBtn(UiLang lang) noexcept;
        const SChar* LangSwitchTarget(UiLang lang) noexcept;
        const SChar* QuantMirrorNote(UiLang lang) noexcept;
        const SChar* QuantSandboxNote(UiLang lang) noexcept;
        // 2. Top KPI Telemetry StatPlates
        const SChar* KpiEquityTitle(UiLang lang) noexcept;
        void FormatKpiEquitySub(SChar* out, u32 cap, UiLang lang, const SChar* ledgerName, f64 initUsdt, f64 deltaPct);
        const SChar* KpiCashTitle(UiLang lang) noexcept;
        void FormatKpiCashSub(SChar* out, u32 cap, UiLang lang, f64 utilPct, u32 openOrderCount);
        const SChar* KpiUpnlTitle(UiLang lang) noexcept;
        void FormatKpiUpnlSub(SChar* out, u32 cap, UiLang lang, u32 positionCount);
        const SChar* KpiRpnlTitle(UiLang lang) noexcept;
        void FormatKpiRpnlSub(SChar* out, u32 cap, UiLang lang, f64 winRatePct, u32 wins, u32 closed, f64 feesUsdt);
        // 3. Left Rail: Watchlist & Read-Only OKX Bridge Status
        const SChar* WatchLead(UiLang lang) noexcept;
        const SChar* WatchTitle(UiLang lang) noexcept;
        void FormatWatchCount(SChar* out, u32 cap, UiLang lang, u32 count);
        const SChar* WatchFilterAll(UiLang lang) noexcept;
        const SChar* WatchFilterSwap(UiLang lang) noexcept;
        const SChar* WatchFilterSpot(UiLang lang) noexcept;
        const SChar* InstPerpOrSpot(UiLang lang, InstType type) noexcept;
        const SChar* InstSwapOrSpot(UiLang lang, InstType type) noexcept;
        const SChar* OkxStatusHeader(UiLang lang, bool synced) noexcept;
        void FormatOkxNetLine(SChar* out, u32 cap, UiLang lang, f64 netUsdt, u32 balCount);
        // 4. Chart Toolbar (6 Modes + Overlays)
        const SChar* ChartModeName(UiLang lang, u32 modeIndex) noexcept;
        const SChar* ChartOverlayEma(UiLang lang) noexcept;
        const SChar* ChartOverlayBoll(UiLang lang) noexcept;
        const SChar* ChartOverlayPat(UiLang lang) noexcept;
        const SChar* ChartModeGroup(UiLang lang) noexcept;
        const SChar* ChartIndGroup(UiLang lang) noexcept;
        const SChar* ChartTfGroup(UiLang lang) noexcept;
        // 5. OrderBook Panel Labels
        const SChar* OrderBookLead(UiLang lang) noexcept;
        const SChar* OrderBookTitle(UiLang lang) noexcept;
        const SChar* OrderBookPriceCol(UiLang lang) noexcept;
        const SChar* OrderBookSizeCol(UiLang lang) noexcept;
        const SChar* OrderBookSpread(UiLang lang) noexcept;
        const SChar* OrderBookImbalance(UiLang lang) noexcept;
        // 6. Blotter Tabs, Empty States & Row Labels
        void FormatTabPositions(SChar* out, u32 cap, UiLang lang, u32 count);
        void FormatTabOrders(SChar* out, u32 cap, UiLang lang, u32 count);
        void FormatTabFills(SChar* out, u32 cap, UiLang lang, u32 count);
        void FormatTabRealOkx(SChar* out, u32 cap, UiLang lang, u32 count);
        const SChar* EmptyPositions(UiLang lang) noexcept;
        const SChar* EmptyOrders(UiLang lang) noexcept;
        const SChar* EmptyFills(UiLang lang) noexcept;
        const SChar* EmptyRealOkxHint(UiLang lang) noexcept;
        const SChar* PosDirLabel(UiLang lang, InstType type, bool isLong) noexcept;
        const SChar* SideLabel(UiLang lang, OrderSide side) noexcept;
        const SChar* OrdTypeShort(UiLang lang, OrderType ordType) noexcept;
        const SChar* OrdTypeFull(UiLang lang, OrderType ordType) noexcept;
        const SChar* OrderSourceLabel(UiLang lang, OrderSource src) noexcept;
        const SChar* MirrorSuffix(UiLang lang) noexcept;
        const SChar* MktCloseBtn(UiLang lang) noexcept;
        const SChar* CancelOrderBtn(UiLang lang) noexcept;
        void FormatPositionRowInfo(SChar* out, u32 cap, UiLang lang, const SChar* instId, InstType type, bool isLong, f64 leverage,
                                   const SChar* qtyStr, const SChar* entryStr, const SChar* markStr, const SChar* liqStr, bool isMirrored);
        void FormatOpenOrderRow(SChar* out, u32 cap, UiLang lang, u64 orderId, const SChar* instId, OrderSide side, const SChar* qtyStr,
                                const SChar* pxStr, f64 leverage);
        void FormatFillRow(SChar* out, u32 cap, UiLang lang, u64 orderId, OrderSource src, const SChar* instId, OrderSide side,
                           const SChar* qtyStr, const SChar* pxStr, f64 feeUsdt);
        void FormatRealBalanceRow(SChar* out, u32 cap, UiLang lang, const SChar* ccy, f64 total, f64 avail, f64 frozen);
        void FormatRealPositionRow(SChar* out, u32 cap, UiLang lang, const SChar* instId, PosSide side, f64 leverage, f64 qty, f64 avgEntry,
                                   f64 markPx);
        // 7. Right Rail: Simulated Order Ticket
        const SChar* TicketLead(UiLang lang) noexcept;
        const SChar* TicketTitle(UiLang lang) noexcept;
        const SChar* TicketBuyBtn(UiLang lang, InstType type) noexcept;
        const SChar* TicketSellBtn(UiLang lang, InstType type) noexcept;
        const SChar* TicketMarketBtn(UiLang lang) noexcept;
        const SChar* TicketLimitBtn(UiLang lang) noexcept;
        const SChar* TicketLimitPxLabel(UiLang lang) noexcept;
        void FormatTicketSizeLabel(SChar* out, u32 cap, UiLang lang, const SChar* baseCcy);
        const SChar* TicketMaxBtn(UiLang lang) noexcept;
        const SChar* TicketTpLabel(UiLang lang) noexcept;
        const SChar* TicketSlLabel(UiLang lang) noexcept;
        const SChar* TicketConfirmBandChk(UiLang lang) noexcept;
        void FormatEstMargin(SChar* out, u32 cap, UiLang lang, f64 estMargin);
        void FormatSubmitOrderBtn(SChar* out, u32 cap, UiLang lang, OrderSide side, OrderType ordType);
        // 8. Right Rail: AI Tactical Copilot
        const SChar* AiLead(UiLang lang) noexcept;
        const SChar* AiTitle(UiLang lang) noexcept;
        const SChar* AiProtocolTag(UiLang lang, AiProtocol proto) noexcept;
        const SChar* AiPromptPlaceholder(UiLang lang) noexcept;
        const SChar* AiAnalyzeBtn(UiLang lang, bool busy) noexcept;
        void FormatAiConfidence(SChar* out, u32 cap, UiLang lang, u32 confidencePct);
        void FormatAiSignalParams(SChar* out, u32 cap, UiLang lang, OrderSide side, OrderType ordType, const SChar* qtyStr,
                                  const SChar* entryStr, f64 leverage, const SChar* tpStr, const SChar* slStr);
        const SChar* AiFillTicketBtn(UiLang lang) noexcept;
        const SChar* AiSimExecuteBtn(UiLang lang) noexcept;
        // 9. Endfield ConfirmBand Overlay
        void FormatConfirmTitle(SChar* out, u32 cap, UiLang lang, const SChar* instId, const SChar* ledgerName);
        void FormatConfirmDesc(SChar* out, u32 cap, UiLang lang, OrderSide side, OrderType ordType, const SChar* qtyStr, const SChar* pxStr,
                               f64 leverage, f64 estMargin, f64 estFee);
        const SChar* ConfirmCancelBtn(UiLang lang) noexcept;
        const SChar* ConfirmAcceptBtn(UiLang lang) noexcept;
        // 10. AI Config Modal
        const SChar* AiModalTitle(UiLang lang) noexcept;
        const SChar* AiModalProtoLabel(UiLang lang) noexcept;
        const SChar* AiModalProtoOpenAi(UiLang lang) noexcept;
        const SChar* AiModalProtoGemini(UiLang lang) noexcept;
        const SChar* AiModalProtoLocalQuant(UiLang lang) noexcept;
        const SChar* AiModalBaseUrlLabel(UiLang lang) noexcept;
        const SChar* AiModalModelLabel(UiLang lang) noexcept;
        const SChar* AiModalApiKeyLabel(UiLang lang) noexcept;
        const SChar* AiModalCancelBtn(UiLang lang) noexcept;
        const SChar* AiModalSaveBtn(UiLang lang) noexcept;
        // 11. v3 Main Overlays, Multi-Pane Sub-Charts, Zoom & Expand Controls
        const SChar* ChartOverlayMa(UiLang lang) noexcept;
        const SChar* ChartOverlayVwap(UiLang lang) noexcept;
        const SChar* ChartOverlaySar(UiLang lang) noexcept;
        const SChar* OverlayEmaTag(UiLang lang) noexcept;
        const SChar* SubChartGroup(UiLang lang) noexcept;
        const SChar* SubChartVol(UiLang lang) noexcept;
        const SChar* SubChartMacd(UiLang lang) noexcept;
        const SChar* SubChartRsi(UiLang lang) noexcept;
        const SChar* SubChartKdj(UiLang lang) noexcept;
        const SChar* SubChartAtr(UiLang lang) noexcept;
        const SChar* ZoomOutBtn() noexcept;
        const SChar* ZoomInBtn() noexcept;
        const SChar* ZoomResetBtn(UiLang lang) noexcept;
        void FormatZoomBarCount(SChar* out, u32 cap, UiLang lang, u32 visibleBars);
        const SChar* ChartExpandBtn(UiLang lang, bool maximized) noexcept;
        const SChar* HistoryLoadingPill(UiLang lang) noexcept;
        // 12. v3 Live Stream Badge & Rich 24h / Derivatives Telemetry
        const SChar* StreamModePill(UiLang lang, StreamMode mode) noexcept;
        const SChar* TelemetryHigh24h(UiLang lang) noexcept;
        const SChar* TelemetryLow24h(UiLang lang) noexcept;
        const SChar* TelemetryVolBase24h(UiLang lang) noexcept;
        const SChar* TelemetryVolUsd24h(UiLang lang) noexcept;
        const SChar* TelemetryFunding(UiLang lang) noexcept;
        const SChar* TelemetryCountdown(UiLang lang) noexcept;
        const SChar* TelemetryOpenInterest(UiLang lang) noexcept;
        const SChar* TelemetryMarkIndex(UiLang lang) noexcept;
        void FormatCompactAmount(SChar* out, u32 cap, f64 val);
        void FormatCompactUsd(SChar* out, u32 cap, f64 usd);
        void FormatFundingRateAndCountdown(SChar* out, u32 cap, f64 fundingRate, u64 nextFundingMs, u64 nowMs);
        // 13. v3 Watchlist Favorites, Search & Catalog Add Modal
        const SChar* WatchFilterFav(UiLang lang) noexcept;
        const SChar* WatchAddBtn(UiLang lang) noexcept;
        const SChar* WatchSearchPlaceholder(UiLang lang) noexcept;
        const SChar* WatchAddModalTitle(UiLang lang) noexcept;
        const SChar* WatchStarGlyph(bool isFavorite) noexcept;
        const SChar* WatchRemoveBtn(UiLang lang) noexcept;
        const SChar* WatchAddedBadge(UiLang lang) noexcept;
        const SChar* WatchAddActionBtn(UiLang lang) noexcept;
        const SChar* WatchEmptyFavHint(UiLang lang) noexcept;
        // 14. v3 Chart-Direct Order Entry Card (Right-Click / Space) & Handles
        const SChar* ChartOrderCardTitle(UiLang lang) noexcept;
        const SChar* ChartOrderHintTag(UiLang lang) noexcept;
        const SChar* ChartOrderBuyLong(UiLang lang, InstType type) noexcept;
        const SChar* ChartOrderSellShort(UiLang lang, InstType type) noexcept;
        const SChar* ChartOrderLimit(UiLang lang) noexcept;
        const SChar* ChartOrderMarket(UiLang lang) noexcept;
        const SChar* ChartOrderPrice(UiLang lang) noexcept;
        const SChar* ChartOrderQty(UiLang lang) noexcept;
        const SChar* ChartOrderTp(UiLang lang) noexcept;
        const SChar* ChartOrderSl(UiLang lang) noexcept;
        const SChar* ChartOrderRr(UiLang lang) noexcept;
        const SChar* ChartOrderSubmit(UiLang lang) noexcept;
        const SChar* ChartOrderCancel(UiLang lang) noexcept;
        void FormatChartDraftHandle(SChar* out, u32 cap, UiLang lang, OrderSide side, OrderType ordType, const SChar* pxStr);
        void FormatChartRrSummary(SChar* out, u32 cap, UiLang lang, f64 tpPnlUsdt, f64 slRiskUsdt, f64 rrRatio);
    } // namespace I18n
} // namespace Trade
