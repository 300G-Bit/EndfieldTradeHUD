#include "core/i18n_internal.h"

namespace Trade::I18nDetail
{
    const StringTable g_enStrings = {
        // 1. Top Industrial AppBar
        .BrandTitle = S("ENDFIELD // TRADE HUD"),
        .SimGuardBadge = S("SIM-ONLY // ZERO LIVE WRITE"),
        .LedgerMirror = S("01 / OKX MIRROR"),
        .LedgerSandbox = S("02 / SANDBOX 100K"),
        .SyncOkxSyncing = S("SYNCING OKX..."),
        .SyncOkxIdle = S("SYNC OKX CLI"),
        .CloneMirrorBtn = S("CLONE -> MIRROR"),
        .ResetSandboxBtn = S("RESET 100K"),
        .AiConfigBtn = S("AI CONFIG"),
        .ThemeTogglePaper = S("PAPER"),
        .ThemeToggleInk = S("INK"),
        .LangToggleBtn = S("EN / 中"),
        .LangSwitchTarget = S("中文"),
        .QuantMirrorNote = S("QUANT // MIRROR LEDGER"),
        .QuantSandboxNote = S("QUANT // SANDBOX LEDGER"),

        // 2. Top KPI Telemetry StatPlates
        .KpiEquityTitle = S("01 // NET EQUITY"),
        .KpiCashTitle = S("02 // FREE CASH & MARGIN"),
        .KpiUpnlTitle = S("03 // UNREALIZED PNL"),
        .KpiRpnlTitle = S("04 // REALIZED PNL & FEES"),

        // 3. Left Rail: Watchlist & Read-Only OKX Bridge Status
        .WatchLead = S("// MARKET / FEED"),
        .WatchTitle = S("WATCHLIST"),
        .WatchFilterAll = S("ALL"),
        .WatchFilterSwap = S("SWAP"),
        .WatchFilterSpot = S("SPOT"),
        .InstPerp = S("PERP"),
        .InstSwap = S("SWAP"),
        .InstSpot = S("SPOT"),
        .OkxStatusSynced = S("OKX CLI // LIVE READ-ONLY"),
        .OkxStatusSeed = S("OKX CLI // LOCAL SEED"),

        // 4. Chart Toolbar (6 Modes + Overlays)
        .ChartModes = {S("CNDL"), S("HLLW"), S("HA"), S("OHLC"), S("AREA"), S("BASE")},
        .ChartOverlayEma = S("EMA"),
        .ChartOverlayBoll = S("BOLL"),
        .ChartOverlayPat = S("PAT"),
        .ChartModeGroup = S("MODE"),
        .ChartIndGroup = S("IND"),
        .ChartTfGroup = S("TF"),

        // 5. OrderBook Panel Labels
        .OrderBookLead = S("// DEPTH / L2"),
        .OrderBookTitle = S("ORDER BOOK"),
        .OrderBookPriceCol = S("PRICE (USDT)"),
        .OrderBookSizeCol = S("SIZE / DEPTH"),
        .OrderBookSpread = S("SPREAD"),
        .OrderBookImbalance = S("OBI"),

        // 6. Blotter Tabs, Empty States & Row Labels
        .EmptyPositions = S("[ NO ACTIVE SIMULATED POSITIONS // USE TICKET OR AI CARDS TO OPEN ]"),
        .EmptyOrders = S("[ NO RESTING LIMIT ORDERS ]"),
        .EmptyFills = S("[ NO SIMULATED FILLS YET ]"),
        .EmptyRealOkxHint = S("[ CLICK `SYNC OKX CLI` ABOVE TO FETCH READ-ONLY LIVE ACCOUNT SNAPSHOT ]"),
        .PosDirSpot = S("SPOT"),
        .PosDirLong = S("LONG"),
        .PosDirShort = S("SHORT"),
        .SideBuy = S("BUY"),
        .SideSell = S("SELL"),
        .OrdTypeMarketShort = S("MKT"),
        .OrdTypeLimitShort = S("LMT"),
        .OrdTypeMarketFull = S("MARKET"),
        .OrdTypeLimitFull = S("LIMIT"),
        .OrderSourceTpSl = S("TP/SL"),
        .OrderSourceManual = S("MANUAL"),
        .MirrorSuffix = S("  [MIRROR]"),
        .MktCloseBtn = S("MKT CLOSE"),
        .CancelOrderBtn = S("CANCEL"),

        // 7. Right Rail: Simulated Order Ticket
        .TicketLead = S("// EXECUTION / LOCAL SIM"),
        .TicketTitle = S("ORDER TICKET"),
        .TicketBuySwap = S("BUY / LONG"),
        .TicketBuySpot = S("BUY SPOT"),
        .TicketSellSwap = S("SELL / SHORT"),
        .TicketSellSpot = S("SELL SPOT"),
        .TicketMarketBtn = S("MARKET"),
        .TicketLimitBtn = S("LIMIT"),
        .TicketLimitPxLabel = S("LIMIT PX"),
        .TicketMaxBtn = S("MAX"),
        .TicketTpLabel = S("TAKE PROFIT (0=OFF)"),
        .TicketSlLabel = S("STOP LOSS (0=OFF)"),
        .TicketConfirmBandChk = S("Confirm band"),

        // 8. Right Rail: AI Tactical Copilot
        .AiLead = S("// AI / TACTICAL ADVISOR"),
        .AiTitle = S("AI COPILOT"),
        .AiProtocolQuant = S("QUANT"),
        .AiPromptPlaceholder = S("Ask AI (e.g. hedge spot ETH, 1% risk)..."),
        .AiAnalyzeIdle = S("ANALYZE"),
        .AiFillTicketBtn = S("FILL TICKET"),
        .AiSimExecuteBtn = S("SIM EXECUTE"),

        // 9. Endfield ConfirmBand Overlay
        .ConfirmCancelBtn = S("ESC // CANCEL"),
        .ConfirmAcceptBtn = S("CONFIRM SIM EXECUTION"),

        // 10. AI Config Modal
        .AiModalTitle = S("AI TACTICAL COPILOT // PROTOCOL & ENDPOINT"),
        .AiModalProtoLabel = S("PROTOCOL"),
        .AiModalProtoOpenAi = S("OPENAI COMPAT"),
        .AiModalProtoGemini = S("GEMINI API"),
        .AiModalProtoLocalQuant = S("LOCAL QUANT"),
        .AiModalBaseUrlLabel = S("BASE URL"),
        .AiModalModelLabel = S("MODEL NAME"),
        .AiModalApiKeyLabel = S("API KEY (OPTIONAL FOR LOCAL ENDPOINTS)"),
        .AiModalCancelBtn = S("CANCEL"),
        .AiModalSaveBtn = S("SAVE CONFIG"),

        // 11. v3 Main Overlays, Multi-Pane Sub-Charts, Zoom & Expand Controls
        .SubChartGroup = S("SUB"),
        .SubChartVol = S("VOL"),
        .ZoomResetBtn = S("RST"),
        .ChartExpandRestore = S("RESTORE"),
        .ChartExpandMax = S("MAX"),
        .HistoryLoadingPill = S("◄ LOADING HISTORY..."),

        // 12. v3 Live Stream Badge & Rich 24h / Derivatives Telemetry
        .StreamModeWsLive = S("WS LIVE"),
        .StreamModeRestPoll = S("REST POLL"),
        .StreamModeSimFeed = S("SIM FEED"),
        .TelemetryHigh24h = S("24H HIGH"),
        .TelemetryLow24h = S("24H LOW"),
        .TelemetryVolBase24h = S("24H VOL"),
        .TelemetryVolUsd24h = S("24H TURN"),
        .TelemetryFunding = S("FUNDING"),
        .TelemetryCountdown = S("NEXT"),
        .TelemetryOpenInterest = S("OI"),
        .TelemetryMarkIndex = S("MARK/IDX"),

        // 13. v3 Watchlist Favorites, Search & Catalog Add Modal
        .WatchFilterFav = S("★ FAV"),
        .WatchAddBtn = S("+ ADD"),
        .WatchSearchPlaceholder = S("Search symbol (DOGE / PEPE / SUI)..."),
        .WatchAddModalTitle = S("ADD INSTRUMENT // OKX SWAP & SPOT CATALOG"),
        .WatchRemoveBtn = S("DEL"),
        .WatchAddedBadge = S("ADDED"),
        .WatchAddActionBtn = S("+ WATCH"),
        .WatchEmptyFavHint = S("[ NO FAVORITES // CLICK ☆ OR `+ ADD` TO STAR SYMBOLS ]"),

        // 14. v3 Chart-Direct Order Entry Card (Right-Click / Space) & Handles
        .ChartOrderCardTitle = S("CHART ORDER (R-CLICK / SPACE)"),
        .ChartOrderHintTag = S("R-CLICK / SPACE ORDER"),
        .ChartOrderBuySwap = S("LONG / BUY"),
        .ChartOrderBuySpot = S("BUY SPOT"),
        .ChartOrderSellSwap = S("SHORT / SELL"),
        .ChartOrderSellSpot = S("SELL SPOT"),
        .ChartOrderLimit = S("LIMIT"),
        .ChartOrderMarket = S("MARKET"),
        .ChartOrderPrice = S("PRICE"),
        .ChartOrderQty = S("QTY"),
        .ChartOrderTp = S("TP"),
        .ChartOrderSl = S("SL"),
        .ChartOrderRr = S("R:R"),
        .ChartOrderSubmit = S("PLACE ORDER"),
        .ChartOrderCancel = S("CANCEL"),
    };
}
