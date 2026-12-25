#include "loopui/loopui.h"
#include "harness/platform.h"
#include "engine/candle_vault.h"
#include "services/okx/okx_l2_book.h"
#include <cmath>
#include <stdio.h>
#include <string.h>

namespace
{
    struct TestCtx
    {
        SArena* Arena;
        u32* Checks;
        u32* Failures;
        const char* Current;
    };

    bool CheckImpl(TestCtx& ctx, bool cond, const char* expr, int line)
    {
        ++(*ctx.Checks);
        if (cond) return true;
        ++(*ctx.Failures);
        printf("FAIL %s:%d: %s\n", ctx.Current, line, expr);
        return false;
    }

    bool Near(f64 a, f64 b, f64 eps = 1e-6)
    {
        return std::isfinite(a) && std::isfinite(b) && std::fabs(a - b) <= eps;
    }

#define SV_CHECK(expr) CheckImpl(ctx, (expr), #expr, __LINE__)
#define SV_NEAR(a, b, eps) CheckImpl(ctx, Near((a), (b), (eps)), #a " ~= " #b, __LINE__)

    void TestLosslessBboOverlayAndSeqGap(TestCtx& ctx)
    {
        using namespace Trade::Bridge::Detail;
        L2BookTable* tbl = SArena_Push<L2BookTable>(ctx.Arena);
        BboOverlay* bbo = SArena_Push<BboOverlay>(ctx.Arena);
        MergedL2Snapshot* out = SArena_Push<MergedL2Snapshot>(ctx.Arena);
        ResetL2BookTable(tbl);
        ResetBboOverlay(bbo);

        L2PriceLevel asks[10] = {};
        L2PriceLevel bids[10] = {};
        for (u32 i = 0; i < 10; i++)
        {
            asks[i] = {95001.0 + (f64)i, 10.0 + (f64)i};
            bids[i] = {95000.0 - (f64)i, 20.0 + (f64)i};
        }

        bool needResync = false;
        SV_CHECK(ApplyAuthoritativeBooksDelta(tbl, bbo, S("BTC-USDT-SWAP"), false, true, 100, false, -1, 1735000000100ull, asks, 10, bids,
                                              10, &needResync));
        SV_CHECK(!needResync);
        SV_CHECK(tbl->AskCount == 10 && tbl->BidCount == 10 && tbl->LastSeqId == 100);

        // 10ms BBO sweeps ask up 4 ticks (95001 -> 95005)
        SV_CHECK(ApplyBboTickOverlay(tbl, bbo, S("BTC-USDT-SWAP"), 1735000000110ull, true, 95005.0, 3.5, true, 95000.0, 18.0));
        SV_CHECK(SynthesizeMergedL2Book(*tbl, *bbo, out));
        SV_CHECK(out->FromBboTick);
        SV_NEAR(out->AskPx[0], 95005.0, 1e-6);
        SV_NEAR(out->AskPx[1], 95006.0, 1e-6);
        // Authoritative table MUST remain untouched (all 10 levels intact!)
        SV_CHECK(tbl->AskCount == 10);
        SV_NEAR(tbl->Asks[0].Price, 95001.0, 1e-6);
        SV_NEAR(tbl->Asks[1].Price, 95002.0, 1e-6);
        SV_NEAR(tbl->Asks[2].Price, 95003.0, 1e-6);
        SV_NEAR(tbl->Asks[3].Price, 95004.0, 1e-6);

        // 20ms later BBO retreats back to 95001: levels 95002..95004 reappear with zero holes!
        SV_CHECK(ApplyBboTickOverlay(tbl, bbo, S("BTC-USDT-SWAP"), 1735000000130ull, true, 95001.0, 9.0, true, 95000.0, 20.0));
        SV_CHECK(SynthesizeMergedL2Book(*tbl, *bbo, out));
        SV_CHECK(out->AskCount == 10);
        SV_NEAR(out->AskPx[0], 95001.0, 1e-6);
        SV_NEAR(out->AskRawSz[0], 9.0, 1e-6);
        SV_NEAR(out->AskPx[1], 95002.0, 1e-6);
        SV_NEAR(out->AskPx[2], 95003.0, 1e-6);
        SV_NEAR(out->AskPx[3], 95004.0, 1e-6);

        // Sequence gap on authoritative update must reset table & flag needResync
        L2PriceLevel upd[1] = {{95001.0, 7.0}};
        SV_CHECK(!ApplyAuthoritativeBooksDelta(tbl, bbo, S("BTC-USDT-SWAP"), true, true, 105, true, 102, 1735000000200ull, upd, 1, nullptr,
                                               0, &needResync));
        SV_CHECK(needResync);
        SV_CHECK(!tbl->HasSnapshot && tbl->AskCount == 0);
    }

    void TestUtc8DailyAndMultiTfBucketing(TestCtx& ctx)
    {
        // 2026-12-25 00:00:00 UTC+8 == 2026-12-24 16:00:00 UTC
        // Compute exact epoch seconds for 2026-12-24 16:00:00 UTC deterministically:
        // Days from 1970-01-01 to 2026-12-24: 56 years (14 leap years: 1972..2024) = 56*365 + 14 = 20454; + 357 days in 2026 = 20811 days.
        const u64 utcMidnight20261224 = 20811ull * 86400000ull;
        const u64 bjMidnightStart = utcMidnight20261224 + 16ull * 3600000ull; // 2026-12-25 00:00 UTC+8
        const u64 bj0300 = bjMidnightStart + 3ull * 3600000ull;               // 03:00 UTC+8
        const u64 bj1730 = bjMidnightStart + 17ull * 3600000ull + 1800000ull; // 17:30 UTC+8
        const u64 nextBj0005 = bjMidnightStart + 86400000ull + 300000ull;     // Next day 00:05 UTC+8

        SV_CHECK(Trade::AlignTimestampToBarBucket(bj0300, 5u, 0) == bjMidnightStart);
        SV_CHECK(Trade::AlignTimestampToBarBucket(bj1730, 5u, 0) == bjMidnightStart);
        SV_CHECK(Trade::AlignTimestampToBarBucket(nextBj0005, 5u, 0) == bjMidnightStart + 86400000ull);
        // Anchored tip phase also keeps both inside bjMidnightStart
        SV_CHECK(Trade::AlignTimestampToBarBucket(bj1730, 5u, bjMidnightStart) == bjMidnightStart);
        // BarIndexFromName round-trip
        SV_CHECK(Trade::BarIndexFromName(S("1m")) == 0);
        SV_CHECK(Trade::BarIndexFromName(S("1H")) == 3);
        SV_CHECK(Trade::BarIndexFromName(S("1D")) == 5);
        SV_CHECK(Trade::BarIndexFromName(S("2H")) == -1);
    }

    void TestPyramidRollupAndGapHealingMerge(TestCtx& ctx)
    {
        // Build 15 1m bars starting at exact 15m boundary -> rolls up to 3 5m bars and 1 15m bar
        const u64 t0 = 1735000200000ull - (1735000200000ull % 900000ull);
        Trade::CandleBar m1[15] = {};
        for (u32 i = 0; i < 15; i++)
        {
            const f64 base = 100.0 + (f64)i;
            m1[i] = {t0 + (u64)i * 60000ull, base, base + 2.0, base - 1.0, base + 0.5, 10.0};
        }

        Trade::CandleBar m5[8] = {};
        const u32 n5 = Trade::SynthesizeCoarseCandlesFromFine(m1, 15, 0u, 1u, m5, 8);
        SV_CHECK(n5 == 3);
        SV_CHECK(m5[0].TimestampMs == t0);
        SV_NEAR(m5[0].Open, 100.0, 1e-6);
        SV_NEAR(m5[0].High, 106.0, 1e-6);
        SV_NEAR(m5[0].Low, 99.0, 1e-6);
        SV_NEAR(m5[0].Close, 104.5, 1e-6);
        SV_NEAR(m5[0].Volume, 50.0, 1e-6);

        Trade::CandleBar m15[4] = {};
        const u32 n15 = Trade::SynthesizeCoarseCandlesFromFine(m5, n5, 1u, 2u, m15, 4);
        SV_CHECK(n15 == 1);
        SV_NEAR(m15[0].Open, 100.0, 1e-6);
        SV_NEAR(m15[0].High, 116.0, 1e-6);
        SV_NEAR(m15[0].Low, 99.0, 1e-6);
        SV_NEAR(m15[0].Close, 114.5, 1e-6);
        SV_NEAR(m15[0].Volume, 150.0, 1e-6);

        // Gap-healing merge: existing has [0, 3] with expanded tip High/Low/Vol; incoming has [1, 2, 3]
        const Trade::CandleBar existing[2] = {
            {t0, 100, 102, 99, 101, 10},
            {t0 + 180000ull, 103, 120, 95, 104, 99},
        };
        const Trade::CandleBar incoming[3] = {
            {t0 + 60000ull, 101, 103, 100, 102, 20},
            {t0 + 120000ull, 102, 104, 101, 103, 30},
            {t0 + 180000ull, 103, 108, 102, 106, 50},
        };
        Trade::CandleBar merged[8] = {};
        const u32 nm = Trade::MergeCandleSeries(existing, 2, incoming, 3, merged, 8, true);
        SV_CHECK(nm == 4);
        SV_CHECK(merged[1].TimestampMs == t0 + 60000ull);
        SV_CHECK(merged[2].TimestampMs == t0 + 120000ull);
        SV_NEAR(merged[3].Close, 106.0, 1e-6); // incoming authoritative close
        SV_NEAR(merged[3].High, 120.0, 1e-6);  // preserved expanded live-tip high
        SV_NEAR(merged[3].Low, 95.0, 1e-6);    // preserved expanded live-tip low
        SV_NEAR(merged[3].Volume, 99.0, 1e-6); // preserved max volume
    }

    void TestObkVaultRoundTripAndCorruptionGuard(TestCtx& ctx)
    {
        SArenaTemp scratch = SArena_BeginScratch();
        const SChar* sysTmp = FileSystem::GetDirectory(scratch.Arena, FileSystem::Directory::Temporary);
        SV_CHECK(sysTmp != nullptr && sysTmp[0] != 0);
        SChar tempDir[FileSystem::MaxPathLength] = {};
        SV_CHECK(FileSystem::JoinPath(sysTmp, S("obsidian_obk_vault"), tempDir, FileSystem::MaxPathLength));
        if (FileSystem::Exists(tempDir)) Harness::Platform::RemoveTree(tempDir);
        SV_CHECK(FileSystem::MakeDirectory(tempDir));

        constexpr u32 kCount = 1200;
        Trade::CandleBar* src = SArena_PushArrayRaw<Trade::CandleBar>(scratch.Arena, kCount);
        Trade::CandleBar* dst = SArena_PushArrayRaw<Trade::CandleBar>(scratch.Arena, kCount);
        const u64 t0 = 1735000000000ull;
        for (u32 i = 0; i < kCount; i++)
        {
            const f64 p = 90000.0 + (f64)i * 0.5;
            src[i] = {t0 + (u64)i * 60000ull, p, p + 12.0, p - 8.0, p + 3.0, 12.5 + (f64)(i % 17)};
        }

        SV_CHECK(Trade::SaveCandleVaultFile(tempDir, S("BTC-USDT-SWAP"), 0u, src, kCount));
        const u32 loaded = Trade::LoadCandleVaultFile(tempDir, S("BTC-USDT-SWAP"), 0u, dst, kCount);
        SV_CHECK(loaded == kCount);
        SV_CHECK(memcmp(src, dst, (size_t)kCount * sizeof(Trade::CandleBar)) == 0);

        // Flip 1 byte in the .obk file and confirm checksum guard rejects it cleanly
        SChar obkPath[FileSystem::MaxPathLength] = {};
        SV_CHECK(Trade::BuildCandleVaultFilePath(tempDir, S("BTC-USDT-SWAP"), 0u, obkPath, FileSystem::MaxPathLength));
        u8* raw = nullptr;
        u64 rawSz = 0;
        SV_CHECK(FileSystem::ReadEntireFile(obkPath, scratch.Arena, &raw, &rawSz, 2ull * 1024ull * 1024ull));
        SV_CHECK(rawSz > 64);
        raw[rawSz / 2] ^= 0x5Au;
        SV_CHECK(FileSystem::WriteEntireFileAtomic(obkPath, raw, rawSz));
        SV_CHECK(Trade::LoadCandleVaultFile(tempDir, S("BTC-USDT-SWAP"), 0u, dst, kCount) == 0);

        Harness::Platform::RemoveTree(tempDir);
        SArena_EndScratch(scratch);
    }
} // namespace

u32 RunStreamVaultTests(SArena* arena, u32* ioChecks, u32* ioFailures)
{
    struct Entry
    {
        const char* Name;
        void (*Fn)(TestCtx&);
    };
    static constexpr Entry c_svTests[] = {
        {"LosslessBboOverlay_AndSeqGapResync", TestLosslessBboOverlayAndSeqGap},
        {"Utc8DailyAndMultiTfBucketing", TestUtc8DailyAndMultiTfBucketing},
        {"PyramidRollup_AndGapHealingMerge", TestPyramidRollupAndGapHealingMerge},
        {"ObkCandleVault_RoundTripAndCorruptionGuard", TestObkVaultRoundTripAndCorruptionGuard},
    };
    u32 failed = 0;
    for (u32 i = 0; i < (u32)(sizeof(c_svTests) / sizeof(c_svTests[0])); i++)
    {
        TestCtx ctx = {arena, ioChecks, ioFailures, c_svTests[i].Name};
        const u32 before = *ioFailures;
        c_svTests[i].Fn(ctx);
        const bool ok = (*ioFailures == before);
        if (!ok) ++failed;
        printf("%s %s\n", ok ? "PASS" : "FAIL", c_svTests[i].Name);
    }
    return failed;
}
