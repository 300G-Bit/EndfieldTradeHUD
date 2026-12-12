#pragma once
#include "core/i18n.h"

namespace Trade::I18nDetail
{
    struct StringTable
    {
        // 1. Top Industrial AppBar
        const SChar* BrandTitle;
        const SChar* SimGuardBadge;
        const SChar* LedgerMirror;
        const SChar* LedgerSandbox;
        const SChar* SyncOkxSyncing;
        const SChar* SyncOkxIdle;
        const SChar* CloneMirrorBtn;
        const SChar* ResetSandboxBtn;
        const SChar* AiConfigBtn;
        const SChar* ThemeTogglePaper;
        const SChar* ThemeToggleInk;
        const SChar* LangToggleBtn;
        const SChar* LangSwitchTarget;
        const SChar* QuantMirrorNote;
        const SChar* QuantSandboxNote;

        // 2. Top KPI Telemetry StatPlates
        const SChar* KpiEquityTitle;
        const SChar* KpiCashTitle;
        const SChar* KpiUpnlTitle;
        const SChar* KpiRpnlTitle;

        // 3. Left Rail: Watchlist & Read-Only OKX Bridge Status
        const SChar* WatchLead;
        const SChar* WatchTitle;
        const SChar* WatchFilterAll;
        const SChar* WatchFilterSwap;
        const SChar* WatchFilterSpot;
        const SChar* InstPerp;
        const SChar* InstSwap;
        const SChar* InstSpot;
        const SChar* OkxStatusSynced;
        const SChar* OkxStatusSeed;

        // 4. Chart Toolbar (6 Modes + Overlays)
        const SChar* ChartModes[6];
        const SChar* ChartOverlayEma;
        const SChar* ChartOverlayBoll;
        const SChar* ChartOverlayPat;
        const SChar* ChartModeGroup;
        const SChar* ChartIndGroup;
        const SChar* ChartTfGroup;

        // 5. OrderBook Panel Labels
        const SChar* OrderBookLead;
        const SChar* OrderBookTitle;
        const SChar* OrderBookPriceCol;
        const SChar* OrderBookSizeCol;
        const SChar* OrderBookSpread;
        const SChar* OrderBookImbalance;

        // 6. Blotter Tabs, Empty States & Row Labels
        const SChar* EmptyPositions;
        const SChar* EmptyOrders;
        const SChar* EmptyFills;
        const SChar* EmptyRealOkxHint;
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
        const SChar* MirrorSuffix;
        const SChar* MktCloseBtn;
        const SChar* CancelOrderBtn;

        // 7. Right Rail: Simulated Order Ticket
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

        // 8. Right Rail: AI Tactical Copilot
        const SChar* AiLead;
        const SChar* AiTitle;
        const SChar* AiProtocolQuant;
        const SChar* AiPromptPlaceholder;
        const SChar* AiAnalyzeIdle;
        const SChar* AiFillTicketBtn;
        const SChar* AiSimExecuteBtn;

        // 9. Endfield ConfirmBand Overlay
        const SChar* ConfirmCancelBtn;
        const SChar* ConfirmAcceptBtn;

        // 10. AI Config Modal
        const SChar* AiModalTitle;
        const SChar* AiModalProtoLabel;
        const SChar* AiModalProtoOpenAi;
        const SChar* AiModalProtoGemini;
        const SChar* AiModalProtoLocalQuant;
        const SChar* AiModalBaseUrlLabel;
        const SChar* AiModalModelLabel;
        const SChar* AiModalApiKeyLabel;
        const SChar* AiModalCancelBtn;
        const SChar* AiModalSaveBtn;

        // 11. v3 Main Overlays, Multi-Pane Sub-Charts, Zoom & Expand Controls
        const SChar* SubChartGroup;
        const SChar* SubChartVol;
        const SChar* ZoomResetBtn;
        const SChar* ChartExpandRestore;
        const SChar* ChartExpandMax;
        const SChar* HistoryLoadingPill;

        // 12. v3 Live Stream Badge & Rich 24h / Derivatives Telemetry
        const SChar* StreamModeWsLive;
        const SChar* StreamModeRestPoll;
        const SChar* StreamModeSimFeed;
        const SChar* TelemetryHigh24h;
        const SChar* TelemetryLow24h;
        const SChar* TelemetryVolBase24h;
        const SChar* TelemetryVolUsd24h;
        const SChar* TelemetryFunding;
        const SChar* TelemetryCountdown;
        const SChar* TelemetryOpenInterest;
        const SChar* TelemetryMarkIndex;

        // 13. v3 Watchlist Favorites, Search & Catalog Add Modal
        const SChar* WatchFilterFav;
        const SChar* WatchAddBtn;
        const SChar* WatchSearchPlaceholder;
        const SChar* WatchAddModalTitle;
        const SChar* WatchRemoveBtn;
        const SChar* WatchAddedBadge;
        const SChar* WatchAddActionBtn;
        const SChar* WatchEmptyFavHint;

        // 14. v3 Chart-Direct Order Entry Card (Right-Click / Space) & Handles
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
        const SChar* ChartOrderRr;
        const SChar* ChartOrderSubmit;
        const SChar* ChartOrderCancel;
    };

    static_assert(__is_trivially_destructible(StringTable), "StringTable must stay trivially destructible");

    extern const StringTable g_zhStrings;
    extern const StringTable g_enStrings;

    inline const StringTable& ActiveTable(UiLang lang) noexcept
    {
        return IsZh(lang) ? g_zhStrings : g_enStrings;
    }
} // namespace Trade::I18nDetail
