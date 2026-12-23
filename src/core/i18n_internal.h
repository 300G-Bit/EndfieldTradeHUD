#pragma once
#include "core/i18n.h"

namespace Trade::I18nDetail
{
    struct StringTable
    {
        // 1. Minimal Top AppBar
        const SChar* BrandTitle;
        const SChar* ModeSimBtn;
        const SChar* ModeLiveBtn;
        const SChar* OrderRailBtn;
        const SChar* SettingsBtn;
        const SChar* SettingsBackBtn;

        // 2. Top KPI Telemetry StatPlates
        const SChar* KpiEquityTitle;
        const SChar* KpiCashTitle;
        const SChar* KpiUpnlTitle;
        const SChar* KpiRpnlTitle;
        const SChar* KpiLiveNetTitle;
        const SChar* KpiLiveTradeTitle;
        const SChar* KpiLiveFundTitle;
        const SChar* KpiLivePosTitle;

        // 3. Left Rail: Watchlist
        const SChar* WatchLead;
        const SChar* WatchTitle;
        const SChar* WatchFilterAll;
        const SChar* WatchFilterStock;
        const SChar* WatchFilterSwap;
        const SChar* WatchFilterSpot;
        const SChar* InstPerp;
        const SChar* InstSwap;
        const SChar* InstSpot;
        const SChar* CatUsStock;
        const SChar* CatMetals;
        const SChar* CatCommodity;
        const SChar* CatForex;
        const SChar* CatBonds;

        // 4. Chart Toolbar
        const SChar* ChartModes[6];
        const SChar* ChartOverlayEma;
        const SChar* ChartOverlayBoll;
        const SChar* SubChartGroup;
        const SChar* SubChartVol;
        const SChar* SubChartShorts[MaxSubIndicators];
        const SChar* SubChartTitles[MaxSubIndicators];
        const SChar* DockIndicatorBtn;
        const SChar* DockAllIndicatorsBtn;
        const SChar* MagneticSnapBtn;
        const SChar* ZoomResetBtn;
        const SChar* ChartExpandRestore;
        const SChar* ChartExpandMax;
        const SChar* HistoryLoadingPill;

        // 5. Stream & 24h Market Telemetry
        const SChar* StreamModeWsLive;
        const SChar* StreamModeRestPoll;
        const SChar* StreamModeSimFeed;
        const SChar* TelemetryHigh24h;
        const SChar* TelemetryLow24h;
        const SChar* TelemetryVolUsd24h;
        const SChar* TelemetryFunding;
        const SChar* TelemetryOpenInterest;
        const SChar* TelemetryMarkIndex;

        // 6. Blotter Tabs, Empty States & Row Labels
        const SChar* EmptyPositions;
        const SChar* EmptyOrders;
        const SChar* EmptyFills;
        const SChar* EmptyLiveAccountHint;
        const SChar* PosDirSpot;
        const SChar* PosDirLong;
        const SChar* PosDirShort;
        const SChar* SideBuy;
        const SChar* SideSell;
        const SChar* OrdTypeMarketShort;
        const SChar* OrdTypeLimitShort;
        const SChar* OrdTypeMarketFull;
        const SChar* OrdTypeLimitFull;
        const SChar* OrderSourceTpSl;
        const SChar* OrderSourceManual;
        const SChar* OrderSourceLiq;
        const SChar* OrderSourceFund;
        const SChar* MktCloseBtn;
        const SChar* CancelOrderBtn;

        // 7. Optional Right Rail: Order Ticket
        const SChar* TicketLead;
        const SChar* TicketTitle;
        const SChar* TicketBuySwap;
        const SChar* TicketBuySpot;
        const SChar* TicketSellSwap;
        const SChar* TicketSellSpot;
        const SChar* TicketMarketBtn;
        const SChar* TicketLimitBtn;
        const SChar* TicketLimitPxLabel;
        const SChar* TicketMaxBtn;
        const SChar* TicketTpLabel;
        const SChar* TicketSlLabel;
        const SChar* TicketConfirmBandChk;

        // 8. Endfield ConfirmBand Overlay
        const SChar* ConfirmCancelBtn;
        const SChar* ConfirmAcceptBtn;

        // 9. Watchlist Favorites & Catalog
        const SChar* WatchFilterFav;
        const SChar* WatchAddBtn;
        const SChar* WatchSearchPlaceholder;
        const SChar* WatchRemoveBtn;
        const SChar* WatchAddedBadge;
        const SChar* WatchAddActionBtn;
        const SChar* WatchEmptyFavHint;

        // 10. Chart-Direct Order Entry Card
        const SChar* ChartOrderCardTitle;
        const SChar* ChartOrderHintTag;
        const SChar* ChartOrderBuySwap;
        const SChar* ChartOrderBuySpot;
        const SChar* ChartOrderSellSwap;
        const SChar* ChartOrderSellSpot;
        const SChar* ChartOrderLimit;
        const SChar* ChartOrderMarket;
        const SChar* ChartOrderPrice;
        const SChar* ChartOrderQty;
        const SChar* ChartOrderTp;
        const SChar* ChartOrderSl;
        const SChar* ChartOrderSubmit;
        const SChar* ChartOrderCancel;

        // 11. Full-Page Settings
        const SChar* SettingsTitle;
        const SChar* SettingsTabGeneral;
        const SChar* SettingsTabSim;
        const SChar* SettingsTabLive;
        const SChar* SettingsTabChart;
        const SChar* SettingsThemeLabel;
        const SChar* SettingsThemeDesc;
        const SChar* SettingsThemeDark;
        const SChar* SettingsThemeLight;
        const SChar* SettingsLangLabel;
        const SChar* SettingsLangDesc;
        const SChar* SettingsLangZh;
        const SChar* SettingsLangEn;
        const SChar* SettingsLayoutLabel;
        const SChar* SettingsShowRightRailChk;
        const SChar* SettingsShowRightRailDesc;
        const SChar* SettingsConfirmBandChk;
        const SChar* SettingsConfirmBandDesc;
        const SChar* SettingsChartConfirmBandChk;
        const SChar* SettingsChartConfirmBandDesc;
        const SChar* SettingsSimCapitalLabel;
        const SChar* SettingsSimApplyBtn;
        const SChar* SettingsSimHint;
        const SChar* SettingsLiveStatusLabel;
        const SChar* SettingsLiveCheckIdle;
        const SChar* SettingsLiveCheckBusy;
        const SChar* SettingsLiveNotice;
        const SChar* SettingsChartExtremesChk;
        const SChar* SettingsChartExtremesDesc;
        const SChar* SettingsChartPosLinesChk;
        const SChar* SettingsChartPosLinesDesc;
        const SChar* SettingsChartCrosshairChk;
        const SChar* SettingsChartCrosshairDesc;
        const SChar* SettingsLightPaperWellChk;
        const SChar* SettingsLightPaperWellDesc;
        const SChar* SettingsMagneticSnapChk;
        const SChar* SettingsMagneticSnapDesc;
        const SChar* SettingsChartModeLabel;
        const SChar* SettingsChartModeDesc;
        const SChar* SettingsCloseBtn;
    };

    static_assert(__is_trivially_destructible(StringTable), "StringTable must stay trivially destructible");

    extern const StringTable g_zhStrings;
    extern const StringTable g_enStrings;

    inline const StringTable& ActiveTable(UiLang lang) noexcept
    {
        return IsZh(lang) ? g_zhStrings : g_enStrings;
    }
} // namespace Trade::I18nDetail
