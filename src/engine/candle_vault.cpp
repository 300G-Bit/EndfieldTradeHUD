#include "engine/candle_vault.h"
#include <cmath>
#include <string.h>

namespace Trade
{
    namespace
    {
        inline constexpr u64 kMinValidCandleTsMs = 1000000000000ull;

        const SChar* VaultBarName(u32 barIdx)
        {
            static constexpr const SChar* c_names[MaxBarIntervals] = {S("1m"), S("5m"), S("15m"), S("1H"), S("4H"), S("1D")};
            return barIdx < MaxBarIntervals ? c_names[barIdx] : S("15m");
        }

        bool IsValidCandleBar(const CandleBar& b)
        {
            return b.TimestampMs >= kMinValidCandleTsMs && std::isfinite(b.Open) && std::isfinite(b.High) && std::isfinite(b.Low) &&
                   std::isfinite(b.Close) && std::isfinite(b.Volume) && b.Open > 0.0 && b.High > 0.0 && b.Low > 0.0 && b.Close > 0.0 &&
                   b.Volume >= 0.0;
        }

        u32 Fnv1aUpdate(u32 hash, const void* data, u64 bytes)
        {
            const u8* p = (const u8*)data;
            for (u64 i = 0; i < bytes; i++)
            {
                hash ^= (u32)p[i];
                hash *= 16777619u;
            }
            return hash;
        }

        u32 ComputeVaultChecksum(u16 barIndex, u32 barCount, u64 oldestTsMs, u64 newestTsMs, const CandleBar* bars)
        {
            u32 h = 2166136261u;
            h = Fnv1aUpdate(h, &barIndex, sizeof(barIndex));
            h = Fnv1aUpdate(h, &barCount, sizeof(barCount));
            h = Fnv1aUpdate(h, &oldestTsMs, sizeof(oldestTsMs));
            h = Fnv1aUpdate(h, &newestTsMs, sizeof(newestTsMs));
            if (barCount > 0 && bars) h = Fnv1aUpdate(h, bars, (u64)barCount * sizeof(CandleBar));
            return h;
        }

        void SanitizeInstIdForPath(const SChar* instId, SChar* outBuf, u32 cap)
        {
            if (!outBuf || cap == 0) return;
            u32 n = 0;
            for (u32 i = 0; instId && instId[i] != u'\0' && n + 1 < cap; i++)
            {
                const SChar ch = instId[i];
                const bool ok =
                    (ch >= u'A' && ch <= u'Z') || (ch >= u'a' && ch <= u'z') || (ch >= u'0' && ch <= u'9') || ch == u'-' || ch == u'_';
                outBuf[n++] = ok ? ch : u'_';
            }
            outBuf[n] = u'\0';
        }
    } // namespace

    u64 AlignTimestampToBarBucket(u64 tsMs, u32 barIndex, u64 anchorTipTsMs)
    {
        const u64 durMs = BarDurationMs((i32)barIndex);
        if (durMs == 0 || tsMs < kMinValidCandleTsMs) return anchorTipTsMs;

        if (anchorTipTsMs >= kMinValidCandleTsMs)
        {
            const u64 phase = anchorTipTsMs % durMs;
            return tsMs >= phase ? (((tsMs - phase) / durMs) * durMs + phase) : 0ull;
        }

        if (barIndex >= 4u)
        {
            // OKX 4H and 1D bars align to UTC+8 midnight (16:00 UTC)
            const u64 off = (u64)kDisplayUtcOffsetMs;
            return ((tsMs + off) / durMs) * durMs - off;
        }
        return (tsMs / durMs) * durMs;
    }

    u32 MergeCandleSeries(const CandleBar* existing, u32 existingCount, const CandleBar* incoming, u32 incomingCount, CandleBar* outMerged,
                          u32 maxOut, bool incomingAuthoritative)
    {
        if (!outMerged || maxOut == 0) return 0;

        u64 maxTs = 0;
        for (u32 i = 0; i < existingCount; i++)
        {
            if (existing && IsValidCandleBar(existing[i]) && existing[i].TimestampMs > maxTs) maxTs = existing[i].TimestampMs;
        }
        for (u32 i = 0; i < incomingCount; i++)
        {
            if (incoming && IsValidCandleBar(incoming[i]) && incoming[i].TimestampMs > maxTs) maxTs = incoming[i].TimestampMs;
        }
        if (maxTs == 0) return 0;

        SArenaTemp scratch = SArena_BeginScratch();
        const u32 cap = existingCount + incomingCount;
        CandleBar* tmp = SArena_PushArrayRaw<CandleBar>(scratch.Arena, cap);
        u32 outN = 0;

        auto pushBar = [&](const CandleBar& b)
        {
            if (!IsValidCandleBar(b)) return;
            if (outN > 0 && b.TimestampMs == tmp[outN - 1].TimestampMs)
            {
                const CandleBar prev = tmp[outN - 1];
                CandleBar chosen = incomingAuthoritative ? b : prev;
                if (b.TimestampMs == maxTs)
                {
                    chosen.High = (b.High > prev.High) ? b.High : prev.High;
                    chosen.Low =
                        (b.Low > 0.0 && prev.Low > 0.0) ? ((b.Low < prev.Low) ? b.Low : prev.Low) : (b.Low > 0.0 ? b.Low : prev.Low);
                    chosen.Volume = (b.Volume > prev.Volume) ? b.Volume : prev.Volume;
                }
                tmp[outN - 1] = chosen;
                return;
            }
            if (outN > 0 && b.TimestampMs < tmp[outN - 1].TimestampMs) return;
            tmp[outN++] = b;
        };

        u32 i = 0;
        u32 j = 0;
        while (i < existingCount || j < incomingCount)
        {
            while (i < existingCount && (!existing || !IsValidCandleBar(existing[i])))
                i++;
            while (j < incomingCount && (!incoming || !IsValidCandleBar(incoming[j])))
                j++;

            const bool hasA = (i < existingCount);
            const bool hasB = (j < incomingCount);
            if (!hasA && !hasB) break;

            if (hasA && hasB)
            {
                const CandleBar& a = existing[i];
                const CandleBar& b = incoming[j];
                if (a.TimestampMs < b.TimestampMs)
                {
                    pushBar(a);
                    i++;
                }
                else if (b.TimestampMs < a.TimestampMs)
                {
                    pushBar(b);
                    j++;
                }
                else
                {
                    CandleBar merged = incomingAuthoritative ? b : a;
                    if (a.TimestampMs == maxTs)
                    {
                        merged.High = (a.High > b.High) ? a.High : b.High;
                        merged.Low = (a.Low > 0.0 && b.Low > 0.0) ? ((a.Low < b.Low) ? a.Low : b.Low) : (a.Low > 0.0 ? a.Low : b.Low);
                        merged.Volume = (a.Volume > b.Volume) ? a.Volume : b.Volume;
                    }
                    pushBar(merged);
                    i++;
                    j++;
                }
            }
            else if (hasA)
            {
                pushBar(existing[i++]);
            }
            else
            {
                pushBar(incoming[j++]);
            }
        }

        const u32 keep = outN <= maxOut ? outN : maxOut;
        const u32 drop = outN - keep;
        if (keep > 0) memcpy(outMerged, tmp + drop, (size_t)keep * sizeof(CandleBar));

        SArena_EndScratch(scratch);
        return keep;
    }

    u32 SynthesizeCoarseCandlesFromFine(const CandleBar* fineBars, u32 fineCount, u32 fineBarIdx, u32 coarseBarIdx, CandleBar* outCoarse,
                                        u32 maxCoarse)
    {
        if (!fineBars || fineCount == 0 || !outCoarse || maxCoarse == 0) return 0;
        if (fineBarIdx >= coarseBarIdx || coarseBarIdx >= MaxBarIntervals) return 0;

        u32 outN = 0;
        for (u32 i = 0; i < fineCount; i++)
        {
            const CandleBar& fb = fineBars[i];
            if (!IsValidCandleBar(fb)) continue;
            const u64 bucketTs = AlignTimestampToBarBucket(fb.TimestampMs, coarseBarIdx, 0);
            if (bucketTs < kMinValidCandleTsMs) continue;

            if (outN > 0 && outCoarse[outN - 1].TimestampMs == bucketTs)
            {
                CandleBar& cb = outCoarse[outN - 1];
                if (fb.High > cb.High) cb.High = fb.High;
                if (fb.Low > 0.0 && (cb.Low <= 0.0 || fb.Low < cb.Low)) cb.Low = fb.Low;
                cb.Close = fb.Close;
                cb.Volume += fb.Volume;
                continue;
            }
            if (outN > 0 && bucketTs < outCoarse[outN - 1].TimestampMs) continue;

            if (outN == maxCoarse)
            {
                if (maxCoarse > 1) memmove(&outCoarse[0], &outCoarse[1], (size_t)(maxCoarse - 1) * sizeof(CandleBar));
                outN = maxCoarse - 1;
            }
            outCoarse[outN++] = {bucketTs, fb.Open, fb.High, fb.Low, fb.Close, fb.Volume};
        }
        return outN;
    }

    bool BuildCandleVaultFilePath(const SChar* appDataDir, const SChar* instId, u32 barIdx, SChar* outPath, u32 outCap)
    {
        if (!appDataDir || !appDataDir[0] || !instId || !instId[0] || barIdx >= MaxBarIntervals || !outPath || outCap == 0) return false;

        SChar dirPath[FileSystem::MaxPathLength] = {};
        if (!FileSystem::JoinPath(appDataDir, S("candles"), dirPath, FileSystem::MaxPathLength)) return false;

        SChar safeInst[40] = {};
        SanitizeInstIdForPath(instId, safeInst, 40);
        if (!safeInst[0]) return false;

        SChar leaf[64] = {};
        SStr_Format(leaf, 64, S("%s_%s.obk"), safeInst, VaultBarName(barIdx));
        return FileSystem::JoinPath(dirPath, leaf, outPath, outCap);
    }

    bool SaveCandleVaultFile(const SChar* appDataDir, const SChar* instId, u32 barIdx, const CandleBar* bars, u32 count)
    {
        if (!appDataDir || !appDataDir[0] || !instId || !instId[0] || barIdx >= MaxBarIntervals || !bars || count == 0) return false;

        SChar dirPath[FileSystem::MaxPathLength] = {};
        SChar filePath[FileSystem::MaxPathLength] = {};
        if (!FileSystem::JoinPath(appDataDir, S("candles"), dirPath, FileSystem::MaxPathLength)) return false;
        if (!BuildCandleVaultFilePath(appDataDir, instId, barIdx, filePath, FileSystem::MaxPathLength)) return false;

        const u32 saveCount = count <= MaxCandles ? count : MaxCandles;
        const CandleBar* src = bars + (count - saveCount);
        for (u32 i = 0; i < saveCount; i++)
        {
            if (!IsValidCandleBar(src[i])) return false;
            if (i > 0 && src[i].TimestampMs <= src[i - 1].TimestampMs) return false;
        }

        const u64 payloadBytes = (u64)saveCount * sizeof(CandleBar);
        const u64 totalBytes = sizeof(CandleVaultHeader) + payloadBytes;

        SArenaTemp scratch = SArena_BeginScratch();
        u8* buf = SArena_PushArrayRaw<u8>(scratch.Arena, (size_t)totalBytes);

        CandleVaultHeader hdr = {};
        hdr.Magic = kCandleVaultMagic;
        hdr.Version = kCandleVaultVersion;
        hdr.BarIndex = (u16)barIdx;
        hdr.BarCount = saveCount;
        hdr.OldestTsMs = src[0].TimestampMs;
        hdr.NewestTsMs = src[saveCount - 1].TimestampMs;
        hdr.Checksum = ComputeVaultChecksum(hdr.BarIndex, hdr.BarCount, hdr.OldestTsMs, hdr.NewestTsMs, src);

        memcpy(buf, &hdr, sizeof(hdr));
        memcpy(buf + sizeof(hdr), src, (size_t)payloadBytes);

        FileSystem::MakeDirectory(appDataDir);
        FileSystem::MakeDirectory(dirPath);
        const bool ok = FileSystem::WriteEntireFileAtomic(filePath, buf, totalBytes);
        SArena_EndScratch(scratch);
        return ok;
    }

    u32 LoadCandleVaultFile(const SChar* appDataDir, const SChar* instId, u32 barIdx, CandleBar* outBars, u32 maxBars)
    {
        if (!appDataDir || !appDataDir[0] || !instId || !instId[0] || barIdx >= MaxBarIntervals || !outBars || maxBars == 0) return 0;

        SChar filePath[FileSystem::MaxPathLength] = {};
        if (!BuildCandleVaultFilePath(appDataDir, instId, barIdx, filePath, FileSystem::MaxPathLength) || !FileSystem::Exists(filePath))
            return 0;

        const u64 maxFileBytes = sizeof(CandleVaultHeader) + (u64)MaxCandles * sizeof(CandleBar);
        SArenaTemp scratch = SArena_BeginScratch();
        u8* bytes = nullptr;
        u64 fileSize = 0;
        if (!FileSystem::ReadEntireFile(filePath, scratch.Arena, &bytes, &fileSize, maxFileBytes) || !bytes ||
            fileSize < sizeof(CandleVaultHeader))
        {
            SArena_EndScratch(scratch);
            return 0;
        }

        CandleVaultHeader hdr = {};
        memcpy(&hdr, bytes, sizeof(hdr));
        if (hdr.Magic != kCandleVaultMagic || hdr.Version != kCandleVaultVersion || (u32)hdr.BarIndex != barIdx || hdr.BarCount == 0 ||
            hdr.BarCount > MaxCandles)
        {
            SArena_EndScratch(scratch);
            return 0;
        }

        const u64 expectedBytes = sizeof(CandleVaultHeader) + (u64)hdr.BarCount * sizeof(CandleBar);
        if (fileSize != expectedBytes)
        {
            SArena_EndScratch(scratch);
            return 0;
        }

        const CandleBar* payload = SArena_PushArrayRaw<CandleBar>(scratch.Arena, hdr.BarCount);
        memcpy((void*)payload, bytes + sizeof(CandleVaultHeader), (size_t)hdr.BarCount * sizeof(CandleBar));

        if (payload[0].TimestampMs != hdr.OldestTsMs || payload[hdr.BarCount - 1].TimestampMs != hdr.NewestTsMs)
        {
            SArena_EndScratch(scratch);
            return 0;
        }

        const u32 chk = ComputeVaultChecksum(hdr.BarIndex, hdr.BarCount, hdr.OldestTsMs, hdr.NewestTsMs, payload);
        if (chk != hdr.Checksum)
        {
            SArena_EndScratch(scratch);
            return 0;
        }

        for (u32 i = 0; i < hdr.BarCount; i++)
        {
            if (!IsValidCandleBar(payload[i]) || (i > 0 && payload[i].TimestampMs <= payload[i - 1].TimestampMs))
            {
                SArena_EndScratch(scratch);
                return 0;
            }
        }

        const u32 keep = hdr.BarCount <= maxBars ? hdr.BarCount : maxBars;
        const u32 drop = hdr.BarCount - keep;
        memcpy(outBars, payload + drop, (size_t)keep * sizeof(CandleBar));
        SArena_EndScratch(scratch);
        return keep;
    }
} // namespace Trade
