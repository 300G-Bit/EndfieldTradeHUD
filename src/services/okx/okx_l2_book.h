#pragma once
#include "core/trade_types.h"
#include <type_traits>

namespace Trade::Bridge::Detail
{
    inline constexpr u32 MaxL2BookTableLevels = 256;

    struct L2PriceLevel
    {
        f64 Price;
        f64 RawSize;
    };

    struct L2BookTable
    {
        SChar InstId[32];
        L2PriceLevel Asks[MaxL2BookTableLevels]; // Ascending: index 0 = best ask
        u32 AskCount;
        L2PriceLevel Bids[MaxL2BookTableLevels]; // Descending: index 0 = best bid
        u32 BidCount;
        i64 LastSeqId;
        u64 UpdatedTsMs;
        bool HasSnapshot;
    };

    struct BboOverlay
    {
        SChar InstId[32];
        f64 BestAskPx;
        f64 BestAskRawSz;
        f64 BestBidPx;
        f64 BestBidRawSz;
        u64 TsMs;
        bool HasAsk;
        bool HasBid;
        bool Valid;
    };

    struct MergedL2Snapshot
    {
        SChar InstId[32];
        u64 TsMs;
        f64 AskPx[MaxBookLevels];
        f64 AskRawSz[MaxBookLevels];
        u32 AskCount;
        f64 BidPx[MaxBookLevels];
        f64 BidRawSz[MaxBookLevels];
        u32 BidCount;
        f64 BestAskPx;
        f64 BestBidPx;
        bool FromBboTick;
    };

    static_assert(std::is_trivially_destructible_v<L2PriceLevel>, "L2PriceLevel must remain POD");
    static_assert(std::is_trivially_destructible_v<L2BookTable>, "L2BookTable must remain POD");
    static_assert(std::is_trivially_destructible_v<BboOverlay>, "BboOverlay must remain POD");
    static_assert(std::is_trivially_destructible_v<MergedL2Snapshot>, "MergedL2Snapshot must remain POD");

    void ResetL2BookTable(L2BookTable* tbl);
    void ResetBboOverlay(BboOverlay* bbo);
    void UpsertL2BookSide(L2PriceLevel* levels, u32 maxLevels, u32* ioCount, bool ascending, f64 px, f64 rawSz);
    void PruneCrossedL2Levels(L2PriceLevel* levels, u32* ioCount, f64 boundaryPx, bool isAskSide);

    // Mutates authoritative L2BookTable ONLY from seqId-tracked `books` / `books5` messages.
    bool ApplyAuthoritativeBooksDelta(L2BookTable* tbl, BboOverlay* bbo, const SChar* instId, bool isUpdate, bool hasSeq, i64 seqId,
                                      bool hasPrevSeq, i64 prevSeqId, u64 tsMs, const L2PriceLevel* askDelta, u32 askDeltaCount,
                                      const L2PriceLevel* bidDelta, u32 bidDeltaCount, bool* outNeedResync);

    // Records 10ms `bbo-tbt` top-of-book overlay WITHOUT mutating the authoritative L2BookTable.
    bool ApplyBboTickOverlay(const L2BookTable* tbl, BboOverlay* bbo, const SChar* instId, u64 tsMs, bool hasAsk, f64 askPx, f64 askRawSz,
                             bool hasBid, f64 bidPx, f64 bidRawSz);

    // Produces a lossless 50-level read-only merged snapshot (fresh 10ms BBO overlaid atop untouched L2BookTable).
    bool SynthesizeMergedL2Book(const L2BookTable& tbl, const BboOverlay& bbo, MergedL2Snapshot* out);
} // namespace Trade::Bridge::Detail
