#include "loopui/loopui.h"
#include "services/okx/okx_internal.h"

#include <string.h>
#include <type_traits>

namespace Trade::Bridge::Detail
{
    namespace
    {
        inline constexpr u32 MaxCachedInstSlots = 16;

        struct CachedSeries
        {
            CandleBar* Bars;
            u32 Count;
            bool AuthoritativeLive;
            bool ProvisionalRollup;
            bool HistoryExhausted;
            bool DiskDirty;
            u8 AutoPrefetchPages;
            u64 LastSyncUs;
            u64 LastFlushUs;
            u64 LastWarmupAttemptUs;
        };

        struct CachedInstSlot
        {
            SChar InstId[32];
            u64 LastTouchSeq;
            bool Used;
            CachedSeries Tf[MaxBarIntervals];
        };

        struct WarmupCtx
        {
            EngineState* Engine;
            Http::RequestId ReqId;
            SChar InstId[32];
            u32 BarIndex;
        };

        struct VaultFlushTask
        {
            SChar AppDataDir[FileSystem::MaxPathLength];
            SChar InstId[32];
            u32 BarIndex;
            u32 Count;
            CandleBar* BarsCopy;
            bool InFlight;
            bool Ok;
            Tasks::Handle Handle;
        };

        static_assert(std::is_trivially_destructible_v<CachedSeries>, "CachedSeries must remain POD");
        static_assert(std::is_trivially_destructible_v<CachedInstSlot>, "CachedInstSlot must remain POD");
        static_assert(std::is_trivially_destructible_v<WarmupCtx>, "WarmupCtx must remain POD");
        static_assert(std::is_trivially_destructible_v<VaultFlushTask>, "VaultFlushTask must remain POD");

        SArena* g_candleArena = nullptr;
        CachedInstSlot* g_slots = nullptr;
        WarmupCtx* g_warmup = nullptr;
        VaultFlushTask* g_flush = nullptr;
        u64 g_touchSeq = 0;
        u64 g_lastFlushCheckUs = 0;

        CachedInstSlot* FindSlot(const SChar* instId)
        {
            if (!g_slots || !instId || !instId[0]) return nullptr;
            for (u32 i = 0; i < MaxCachedInstSlots; i++)
            {
                if (g_slots[i].Used && SStr_CompareIgnoreCaseAscii(g_slots[i].InstId, instId) == 0)
                {
                    g_slots[i].LastTouchSeq = ++g_touchSeq;
                    return &g_slots[i];
                }
            }
            return nullptr;
        }

        CachedInstSlot* FindOrAllocSlot(const SChar* instId)
        {
            if (!g_slots || !instId || !instId[0]) return nullptr;
            if (CachedInstSlot* found = FindSlot(instId)) return found;

            u32 pick = 0;
            u64 oldestSeq = UINT64_MAX;
            for (u32 i = 0; i < MaxCachedInstSlots; i++)
            {
                if (!g_slots[i].Used)
                {
                    pick = i;
                    break;
                }
                if (g_slots[i].LastTouchSeq < oldestSeq)
                {
                    oldestSeq = g_slots[i].LastTouchSeq;
                    pick = i;
                }
            }

            CachedInstSlot& slot = g_slots[pick];
            // Flush evicted dirty bars before reusing the preallocated CandleBar buffers.
            if (slot.Used && g_warmup && g_warmup->Engine && !UI::IsAutomated() && !g_warmup->Engine->AutomationMode &&
                g_warmup->Engine->AppDataDir[0])
            {
                for (u32 b = 0; b < MaxBarIntervals; b++)
                {
                    CachedSeries& s = slot.Tf[b];
                    if (s.DiskDirty && s.AuthoritativeLive && !s.ProvisionalRollup && s.Bars && s.Count >= 5)
                    {
                        SaveCandleVaultFile(g_warmup->Engine->AppDataDir, slot.InstId, b, s.Bars, s.Count);
                    }
                }
            }

            SStr_Copy(slot.InstId, instId);
            slot.LastTouchSeq = ++g_touchSeq;
            slot.Used = true;
            for (u32 b = 0; b < MaxBarIntervals; b++)
            {
                CandleBar* keepBuf = slot.Tf[b].Bars;
                slot.Tf[b] = {};
                slot.Tf[b].Bars = keepBuf;
            }
            return &slot;
        }

        bool EnsureSeriesBuffer(CachedSeries* s)
        {
            if (!s || !g_candleArena) return false;
            if (!s->Bars)
            {
                s->Bars = SArena_PushArrayRaw<CandleBar>(g_candleArena, MaxCandles);
            }
            return s->Bars != nullptr;
        }

        void RunVaultFlush(void* ctx)
        {
            VaultFlushTask* t = (VaultFlushTask*)ctx;
            if (!t || Tasks::IsCanceled() || !t->BarsCopy || t->Count == 0)
            {
                if (t) t->Ok = false;
                return;
            }
            t->Ok = SaveCandleVaultFile(t->AppDataDir, t->InstId, t->BarIndex, t->BarsCopy, t->Count);
        }

        void OnVaultFlushDone(void* ctx)
        {
            VaultFlushTask* t = (VaultFlushTask*)ctx;
            if (!t) return;
            t->Handle = Tasks::InvalidHandle;
            t->InFlight = false;
        }

        void OnWarmupCandlesResponse(Http::Response* resp)
        {
            if (!resp) return;
            WarmupCtx* wc = (WarmupCtx*)resp->UserData;
            if (!wc || resp->Id == Http::InvalidRequestId || resp->Id != wc->ReqId) return;
            wc->ReqId = Http::InvalidRequestId;

            EngineState* eng = wc->Engine;
            if (!eng || wc->BarIndex >= MaxBarIntervals) return;

            Json::Value root = {};
            bool ok = false;
            ParseUtf8HttpBody(resp, &root, &ok);
            if (!ok) return;

            const Json::Value* arr = UnwrapOkxData(&root);
            if (!Json::IsArray(arr) || arr->ArrayValue.Count < 5) return;

            const i32 instIdx = FindInstrumentIndex(eng, wc->InstId);
            const bool isSwap =
                instIdx >= 0 ? (eng->Instruments[instIdx].Type == InstType::Swap) : EndsWithIgnoreCaseAscii(wc->InstId, S("-SWAP"));
            const f64 ctVal = (instIdx >= 0 && eng->Instruments[instIdx].ContractVal > 0.0) ? eng->Instruments[instIdx].ContractVal : 1.0;

            const u32 rawCount = arr->ArrayValue.Count < MaxCandles ? arr->ArrayValue.Count : MaxCandles;
            CandleBar* incoming = SArena_PushArrayRaw<CandleBar>(resp->Arena, rawCount);
            u32 inCount = 0;
            for (i32 i = (i32)rawCount - 1; i >= 0; i--)
            {
                CandleBar b = {};
                if (ParseOkxCandleRow(&arr->ArrayValue.Items[i], isSwap, ctVal, &b)) incoming[inCount++] = b;
            }
            if (inCount < 5) return;

            const u64 nowUs = UI::GetFrameTimeUs();
            if (instIdx >= 0)
            {
                CandleCacheOnRestBars(eng, (u32)instIdx, wc->BarIndex, incoming, inCount, true, false, nowUs);
            }
            else if (CachedInstSlot* slot = FindOrAllocSlot(wc->InstId))
            {
                CachedSeries& s = slot->Tf[wc->BarIndex];
                if (EnsureSeriesBuffer(&s))
                {
                    if (s.ProvisionalRollup || s.Count == 0)
                    {
                        memcpy(s.Bars, incoming, (size_t)inCount * sizeof(CandleBar));
                        s.Count = inCount;
                    }
                    else
                    {
                        s.Count = MergeCandleSeries(s.Bars, s.Count, incoming, inCount, s.Bars, MaxCandles, true);
                    }
                    s.ProvisionalRollup = false;
                    s.AuthoritativeLive = true;
                    s.DiskDirty = true;
                    s.LastSyncUs = nowUs;
                }
            }
        }
    } // namespace

    void CandleCacheInitialize(SArena* permanentArena, EngineState* eng)
    {
        g_candleArena = SArena_Create({.Name = "okx_candle_cache", .Reserve = 64 * 1024 * 1024, .Flags = SArenaFlag::Untracked});
        g_slots = SArena_PushArray<CachedInstSlot>(permanentArena, MaxCachedInstSlots);
        g_warmup = SArena_Push<WarmupCtx>(permanentArena);
        g_warmup->Engine = eng;
        g_warmup->ReqId = Http::InvalidRequestId;

        g_flush = SArena_Push<VaultFlushTask>(permanentArena);
        g_flush->BarsCopy = SArena_PushArrayRaw<CandleBar>(g_candleArena, MaxCandles);
        g_flush->Handle = Tasks::InvalidHandle;
        g_touchSeq = 0;
        g_lastFlushCheckUs = 0;
    }

    void CandleCacheShutdown(EngineState* eng)
    {
        if (g_warmup && g_warmup->ReqId != Http::InvalidRequestId)
        {
            Http::Cancel(g_warmup->ReqId);
            g_warmup->ReqId = Http::InvalidRequestId;
        }
        if (g_flush && Tasks::IsValid(g_flush->Handle))
        {
            Tasks::Cancel(g_flush->Handle);
            g_flush->Handle = Tasks::InvalidHandle;
            g_flush->InFlight = false;
        }

        if (eng && g_slots && !UI::IsAutomated() && !eng->AutomationMode && eng->AppDataDir[0])
        {
            for (u32 i = 0; i < MaxCachedInstSlots; i++)
            {
                const CachedInstSlot& slot = g_slots[i];
                if (!slot.Used) continue;
                for (u32 b = 0; b < MaxBarIntervals; b++)
                {
                    const CachedSeries& s = slot.Tf[b];
                    if (s.DiskDirty && s.AuthoritativeLive && !s.ProvisionalRollup && s.Bars && s.Count >= 5)
                    {
                        SaveCandleVaultFile(eng->AppDataDir, slot.InstId, b, s.Bars, s.Count);
                    }
                }
            }
        }

        if (g_candleArena)
        {
            SArena_Release(g_candleArena);
            g_candleArena = nullptr;
        }
        g_slots = nullptr;
        g_warmup = nullptr;
        g_flush = nullptr;
        g_touchSeq = 0;
        g_lastFlushCheckUs = 0;
    }

    bool CandleCacheActivateSelection(EngineState* eng)
    {
        if (!eng || eng->InstrumentCount == 0 || !g_slots || UI::IsAutomated()) return true;
        const u32 selIdx = eng->SelectedInstrument < eng->InstrumentCount ? eng->SelectedInstrument : 0u;
        const u32 barIdx = eng->SelectedBarIndex < MaxBarIntervals ? eng->SelectedBarIndex : 2u;
        const InstrumentSpec& spec = eng->Instruments[selIdx];
        MarketPollContext* mkt = GetMarketPollContext();
        if (mkt) SyncMarketPollSlot(mkt, eng, selIdx);

        CachedInstSlot* slot = FindOrAllocSlot(spec.InstId);
        if (!slot) return true;
        CachedSeries& s = slot->Tf[barIdx];

        if (s.Count == 0 && !eng->AutomationMode && eng->AppDataDir[0] && EnsureSeriesBuffer(&s))
        {
            const u32 loaded = LoadCandleVaultFile(eng->AppDataDir, spec.InstId, barIdx, s.Bars, MaxCandles);
            if (loaded >= 2)
            {
                s.Count = loaded;
                s.AuthoritativeLive = false;
                s.ProvisionalRollup = false;
                s.HistoryExhausted = (loaded >= MaxCandles);
            }
        }

        if (s.Count == 0 && EnsureSeriesBuffer(&s))
        {
            i32 bestFine = -1;
            for (i32 f = (i32)barIdx - 1; f >= 0; f--)
            {
                if (slot->Tf[f].Bars && slot->Tf[f].Count >= 4)
                {
                    if (slot->Tf[f].AuthoritativeLive)
                    {
                        bestFine = f;
                        break;
                    }
                    if (bestFine < 0) bestFine = f;
                }
            }
            if (bestFine >= 0)
            {
                const CachedSeries& fs = slot->Tf[bestFine];
                const u32 synth = SynthesizeCoarseCandlesFromFine(fs.Bars, fs.Count, (u32)bestFine, barIdx, s.Bars, MaxCandles);
                if (synth >= 2)
                {
                    s.Count = synth;
                    s.AuthoritativeLive = false;
                    s.ProvisionalRollup = true;
                    s.HistoryExhausted = false;
                }
            }
        }

        if (s.Count >= 2 && s.Bars)
        {
            memcpy(&eng->Candles[selIdx][0], s.Bars, (size_t)s.Count * sizeof(CandleBar));
            eng->CandleCounts[selIdx] = s.Count;
            eng->HasLiveCandles[selIdx] = true;
            eng->CandleHistoryExhausted[selIdx] = s.HistoryExhausted;
            eng->CandleHistoryLoading[selIdx] = false;
            eng->CandleResetRevision[selIdx]++;
            if (mkt) mkt->HasLiveCandles[selIdx] = true;
            RecomputeTechnicals(eng, selIdx);

            const u64 nowUs = UI::GetFrameTimeUs();
            return !s.AuthoritativeLive || s.ProvisionalRollup || (nowUs >= s.LastSyncUs && (nowUs - s.LastSyncUs) >= 15000000ull);
        }

        eng->HasLiveCandles[selIdx] = false;
        if (mkt) mkt->HasLiveCandles[selIdx] = false;
        return true;
    }

    void CandleCacheOnLiveTick(EngineState* eng, u32 instIdx, f64 price, f64 baseVolDelta, u64 tsMs)
    {
        if (!eng || instIdx >= eng->InstrumentCount || !g_slots || price <= 0.0 || UI::IsAutomated()) return;
        CachedInstSlot* slot = FindSlot(eng->Instruments[instIdx].InstId);
        if (!slot) return;

        for (u32 b = 0; b < MaxBarIntervals; b++)
        {
            CachedSeries& s = slot->Tf[b];
            if (!s.Bars || s.Count == 0 || s.ProvisionalRollup) continue;

            CandleBar* tip = &s.Bars[s.Count - 1];
            const u64 barTs = AlignTimestampToBarBucket(tsMs, b, tip->TimestampMs);
            if (barTs == tip->TimestampMs)
            {
                tip->Close = price;
                if (price > tip->High) tip->High = price;
                if (tip->Low <= 0.0 || price < tip->Low) tip->Low = price;
                if (baseVolDelta > 0.0) tip->Volume += baseVolDelta;
                s.DiskDirty = true;
            }
            else if (barTs > tip->TimestampMs)
            {
                const u64 barDurMs = BarIntervalDurationMs(b);
                if (barDurMs == 0 || barTs <= tip->TimestampMs + barDurMs * 8ull)
                {
                    const f64 openPx = tip->Close > 0.0 ? tip->Close : price;
                    const CandleBar nb = {
                        barTs, openPx, MaxF64(openPx, price), MinF64(openPx, price), price, baseVolDelta > 0.0 ? baseVolDelta : 0.0};
                    if (s.Count < MaxCandles)
                    {
                        s.Bars[s.Count++] = nb;
                    }
                    else
                    {
                        memmove(&s.Bars[0], &s.Bars[1], (size_t)(MaxCandles - 1) * sizeof(CandleBar));
                        s.Bars[MaxCandles - 1] = nb;
                    }
                    s.DiskDirty = true;
                }
            }
        }
    }

    void CandleCacheOnRestBars(EngineState* eng, u32 instIdx, u32 barIdx, const CandleBar* incoming, u32 inCount, bool isSnapshot,
                               bool exhausted, u64 nowUs)
    {
        if (!eng || instIdx >= eng->InstrumentCount || barIdx >= MaxBarIntervals || !g_slots || UI::IsAutomated()) return;
        CachedInstSlot* slot = FindOrAllocSlot(eng->Instruments[instIdx].InstId);
        if (!slot) return;
        CachedSeries& s = slot->Tf[barIdx];
        if (!EnsureSeriesBuffer(&s)) return;

        if (incoming && inCount > 0)
        {
            if (s.ProvisionalRollup || s.Count == 0)
            {
                const u32 keep = inCount <= MaxCandles ? inCount : MaxCandles;
                memcpy(s.Bars, incoming + (inCount - keep), (size_t)keep * sizeof(CandleBar));
                s.Count = keep;
            }
            else
            {
                s.Count = MergeCandleSeries(s.Bars, s.Count, incoming, inCount, s.Bars, MaxCandles, isSnapshot);
            }
            s.ProvisionalRollup = false;
            if (isSnapshot)
            {
                s.AuthoritativeLive = true;
                s.LastSyncUs = nowUs;
            }
            s.DiskDirty = true;
        }
        if (exhausted || s.Count >= MaxCandles) s.HistoryExhausted = true;
        if (barIdx == eng->SelectedBarIndex && s.Bars && s.Count > 0)
        {
            memcpy(&eng->Candles[instIdx][0], s.Bars, (size_t)s.Count * sizeof(CandleBar));
            eng->CandleCounts[instIdx] = s.Count;
            eng->HasLiveCandles[instIdx] = true;
            if (MarketPollContext* mkt = GetMarketPollContext()) mkt->HasLiveCandles[instIdx] = true;
            if (s.HistoryExhausted) eng->CandleHistoryExhausted[instIdx] = true;
        }
    }

    bool CandleCacheOnWsBar(EngineState* eng, const SChar* instId, u32 barIdx, const CandleBar& rawBar, bool isSwapRawUnits,
                            bool freshWsTrade, bool* outTouchedSelected)
    {
        if (outTouchedSelected) *outTouchedSelected = false;
        if (!eng || !instId || !instId[0] || barIdx >= MaxBarIntervals || !g_slots || UI::IsAutomated()) return false;

        const i32 instIdx = FindInstrumentIndex(eng, instId);
        CandleBar bar = rawBar;
        if (instIdx >= 0 && isSwapRawUnits)
        {
            const f64 ctVal = eng->Instruments[instIdx].ContractVal > 0.0 ? eng->Instruments[instIdx].ContractVal : 1.0;
            bar.Volume *= ctVal;
        }

        CachedInstSlot* slot = FindSlot(instId);
        if (!slot) return false;
        CachedSeries& s = slot->Tf[barIdx];
        if (!s.Bars || s.Count == 0 || s.ProvisionalRollup) return false;

        bool mutated = false;
        CandleBar& tip = s.Bars[s.Count - 1];
        if (bar.TimestampMs == tip.TimestampMs)
        {
            tip.Open = bar.Open;
            tip.High = MaxF64(bar.High, tip.High);
            tip.Low = (tip.Low > 0.0) ? MinF64(bar.Low, tip.Low) : bar.Low;
            tip.Volume = MaxF64(bar.Volume, tip.Volume);
            if (!freshWsTrade && bar.Close > 0.0) tip.Close = bar.Close;
            mutated = true;
        }
        else if (bar.TimestampMs > tip.TimestampMs)
        {
            if (s.Count < MaxCandles)
            {
                s.Bars[s.Count++] = bar;
            }
            else
            {
                memmove(&s.Bars[0], &s.Bars[1], (size_t)(MaxCandles - 1) * sizeof(CandleBar));
                s.Bars[MaxCandles - 1] = bar;
            }
            mutated = true;
        }
        else if (s.Count >= 2 && bar.TimestampMs == s.Bars[s.Count - 2].TimestampMs)
        {
            s.Bars[s.Count - 2] = bar;
            mutated = true;
        }

        if (mutated)
        {
            s.DiskDirty = true;
            if (instIdx >= 0 && (u32)instIdx == eng->SelectedInstrument && barIdx == eng->SelectedBarIndex && outTouchedSelected)
                *outTouchedSelected = true;
        }
        return mutated;
    }

    bool CandleCacheIsSeriesAuthoritative(const SChar* instId, u32 barIdx)
    {
        if (!g_slots || !instId || barIdx >= MaxBarIntervals) return false;
        const CachedInstSlot* slot = FindSlot(instId);
        return slot && slot->Tf[barIdx].AuthoritativeLive && !slot->Tf[barIdx].ProvisionalRollup;
    }

    void CandleCacheTick(EngineState* eng, u64 frameTimeUs)
    {
        if (!eng || !g_slots || !g_warmup || !g_flush || UI::IsAutomated() || eng->AutomationMode || eng->InstrumentCount == 0) return;

        const u32 selIdx = eng->SelectedInstrument < eng->InstrumentCount ? eng->SelectedInstrument : 0u;
        const u32 selBar = eng->SelectedBarIndex < MaxBarIntervals ? eng->SelectedBarIndex : 2u;
        const InstrumentSpec& sel = eng->Instruments[selIdx];
        HistoryFetchContext* hist = GetHistoryFetchContext();
        CachedInstSlot* slot = FindOrAllocSlot(sel.InstId);

        // 1. Speculative active history prefetch (~900 bars cushion)
        if (slot && hist && hist->ReqId == Http::InvalidRequestId && !eng->CandleHistoryLoading[selIdx])
        {
            CachedSeries& active = slot->Tf[selBar];
            if (active.AuthoritativeLive && !active.ProvisionalRollup && active.AutoPrefetchPages < 2 && active.Count < 900 &&
                !active.HistoryExhausted && frameTimeUs >= active.LastSyncUs + 250000ull)
            {
                active.AutoPrefetchPages++;
                RestRequestMoreHistory(eng, selIdx);
            }
        }

        // 2. Single-slot sequential 6-TF background warmup (respects LoopUI's 8-HTTP-request cap)
        if (slot && g_warmup->ReqId == Http::InvalidRequestId && (!hist || hist->ReqId == Http::InvalidRequestId) &&
            !RestIsMarketPollInFlight())
        {
            for (u32 b = 0; b < MaxBarIntervals; b++)
            {
                if (b == selBar) continue;
                CachedSeries& s = slot->Tf[b];
                if (s.AuthoritativeLive && !s.ProvisionalRollup) continue;
                if (s.LastWarmupAttemptUs > 0 && frameTimeUs >= s.LastWarmupAttemptUs &&
                    (frameTimeUs - s.LastWarmupAttemptUs) < 30000000ull)
                    continue;

                if (s.Count == 0 && eng->AppDataDir[0] && EnsureSeriesBuffer(&s))
                {
                    const u32 loaded = LoadCandleVaultFile(eng->AppDataDir, sel.InstId, b, s.Bars, MaxCandles);
                    if (loaded >= 2)
                    {
                        s.Count = loaded;
                        s.HistoryExhausted = (loaded >= MaxCandles);
                    }
                }

                s.LastWarmupAttemptUs = frameTimeUs;
                g_warmup->Engine = eng;
                SStr_Copy(g_warmup->InstId, sel.InstId);
                g_warmup->BarIndex = b;
                SChar url[256];
                SStr_Format(url, S("%s/api/v5/market/candles?instId=%s&bar=%s&limit=300"), OkxRestBaseUrl(eng->Prefs.Site), sel.InstId,
                            BarIntervalName(b));
                Http::Request req = {};
                req.Method = Http::Method::Get;
                req.Url = url;
                req.ResponseCallback = OnWarmupCandlesResponse;
                req.UserData = g_warmup;
                g_warmup->ReqId = Http::Start(req);
                break;
            }
        }

        // 3. Throttled non-blocking async .obk disk vault flush (at most 1 series every 4s)
        if (!g_flush->InFlight && eng->AppDataDir[0] && frameTimeUs >= g_lastFlushCheckUs + 4000000ull)
        {
            g_lastFlushCheckUs = frameTimeUs;
            for (u32 i = 0; i < MaxCachedInstSlots; i++)
            {
                CachedInstSlot& sl = g_slots[i];
                if (!sl.Used) continue;
                for (u32 b = 0; b < MaxBarIntervals; b++)
                {
                    CachedSeries& s = sl.Tf[b];
                    if (!s.DiskDirty || !s.AuthoritativeLive || s.ProvisionalRollup || !s.Bars || s.Count < 5) continue;
                    if (s.LastFlushUs > 0 && frameTimeUs < s.LastFlushUs + 4000000ull) continue;

                    SStr_Copy(g_flush->AppDataDir, eng->AppDataDir);
                    SStr_Copy(g_flush->InstId, sl.InstId);
                    g_flush->BarIndex = b;
                    g_flush->Count = s.Count;
                    memcpy(g_flush->BarsCopy, s.Bars, (size_t)s.Count * sizeof(CandleBar));
                    s.DiskDirty = false;
                    s.LastFlushUs = frameTimeUs;
                    g_flush->Ok = false;
                    g_flush->Handle = Tasks::Submit(RunVaultFlush, OnVaultFlushDone, g_flush);
                    if (Tasks::IsValid(g_flush->Handle))
                    {
                        g_flush->InFlight = true;
                        return;
                    }
                    s.DiskDirty = true;
                    return;
                }
            }
        }
    }
} // namespace Trade::Bridge::Detail
