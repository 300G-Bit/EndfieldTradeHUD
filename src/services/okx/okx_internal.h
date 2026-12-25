#pragma once
#include "services/okx/okx_bridge.h"
#include "services/okx/okx_l2_book.h"
#include "engine/candle_vault.h"
#include <type_traits>

namespace Trade::Bridge::Detail
{
    inline constexpr u64 MinValidEpochMs = 1000000000000ull; // 2001-09-09 UTC (rejects relative uptime ms)

    struct WsPlatformState;

    struct MarketPollContext
    {
        EngineState* Engine;
        Http::RequestId TickerSwapReq;
        Http::RequestId TickerSpotReq;
        Http::RequestId BookReq;
        Http::RequestId TradesReq;
        Http::RequestId CandleReq;
        Http::RequestId FundingReq;
        Http::RequestId OpenInterestReq;
        Http::RequestId CatalogSwapReq;
        Http::RequestId CatalogSpotReq;

        SChar BookReqInstId[32];
        SChar TradesReqInstId[32];
        SChar CandleReqInstId[32];
        u32 CandleReqBarIndex;
        SChar FundingReqInstId[32];
        SChar OiReqInstId[32];

        SChar TrackedInstId[MaxInstruments][32];
        bool HasLiveTicker[MaxInstruments];
        bool HasLiveMarkPrice[MaxInstruments];
        bool HasLiveIndexPrice[MaxInstruments];
        bool HasLiveCandles[MaxInstruments];
        bool HasLiveTrades[MaxInstruments];
        bool HasLiveSwapAux[MaxInstruments];
        bool OfflineFallbackActive;
        u64 LastTradeId[MaxInstruments];
        u64 LastTradeTsMs[MaxInstruments];
        u64 LastPriceTsMs[MaxInstruments];
        u64 LastWsTradeUs[MaxInstruments];
        u64 LastMomUpdateUs[MaxInstruments];
        f64 MomBuyVol[MaxInstruments];
        f64 MomSellVol[MaxInstruments];
        u64 LastFastPollUs;
        u64 LastCandlePollUs;
        u32 LastPolledInst;
        u32 LastPolledBar;
    };

    struct HistoryFetchContext
    {
        EngineState* Engine;
        Http::RequestId ReqId;
        u32 InstIndex;
        u32 BarIndex;
        SChar InstId[32];
        u64 AfterTsMs;
        bool TriedArchiveEndpoint;
    };

    enum class WsEventKind : u8
    {
        Ticker = 0,
        MarkPrice = 1,
        IndexPrice = 2,
        FundingRate = 3,
        OpenInterest = 4,
        Candle = 5,
        Trade = 6,
        BboQuote = 7,
    };

    struct WsEvent
    {
        WsEventKind Kind;
        bool IsSwap;
        bool HasAux2;
        SChar InstId[32];
        SChar BarName[8];
        u64 TsMs;

        union
        {
            struct
            {
                f64 Last;
                f64 Open24h;
                f64 High24h;
                f64 Low24h;
                f64 Vol24hRaw;
                f64 VolCcy24hRaw;
                f64 AskPx;
                f64 AskRawSz;
                f64 BidPx;
                f64 BidRawSz;
            } Ticker;

            struct
            {
                f64 AskPx;
                f64 AskRawSz;
                f64 BidPx;
                f64 BidRawSz;
            } Bbo;

            struct
            {
                f64 Price;
                f64 RawSize;
                u64 TradeId;
                OrderSide Side;
            } Trade;

            struct
            {
                f64 Val1;
                f64 Val2;
                f64 Val3;
                u64 TimeMs;
            } Aux;

            CandleBar Candle;
        };
    };

    struct ParsedRawTrade
    {
        SChar InstId[32];
        f64 Price;
        f64 RawSize;
        u64 TimestampMs;
        u64 TradeId;
        OrderSide Side;
    };

    inline constexpr u32 MaxWsSubArgs = 128;
    inline constexpr u32 MaxStagedWsEvents = 4096;

    struct WsSubArg
    {
        char Channel[24];
        char InstId[32];
    };

    struct WsSubSet
    {
        WsSubArg Args[MaxWsSubArgs];
        u32 Count;
    };

    struct WsBridgeState
    {
        SArena* StateArena;
        u32 StateRefs;
        EngineState* Engine;
        EventQueue::Queue* UiQueue;
        u32 StopRequested;
        u32 WakePending;
        u32 StatusChanged;
        u32 BookResyncRequested;
        u32 BookRestRefreshNeeded;
        u32 StagedBookDirty;
        u32 HasAuthoritativeWsBook;

        SLock QueueLock;
        u32 QueueHead;
        u32 QueueTail;
        WsEvent Queue[MaxStagedWsEvents];

        SLock L2BookLock;
        L2BookTable L2Book;
        BboOverlay Bbo;
        MergedL2Snapshot StagedBook;

        SLock SubLock;
        u32 DesiredGen;
        WsSubSet DesiredPub;
        WsSubSet DesiredBiz;
        WsSubSet CachedDesiredPub;
        WsSubSet CachedDesiredBiz;
        SEvent ControlWakeEvent;

        WsPlatformState* Platform;
    };

    enum class CliExecStatus : u8
    {
        Ok = 0,
        NotInstalled,
        SpawnFailed,
        Canceled,
        TimedOut,
        NonZeroExit,
        InvalidJson
    };

    struct CliExecResult
    {
        CliExecStatus Status;
        u32 ExitCode;
        SChar ErrorSummary[128];
    };

    struct CliProcControl
    {
        u32 CancelRequested;
        SLock ProcLock;
        void* ActiveJobObj;
        void* ActiveProcHandle;
    };

    struct OkxAccountParseMeta
    {
        f64 UnvaluedFundingQty[MaxRealBalances];
        u32 PosNeedsCtValMask;
        bool GotValuationTotal;
        bool GotFundingValuation;
        bool GotTradingBalance;
        bool GotFundingBalance;
    };

    static_assert(std::is_trivially_destructible_v<MarketPollContext>, "MarketPollContext must remain POD");
    static_assert(std::is_trivially_destructible_v<HistoryFetchContext>, "HistoryFetchContext must remain POD");
    static_assert(std::is_trivially_destructible_v<WsEvent>, "WsEvent must remain POD");
    static_assert(std::is_trivially_destructible_v<ParsedRawTrade>, "ParsedRawTrade must remain POD");
    static_assert(std::is_trivially_destructible_v<WsBridgeState>, "WsBridgeState must remain POD");
    static_assert(std::is_trivially_destructible_v<CliExecResult>, "CliExecResult must remain POD");
    static_assert(std::is_trivially_destructible_v<CliProcControl>, "CliProcControl must remain POD");
    static_assert(std::is_trivially_destructible_v<OkxAccountParseMeta>, "OkxAccountParseMeta must remain POD");

    inline f64 MaxF64(f64 a, f64 b)
    {
        return a > b ? a : b;
    }
    inline f64 MinF64(f64 a, f64 b)
    {
        return a < b ? a : b;
    }
    inline const SChar* OkxRestBaseUrl(OkxSite site)
    {
        switch (site)
        {
        case OkxSite::Eea:
            return S("https://my.okx.com");
        case OkxSite::Us:
            return S("https://app.okx.com");
        case OkxSite::Tr:
            return S("https://tr.okx.com");
        case OkxSite::Global:
        default:
            return S("https://www.okx.com");
        }
    }

    // okx_parser.cpp — pure JSON primitives, market/book/candle/trade & WebSocket parsers (zero OS headers)
    f64 ParseJsonNumberFlexible(const Json::Value* v, f64 fallback = 0.0);
    bool TryParseJsonNumberFlexible(const Json::Value* v, f64* outValue);
    u64 ParseJsonU64Flexible(const Json::Value* v, u64 fallback = 0);
    u64 BarIntervalDurationMs(u32 barIndex);
    bool StartsWithAscii(const SChar* str, const char* prefix);
    bool EndsWithIgnoreCaseAscii(const SChar* str, const SChar* suffix);
    void ExtractBaseBeforeDash(const SChar* instId, SChar* outBase, u32 outCap);
    const Json::Value* UnwrapOkxData(const Json::Value* root);
    void ParseUtf8HttpBody(Http::Response* resp, Json::Value* outRoot, bool* outOk);
    void AppendAscii(char* dst, u32 cap, u32* ioLen, const char* src);
    void CopySCharToSafeAscii(const SChar* src, char* dst, u32 cap);
    void ParseJsonBookSideSorted(const Json::Value* sideArr, bool ascending, f64* outPx, f64* outRawSz, u32 maxLevels, u32* outCount);
    bool ParseOkxTradeObject(const Json::Value* item, const SChar* fallbackInstId, ParsedRawTrade* outTrade);
    bool ParseOkxCandleRow(const Json::Value* row, bool isSwap, f64 ctVal, CandleBar* outBar, bool* outUsedBaseVol = nullptr);
    void ResetWsL2Book(WsBridgeState* ws);
    void ParseAndStageWsMessage(WsBridgeState* ws, SArena* scratchArena, const char* utf8, u32 utf8Len);

    // okx_parser_account.cpp — read-only OKX account, balance, position, fee & snapshot enrichment parsers (zero OS headers)
    void ParseOkxAuthStatusJson(const Json::Value* authVal, OkxRealSnapshot* snap);
    void ParseOkxBalanceAllJson(const Json::Value* balAll, OkxRealSnapshot* snap, OkxAccountParseMeta* meta);
    void ParseOkxRestAssetValuationJson(const Json::Value* valJson, OkxRealSnapshot* snap, OkxAccountParseMeta* meta);
    void ParseOkxRestTradingBalanceJson(const Json::Value* trJson, OkxRealSnapshot* snap, OkxAccountParseMeta* meta);
    void ParseOkxRestFundingBalancesJson(const Json::Value* fdJson, OkxRealSnapshot* snap, OkxAccountParseMeta* meta);
    void ParseOkxPositionsJson(const Json::Value* posJson, OkxRealSnapshot* snap, OkxAccountParseMeta* meta);
    void ParseOkxSwapFeesJson(const Json::Value* feeSwapJson, OkxRealSnapshot* snap);
    void ParseOkxSpotFeesJson(const Json::Value* feeSpotJson, OkxRealSnapshot* snap);
    void EnrichOkxSnapshotFromMarket(const EngineState* eng, OkxRealSnapshot* snap, const OkxAccountParseMeta& meta);
    void FinalizeOkxSnapshotStatus(OkxRealSnapshot* snap, UiLang lang);

    // okx_bridge.cpp — subscription sets, WS ring buffer, coalesced book drain, monotonic clock & UI wake coordination
    bool SubArgEquals(const WsSubArg& a, const WsSubArg& b);
    bool SubSetContains(const WsSubSet& set, const WsSubArg& arg);
    bool SubSetEquals(const WsSubSet& a, const WsSubSet& b);
    void BuildDesiredSubscriptions(const EngineState* eng, WsSubSet* outPub, WsSubSet* outBiz);
    void RetainWsBridgeState(WsBridgeState* ws);
    void ReleaseWsBridgeState(WsBridgeState* ws);
    void NotifyWsUiThread(WsBridgeState* ws);
    void EnqueueWsEvent(WsBridgeState* ws, const WsEvent& ev);
    void NoteLiveMarketTimestampMs(EngineState* eng, u64 tsMs);
    u64 GetMaxLiveMarketTimestampMs();
    u64 EffectiveMarketNowSec(u64 fallbackFrameTimeUs);
    void NoteLiveAccountSyncAttempt(u64 attemptTimeUs);
    void ResetLiveAutoSyncState();
    bool WsHasLiveBookForInst(const SChar* instId);

    // okx_cli_proc_win32.cpp — Win32 Job Object read-only OKX CLI subprocess runner & browser URL launcher
    bool IsStrictlyReadOnlyOkxArgs(const SChar* args);
    bool IsCliProcCanceled(const CliProcControl* proc);
    void TerminateActiveCliJobTree(CliProcControl* proc);
    bool RunOkxReadOnlyJson(CliProcControl* proc, SArena* arena, const SChar* subArgs, Json::Value* outVal, CliExecResult* outExec,
                            u32 timeoutMs);
    void PlatformOpenUrlInBrowser(const SChar* url);

    // okx_cli_win32.cpp — OKX CLI read-only account sync & OAuth manual device-flow state machine
    void CliInitialize(SArena* permanentArena, EngineState* eng);
    void CliBeginShutdownCancel();
    void CliFinishShutdown();
    void CliRequestReadOnlySync(EngineState* eng, bool isAutoRefresh = false);
    bool CliIsSyncInFlight();
    void CliStartOAuthLogin(EngineState* eng, OkxSite site);
    bool CliIsOAuthInFlight();

    // okx_api_win32.cpp — Win32 DPAPI + BCrypt HMAC-SHA256 + WinHTTP read-only OKX API Key client
    void ApiInitialize(SArena* permanentArena, EngineState* eng);
    void ApiBeginShutdownCancel();
    void ApiFinishShutdown();
    bool ApiSaveCredentials(EngineState* eng, const SChar* apiKey, const SChar* secretKey, const SChar* passphrase);
    void ApiClearCredentials(EngineState* eng);
    void ApiRequestAccountSync(EngineState* eng, bool isAutoRefresh = false);
    bool ApiIsSyncInFlight();

    // okx_ws_win32.cpp — WinHTTP WebSocket client (/ws/v5/public + /ws/v5/business)
    void WsPlatformInitialize(SArena* stateArena, WsBridgeState* ws);
    void WsPlatformShutdown(WsBridgeState* ws);
    bool WsPlatformIsPublicConnected(const WsBridgeState* ws);
    bool WsPlatformIsBusinessConnected(const WsBridgeState* ws);

    // okx_engine_apply.cpp — shared ticker/book/trade/BBO-crossing engine mutators (zero OS headers)
    void SyncMarketPollSlot(MarketPollContext* ctx, EngineState* eng, u32 instIdx);
    void ApplyTickerToEngine(EngineState* eng, const SChar* instId, bool isSwapHint, f64 last, f64 open24, f64 high24, f64 low24,
                             f64 vol24Raw, f64 volCcy24Raw, u64 tickerTsMs, bool fromWs, bool* outTouchedSelectedCandles, f64 askPx = 0.0,
                             f64 askRawSz = 0.0, f64 bidPx = 0.0, f64 bidRawSz = 0.0);
    void ApplyTopOfBookQuoteToEngine(EngineState* eng, u32 instIdx, f64 askPx, f64 askRawSz, f64 bidPx, f64 bidRawSz, u64 updatedMs);
    void ApplyRawBookToEngine(EngineState* eng, u32 instIdx, const f64* askPx, const f64* askRawSz, u32 askCount, const f64* bidPx,
                              const f64* bidRawSz, u32 bidCount, u64 updatedMs, bool updateLastFromMid);
    void FinalizeOrderBookMetrics(EngineState* eng, u32 instIdx, u64 updatedMs, bool updateLastFromMid);
    void ApplyLiveTradeToEngine(EngineState* eng, u32 instIdx, f64 price, f64 rawSize, OrderSide side, u64 tsMs, u64 tradeId, bool fromWs,
                                bool* outTouchedCandles = nullptr);
    void ApplyBboCrossingToEngine(EngineState* eng, u32 instIdx, f64 bestBid, f64 bestAsk, u64 tsMs, bool* outTouchedCandles = nullptr);
    void ApplyWsCandleToEngine(EngineState* eng, const SChar* instId, const SChar* barName, const CandleBar& rawBar, bool isSwapRawUnits,
                               u64 frameTimeUs, bool* outTouchedCandles, u32* outTouchedInstIdx);

    // okx_rest_market.cpp — public OKX REST tickers, 50-level orderbook, trades, funding/OI & catalog polling
    void RestInitialize(SArena* permanentArena, EngineState* eng);
    void RestShutdown();
    MarketPollContext* GetMarketPollContext();
    HistoryFetchContext* GetHistoryFetchContext();
    void RestRequestCatalogRefresh(EngineState* eng);
    void RestRequestMarketRefresh(EngineState* eng, bool includeCandles);
    void RestRequestSelectedBook(EngineState* eng);
    bool RestIsMarketPollInFlight();

    // okx_rest_candles.cpp — 300-bar REST snapshot & 8192-bar history pagination
    void StartCandleSnapshotRequest(MarketPollContext* ctx, EngineState* eng, const InstrumentSpec& spec);
    void RestRequestMoreHistory(EngineState* eng, u32 instIdx);
    void RestOnBarChanged(EngineState* eng);

    // okx_candle_cache.cpp — 6-timeframe hot LRU pyramid cache, async .obk disk vault & background warmup
    void CandleCacheInitialize(SArena* permanentArena, EngineState* eng);
    void CandleCacheShutdown(EngineState* eng);
    bool CandleCacheActivateSelection(EngineState* eng);
    void CandleCacheOnLiveTick(EngineState* eng, u32 instIdx, f64 price, f64 baseVolDelta, u64 tsMs);
    void CandleCacheOnRestBars(EngineState* eng, u32 instIdx, u32 barIdx, const CandleBar* incoming, u32 inCount, bool isSnapshot,
                               bool exhausted, u64 nowUs);
    bool CandleCacheOnWsBar(EngineState* eng, const SChar* instId, u32 barIdx, const CandleBar& bar, bool isSwapRawUnits, bool freshWsTrade,
                            bool* outTouchedSelected);
    bool CandleCacheIsSeriesAuthoritative(const SChar* instId, u32 barIdx);
    void CandleCacheTick(EngineState* eng, u64 frameTimeUs);
} // namespace Trade::Bridge::Detail
