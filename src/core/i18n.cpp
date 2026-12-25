#include "core/i18n_internal.h"

namespace Trade::I18n
{
    using I18nDetail::ActiveTable;

    // 1. Minimal Top AppBar
    const SChar* BrandTitle(UiLang lang) noexcept
    {
        return ActiveTable(lang).BrandTitle;
    }
    const SChar* ModeSimBtn(UiLang lang) noexcept
    {
        return ActiveTable(lang).ModeSimBtn;
    }
    const SChar* ModeLiveBtn(UiLang lang) noexcept
    {
        return ActiveTable(lang).ModeLiveBtn;
    }
    const SChar* OrderRailBtn(UiLang lang) noexcept
    {
        return ActiveTable(lang).OrderRailBtn;
    }
    const SChar* SettingsBtn(UiLang lang) noexcept
    {
        return ActiveTable(lang).SettingsBtn;
    }
    const SChar* SettingsBackBtn(UiLang lang) noexcept
    {
        return ActiveTable(lang).SettingsBackBtn;
    }

    // 2. Top KPI Telemetry StatPlates
    const SChar* KpiEquityTitle(UiLang lang) noexcept
    {
        return ActiveTable(lang).KpiEquityTitle;
    }
    const SChar* KpiCashTitle(UiLang lang) noexcept
    {
        return ActiveTable(lang).KpiCashTitle;
    }
    const SChar* KpiUpnlTitle(UiLang lang) noexcept
    {
        return ActiveTable(lang).KpiUpnlTitle;
    }
    const SChar* KpiRpnlTitle(UiLang lang) noexcept
    {
        return ActiveTable(lang).KpiRpnlTitle;
    }
    const SChar* KpiLiveNetTitle(UiLang lang) noexcept
    {
        return ActiveTable(lang).KpiLiveNetTitle;
    }
    const SChar* KpiLiveTradeTitle(UiLang lang) noexcept
    {
        return ActiveTable(lang).KpiLiveTradeTitle;
    }
    const SChar* KpiLiveFundTitle(UiLang lang) noexcept
    {
        return ActiveTable(lang).KpiLiveFundTitle;
    }
    const SChar* KpiLivePosTitle(UiLang lang) noexcept
    {
        return ActiveTable(lang).KpiLivePosTitle;
    }

    // 3. Left Rail: Watchlist
    const SChar* WatchLead(UiLang lang) noexcept
    {
        return ActiveTable(lang).WatchLead;
    }
    const SChar* WatchTitle(UiLang lang) noexcept
    {
        return ActiveTable(lang).WatchTitle;
    }
    const SChar* WatchFilterAll(UiLang lang) noexcept
    {
        return ActiveTable(lang).WatchFilterAll;
    }
    const SChar* WatchFilterStock(UiLang lang) noexcept
    {
        return ActiveTable(lang).WatchFilterStock;
    }
    const SChar* WatchFilterSwap(UiLang lang) noexcept
    {
        return ActiveTable(lang).WatchFilterSwap;
    }
    const SChar* WatchFilterSpot(UiLang lang) noexcept
    {
        return ActiveTable(lang).WatchFilterSpot;
    }
    const SChar* InstPerpOrSpot(UiLang lang, InstType type) noexcept
    {
        const auto& tbl = ActiveTable(lang);
        return type == InstType::Swap ? tbl.InstPerp : tbl.InstSpot;
    }
    const SChar* InstSwapOrSpot(UiLang lang, InstType type) noexcept
    {
        const auto& tbl = ActiveTable(lang);
        return type == InstType::Swap ? tbl.InstSwap : tbl.InstSpot;
    }
    const SChar* InstCategoryTag(UiLang lang, InstCategory cat) noexcept
    {
        const auto& tbl = ActiveTable(lang);
        if (cat == InstCategory::UsStock) return tbl.CatUsStock;
        if (cat == InstCategory::Metals) return tbl.CatMetals;
        if (cat == InstCategory::Commodity) return tbl.CatCommodity;
        if (cat == InstCategory::Forex) return tbl.CatForex;
        if (cat == InstCategory::Bonds) return tbl.CatBonds;
        return S("");
    }

    // 4. Chart Toolbar
    const SChar* ChartModeName(UiLang lang, u32 modeIndex) noexcept
    {
        const auto& tbl = ActiveTable(lang);
        return tbl.ChartModes[modeIndex < 6 ? modeIndex : 0];
    }
    const SChar* ChartOverlayEma(UiLang lang) noexcept
    {
        return ActiveTable(lang).ChartOverlayEma;
    }
    const SChar* ChartOverlayBoll(UiLang lang) noexcept
    {
        return ActiveTable(lang).ChartOverlayBoll;
    }
    const SChar* ChartOverlayMa(UiLang lang) noexcept
    {
        (void)lang;
        return S("MA");
    }
    const SChar* ChartOverlayVwap(UiLang lang) noexcept
    {
        (void)lang;
        return S("VWAP");
    }
    const SChar* ChartOverlaySar(UiLang lang) noexcept
    {
        (void)lang;
        return S("SAR");
    }
    const SChar* SubChartGroup(UiLang lang) noexcept
    {
        return ActiveTable(lang).SubChartGroup;
    }
    const SChar* SubChartVol(UiLang lang) noexcept
    {
        return ActiveTable(lang).SubChartVol;
    }
    const SChar* SubChartMacd(UiLang lang) noexcept
    {
        (void)lang;
        return S("MACD");
    }
    const SChar* SubChartRsi(UiLang lang) noexcept
    {
        (void)lang;
        return S("RSI");
    }
    const SChar* SubChartKdj(UiLang lang) noexcept
    {
        (void)lang;
        return S("KDJ");
    }
    const SChar* SubChartAtr(UiLang lang) noexcept
    {
        (void)lang;
        return S("ATR");
    }
    const SChar* SubChartObv(UiLang lang) noexcept
    {
        return SubChartShortName(lang, (u32)SubIndicatorId::Obv);
    }
    const SChar* SubChartCci(UiLang lang) noexcept
    {
        return SubChartShortName(lang, (u32)SubIndicatorId::Cci);
    }
    const SChar* SubChartWr(UiLang lang) noexcept
    {
        return SubChartShortName(lang, (u32)SubIndicatorId::Wr);
    }
    const SChar* SubChartCvd(UiLang lang) noexcept
    {
        return SubChartShortName(lang, (u32)SubIndicatorId::Cvd);
    }
    const SChar* SubChartRoc(UiLang lang) noexcept
    {
        return SubChartShortName(lang, (u32)SubIndicatorId::Roc);
    }
    const SChar* SubIndicatorCode(u32 idx) noexcept
    {
        static constexpr const SChar* c_codes[MaxSubIndicators] = {
            S("VOL"), S("MACD"), S("RSI"), S("KDJ"), S("ATR"), S("OBV"), S("CCI"), S("WR"), S("CVD"), S("ROC"),
        };
        return c_codes[idx < MaxSubIndicators ? idx : 0];
    }
    const SChar* SubChartShortName(UiLang lang, u32 idx) noexcept
    {
        const auto& tbl = ActiveTable(lang);
        return tbl.SubChartShorts[idx < MaxSubIndicators ? idx : 0];
    }
    const SChar* SubChartTitle(UiLang lang, u32 idx) noexcept
    {
        const auto& tbl = ActiveTable(lang);
        return tbl.SubChartTitles[idx < MaxSubIndicators ? idx : 0];
    }
    const SChar* DeckModuleShortName(UiLang lang, u32 idx) noexcept
    {
        static constexpr const SChar* c_zh[MaxDeckModules] = {S("标的"), S("持仓"), S("盘口深度")};
        static constexpr const SChar* c_en[MaxDeckModules] = {S("WATCH"), S("BLOTTER"), S("DEPTH")};
        const u32 safeIdx = idx < MaxDeckModules ? idx : 0;
        return IsZh(lang) ? c_zh[safeIdx] : c_en[safeIdx];
    }
    const SChar* DeckModuleCode(u32 idx) noexcept
    {
        static constexpr const SChar* c_codes[MaxDeckModules] = {
            S("MOD // 01 · WATCHLIST"),
            S("LEDGER // 02 · EXEC_BLOTTER"),
            S("BOOK // 03 · L2_DEPTH_&_TAPE"),
        };
        return c_codes[idx < MaxDeckModules ? idx : 0];
    }
    const SChar* DockIndicatorBtn(UiLang lang) noexcept
    {
        return ActiveTable(lang).DockIndicatorBtn;
    }
    const SChar* DockAllIndicatorsBtn(UiLang lang) noexcept
    {
        return ActiveTable(lang).DockAllIndicatorsBtn;
    }
    const SChar* MagneticSnapBtn(UiLang lang) noexcept
    {
        return ActiveTable(lang).MagneticSnapBtn;
    }
    const SChar* ZoomOutBtn() noexcept
    {
        return S("-");
    }
    const SChar* ZoomInBtn() noexcept
    {
        return S("+");
    }
    const SChar* ZoomResetBtn(UiLang lang) noexcept
    {
        return ActiveTable(lang).ZoomResetBtn;
    }
    const SChar* ChartExpandBtn(UiLang lang, bool maximized) noexcept
    {
        const auto& tbl = ActiveTable(lang);
        return maximized ? tbl.ChartExpandRestore : tbl.ChartExpandMax;
    }
    const SChar* HistoryLoadingPill(UiLang lang) noexcept
    {
        return ActiveTable(lang).HistoryLoadingPill;
    }

    // 5. Stream & 24h Market Telemetry
    const SChar* StreamModePill(UiLang lang, StreamMode mode) noexcept
    {
        const auto& tbl = ActiveTable(lang);
        if (mode == StreamMode::WebSocketLive) return tbl.StreamModeWsLive;
        if (mode == StreamMode::RestPolling) return tbl.StreamModeRestPoll;
        return tbl.StreamModeSimFeed;
    }
    const SChar* TelemetryHigh24h(UiLang lang) noexcept
    {
        return ActiveTable(lang).TelemetryHigh24h;
    }
    const SChar* TelemetryLow24h(UiLang lang) noexcept
    {
        return ActiveTable(lang).TelemetryLow24h;
    }
    const SChar* TelemetryVolUsd24h(UiLang lang) noexcept
    {
        return ActiveTable(lang).TelemetryVolUsd24h;
    }
    const SChar* TelemetryFunding(UiLang lang) noexcept
    {
        return ActiveTable(lang).TelemetryFunding;
    }
    const SChar* TelemetryOpenInterest(UiLang lang) noexcept
    {
        return ActiveTable(lang).TelemetryOpenInterest;
    }
    const SChar* TelemetryMarkIndex(UiLang lang) noexcept
    {
        return ActiveTable(lang).TelemetryMarkIndex;
    }

    // 6. Blotter Tabs, Empty States & Row Labels
    const SChar* EmptyPositions(UiLang lang) noexcept
    {
        return ActiveTable(lang).EmptyPositions;
    }
    const SChar* EmptyOrders(UiLang lang) noexcept
    {
        return ActiveTable(lang).EmptyOrders;
    }
    const SChar* EmptyFills(UiLang lang) noexcept
    {
        return ActiveTable(lang).EmptyFills;
    }
    const SChar* EmptyLiveAccountHint(UiLang lang) noexcept
    {
        return ActiveTable(lang).EmptyLiveAccountHint;
    }
    const SChar* PosDirLabel(UiLang lang, InstType type, bool isLong) noexcept
    {
        const auto& tbl = ActiveTable(lang);
        if (type == InstType::Spot) return tbl.PosDirSpot;
        return isLong ? tbl.PosDirLong : tbl.PosDirShort;
    }
    const SChar* SideLabel(UiLang lang, OrderSide side) noexcept
    {
        const auto& tbl = ActiveTable(lang);
        return side == OrderSide::Buy ? tbl.SideBuy : tbl.SideSell;
    }
    const SChar* OrdTypeShort(UiLang lang, OrderType ordType) noexcept
    {
        const auto& tbl = ActiveTable(lang);
        return ordType == OrderType::Market ? tbl.OrdTypeMarketShort : tbl.OrdTypeLimitShort;
    }
    const SChar* OrdTypeFull(UiLang lang, OrderType ordType) noexcept
    {
        const auto& tbl = ActiveTable(lang);
        return ordType == OrderType::Market ? tbl.OrdTypeMarketFull : tbl.OrdTypeLimitFull;
    }
    const SChar* OrderSourceLabel(UiLang lang, OrderSource src) noexcept
    {
        const auto& tbl = ActiveTable(lang);
        if (src == OrderSource::Funding) return tbl.OrderSourceFund;
        if (src == OrderSource::Liquidation) return tbl.OrderSourceLiq;
        if (src == OrderSource::TpSl) return tbl.OrderSourceTpSl;
        return tbl.OrderSourceManual;
    }
    const SChar* MktCloseBtn(UiLang lang) noexcept
    {
        return ActiveTable(lang).MktCloseBtn;
    }
    const SChar* CancelOrderBtn(UiLang lang) noexcept
    {
        return ActiveTable(lang).CancelOrderBtn;
    }

    // 7. Optional Right Rail: Order Ticket
    const SChar* TicketLead(UiLang lang) noexcept
    {
        return ActiveTable(lang).TicketLead;
    }
    const SChar* TicketTitle(UiLang lang) noexcept
    {
        return ActiveTable(lang).TicketTitle;
    }
    const SChar* TicketBuyBtn(UiLang lang, InstType type) noexcept
    {
        const auto& tbl = ActiveTable(lang);
        return type == InstType::Swap ? tbl.TicketBuySwap : tbl.TicketBuySpot;
    }
    const SChar* TicketSellBtn(UiLang lang, InstType type) noexcept
    {
        const auto& tbl = ActiveTable(lang);
        return type == InstType::Swap ? tbl.TicketSellSwap : tbl.TicketSellSpot;
    }
    const SChar* TicketMarketBtn(UiLang lang) noexcept
    {
        return ActiveTable(lang).TicketMarketBtn;
    }
    const SChar* TicketLimitBtn(UiLang lang) noexcept
    {
        return ActiveTable(lang).TicketLimitBtn;
    }
    const SChar* TicketLimitPxLabel(UiLang lang) noexcept
    {
        return ActiveTable(lang).TicketLimitPxLabel;
    }
    const SChar* TicketMaxBtn(UiLang lang) noexcept
    {
        return ActiveTable(lang).TicketMaxBtn;
    }
    const SChar* TicketTpLabel(UiLang lang) noexcept
    {
        return ActiveTable(lang).TicketTpLabel;
    }
    const SChar* TicketSlLabel(UiLang lang) noexcept
    {
        return ActiveTable(lang).TicketSlLabel;
    }
    const SChar* TicketConfirmBandChk(UiLang lang) noexcept
    {
        return ActiveTable(lang).TicketConfirmBandChk;
    }

    // 8. Obsidian ConfirmBand Overlay
    const SChar* ConfirmCancelBtn(UiLang lang) noexcept
    {
        return ActiveTable(lang).ConfirmCancelBtn;
    }
    const SChar* ConfirmAcceptBtn(UiLang lang) noexcept
    {
        return ActiveTable(lang).ConfirmAcceptBtn;
    }

    // 9. Watchlist Favorites & Catalog
    const SChar* WatchFilterFav(UiLang lang) noexcept
    {
        return ActiveTable(lang).WatchFilterFav;
    }
    const SChar* WatchAddBtn(UiLang lang) noexcept
    {
        return ActiveTable(lang).WatchAddBtn;
    }
    const SChar* WatchSearchPlaceholder(UiLang lang) noexcept
    {
        return ActiveTable(lang).WatchSearchPlaceholder;
    }
    const SChar* WatchRemoveBtn(UiLang lang) noexcept
    {
        return ActiveTable(lang).WatchRemoveBtn;
    }
    const SChar* WatchAddedBadge(UiLang lang) noexcept
    {
        return ActiveTable(lang).WatchAddedBadge;
    }
    const SChar* WatchAddActionBtn(UiLang lang) noexcept
    {
        return ActiveTable(lang).WatchAddActionBtn;
    }
    const SChar* WatchEmptyFavHint(UiLang lang) noexcept
    {
        return ActiveTable(lang).WatchEmptyFavHint;
    }
    const SChar* WatchStarGlyph(bool isFavorite) noexcept
    {
        return isFavorite ? S("★") : S("☆");
    }

    // 10. Chart-Direct Order Entry Card
    const SChar* ChartOrderCardTitle(UiLang lang) noexcept
    {
        return ActiveTable(lang).ChartOrderCardTitle;
    }
    const SChar* ChartOrderHintTag(UiLang lang) noexcept
    {
        return ActiveTable(lang).ChartOrderHintTag;
    }
    const SChar* ChartOrderBuyLong(UiLang lang, InstType type) noexcept
    {
        const auto& tbl = ActiveTable(lang);
        return type == InstType::Swap ? tbl.ChartOrderBuySwap : tbl.ChartOrderBuySpot;
    }
    const SChar* ChartOrderSellShort(UiLang lang, InstType type) noexcept
    {
        const auto& tbl = ActiveTable(lang);
        return type == InstType::Swap ? tbl.ChartOrderSellSwap : tbl.ChartOrderSellSpot;
    }
    const SChar* ChartOrderLimit(UiLang lang) noexcept
    {
        return ActiveTable(lang).ChartOrderLimit;
    }
    const SChar* ChartOrderMarket(UiLang lang) noexcept
    {
        return ActiveTable(lang).ChartOrderMarket;
    }
    const SChar* ChartOrderPrice(UiLang lang) noexcept
    {
        return ActiveTable(lang).ChartOrderPrice;
    }
    const SChar* ChartOrderQty(UiLang lang) noexcept
    {
        return ActiveTable(lang).ChartOrderQty;
    }
    const SChar* ChartOrderTp(UiLang lang) noexcept
    {
        return ActiveTable(lang).ChartOrderTp;
    }
    const SChar* ChartOrderSl(UiLang lang) noexcept
    {
        return ActiveTable(lang).ChartOrderSl;
    }
    const SChar* ChartOrderSubmit(UiLang lang) noexcept
    {
        return ActiveTable(lang).ChartOrderSubmit;
    }
    const SChar* ChartOrderCancel(UiLang lang) noexcept
    {
        return ActiveTable(lang).ChartOrderCancel;
    }

    // 11. Full-Page Settings
    const SChar* SettingsTitle(UiLang lang) noexcept
    {
        return ActiveTable(lang).SettingsTitle;
    }
    const SChar* SettingsTabGeneral(UiLang lang) noexcept
    {
        return ActiveTable(lang).SettingsTabGeneral;
    }
    const SChar* SettingsTabSim(UiLang lang) noexcept
    {
        return ActiveTable(lang).SettingsTabSim;
    }
    const SChar* SettingsTabLive(UiLang lang) noexcept
    {
        return ActiveTable(lang).SettingsTabLive;
    }
    const SChar* SettingsTabChart(UiLang lang) noexcept
    {
        return ActiveTable(lang).SettingsTabChart;
    }
    const SChar* SettingsThemeLabel(UiLang lang) noexcept
    {
        return ActiveTable(lang).SettingsThemeLabel;
    }
    const SChar* SettingsThemeDesc(UiLang lang) noexcept
    {
        return ActiveTable(lang).SettingsThemeDesc;
    }
    const SChar* SettingsThemeDark(UiLang lang) noexcept
    {
        return ActiveTable(lang).SettingsThemeDark;
    }
    const SChar* SettingsThemeLight(UiLang lang) noexcept
    {
        return ActiveTable(lang).SettingsThemeLight;
    }
    const SChar* SettingsLangLabel(UiLang lang) noexcept
    {
        return ActiveTable(lang).SettingsLangLabel;
    }
    const SChar* SettingsLangDesc(UiLang lang) noexcept
    {
        return ActiveTable(lang).SettingsLangDesc;
    }
    const SChar* SettingsLangZh(UiLang lang) noexcept
    {
        return ActiveTable(lang).SettingsLangZh;
    }
    const SChar* SettingsLangEn(UiLang lang) noexcept
    {
        return ActiveTable(lang).SettingsLangEn;
    }
    const SChar* SettingsLayoutLabel(UiLang lang) noexcept
    {
        return ActiveTable(lang).SettingsLayoutLabel;
    }
    const SChar* SettingsShowRightRailChk(UiLang lang) noexcept
    {
        return ActiveTable(lang).SettingsShowRightRailChk;
    }
    const SChar* SettingsShowRightRailDesc(UiLang lang) noexcept
    {
        return ActiveTable(lang).SettingsShowRightRailDesc;
    }
    const SChar* SettingsConfirmBandChk(UiLang lang) noexcept
    {
        return ActiveTable(lang).SettingsConfirmBandChk;
    }
    const SChar* SettingsConfirmBandDesc(UiLang lang) noexcept
    {
        return ActiveTable(lang).SettingsConfirmBandDesc;
    }
    const SChar* SettingsChartConfirmBandChk(UiLang lang) noexcept
    {
        return ActiveTable(lang).SettingsChartConfirmBandChk;
    }
    const SChar* SettingsChartConfirmBandDesc(UiLang lang) noexcept
    {
        return ActiveTable(lang).SettingsChartConfirmBandDesc;
    }
    const SChar* SettingsSimCapitalLabel(UiLang lang) noexcept
    {
        return ActiveTable(lang).SettingsSimCapitalLabel;
    }
    const SChar* SettingsSimApplyBtn(UiLang lang) noexcept
    {
        return ActiveTable(lang).SettingsSimApplyBtn;
    }
    const SChar* SettingsSimHint(UiLang lang) noexcept
    {
        return ActiveTable(lang).SettingsSimHint;
    }
    const SChar* SettingsLiveStatusLabel(UiLang lang) noexcept
    {
        return ActiveTable(lang).SettingsLiveStatusLabel;
    }
    const SChar* SettingsLiveCheckBtn(UiLang lang, bool busy) noexcept
    {
        const auto& tbl = ActiveTable(lang);
        return busy ? tbl.SettingsLiveCheckBusy : tbl.SettingsLiveCheckIdle;
    }
    const SChar* SettingsLiveNotice(UiLang lang) noexcept
    {
        return ActiveTable(lang).SettingsLiveNotice;
    }
    const SChar* SettingsChartExtremesChk(UiLang lang) noexcept
    {
        return ActiveTable(lang).SettingsChartExtremesChk;
    }
    const SChar* SettingsChartExtremesDesc(UiLang lang) noexcept
    {
        return ActiveTable(lang).SettingsChartExtremesDesc;
    }
    const SChar* SettingsChartPosLinesChk(UiLang lang) noexcept
    {
        return ActiveTable(lang).SettingsChartPosLinesChk;
    }
    const SChar* SettingsChartPosLinesDesc(UiLang lang) noexcept
    {
        return ActiveTable(lang).SettingsChartPosLinesDesc;
    }
    const SChar* SettingsChartCrosshairChk(UiLang lang) noexcept
    {
        return ActiveTable(lang).SettingsChartCrosshairChk;
    }
    const SChar* SettingsChartCrosshairDesc(UiLang lang) noexcept
    {
        return ActiveTable(lang).SettingsChartCrosshairDesc;
    }
    const SChar* SettingsLightPaperWellChk(UiLang lang) noexcept
    {
        return ActiveTable(lang).SettingsLightPaperWellChk;
    }
    const SChar* SettingsLightPaperWellDesc(UiLang lang) noexcept
    {
        return ActiveTable(lang).SettingsLightPaperWellDesc;
    }
    const SChar* SettingsMagneticSnapChk(UiLang lang) noexcept
    {
        return ActiveTable(lang).SettingsMagneticSnapChk;
    }
    const SChar* SettingsMagneticSnapDesc(UiLang lang) noexcept
    {
        return ActiveTable(lang).SettingsMagneticSnapDesc;
    }
    const SChar* SettingsShowPopoutBtnsChk(UiLang lang) noexcept
    {
        return Tr(lang, S("显示卡片右上角快捷浮出按钮 [↗]"), S("Show card top-right quick pop-out button [↗]"));
    }
    const SChar* SettingsShowPopoutBtnsDesc(UiLang lang) noexcept
    {
        return Tr(lang, S("默认隐藏右上角 [↗] 按钮，直接按住模块顶栏或副图标题栏拖动即可提取为独立浮动窗口"),
                  S("Hidden by default — drag any module bezel or sub-chart header directly to float as an OS window"));
    }
    const SChar* SettingsFontStackLabel(UiLang lang) noexcept
    {
        return Tr(lang, S("字体渲染引擎"), S("Font Rendering Stack"));
    }
    const SChar* SettingsFontStackDesc(UiLang lang) noexcept
    {
        return Tr(lang, S("默认启用 Windows ClearType 像素网格微调字体栈（与 Argus 同级锐度），或切换为内嵌工业字库"),
                  S("Default to Windows ClearType grid-fitted font stack (Argus-grade sharpness) or bundled CAD fonts"));
    }
    const SChar* SettingsFontNative(UiLang lang) noexcept
    {
        return Tr(lang, S("系统锐利 (ClearType)"), S("System Crisp (ClearType)"));
    }
    const SChar* SettingsFontBundled(UiLang lang) noexcept
    {
        return Tr(lang, S("内嵌工业 (Harmony/Noto)"), S("Bundled CAD (Harmony/Noto)"));
    }
    const SChar* SettingsChartModeLabel(UiLang lang) noexcept
    {
        return ActiveTable(lang).SettingsChartModeLabel;
    }
    const SChar* SettingsChartModeDesc(UiLang lang) noexcept
    {
        return ActiveTable(lang).SettingsChartModeDesc;
    }
    const SChar* SettingsCloseBtn(UiLang lang) noexcept
    {
        return ActiveTable(lang).SettingsCloseBtn;
    }
} // namespace Trade::I18n
