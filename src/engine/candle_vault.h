#pragma once
#include "core/trade_types.h"

namespace Trade
{
    inline constexpr u32 kCandleVaultMagic = 0x564B424Fu; // 'OBKV'
    inline constexpr u16 kCandleVaultVersion = 1u;

    struct CandleVaultHeader
    {
        u32 Magic;
        u16 Version;
        u16 BarIndex;
        u32 BarCount;
        u32 Checksum;
        u64 OldestTsMs;
        u64 NewestTsMs;
    };

    static_assert(sizeof(CandleVaultHeader) == 32, "CandleVaultHeader must remain exactly 32 bytes");
    static_assert(__is_trivially_destructible(CandleVaultHeader), "CandleVaultHeader must remain POD");

    // Aligns epoch millisecond timestamps to OKX bar bucket boundaries (UTC+8 midnight for 4H/1D).
    u64 AlignTimestampToBarBucket(u64 tsMs, u32 barIndex, u64 anchorTipTsMs = 0);

    // Chronological two-pointer merge keeping strictly ascending timestamps and newest maxOut bars.
    // On matching timestamps at the newest tip bar, preserves expanded High/Low and max Volume.
    u32 MergeCandleSeries(const CandleBar* existing, u32 existingCount, const CandleBar* incoming, u32 incomingCount, CandleBar* outMerged,
                          u32 maxOut, bool incomingAuthoritative = true);

    // Aggregates ascending fine-grained candles into exact coarse OHLCV bars (e.g. 1m -> 5m, 5m -> 15m).
    u32 SynthesizeCoarseCandlesFromFine(const CandleBar* fineBars, u32 fineCount, u32 fineBarIdx, u32 coarseBarIdx, CandleBar* outCoarse,
                                        u32 maxCoarse);

    // Flat binary POD .obk disk vault under <appDataDir>/candles/<SanitizedInstId>_<BarName>.obk.
    bool BuildCandleVaultFilePath(const SChar* appDataDir, const SChar* instId, u32 barIdx, SChar* outPath, u32 outCap);
    bool SaveCandleVaultFile(const SChar* appDataDir, const SChar* instId, u32 barIdx, const CandleBar* bars, u32 count);
    u32 LoadCandleVaultFile(const SChar* appDataDir, const SChar* instId, u32 barIdx, CandleBar* outBars, u32 maxBars);
} // namespace Trade
