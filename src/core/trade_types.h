#pragma once
#include "loopui/loopui.h"
#include <cmath>

namespace Trade
{
    inline constexpr u32 MaxInstruments = 64;
    inline constexpr u32 MaxCandles = 8192;
    inline constexpr u32 MaxBarIntervals = 6;
    inline constexpr u32 MaxCatalogItems = 2048;
    inline constexpr u32 MaxBookLevels = 50;
    inline constexpr u32 MaxPositions = 24;
    inline constexpr u32 MaxOrders = 128;
    inline constexpr u32 MaxFills = 256;
    inline constexpr u32 MaxLedgerSymbolStats = 64;
    inline constexpr u32 MaxDepletedLevels = 16;
    inline constexpr u32 MaxToastSlots = 8;
    inline constexpr u32 MaxRealBalances = 32;
    inline constexpr u32 MaxRealPositions = 24;
    inline constexpr u32 MaxEquitySamples = 96;
    inline constexpr u32 MaxRecentTrades = 48;
    inline constexpr u32 MaxAnalyticsSymbols = 16;
    inline constexpr u32 MaxSubIndicators = 10;
    inline constexpr u32 DefaultSubIndicatorMask = (1u << 0) | (1u << 1);
    inline constexpr u32 AllSubIndicatorsMask = (1u << MaxSubIndicators) - 1u;

    inline constexpr i64 kDisplayUtcOffsetSec = 8LL * 3600LL;
    inline constexpr i64 kDisplayUtcOffsetMs = kDisplayUtcOffsetSec * 1000LL;

    inline constexpr u64 BarDurationMs(i32 barIdx)
    {
        switch (barIdx)
        {
        case 0:
            return 60000ull;
        case 1:
            return 300000ull;
        case 2:
            return 900000ull;
        case 3:
            return 3600000ull;
        case 4:
            return 14400000ull;
        case 5:
            return 86400000ull;
        default:
            return 900000ull;
        }
    }

    inline i32 BarIndexFromName(const SChar* name)
    {
        if (!name || !name[0]) return -1;
        if (SStr_CompareIgnoreCaseAscii(name, S("1m")) == 0) return 0;
        if (SStr_CompareIgnoreCaseAscii(name, S("5m")) == 0) return 1;
        if (SStr_CompareIgnoreCaseAscii(name, S("15m")) == 0) return 2;
        if (SStr_CompareIgnoreCaseAscii(name, S("1H")) == 0) return 3;
        if (SStr_CompareIgnoreCaseAscii(name, S("4H")) == 0) return 4;
        if (SStr_CompareIgnoreCaseAscii(name, S("1D")) == 0) return 5;
        return -1;
    }

    enum class InstType : u8
    {
        Spot = 0,
        Swap = 1,
    };

    enum class OrderSide : u8
    {
        Buy = 0,
        Sell = 1,
    };

    enum class PosSide : u8
    {
        Long = 0,
        Short = 1,
    };

    enum class OrderType : u8
    {
        Market = 0,
        Limit = 1,
    };

    enum class OrderStatus : u8
    {
        Open = 0,
        Filled = 1,
        Cancelled = 2,
    };

    enum class OrderSource : u8
    {
        Manual = 0,
        TpSl = 1,
        Liquidation = 2,
        Funding = 3,
    };

    enum class TimeInForce : u8
    {
        GTC = 0,
        IOC = 1,
        FOK = 2,
    };

    enum class TriggerPriceBasis : u8
    {
        Last = 0,
        Mark = 1,
    };

    enum class TradingMode : u8
    {
        Sim = 0,  // Local paper trading with user-configurable virtual capital
        Live = 1, // Connected OKX live account mode
    };

    enum class UiLang : u8
    {
        ZhCN = 0, // Simplified Chinese (default)
        EnUS = 1, // English
    };

    enum class StreamMode : u8
    {
        OfflineSim = 0,
        RestPolling = 1,
        WebSocketLive = 2,
    };

    enum class InstCategory : u8
    {
        Crypto = 0,
        UsStock = 3,
        Metals = 4,
        Commodity = 5,
        Forex = 6,
        Bonds = 7,
    };

    enum class OkxAuthMode : u8
    {
        ApiKey = 0,   // In-app OKX Read-Only API Key (non-expiring, DPAPI encrypted)
        CliOAuth = 1, // Local okx CLI OAuth device flow (browser login)
    };

    enum class OkxSite : u8
    {
        Global = 0, // www.okx.com
        Eea = 1,    // my.okx.com
        Us = 2,     // app.okx.com
        Tr = 3,     // tr.okx.com
    };

    enum class SubIndicatorId : u8
    {
        Vol = 0,  // Volume + MA5/MA20
        Macd = 1, // MACD(12,26,9)
        Rsi = 2,  // RSI(6,14,24)
        Kdj = 3,  // KDJ(9,3,3)
        Atr = 4,  // ATR(14)
        Obv = 5,  // OBV + MA20
        Cci = 6,  // CCI(20)
        Wr = 7,   // Williams %R(14)
        Cvd = 8,  // Cumulative Volume Delta + MA14
        Roc = 9,  // Rate of Change ROC(12)
        Count = 10
    };

    enum class DeckModuleId : u8
    {
        Watchlist = 0, // MOD // 01 · WATCHLIST (标的)
        Blotter = 1,   // LEDGER // 02 · EXEC_BLOTTER (持仓)
        OrderBook = 2, // BOOK // 03 · L2_DEPTH_&_TAPE (盘口深度)
        Count = 3
    };

    inline constexpr u32 MaxDeckModules = (u32)DeckModuleId::Count;
    inline constexpr u32 AllDeckModulesMask = (1u << MaxDeckModules) - 1u;
    inline constexpr u32 MaxSatelliteSlots = MaxSubIndicators + MaxDeckModules; // 13 (0..9 = SubIndicators, 10..12 = DeckModules)

    struct InstrumentSpec
    {
        SChar InstId[32];
        SChar BaseCcy[16];
        SChar QuoteCcy[12];
        InstType Type;
        InstCategory Category;
        f64 TickSize;
        f64 LotSize;
        f64 ContractVal; // Base currency per contract for SWAP (e.g. 0.01 BTC), 1.0 for SPOT
        f64 MinOrderQty; // Base currency minimum order quantity
        f64 MaxLeverage; // 1.0 for SPOT, 1.0..100.0 for SWAP
        f64 LastPrice;
        f64 Open24h;
        f64 High24h;
        f64 Low24h;
        f64 VolUsd24h;
        f64 Change24hPct;
        f64 FundingRate; // SWAP funding rate (e.g. 0.0001 = 0.01%)
        f64 MarkPrice;
        f64 VolBase24h;
        f64 IndexPrice;
        f64 NextFundingRate;
        u64 NextFundingTimeMs;
        f64 OpenInterestBase;
        f64 OpenInterestUsd;
        i8 LastTickDir;   // +1 = uptick / buy sweep, -1 = downtick / sell sweep, 0 = neutral
        f32 MomentumBps;  // Short-horizon (~1.8s EWMA) signed price velocity in basis points
        f32 TradeRateTps; // Short-horizon (~1.8s EWMA) trade arrival rate (trades/sec)
        f32 AggrBuyRatio; // Short-horizon [0..1] aggressive buy volume share (default 0.5f)
        bool IsFavorite;
        bool InWatchlist;
    };

    struct CatalogInstrument
    {
        SChar InstId[32];
        SChar BaseCcy[16];
        SChar QuoteCcy[12];
        InstType Type;
        InstCategory Category;
        f64 TickSize;
        f64 LotSize;
        f64 ContractVal;
        f64 MinOrderQty;
        f64 MaxLeverage;
        f64 LastPrice;
        f64 Change24hPct;
        f64 VolUsd24h;
    };

    struct MarketTradeItem
    {
        f64 Price;
        f64 Size; // Base currency quantity
        OrderSide Side;
        u64 TimestampMs;
    };

    struct CandleBar
    {
        u64 TimestampMs;
        f64 Open;
        f64 High;
        f64 Low;
        f64 Close;
        f64 Volume;
    };

    struct BookLevel
    {
        f64 Price;
        f64 Size;
        f64 CumSize;
    };

    struct OrderBookSnapshot
    {
        SChar InstId[32];
        BookLevel Asks[MaxBookLevels]; // Index 0 = Best Ask (lowest ask)
        u32 AskCount;
        BookLevel Bids[MaxBookLevels]; // Index 0 = Best Bid (highest bid)
        u32 BidCount;
        f64 Spread;
        f64 SpreadBps;
        f64 ImbalancePct; // -100 (all ask) .. +100 (all bid)
        u64 UpdatedMs;
    };

    struct TechnicalSnapshot
    {
        f64 Ema9;
        f64 Ema21;
        f64 Rsi14;
        f64 Atr14;
        f64 Vwap;
        f64 PeriodHigh;
        f64 PeriodLow;
    };

    struct RealAssetItem
    {
        SChar Ccy[16];
        f64 TotalBal;
        f64 AvailBal;
        f64 FrozenBal;
        f64 UsdValue;
    };

    struct RealPositionItem
    {
        SChar InstId[32];
        InstType Type;
        PosSide Side;
        f64 Quantity; // Base qty (converted via ctVal if SWAP)
        f64 AvgEntry;
        f64 MarkPrice;
        f64 UnrealizedPnl;
        f64 Leverage;
        f64 MarginUsed;
    };

    struct OkxRealSnapshot
    {
        bool Synced;
        bool CliLoggedIn;
        bool ApiConnected;
        bool HasSavedApiCreds;
        bool OAuthLoginPending;
        u64 LastSyncEpochSec;
        f64 TotalValuationUsdt;
        f64 TradingEquityUsdt;
        f64 FundingTotalUsdt;
        f64 SpotMakerFee; // e.g. 0.0008
        f64 SpotTakerFee; // e.g. 0.0010
        f64 SwapMakerFee; // e.g. 0.0002
        f64 SwapTakerFee; // e.g. 0.0005
        RealAssetItem Balances[MaxRealBalances];
        u32 BalanceCount;
        RealPositionItem Positions[MaxRealPositions];
        u32 PositionCount;
        SChar ApiKeyHint[28];
        SChar OAuthUrl[256];
        SChar OAuthCode[32];
        u32 OAuthExpiresSec;
        SChar StatusNote[160];
    };

    struct PaperPosition
    {
        u64 Id;
        SChar InstId[32];
        InstType Type;
        PosSide Side;
        f64 Quantity; // Base asset amount (e.g. 0.25 BTC)
        f64 AvgEntry;
        f64 MarkPrice;
        f64 Leverage; // 1.0 for SPOT, 1..20 for SWAP
        f64 MarginUsed;
        f64 UnrealizedPnl;
        f64 UnrealizedRoePct;
        f64 EstLiqPrice;
        f64 TpPrice; // 0 = none
        f64 SlPrice; // 0 = none
        TriggerPriceBasis TpSlBasis;
        f64 UnamortizedOpenFee;
    };

    struct PaperOrder
    {
        u64 OrderId;
        SChar InstId[32];
        InstType Type;
        OrderSide Side;
        OrderType OrdType;
        OrderStatus Status;
        OrderSource Source;
        TimeInForce Tif;
        TriggerPriceBasis TriggerBasis; // Basis for conditional IsTriggerOrder
        TriggerPriceBasis TpSlBasis;    // Basis propagated to PaperPosition TP/SL on fill
        f64 Price;                      // Limit price (or reference price for Market)
        f64 Quantity;                   // Remaining open quantity for working orders; slice qty for FillHistory
        f64 InitialQuantity;            // Original submitted quantity (0 defaults to Quantity)
        f64 FilledQuantity;             // Cumulative filled quantity across partial fills
        f64 TriggerPrice;               // > 0 when IsTriggerOrder
        f64 QueueAheadQty;              // Estimated base qty ahead of this resting limit order at Price
        f64 LastObservedLevelQty;       // Last observed own-side L2 level size at Price
        f64 PendingTradeFillQty;        // Intra-batch trade-through / queue-drained fill qty accumulated from live trades
        f64 FilledPrice;
        f64 FeeUsdt;
        f64 RealizedPnl;
        f64 Leverage;
        f64 TpPrice;
        f64 SlPrice;
        bool ReduceOnly;
        bool PostOnly;
        bool IsTriggerOrder; // true = untriggered Stop-Market / Stop-Limit order (LockedCash == 0 until triggered)
        bool TriggerAbove;   // true = triggers when basis >= TriggerPrice; false = basis <= TriggerPrice
        u64 CreatedSec;
        u64 FilledTsMs;
        f64 LockedCash;
    };

    struct SymbolPnlStat
    {
        SChar InstId[32];
        u32 TradeCount;
        u32 WinCount;
        f64 RealizedPnlUsdt;
        f64 FeesUsdt;
    };

    struct DepletedPriceLevel
    {
        f64 Price;
        f64 ConsumedQty;
        u64 ConsumedTsMs;
    };

    struct BookDepletionOverlay
    {
        DepletedPriceLevel Asks[MaxDepletedLevels];
        u32 AskCount;
        DepletedPriceLevel Bids[MaxDepletedLevels];
        u32 BidCount;
    };

    struct IntraBatchEnvelope
    {
        bool HasPrice;
        bool HasMark;
        bool HasAsk;
        bool HasBid;
        f64 MinLastPx;
        f64 MaxLastPx;
        f64 MinMarkPx;
        f64 MaxMarkPx;
        f64 MinAskPx;
        f64 MinAskAvailSz;
        f64 MaxBidPx;
        f64 MaxBidAvailSz;
    };

    struct EngineToastItem
    {
        u32 Seq;
        u8 Kind;
        SChar Title[80];
        SChar Message[180];
    };

    struct PaperLedger
    {
        SChar Name[32];
        f64 InitialEquityUsdt;
        f64 CashUsdt; // Free/available USDT balance
        f64 RealizedPnlUsdt;
        f64 TotalFeesUsdt;
        f64 CumulativeFundingUsdt;
        f64 GrossProfitUsdt;
        f64 GrossLossUsdt;
        f64 PeakEquityUsdt;
        f64 MaxDrawdownPct;
        u32 WinningTrades;
        u32 ClosedTrades;
        u64 NextOrderId;
        u64 NextPositionId;
        u64 TableRevision;

        PaperPosition Positions[MaxPositions];
        u32 PositionCount;

        PaperOrder OpenOrders[MaxOrders];
        u32 OpenOrderCount;

        PaperOrder FillHistory[MaxFills];
        u32 FillCount;

        SymbolPnlStat SymbolStats[MaxLedgerSymbolStats];
        u32 SymbolStatCount;

        f64 EquityCurve[MaxEquitySamples];
        f64 BaselineCurve[MaxEquitySamples];
        u32 CurveCount;

        // Computed each tick
        f64 TotalMarginUsed;
        f64 TotalSpotValue;
        f64 TotalUnrealizedPnl;
        f64 TotalEquityUsdt;
    };

    struct PendingConfirmOrder
    {
        bool Active;
        SChar InstId[32];
        InstType Type;
        OrderSide Side;
        OrderType OrdType;
        OrderSource Source;
        TimeInForce Tif;
        TriggerPriceBasis TriggerBasis;
        TriggerPriceBasis TpSlBasis;
        f64 Price;
        f64 TriggerPrice;
        f64 Quantity;
        f64 Leverage;
        f64 TpPrice;
        f64 SlPrice;
        bool ReduceOnly;
        bool PostOnly;
        bool IsTriggerOrder;
        f64 EstNotional;
        f64 EstMargin;
        f64 EstFee;
    };

    struct LedgerAnalytics
    {
        f64 NetRealizedPnlUsdt;
        f64 TotalReturnPct;
        f64 WinRatePct;
        f64 ProfitFactor;
        f64 MaxDrawdownPct;
        f64 AvgWinUsdt;
        f64 AvgLossUsdt;
        f64 TotalFeesUsdt;
        f64 CumulativeFundingUsdt;
        u32 ClosedTrades;
        u32 WinningTrades;
        u32 LosingTrades;
        SymbolPnlStat BySymbol[MaxAnalyticsSymbols];
        u32 SymbolCount;
    };

    struct WindowPlacementState
    {
        bool HasSaved;
        bool Maximized;
        i32 X;
        i32 Y;
        i32 Width;
        i32 Height;
    };

    struct UiPreferences
    {
        bool ShowRightOrderRail;              // Default false: right order panel hidden, chart-direct order entry active
        bool UseConfirmBand;                  // Default true: show confirmation bar before executing side-ticket order
        bool UseChartOrderConfirm;            // Default false: show confirmation bar before executing chart quick order
        bool ShowExtremes;                    // Default true: annotate visible K-line high/low prices
        bool ShowPositionLines;               // Default true: draw active entry, open limit & TP/SL lines on chart
        bool ShowCrosshair;                   // Default true: show cursor crosshair & hover OHLC card
        bool ShowFillMarkers;                 // Default true: draw historical simulated fill markers on chart candles
        bool ShowEma;                         // Default true: EMA 9/21/55 main-chart overlay
        bool ShowMa;                          // Default false: MA 20/60/120 main-chart overlay
        bool ShowBoll;                        // Default false: Bollinger Bands main-chart overlay
        bool ShowVwap;                        // Default false: cumulative VWAP main-chart overlay
        bool ShowSar;                         // Default false: Parabolic SAR main-chart overlay
        bool ShowSubVol;                      // Default true: Volume sub-pane (synced with bit 0)
        bool ShowSubMacd;                     // Default true: MACD sub-pane (synced with bit 1)
        bool ShowSubRsi;                      // Default false: RSI sub-pane (synced with bit 2)
        bool ShowSubKdj;                      // Default false: KDJ sub-pane (synced with bit 3)
        bool ShowSubAtr;                      // Default false: ATR sub-pane (synced with bit 4)
        bool MagneticWindowSnap;              // Default true: magnetic 0px-gap edge snapping & glued follow for detached indicator windows
        bool ShowPopoutButtons;               // Default false: hide top-right [↗] quick pop-out buttons; drag headers directly to float
        bool UseBundledFonts;                 // Default false: Argus-grade Windows ClearType stack; true = bundled HarmonyOS/Noto fonts
        u8 PrimaryChartMode;                  // Default 1 (HollowCandle): 0=Candle..5=Baseline
        u8 DetachedDeckMask;                  // Default 0u: bits 0..2 (Watchlist, Blotter, OrderBook) detached into native OS windows
        u32 SubIndicatorActiveMask;           // Bits 0..9 active sub-chart indicators (default VOL | MACD)
        u32 DetachedIndicatorMask;            // Bits 0..9 active indicators detached into native OS windows
        f32 SubPaneWeights[MaxSubIndicators]; // Relative sub-pane height weights [0.35f..3.0f]
        f32 ChartDeckRatio;                   // Vertical fraction [0.42f..0.80f] allocated to Top Full-Width Chart Stage (default 0.60f)
        f64 SimInitialUsdt;                   // Default 100000.0; user-configurable arbitrary simulation capital
        OkxAuthMode AuthMode;                 // ApiKey (non-expiring read-only) or CliOAuth
        OkxSite Site;                         // OKX regional endpoint (global / eea / us / tr)
        TriggerPriceBasis DefaultTpSlBasis;   // Default Last (0) or Mark (1)
        WindowPlacementState Window;
        WindowPlacementState IndicatorWindows[MaxSubIndicators];
        WindowPlacementState DeckWindows[MaxDeckModules];

        u32 LegacyLow5SubMask() const noexcept
        {
            return (ShowSubVol ? (1u << 0) : 0u) | (ShowSubMacd ? (1u << 1) : 0u) | (ShowSubRsi ? (1u << 2) : 0u) |
                   (ShowSubKdj ? (1u << 3) : 0u) | (ShowSubAtr ? (1u << 4) : 0u);
        }

        void SyncLegacySubBoolsFromMask() noexcept
        {
            SubIndicatorActiveMask &= AllSubIndicatorsMask;
            DetachedIndicatorMask &= SubIndicatorActiveMask;
            ShowSubVol = (SubIndicatorActiveMask & (1u << 0)) != 0;
            ShowSubMacd = (SubIndicatorActiveMask & (1u << 1)) != 0;
            ShowSubRsi = (SubIndicatorActiveMask & (1u << 2)) != 0;
            ShowSubKdj = (SubIndicatorActiveMask & (1u << 3)) != 0;
            ShowSubAtr = (SubIndicatorActiveMask & (1u << 4)) != 0;
        }

        void SyncSubMaskFromLegacyBools() noexcept
        {
            SubIndicatorActiveMask = ((SubIndicatorActiveMask & ~0x1Fu) | LegacyLow5SubMask()) & AllSubIndicatorsMask;
            DetachedIndicatorMask &= SubIndicatorActiveMask;
        }

        bool IsSubActive(u32 idx) const noexcept { return idx < MaxSubIndicators && ((SubIndicatorActiveMask & (1u << idx)) != 0); }
        bool IsSubActive(SubIndicatorId id) const noexcept { return IsSubActive((u32)id); }

        void SetSubActive(u32 idx, bool on) noexcept
        {
            if (idx >= MaxSubIndicators) return;
            if (on)
            {
                SubIndicatorActiveMask |= (1u << idx);
            }
            else
            {
                SubIndicatorActiveMask &= ~(1u << idx);
                DetachedIndicatorMask &= ~(1u << idx);
            }
            SyncLegacySubBoolsFromMask();
        }
        void SetSubActive(SubIndicatorId id, bool on) noexcept { SetSubActive((u32)id, on); }

        bool IsSubDetached(u32 idx) const noexcept
        {
            return idx < MaxSubIndicators && ((SubIndicatorActiveMask & (1u << idx)) != 0) && ((DetachedIndicatorMask & (1u << idx)) != 0);
        }
        bool IsSubDetached(SubIndicatorId id) const noexcept { return IsSubDetached((u32)id); }

        void SetSubDetached(u32 idx, bool det) noexcept
        {
            if (idx >= MaxSubIndicators) return;
            if (det)
            {
                SubIndicatorActiveMask |= (1u << idx);
                DetachedIndicatorMask |= (1u << idx);
                SyncLegacySubBoolsFromMask();
            }
            else
            {
                DetachedIndicatorMask &= ~(1u << idx);
            }
        }
        void SetSubDetached(SubIndicatorId id, bool det) noexcept { SetSubDetached((u32)id, det); }

        bool IsDeckDetached(u32 idx) const noexcept { return idx < MaxDeckModules && ((DetachedDeckMask & (1u << idx)) != 0u); }
        bool IsDeckDetached(DeckModuleId id) const noexcept { return IsDeckDetached((u32)id); }

        void SetDeckDetached(u32 idx, bool det) noexcept
        {
            if (idx >= MaxDeckModules) return;
            if (det)
                DetachedDeckMask = (u8)((DetachedDeckMask | (1u << idx)) & AllDeckModulesMask);
            else
                DetachedDeckMask = (u8)(DetachedDeckMask & ~(1u << idx));
        }
        void SetDeckDetached(DeckModuleId id, bool det) noexcept { SetDeckDetached((u32)id, det); }

        bool HasAnyDetachedWindow() const noexcept
        {
            return (DetachedIndicatorMask & SubIndicatorActiveMask) != 0u || (DetachedDeckMask & AllDeckModulesMask) != 0u;
        }
    };

    using UserPrefs = UiPreferences;

    static_assert(__is_trivially_destructible(InstrumentSpec), "InstrumentSpec must stay trivially destructible");
    static_assert(__is_trivially_destructible(CatalogInstrument), "CatalogInstrument must stay trivially destructible");
    static_assert(__is_trivially_destructible(MarketTradeItem), "MarketTradeItem must stay trivially destructible");
    static_assert(__is_trivially_destructible(CandleBar), "CandleBar must stay trivially destructible");
    static_assert(__is_trivially_destructible(OrderBookSnapshot), "OrderBookSnapshot must stay trivially destructible");
    static_assert(__is_trivially_destructible(TechnicalSnapshot), "TechnicalSnapshot must stay trivially destructible");
    static_assert(__is_trivially_destructible(OkxRealSnapshot), "OkxRealSnapshot must stay trivially destructible");
    static_assert(__is_trivially_destructible(PaperPosition), "PaperPosition must stay trivially destructible");
    static_assert(__is_trivially_destructible(PaperOrder), "PaperOrder must stay trivially destructible");
    static_assert(__is_trivially_destructible(PaperLedger), "PaperLedger must stay trivially destructible");
    static_assert(__is_trivially_destructible(PendingConfirmOrder), "PendingConfirmOrder must stay trivially destructible");
    static_assert(__is_trivially_destructible(SymbolPnlStat), "SymbolPnlStat must stay trivially destructible");
    static_assert(__is_trivially_destructible(DepletedPriceLevel), "DepletedPriceLevel must stay trivially destructible");
    static_assert(__is_trivially_destructible(BookDepletionOverlay), "BookDepletionOverlay must stay trivially destructible");
    static_assert(__is_trivially_destructible(IntraBatchEnvelope), "IntraBatchEnvelope must stay trivially destructible");
    static_assert(__is_trivially_destructible(EngineToastItem), "EngineToastItem must stay trivially destructible");
    static_assert(__is_trivially_destructible(LedgerAnalytics), "LedgerAnalytics must stay trivially destructible");
    static_assert(__is_trivially_destructible(WindowPlacementState), "WindowPlacementState must stay trivially destructible");
    static_assert(__is_trivially_destructible(UiPreferences), "UiPreferences must stay trivially destructible");
    static_assert(__is_trivially_destructible(UserPrefs), "UserPrefs must stay trivially destructible");

    // Price formatting helper tailored to tick precision (including micro-priced tokens like PEPE)
    inline void FormatPrice(SChar* out, u32 cap, f64 price, f64 tickSize = 0.0)
    {
        if (!out || cap == 0) return;
        if (!std::isfinite(price))
        {
            SStr_Copy(out, cap, S("--"));
            return;
        }

        u32 dec = 2;
        if (std::isfinite(tickSize) && tickSize > 0.0)
        {
            dec = 0;
            f64 scaled = tickSize;
            while (dec < 8 && (scaled < 0.999999 || std::fabs(scaled - std::round(scaled)) > 1e-4))
            {
                scaled *= 10.0;
                dec++;
            }
        }
        else
        {
            const f64 ap = std::fabs(price);
            if (ap >= 100.0)
                dec = 2;
            else if (ap >= 1.0)
                dec = 4;
            else if (ap >= 0.005)
                dec = 6;
            else
                dec = 8;
        }

        static constexpr f64 c_halfLsb[9] = {0.5, 0.05, 0.005, 0.0005, 0.00005, 0.000005, 0.0000005, 0.00000005, 0.000000005};
        if (std::fabs(price) < c_halfLsb[dec]) price = 0.0;

        switch (dec)
        {
        case 0:
            SStr_Format(out, cap, S("%.0f"), price);
            break;
        case 1:
            SStr_Format(out, cap, S("%.1f"), price);
            break;
        case 2:
            SStr_Format(out, cap, S("%.2f"), price);
            break;
        case 3:
            SStr_Format(out, cap, S("%.3f"), price);
            break;
        case 4:
            SStr_Format(out, cap, S("%.4f"), price);
            break;
        case 5:
            SStr_Format(out, cap, S("%.5f"), price);
            break;
        case 6:
            SStr_Format(out, cap, S("%.6f"), price);
            break;
        case 7:
            SStr_Format(out, cap, S("%.7f"), price);
            break;
        default:
            SStr_Format(out, cap, S("%.8f"), price);
            break;
        }
    }

    inline void FormatSignedUsdt(SChar* out, u32 cap, f64 val)
    {
        if (!out || cap == 0) return;
        if (!std::isfinite(val))
        {
            SStr_Copy(out, cap, S("--"));
            return;
        }
        if (std::fabs(val) < 0.005) val = 0.0;
        if (val >= 0.0)
            SStr_Format(out, cap, S("+%.2f"), val);
        else
            SStr_Format(out, cap, S("%.2f"), val);
    }

    inline void FormatQty(SChar* out, u32 cap, f64 qty)
    {
        if (!out || cap == 0) return;
        if (!std::isfinite(qty))
        {
            SStr_Copy(out, cap, S("--"));
            return;
        }
        const f64 aq = std::fabs(qty);
        if (aq < 1e-8) qty = 0.0;
        if (aq >= 10000.0)
            SStr_Format(out, cap, S("%.0f"), qty);
        else if (aq >= 100.0)
            SStr_Format(out, cap, S("%.2f"), qty);
        else if (aq >= 1.0)
            SStr_Format(out, cap, S("%.4f"), qty);
        else if (aq >= 0.0001 || qty == 0.0)
            SStr_Format(out, cap, S("%.5f"), qty);
        else
            SStr_Format(out, cap, S("%.6f"), qty);
    }

    inline SString FrameText(const SChar* cstr)
    {
        return SString_FromCStr(UI::GetArena(), cstr ? cstr : S(""));
    }
} // namespace Trade
