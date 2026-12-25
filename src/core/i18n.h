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

        // 1. Minimal Top AppBar
        const SChar* BrandTitle(UiLang lang) noexcept;
        const SChar* ModeSimBtn(UiLang lang) noexcept;
        const SChar* ModeLiveBtn(UiLang lang) noexcept;
        const SChar* OrderRailBtn(UiLang lang) noexcept;
        const SChar* SettingsBtn(UiLang lang) noexcept;
        const SChar* SettingsBackBtn(UiLang lang) noexcept;

        // 2. Top KPI Telemetry StatPlates (Sim + Live modes)
        const SChar* KpiEquityTitle(UiLang lang) noexcept;
        void FormatKpiEquitySub(SChar* out, u32 cap, UiLang lang, const SChar* ledgerName, f64 initUsdt, f64 deltaPct);
        const SChar* KpiCashTitle(UiLang lang) noexcept;
        void FormatKpiCashSub(SChar* out, u32 cap, UiLang lang, f64 utilPct, u32 openOrderCount);
        const SChar* KpiUpnlTitle(UiLang lang) noexcept;
        void FormatKpiUpnlSub(SChar* out, u32 cap, UiLang lang, u32 positionCount);
        const SChar* KpiRpnlTitle(UiLang lang) noexcept;
        void FormatKpiRpnlSub(SChar* out, u32 cap, UiLang lang, f64 winRatePct, u32 wins, u32 closed, f64 feesUsdt);

        const SChar* KpiLiveNetTitle(UiLang lang) noexcept;
        const SChar* KpiLiveTradeTitle(UiLang lang) noexcept;
        const SChar* KpiLiveFundTitle(UiLang lang) noexcept;
        const SChar* KpiLivePosTitle(UiLang lang) noexcept;

        // 3. Left Rail: Watchlist
        const SChar* WatchLead(UiLang lang) noexcept;
        const SChar* WatchTitle(UiLang lang) noexcept;
        void FormatWatchCount(SChar* out, u32 cap, UiLang lang, u32 count);
        const SChar* WatchFilterAll(UiLang lang) noexcept;
        const SChar* WatchFilterStock(UiLang lang) noexcept;
        const SChar* WatchFilterSwap(UiLang lang) noexcept;
        const SChar* WatchFilterSpot(UiLang lang) noexcept;
        const SChar* InstPerpOrSpot(UiLang lang, InstType type) noexcept;
        const SChar* InstSwapOrSpot(UiLang lang, InstType type) noexcept;
        const SChar* InstCategoryTag(UiLang lang, InstCategory cat) noexcept;

        // 4. Chart Toolbar (6 Modes + Overlays)
        const SChar* ChartModeName(UiLang lang, u32 modeIndex) noexcept;
        const SChar* ChartOverlayEma(UiLang lang) noexcept;
        const SChar* ChartOverlayBoll(UiLang lang) noexcept;
        const SChar* ChartOverlayMa(UiLang lang) noexcept;
        const SChar* ChartOverlayVwap(UiLang lang) noexcept;
        const SChar* ChartOverlaySar(UiLang lang) noexcept;
        const SChar* SubChartGroup(UiLang lang) noexcept;
        const SChar* SubChartVol(UiLang lang) noexcept;
        const SChar* SubChartMacd(UiLang lang) noexcept;
        const SChar* SubChartRsi(UiLang lang) noexcept;
        const SChar* SubChartKdj(UiLang lang) noexcept;
        const SChar* SubChartAtr(UiLang lang) noexcept;
        const SChar* SubChartObv(UiLang lang) noexcept;
        const SChar* SubChartCci(UiLang lang) noexcept;
        const SChar* SubChartWr(UiLang lang) noexcept;
        const SChar* SubChartCvd(UiLang lang) noexcept;
        const SChar* SubChartRoc(UiLang lang) noexcept;
        const SChar* SubIndicatorCode(u32 idx) noexcept;
        const SChar* SubChartShortName(UiLang lang, u32 idx) noexcept;
        const SChar* SubChartTitle(UiLang lang, u32 idx) noexcept;
        inline const SChar* SubChartShortName(UiLang lang, SubIndicatorId id) noexcept
        {
            return SubChartShortName(lang, (u32)id);
        }
        inline const SChar* SubChartTitle(UiLang lang, SubIndicatorId id) noexcept
        {
            return SubChartTitle(lang, (u32)id);
        }
        const SChar* DeckModuleShortName(UiLang lang, u32 idx) noexcept;
        const SChar* DeckModuleCode(u32 idx) noexcept;
        inline const SChar* DeckModuleShortName(UiLang lang, DeckModuleId id) noexcept
        {
            return DeckModuleShortName(lang, (u32)id);
        }
        inline const SChar* DeckModuleCode(DeckModuleId id) noexcept
        {
            return DeckModuleCode((u32)id);
        }
        const SChar* DockIndicatorBtn(UiLang lang) noexcept;
        const SChar* DockAllIndicatorsBtn(UiLang lang) noexcept;
        const SChar* MagneticSnapBtn(UiLang lang) noexcept;
        const SChar* ZoomOutBtn() noexcept;
        const SChar* ZoomInBtn() noexcept;
        const SChar* ZoomResetBtn(UiLang lang) noexcept;
        void FormatZoomBarCount(SChar* out, u32 cap, UiLang lang, u32 visibleBars);
        const SChar* ChartExpandBtn(UiLang lang, bool maximized) noexcept;
        const SChar* HistoryLoadingPill(UiLang lang) noexcept;

        // 5. OrderBook & 24h Market Telemetry
        const SChar* StreamModePill(UiLang lang, StreamMode mode) noexcept;
        const SChar* TelemetryHigh24h(UiLang lang) noexcept;
        const SChar* TelemetryLow24h(UiLang lang) noexcept;
        const SChar* TelemetryVolUsd24h(UiLang lang) noexcept;
        const SChar* TelemetryFunding(UiLang lang) noexcept;
        const SChar* TelemetryOpenInterest(UiLang lang) noexcept;
        const SChar* TelemetryMarkIndex(UiLang lang) noexcept;
        void FormatCompactAmount(SChar* out, u32 cap, f64 val);
        void FormatCompactUsd(SChar* out, u32 cap, f64 usd);
        void FormatFundingRateAndCountdown(SChar* out, u32 cap, f64 fundingRate, u64 nextFundingMs, u64 nowMs);

        // 6. Blotter Tabs, Empty States & Row Labels
        void FormatTabPositions(SChar* out, u32 cap, UiLang lang, u32 count);
        void FormatTabOrders(SChar* out, u32 cap, UiLang lang, u32 count);
        void FormatTabFills(SChar* out, u32 cap, UiLang lang, u32 count);
        void FormatTabLivePositions(SChar* out, u32 cap, UiLang lang, u32 count);
        void FormatTabLiveAssets(SChar* out, u32 cap, UiLang lang, u32 count);
        const SChar* EmptyPositions(UiLang lang) noexcept;
        const SChar* EmptyOrders(UiLang lang) noexcept;
        const SChar* EmptyFills(UiLang lang) noexcept;
        const SChar* EmptyLiveAccountHint(UiLang lang) noexcept;
        const SChar* PosDirLabel(UiLang lang, InstType type, bool isLong) noexcept;
        const SChar* SideLabel(UiLang lang, OrderSide side) noexcept;
        const SChar* OrdTypeShort(UiLang lang, OrderType ordType) noexcept;
        const SChar* OrdTypeFull(UiLang lang, OrderType ordType) noexcept;
        const SChar* OrderSourceLabel(UiLang lang, OrderSource src) noexcept;
        const SChar* MktCloseBtn(UiLang lang) noexcept;
        const SChar* CancelOrderBtn(UiLang lang) noexcept;
        void FormatPositionRowInfo(SChar* out, u32 cap, UiLang lang, const SChar* instId, InstType type, bool isLong, f64 leverage,
                                   const SChar* qtyStr, const SChar* entryStr, const SChar* markStr, const SChar* liqStr);
        void FormatOpenOrderRow(SChar* out, u32 cap, UiLang lang, u64 orderId, const SChar* instId, OrderSide side, const SChar* qtyStr,
                                const SChar* pxStr, f64 leverage);
        void FormatFillRow(SChar* out, u32 cap, UiLang lang, u64 orderId, OrderSource src, const SChar* instId, OrderSide side,
                           const SChar* qtyStr, const SChar* pxStr, f64 feeUsdt);
        void FormatRealBalanceRow(SChar* out, u32 cap, UiLang lang, const SChar* ccy, f64 total, f64 avail, f64 frozen);
        void FormatRealPositionRow(SChar* out, u32 cap, UiLang lang, const SChar* instId, PosSide side, f64 leverage, f64 qty, f64 avgEntry,
                                   f64 markPx);

        // 7. Optional Right Rail: Order Ticket
        const SChar* TicketLead(UiLang lang) noexcept;
        const SChar* TicketTitle(UiLang lang) noexcept;
        const SChar* TicketBuyBtn(UiLang lang, InstType type) noexcept;
        const SChar* TicketSellBtn(UiLang lang, InstType type) noexcept;
        const SChar* TicketMarketBtn(UiLang lang) noexcept;
        const SChar* TicketLimitBtn(UiLang lang) noexcept;
        const SChar* TicketLimitPxLabel(UiLang lang) noexcept;
        const SChar* TicketMaxBtn(UiLang lang) noexcept;
        const SChar* TicketTpLabel(UiLang lang) noexcept;
        const SChar* TicketSlLabel(UiLang lang) noexcept;
        const SChar* TicketConfirmBandChk(UiLang lang) noexcept;
        void FormatTicketSizeLabel(SChar* out, u32 cap, UiLang lang, const SChar* baseCcy);
        void FormatEstMargin(SChar* out, u32 cap, UiLang lang, f64 estMargin);
        void FormatSubmitOrderBtn(SChar* out, u32 cap, UiLang lang, OrderSide side, OrderType ordType, TradingMode mode);

        // 8. Obsidian ConfirmBand Overlay
        void FormatConfirmTitle(SChar* out, u32 cap, UiLang lang, const SChar* instId, const SChar* ledgerName);
        void FormatConfirmDesc(SChar* out, u32 cap, UiLang lang, OrderSide side, OrderType ordType, const SChar* qtyStr, const SChar* pxStr,
                               f64 leverage, f64 estMargin, f64 estFee);
        const SChar* ConfirmCancelBtn(UiLang lang) noexcept;
        const SChar* ConfirmAcceptBtn(UiLang lang) noexcept;

        // 9. Watchlist Favorites, Search & Catalog Drawer
        const SChar* WatchFilterFav(UiLang lang) noexcept;
        const SChar* WatchAddBtn(UiLang lang) noexcept;
        const SChar* WatchSearchPlaceholder(UiLang lang) noexcept;
        const SChar* WatchRemoveBtn(UiLang lang) noexcept;
        const SChar* WatchAddedBadge(UiLang lang) noexcept;
        const SChar* WatchAddActionBtn(UiLang lang) noexcept;
        const SChar* WatchEmptyFavHint(UiLang lang) noexcept;
        const SChar* WatchStarGlyph(bool isFavorite) noexcept;

        // 10. Chart-Direct Order Entry Card (Right-Click / Space) & Handles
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
        const SChar* ChartOrderSubmit(UiLang lang) noexcept;
        const SChar* ChartOrderCancel(UiLang lang) noexcept;
        void FormatChartDraftHandle(SChar* out, u32 cap, UiLang lang, OrderSide side, OrderType ordType, const SChar* pxStr,
                                    InstType instType = InstType::Swap);
        void FormatChartRrSummary(SChar* out, u32 cap, UiLang lang, f64 tpPnlUsdt, f64 slRiskUsdt, f64 rrRatio);

        // 11. Full-Page Settings (Argus-style: General / Sim / OKX Account / Chart)
        const SChar* SettingsTitle(UiLang lang) noexcept;
        const SChar* SettingsTabGeneral(UiLang lang) noexcept;
        const SChar* SettingsTabSim(UiLang lang) noexcept;
        const SChar* SettingsTabLive(UiLang lang) noexcept;
        const SChar* SettingsTabChart(UiLang lang) noexcept;
        const SChar* SettingsThemeLabel(UiLang lang) noexcept;
        const SChar* SettingsThemeDesc(UiLang lang) noexcept;
        const SChar* SettingsThemeDark(UiLang lang) noexcept;
        const SChar* SettingsThemeLight(UiLang lang) noexcept;
        const SChar* SettingsLangLabel(UiLang lang) noexcept;
        const SChar* SettingsLangDesc(UiLang lang) noexcept;
        const SChar* SettingsLangZh(UiLang lang) noexcept;
        const SChar* SettingsLangEn(UiLang lang) noexcept;
        const SChar* SettingsLayoutLabel(UiLang lang) noexcept;
        const SChar* SettingsShowRightRailChk(UiLang lang) noexcept;
        const SChar* SettingsShowRightRailDesc(UiLang lang) noexcept;
        const SChar* SettingsConfirmBandChk(UiLang lang) noexcept;
        const SChar* SettingsConfirmBandDesc(UiLang lang) noexcept;
        const SChar* SettingsChartConfirmBandChk(UiLang lang) noexcept;
        const SChar* SettingsChartConfirmBandDesc(UiLang lang) noexcept;
        const SChar* SettingsSimCapitalLabel(UiLang lang) noexcept;
        const SChar* SettingsSimApplyBtn(UiLang lang) noexcept;
        const SChar* SettingsSimHint(UiLang lang) noexcept;
        const SChar* SettingsLiveStatusLabel(UiLang lang) noexcept;
        const SChar* SettingsLiveCheckBtn(UiLang lang, bool busy) noexcept;
        const SChar* SettingsLiveNotice(UiLang lang) noexcept;
        const SChar* SettingsChartExtremesChk(UiLang lang) noexcept;
        const SChar* SettingsChartExtremesDesc(UiLang lang) noexcept;
        const SChar* SettingsChartPosLinesChk(UiLang lang) noexcept;
        const SChar* SettingsChartPosLinesDesc(UiLang lang) noexcept;
        const SChar* SettingsChartCrosshairChk(UiLang lang) noexcept;
        const SChar* SettingsChartCrosshairDesc(UiLang lang) noexcept;
        const SChar* SettingsLightPaperWellChk(UiLang lang) noexcept;
        const SChar* SettingsLightPaperWellDesc(UiLang lang) noexcept;
        const SChar* SettingsMagneticSnapChk(UiLang lang) noexcept;
        const SChar* SettingsMagneticSnapDesc(UiLang lang) noexcept;
        const SChar* SettingsShowPopoutBtnsChk(UiLang lang) noexcept;
        const SChar* SettingsShowPopoutBtnsDesc(UiLang lang) noexcept;
        const SChar* SettingsFontStackLabel(UiLang lang) noexcept;
        const SChar* SettingsFontStackDesc(UiLang lang) noexcept;
        const SChar* SettingsFontNative(UiLang lang) noexcept;
        const SChar* SettingsFontBundled(UiLang lang) noexcept;
        const SChar* SettingsChartModeLabel(UiLang lang) noexcept;
        const SChar* SettingsChartModeDesc(UiLang lang) noexcept;
        const SChar* SettingsCloseBtn(UiLang lang) noexcept;
    } // namespace I18n
} // namespace Trade
