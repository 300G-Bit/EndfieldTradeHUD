#include "core/i18n_internal.h"

namespace Trade::I18n
{
    using I18nDetail::ActiveTable;

    // =========================================================================
    // 1. Top Industrial AppBar
    // =========================================================================
    const SChar* BrandTitle(UiLang lang) noexcept
    {
        return ActiveTable(lang).BrandTitle;
    }

    const SChar* SimGuardBadge(UiLang lang) noexcept
    {
        return ActiveTable(lang).SimGuardBadge;
    }

    const SChar* LedgerMirror(UiLang lang) noexcept
    {
        return ActiveTable(lang).LedgerMirror;
    }

    const SChar* LedgerSandbox(UiLang lang) noexcept
    {
        return ActiveTable(lang).LedgerSandbox;
    }

    const SChar* SyncOkxBtn(UiLang lang, bool syncing) noexcept
    {
        const auto& tbl = ActiveTable(lang);
        return syncing ? tbl.SyncOkxSyncing : tbl.SyncOkxIdle;
    }

    const SChar* CloneMirrorBtn(UiLang lang) noexcept
    {
        return ActiveTable(lang).CloneMirrorBtn;
    }

    const SChar* ResetSandboxBtn(UiLang lang) noexcept
    {
        return ActiveTable(lang).ResetSandboxBtn;
    }

    const SChar* AiConfigBtn(UiLang lang) noexcept
    {
        return ActiveTable(lang).AiConfigBtn;
    }

    const SChar* ThemeToggleBtn(UiLang lang, bool isDark) noexcept
    {
        const auto& tbl = ActiveTable(lang);
        return isDark ? tbl.ThemeTogglePaper : tbl.ThemeToggleInk;
    }

    const SChar* LangToggleBtn(UiLang lang) noexcept
    {
        return ActiveTable(lang).LangToggleBtn;
    }

    const SChar* LangSwitchTarget(UiLang lang) noexcept
    {
        return ActiveTable(lang).LangSwitchTarget;
    }

    const SChar* QuantMirrorNote(UiLang lang) noexcept
    {
        return ActiveTable(lang).QuantMirrorNote;
    }

    const SChar* QuantSandboxNote(UiLang lang) noexcept
    {
        return ActiveTable(lang).QuantSandboxNote;
    }

    // =========================================================================
    // 2. Top KPI Telemetry StatPlates
    // =========================================================================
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

    // =========================================================================
    // 3. Left Rail: Watchlist & Read-Only OKX Bridge Status
    // =========================================================================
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

    const SChar* OkxStatusHeader(UiLang lang, bool synced) noexcept
    {
        const auto& tbl = ActiveTable(lang);
        return synced ? tbl.OkxStatusSynced : tbl.OkxStatusSeed;
    }

    // =========================================================================
    // 4. Chart Toolbar (6 Modes + Overlays)
    // =========================================================================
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

    const SChar* ChartOverlayPat(UiLang lang) noexcept
    {
        return ActiveTable(lang).ChartOverlayPat;
    }

    const SChar* ChartModeGroup(UiLang lang) noexcept
    {
        return ActiveTable(lang).ChartModeGroup;
    }

    const SChar* ChartIndGroup(UiLang lang) noexcept
    {
        return ActiveTable(lang).ChartIndGroup;
    }

    const SChar* ChartTfGroup(UiLang lang) noexcept
    {
        return ActiveTable(lang).ChartTfGroup;
    }

    // =========================================================================
    // 5. OrderBook Panel Labels
    // =========================================================================
    const SChar* OrderBookLead(UiLang lang) noexcept
    {
        return ActiveTable(lang).OrderBookLead;
    }

    const SChar* OrderBookTitle(UiLang lang) noexcept
    {
        return ActiveTable(lang).OrderBookTitle;
    }

    const SChar* OrderBookPriceCol(UiLang lang) noexcept
    {
        return ActiveTable(lang).OrderBookPriceCol;
    }

    const SChar* OrderBookSizeCol(UiLang lang) noexcept
    {
        return ActiveTable(lang).OrderBookSizeCol;
    }

    const SChar* OrderBookSpread(UiLang lang) noexcept
    {
        return ActiveTable(lang).OrderBookSpread;
    }

    const SChar* OrderBookImbalance(UiLang lang) noexcept
    {
        return ActiveTable(lang).OrderBookImbalance;
    }

    // =========================================================================
    // 6. Blotter Tabs, Empty States & Row Labels
    // =========================================================================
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

    const SChar* EmptyRealOkxHint(UiLang lang) noexcept
    {
        return ActiveTable(lang).EmptyRealOkxHint;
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
        if (src == OrderSource::AiCopilot) return S("AI");
        const auto& tbl = ActiveTable(lang);
        if (src == OrderSource::TpSl) return tbl.OrderSourceTpSl;
        return tbl.OrderSourceManual;
    }

    const SChar* MirrorSuffix(UiLang lang) noexcept
    {
        return ActiveTable(lang).MirrorSuffix;
    }

    const SChar* MktCloseBtn(UiLang lang) noexcept
    {
        return ActiveTable(lang).MktCloseBtn;
    }

    const SChar* CancelOrderBtn(UiLang lang) noexcept
    {
        return ActiveTable(lang).CancelOrderBtn;
    }

    // =========================================================================
    // 7. Right Rail: Simulated Order Ticket
    // =========================================================================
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

    // =========================================================================
    // 8. Right Rail: AI Tactical Copilot
    // =========================================================================
    const SChar* AiLead(UiLang lang) noexcept
    {
        return ActiveTable(lang).AiLead;
    }

    const SChar* AiTitle(UiLang lang) noexcept
    {
        return ActiveTable(lang).AiTitle;
    }

    const SChar* AiProtocolTag(UiLang lang, AiProtocol proto) noexcept
    {
        if (proto == AiProtocol::GeminiNative) return S("GEMINI");
        if (proto == AiProtocol::OpenAiCompatible) return S("OPENAI");
        return ActiveTable(lang).AiProtocolQuant;
    }

    const SChar* AiPromptPlaceholder(UiLang lang) noexcept
    {
        return ActiveTable(lang).AiPromptPlaceholder;
    }

    const SChar* AiAnalyzeBtn(UiLang lang, bool busy) noexcept
    {
        if (busy) return S("...");
        return ActiveTable(lang).AiAnalyzeIdle;
    }

    const SChar* AiFillTicketBtn(UiLang lang) noexcept
    {
        return ActiveTable(lang).AiFillTicketBtn;
    }

    const SChar* AiSimExecuteBtn(UiLang lang) noexcept
    {
        return ActiveTable(lang).AiSimExecuteBtn;
    }

    // =========================================================================
    // 9. Endfield ConfirmBand Overlay
    // =========================================================================
    const SChar* ConfirmCancelBtn(UiLang lang) noexcept
    {
        return ActiveTable(lang).ConfirmCancelBtn;
    }

    const SChar* ConfirmAcceptBtn(UiLang lang) noexcept
    {
        return ActiveTable(lang).ConfirmAcceptBtn;
    }

    // =========================================================================
    // 10. AI Config Modal
    // =========================================================================
    const SChar* AiModalTitle(UiLang lang) noexcept
    {
        return ActiveTable(lang).AiModalTitle;
    }

    const SChar* AiModalProtoLabel(UiLang lang) noexcept
    {
        return ActiveTable(lang).AiModalProtoLabel;
    }

    const SChar* AiModalProtoOpenAi(UiLang lang) noexcept
    {
        return ActiveTable(lang).AiModalProtoOpenAi;
    }

    const SChar* AiModalProtoGemini(UiLang lang) noexcept
    {
        return ActiveTable(lang).AiModalProtoGemini;
    }

    const SChar* AiModalProtoLocalQuant(UiLang lang) noexcept
    {
        return ActiveTable(lang).AiModalProtoLocalQuant;
    }

    const SChar* AiModalBaseUrlLabel(UiLang lang) noexcept
    {
        return ActiveTable(lang).AiModalBaseUrlLabel;
    }

    const SChar* AiModalModelLabel(UiLang lang) noexcept
    {
        return ActiveTable(lang).AiModalModelLabel;
    }

    const SChar* AiModalApiKeyLabel(UiLang lang) noexcept
    {
        return ActiveTable(lang).AiModalApiKeyLabel;
    }

    const SChar* AiModalCancelBtn(UiLang lang) noexcept
    {
        return ActiveTable(lang).AiModalCancelBtn;
    }

    const SChar* AiModalSaveBtn(UiLang lang) noexcept
    {
        return ActiveTable(lang).AiModalSaveBtn;
    }

    // =========================================================================
    // 11. v3 Main Overlays, Multi-Pane Sub-Charts, Zoom & Expand Controls
    // =========================================================================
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

    const SChar* OverlayEmaTag(UiLang lang) noexcept
    {
        (void)lang;
        return S("EMA");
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

    // =========================================================================
    // 12. v3 Live Stream Badge & Rich 24h / Derivatives Telemetry
    // =========================================================================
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

    const SChar* TelemetryVolBase24h(UiLang lang) noexcept
    {
        return ActiveTable(lang).TelemetryVolBase24h;
    }

    const SChar* TelemetryVolUsd24h(UiLang lang) noexcept
    {
        return ActiveTable(lang).TelemetryVolUsd24h;
    }

    const SChar* TelemetryFunding(UiLang lang) noexcept
    {
        return ActiveTable(lang).TelemetryFunding;
    }

    const SChar* TelemetryCountdown(UiLang lang) noexcept
    {
        return ActiveTable(lang).TelemetryCountdown;
    }

    const SChar* TelemetryOpenInterest(UiLang lang) noexcept
    {
        return ActiveTable(lang).TelemetryOpenInterest;
    }

    const SChar* TelemetryMarkIndex(UiLang lang) noexcept
    {
        return ActiveTable(lang).TelemetryMarkIndex;
    }

    // =========================================================================
    // 13. v3 Watchlist Favorites, Search & Catalog Add Modal
    // =========================================================================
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

    const SChar* WatchAddModalTitle(UiLang lang) noexcept
    {
        return ActiveTable(lang).WatchAddModalTitle;
    }

    const SChar* WatchStarGlyph(bool isFavorite) noexcept
    {
        return isFavorite ? S("★") : S("☆");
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

    // =========================================================================
    // 14. v3 Chart-Direct Order Entry Card (Right-Click / Space) & Handles
    // =========================================================================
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

    const SChar* ChartOrderRr(UiLang lang) noexcept
    {
        return ActiveTable(lang).ChartOrderRr;
    }

    const SChar* ChartOrderSubmit(UiLang lang) noexcept
    {
        return ActiveTable(lang).ChartOrderSubmit;
    }

    const SChar* ChartOrderCancel(UiLang lang) noexcept
    {
        return ActiveTable(lang).ChartOrderCancel;
    }
} // namespace Trade::I18n
