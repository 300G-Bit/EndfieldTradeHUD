#pragma once
#include "loopui/loopui.h"

namespace Trade
{
    inline constexpr u32 MaxInstruments = 48;
    inline constexpr u32 MaxCandles = 2048;
    inline constexpr u32 MaxCatalogItems = 512;
    inline constexpr u32 MaxBookLevels = 12;
    inline constexpr u32 MaxPositions = 24;
    inline constexpr u32 MaxOrders = 128;
    inline constexpr u32 MaxFills = 128;
    inline constexpr u32 MaxRealBalances = 32;
    inline constexpr u32 MaxRealPositions = 24;
    inline constexpr u32 MaxEquitySamples = 96;
    inline constexpr u32 MaxAiSignals = 3;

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
        AiCopilot = 1,
        TpSl = 2,
    };

    enum class LedgerKind : u8
    {
        Mirror = 0,  // Cloned/synced from read-only OKX real account + local sim overlay
        Sandbox = 1, // Pure standalone virtual capital ledger (default 100,000 USDT)
        Count = 2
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

    enum class AiProtocol : u8
    {
        OpenAiCompatible = 0,
        GeminiNative = 1,
        LocalQuantOnly = 2,
    };

    enum class SignalBias : u8
    {
        Long = 0,
        Short = 1,
        Hedge = 2,
        Neutral = 3,
    };

    struct InstrumentSpec
    {
        SChar InstId[32];
        SChar BaseCcy[12];
        SChar QuoteCcy[12];
        InstType Type;
        f64 TickSize;
        f64 LotSize;
        f64 ContractVal; // Base currency per contract for SWAP (e.g. 0.01 BTC), 1.0 for SPOT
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
        bool IsFavorite;
        bool InWatchlist;
    };

    struct CatalogInstrument
    {
        SChar InstId[32];
        SChar BaseCcy[12];
        SChar QuoteCcy[12];
        InstType Type;
        f64 TickSize;
        f64 LotSize;
        f64 ContractVal;
        f64 LastPrice;
        f64 Change24hPct;
        f64 VolUsd24h;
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
        SChar StatusNote[160];
    };

    struct PaperPosition
    {
        u64 Id;
        SChar InstId[32];
        InstType Type;
        PosSide Side;
        f64 Quantity;    // Base asset amount (e.g. 0.25 BTC)
        f64 RealBaseQty; // Portion cloned from real OKX account (for Mirror delta display)
        f64 AvgEntry;
        f64 MarkPrice;
        f64 Leverage; // 1.0 for SPOT, 1..20 for SWAP
        f64 MarginUsed;
        f64 UnrealizedPnl;
        f64 UnrealizedRoePct;
        f64 EstLiqPrice;
        f64 TpPrice; // 0 = none
        f64 SlPrice; // 0 = none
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
        f64 Price;    // Limit price (or reference price for Market)
        f64 Quantity; // Base asset quantity
        f64 FilledPrice;
        f64 FeeUsdt;
        f64 RealizedPnl;
        f64 Leverage;
        f64 TpPrice;
        f64 SlPrice;
        bool ReduceOnly;
        u64 CreatedSec;
    };

    struct PaperLedger
    {
        LedgerKind Kind;
        SChar Name[32];
        f64 InitialEquityUsdt;
        f64 CashUsdt; // Free/available USDT balance
        f64 RealizedPnlUsdt;
        f64 TotalFeesUsdt;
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
        f64 Price;
        f64 Quantity;
        f64 Leverage;
        f64 TpPrice;
        f64 SlPrice;
        bool ReduceOnly;
        f64 EstNotional;
        f64 EstMargin;
        f64 EstFee;
    };

    struct AiConfig
    {
        AiProtocol Protocol;
        SChar BaseUrl[192];
        SChar ApiKey[192];
        SChar ModelName[64];
    };

    struct AiSignalCard
    {
        bool Valid;
        SChar Title[64];
        SChar InstId[32];
        InstType Type;
        SignalBias Bias;
        OrderSide Side;
        OrderType OrdType;
        u32 ConfidencePct;
        f64 EntryPrice;
        f64 Quantity;
        f64 Leverage;
        f64 TpPrice;
        f64 SlPrice;
        f64 RiskEquityPct;
        SChar Rationale[220];
        SChar RiskNote[160];
    };

    struct AiCopilotState
    {
        bool Busy;
        SChar LastSourceLabel[64];
        SChar MarketRegime[64];
        SChar Summary[420];
        AiSignalCard Signals[MaxAiSignals];
        u32 SignalCount;
        u64 UpdatedSec;
    };

    static_assert(__is_trivially_destructible(InstrumentSpec), "InstrumentSpec must stay trivially destructible");
    static_assert(__is_trivially_destructible(CatalogInstrument), "CatalogInstrument must stay trivially destructible");
    static_assert(__is_trivially_destructible(CandleBar), "CandleBar must stay trivially destructible");
    static_assert(__is_trivially_destructible(OrderBookSnapshot), "OrderBookSnapshot must stay trivially destructible");
    static_assert(__is_trivially_destructible(TechnicalSnapshot), "TechnicalSnapshot must stay trivially destructible");
    static_assert(__is_trivially_destructible(OkxRealSnapshot), "OkxRealSnapshot must stay trivially destructible");
    static_assert(__is_trivially_destructible(PaperPosition), "PaperPosition must stay trivially destructible");
    static_assert(__is_trivially_destructible(PaperOrder), "PaperOrder must stay trivially destructible");
    static_assert(__is_trivially_destructible(PaperLedger), "PaperLedger must stay trivially destructible");
    static_assert(__is_trivially_destructible(PendingConfirmOrder), "PendingConfirmOrder must stay trivially destructible");
    static_assert(__is_trivially_destructible(AiConfig), "AiConfig must stay trivially destructible");
    static_assert(__is_trivially_destructible(AiSignalCard), "AiSignalCard must stay trivially destructible");
    static_assert(__is_trivially_destructible(AiCopilotState), "AiCopilotState must stay trivially destructible");

    // Price formatting helper tailored to tick precision (including micro-priced tokens like PEPE)
    inline void FormatPrice(SChar* out, u32 cap, f64 price, f64 tickSize = 0.01)
    {
        if (tickSize >= 0.1 || price >= 1000.0)
            SStr_Format(out, cap, S("%.2f"), price);
        else if (tickSize >= 0.001 || price >= 1.0)
            SStr_Format(out, cap, S("%.4f"), price);
        else if (tickSize >= 0.000005 || price >= 0.005)
            SStr_Format(out, cap, S("%.6f"), price);
        else
            SStr_Format(out, cap, S("%.8f"), price);
    }

    inline void FormatSignedUsdt(SChar* out, u32 cap, f64 val)
    {
        if (val >= 0.0)
            SStr_Format(out, cap, S("+%.2f"), val);
        else
            SStr_Format(out, cap, S("%.2f"), val);
    }

    inline void FormatQty(SChar* out, u32 cap, f64 qty)
    {
        if (qty >= 10000.0)
            SStr_Format(out, cap, S("%.0f"), qty);
        else if (qty >= 100.0)
            SStr_Format(out, cap, S("%.2f"), qty);
        else if (qty >= 1.0)
            SStr_Format(out, cap, S("%.4f"), qty);
        else
            SStr_Format(out, cap, S("%.5f"), qty);
    }

    inline SString FrameText(const SChar* cstr)
    {
        return SString_FromCStr(UI::GetArena(), cstr ? cstr : S(""));
    }
} // namespace Trade
