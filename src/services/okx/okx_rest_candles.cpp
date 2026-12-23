#include "loopui/loopui.h"
#include "services/okx/okx_internal.h"

#include <cmath>
#include <stdint.h>
#include <string.h>

namespace Trade::Bridge::Detail
{
    namespace
    {
        void OnCandlesResponse(Http::Response* resp)
        {
            if (!resp) return;
            MarketPollContext* ctx = (MarketPollContext*)resp->UserData;
            if (!ctx || resp->Id == Http::InvalidRequestId || resp->Id != ctx->CandleReq) return;
            ctx->CandleReq = Http::InvalidRequestId;

            EngineState* eng = ctx->Engine;
            if (!eng || ctx->CandleReqBarIndex != eng->SelectedBarIndex) return;

            const i32 foundIdx = FindInstrumentIndex(eng, ctx->CandleReqInstId);
            if (foundIdx < 0) return;
            const u32 instIdx = (u32)foundIdx;
            SyncMarketPollSlot(ctx, eng, instIdx);

            auto fallbackToOfflineSeedIfNeeded = [&]()
            {
                if (!eng->HasLiveCandles[instIdx] && !IsWebSocketConnected())
                {
                    ctx->OfflineFallbackActive = true;
                    eng->MarketStreamMode = StreamMode::OfflineSim;
                    eng->CandleResetRevision[instIdx]++;
                }
            };

            Json::Value root = {};
            bool ok = false;
            ParseUtf8HttpBody(resp, &root, &ok);
            if (!ok)
            {
                fallbackToOfflineSeedIfNeeded();
                return;
            }

            const Json::Value* arr = UnwrapOkxData(&root);
            if (!Json::IsArray(arr) || arr->ArrayValue.Count < 5)
            {
                fallbackToOfflineSeedIfNeeded();
                return;
            }

            const InstrumentSpec& spec = eng->Instruments[instIdx];
            const bool isSwap = (spec.Type == InstType::Swap);
            const f64 ctVal = spec.ContractVal > 0.0 ? spec.ContractVal : 1.0;

            const u32 rawCount = arr->ArrayValue.Count < MaxCandles ? arr->ArrayValue.Count : MaxCandles;
            CandleBar* incoming = SArena_PushArrayRaw<CandleBar>(resp->Arena, rawCount);
            u32 inCount = 0;

            // OKX returns newest first; reverse into chronological oldest -> newest
            for (i32 i = (i32)rawCount - 1; i >= 0; i--)
            {
                const Json::Value* row = &arr->ArrayValue.Items[i];
                CandleBar b = {};
                if (ParseOkxCandleRow(row, isSwap, ctVal, &b))
                {
                    incoming[inCount++] = b;
                }
            }

            if (inCount < 5)
            {
                fallbackToOfflineSeedIfNeeded();
                return;
            }

            ctx->OfflineFallbackActive = false;
            if (!UI::IsAutomated() && eng->MarketStreamMode == StreamMode::OfflineSim)
            {
                eng->MarketStreamMode = IsWebSocketConnected() ? StreamMode::WebSocketLive : StreamMode::RestPolling;
            }

            const bool hadLiveCandles = ctx->HasLiveCandles[instIdx] && eng->HasLiveCandles[instIdx] && eng->CandleCounts[instIdx] > 0;
            const bool hasLivePrice =
                ctx->HasLiveTicker[instIdx] || eng->HasLiveBook[instIdx] || ctx->HasLiveTrades[instIdx] || hadLiveCandles;

            if (!hadLiveCandles)
            {
                memcpy(&eng->Candles[instIdx][0], incoming, inCount * sizeof(CandleBar));
                eng->CandleCounts[instIdx] = inCount;
                ctx->HasLiveCandles[instIdx] = true;
                eng->HasLiveCandles[instIdx] = true;
                eng->CandleHistoryExhausted[instIdx] = false;
                eng->CandleResetRevision[instIdx]++;
            }
            else
            {
                // Preserve older deep-paginated history strictly preceding incoming[0] AND any newer WS bars > incoming[inCount - 1]
                const u64 firstIncomingTs = incoming[0].TimestampMs;
                const u64 lastIncomingTs = incoming[inCount - 1].TimestampMs;
                const u32 oldCount = eng->CandleCounts[instIdx];

                CandleBar newerTail[16] = {};
                u32 newerCount = 0;
                u32 newerStart = oldCount;
                while (newerStart > 0 && eng->Candles[instIdx][newerStart - 1].TimestampMs > lastIncomingTs)
                    newerStart--;
                for (u32 k = newerStart; k < oldCount && newerCount < 16; k++)
                    newerTail[newerCount++] = eng->Candles[instIdx][k];

                // If WS was updating the matching tip bar while the REST snapshot was in flight, preserve expanded High/Low/Volume/Close
                if (newerCount == 0 && newerStart > 0 && eng->Candles[instIdx][newerStart - 1].TimestampMs == lastIncomingTs)
                {
                    const CandleBar& liveTip = eng->Candles[instIdx][newerStart - 1];
                    CandleBar& restTip = incoming[inCount - 1];
                    restTip.High = MaxF64(restTip.High, liveTip.High);
                    restTip.Low =
                        restTip.Low > 0.0 && liveTip.Low > 0.0 ? MinF64(restTip.Low, liveTip.Low) : MaxF64(restTip.Low, liveTip.Low);
                    restTip.Volume = MaxF64(restTip.Volume, liveTip.Volume);
                    if (IsWebSocketConnected() && eng->Instruments[instIdx].LastPrice > 0.0)
                    {
                        const f64 livePx = eng->Instruments[instIdx].LastPrice;
                        restTip.Close = livePx;
                        if (livePx > restTip.High) restTip.High = livePx;
                        if (restTip.Low <= 0.0 || livePx < restTip.Low) restTip.Low = livePx;
                    }
                }

                u32 keepOlder = 0;
                while (keepOlder < newerStart && eng->Candles[instIdx][keepOlder].TimestampMs < firstIncomingTs)
                    keepOlder++;

                const u32 incomingAndNewer = inCount + newerCount;
                const u32 effectiveInCount =
                    incomingAndNewer <= MaxCandles ? inCount : (MaxCandles > newerCount ? MaxCandles - newerCount : 0);
                const u32 effectiveNewer =
                    incomingAndNewer <= MaxCandles ? newerCount : (newerCount <= MaxCandles ? newerCount : MaxCandles);
                const u32 tailTotal = effectiveInCount + effectiveNewer;

                if (keepOlder + tailTotal <= MaxCandles)
                {
                    if (effectiveInCount > 0)
                        memcpy(&eng->Candles[instIdx][keepOlder], incoming + (inCount - effectiveInCount),
                               effectiveInCount * sizeof(CandleBar));
                    if (effectiveNewer > 0)
                        memcpy(&eng->Candles[instIdx][keepOlder + effectiveInCount], newerTail + (newerCount - effectiveNewer),
                               effectiveNewer * sizeof(CandleBar));
                    eng->CandleCounts[instIdx] = keepOlder + tailTotal;
                }
                else
                {
                    const u32 maxKeep = MaxCandles > tailTotal ? (MaxCandles - tailTotal) : 0;
                    const u32 dropPrefix = keepOlder > maxKeep ? (keepOlder - maxKeep) : 0;
                    if (maxKeep > 0 && dropPrefix > 0)
                        memmove(&eng->Candles[instIdx][0], &eng->Candles[instIdx][dropPrefix], maxKeep * sizeof(CandleBar));
                    if (effectiveInCount > 0)
                        memcpy(&eng->Candles[instIdx][maxKeep], incoming + (inCount - effectiveInCount),
                               effectiveInCount * sizeof(CandleBar));
                    if (effectiveNewer > 0)
                        memcpy(&eng->Candles[instIdx][maxKeep + effectiveInCount], newerTail + (newerCount - effectiveNewer),
                               effectiveNewer * sizeof(CandleBar));
                    eng->CandleCounts[instIdx] = maxKeep + tailTotal;
                }
            }

            const u32 finalCount = eng->CandleCounts[instIdx];
            if (finalCount > 0)
            {
                InstrumentSpec& s = eng->Instruments[instIdx];
                if (!hasLivePrice || s.LastPrice <= 0.0)
                {
                    s.LastPrice = eng->Candles[instIdx][finalCount - 1].Close;
                    if (s.Type == InstType::Spot || s.MarkPrice <= 0.0 || !(IsWebSocketConnected() && ctx->HasLiveMarkPrice[instIdx]))
                    {
                        s.MarkPrice = s.LastPrice;
                    }
                }
                else if (!hadLiveCandles && IsWebSocketConnected() && s.LastPrice > 0.0)
                {
                    CandleBar& tip = eng->Candles[instIdx][finalCount - 1];
                    tip.Close = s.LastPrice;
                    if (s.LastPrice > tip.High) tip.High = s.LastPrice;
                    if (tip.Low <= 0.0 || s.LastPrice < tip.Low) tip.Low = s.LastPrice;
                }
                RecomputeTechnicals(eng, instIdx);
            }
        }

        void StartHistoryHttpRequest(HistoryFetchContext* hctx)
        {
            if (!hctx || !hctx->Engine) return;
            SChar url[256];
            const SChar* endpoint = hctx->TriedArchiveEndpoint ? S("https://www.okx.com/api/v5/market/history-candles")
                                                               : S("https://www.okx.com/api/v5/market/candles");
            SStr_Format(url, S("%s?instId=%s&bar=%s&after=%llu&limit=100"), endpoint, hctx->InstId, BarIntervalName(hctx->BarIndex),
                        (unsigned long long)hctx->AfterTsMs);

            Http::Request req = {};
            req.Method = Http::Method::Get;
            req.Url = url;
            req.UserData = hctx;
            req.ResponseCallback = [](Http::Response* resp)
            {
                if (!resp) return;
                HistoryFetchContext* hc = (HistoryFetchContext*)resp->UserData;
                if (!hc || resp->Id == Http::InvalidRequestId || resp->Id != hc->ReqId) return;
                hc->ReqId = Http::InvalidRequestId;

                EngineState* eng = hc->Engine;
                if (!eng) return;

                const u32 instIdx = hc->InstIndex;
                if (instIdx >= eng->InstrumentCount || hc->BarIndex != eng->SelectedBarIndex ||
                    SStr_CompareIgnoreCaseAscii(eng->Instruments[instIdx].InstId, hc->InstId) != 0)
                {
                    if (instIdx < MaxInstruments) eng->CandleHistoryLoading[instIdx] = false;
                    return;
                }

                if (!resp->Succeeded())
                {
                    eng->CandleHistoryLoading[instIdx] = false;
                    return;
                }

                Json::Value root = {};
                bool ok = false;
                ParseUtf8HttpBody(resp, &root, &ok);
                if (!ok || !Json::IsObject(&root) || !Json::Get(&root, S("code")))
                {
                    eng->CandleHistoryLoading[instIdx] = false;
                    return;
                }

                const Json::Value* arr = UnwrapOkxData(&root);
                if (!Json::IsArray(arr))
                {
                    eng->CandleHistoryLoading[instIdx] = false;
                    return;
                }

                const u32 rawCount = arr->ArrayValue.Count;
                const u32 curCount = eng->CandleCounts[instIdx];
                const u64 oldestExistingTs = curCount > 0 ? eng->Candles[instIdx][0].TimestampMs : UINT64_MAX;
                const InstrumentSpec& spec = eng->Instruments[instIdx];
                const bool isSwap = (spec.Type == InstType::Swap);
                const f64 ctVal = spec.ContractVal > 0.0 ? spec.ContractVal : 1.0;

                CandleBar* parsed = rawCount > 0 ? SArena_PushArrayRaw<CandleBar>(resp->Arena, rawCount) : nullptr;
                u32 parsedCount = 0;
                u32 validRowCount = 0;

                // OKX returns newest first; reverse into oldest -> newest and keep strictly < oldestExistingTs
                for (i32 i = (i32)rawCount - 1; i >= 0; i--)
                {
                    const Json::Value* row = &arr->ArrayValue.Items[i];
                    CandleBar b = {};
                    if (ParseOkxCandleRow(row, isSwap, ctVal, &b))
                    {
                        validRowCount++;
                        if (b.TimestampMs < oldestExistingTs) parsed[parsedCount++] = b;
                    }
                }

                if (rawCount > 0 && validRowCount == 0)
                {
                    eng->CandleHistoryLoading[instIdx] = false;
                    return;
                }

                if (parsedCount == 0)
                {
                    if (!hc->TriedArchiveEndpoint)
                    {
                        hc->TriedArchiveEndpoint = true;
                        StartHistoryHttpRequest(hc);
                        return;
                    }
                    eng->CandleHistoryLoading[instIdx] = false;
                    eng->CandleHistoryExhausted[instIdx] = true;
                    return;
                }

                const u32 room = curCount < MaxCandles ? (MaxCandles - curCount) : 0;
                const u32 take = parsedCount <= room ? parsedCount : room;
                if (take > 0)
                {
                    memmove(&eng->Candles[instIdx][take], &eng->Candles[instIdx][0], curCount * sizeof(CandleBar));
                    memcpy(&eng->Candles[instIdx][0], parsed + (parsedCount - take), take * sizeof(CandleBar));
                    eng->CandleCounts[instIdx] = curCount + take;
                }

                eng->CandleHistoryLoading[instIdx] = false;
                if (eng->CandleCounts[instIdx] >= MaxCandles) eng->CandleHistoryExhausted[instIdx] = true;

                RecomputeTechnicals(eng, instIdx);
            };

            hctx->ReqId = Http::Start(req);
            if (hctx->ReqId == Http::InvalidRequestId && hctx->InstIndex < MaxInstruments)
                hctx->Engine->CandleHistoryLoading[hctx->InstIndex] = false;
        }
    } // namespace

    void StartCandleSnapshotRequest(MarketPollContext* ctx, EngineState* eng, const InstrumentSpec& spec)
    {
        if (!ctx || !eng) return;

        if (ctx->CandleReq != Http::InvalidRequestId &&
            (SStr_CompareIgnoreCaseAscii(ctx->CandleReqInstId, spec.InstId) != 0 || ctx->CandleReqBarIndex != eng->SelectedBarIndex))
        {
            Http::Cancel(ctx->CandleReq);
            ctx->CandleReq = Http::InvalidRequestId;
        }

        if (ctx->CandleReq == Http::InvalidRequestId)
        {
            SStr_Copy(ctx->CandleReqInstId, spec.InstId);
            ctx->CandleReqBarIndex = eng->SelectedBarIndex;
            SChar url[192];
            SStr_Format(url, S("https://www.okx.com/api/v5/market/candles?instId=%s&bar=%s&limit=300"), spec.InstId,
                        BarIntervalName(eng->SelectedBarIndex));
            Http::Request req = {};
            req.Method = Http::Method::Get;
            req.Url = url;
            req.ResponseCallback = OnCandlesResponse;
            req.UserData = ctx;
            ctx->CandleReq = Http::Start(req);
        }
    }

    void RestRequestMoreHistory(EngineState* eng, u32 instIdx)
    {
        if (!eng || instIdx >= eng->InstrumentCount) return;

        const u32 curCount = eng->CandleCounts[instIdx];
        if (curCount == 0) return;
        if (curCount >= MaxCandles)
        {
            eng->CandleHistoryLoading[instIdx] = false;
            eng->CandleHistoryExhausted[instIdx] = true;
            return;
        }
        if (eng->CandleHistoryLoading[instIdx] || eng->CandleHistoryExhausted[instIdx]) return;

        if (UI::IsAutomated())
        {
            const u32 room = MaxCandles - curCount;
            const u32 addCount = room < 160u ? room : 160u;
            const u64 stepMs = (curCount >= 2 && eng->Candles[instIdx][1].TimestampMs > eng->Candles[instIdx][0].TimestampMs)
                                   ? (eng->Candles[instIdx][1].TimestampMs - eng->Candles[instIdx][0].TimestampMs)
                                   : BarIntervalDurationMs(eng->SelectedBarIndex);

            memmove(&eng->Candles[instIdx][addCount], &eng->Candles[instIdx][0], curCount * sizeof(CandleBar));

            u32 rng = 0xA5A5F00Du ^ (instIdx * 2654435761u) ^ (curCount * 2246822519u);
            auto nextRand = [&]() -> f64
            {
                rng ^= rng << 13;
                rng ^= rng >> 17;
                rng ^= rng << 5;
                return (f64)(rng & 0xFFFFu) / 65535.0;
            };

            const f64 anchorPrice =
                eng->Instruments[instIdx].LastPrice > 0.0 ? eng->Instruments[instIdx].LastPrice : eng->Candles[instIdx][addCount].Close;

            for (i32 i = (i32)addCount - 1; i >= 0; i--)
            {
                const CandleBar& newer = eng->Candles[instIdx][i + 1];
                CandleBar& b = eng->Candles[instIdx][i];
                b.TimestampMs = newer.TimestampMs > stepMs ? (newer.TimestampMs - stepMs) : 0ull;
                b.Close = newer.Open;

                const f64 volStep = MaxF64(eng->Instruments[instIdx].TickSize, b.Close * 0.0038);
                const f64 drift = (nextRand() - 0.495) * volStep;
                const f64 wave = sin((f64)(curCount + (u32)i) * 0.14 + (f64)instIdx) * (volStep * 0.32);
                b.Open = MaxF64(anchorPrice * 0.25, b.Close - drift - wave);

                const f64 hiBase = MaxF64(b.Open, b.Close);
                const f64 loBase = MinF64(b.Open, b.Close);
                b.High = hiBase + nextRand() * volStep * 0.72;
                b.Low = MaxF64(anchorPrice * 0.15, loBase - nextRand() * volStep * 0.72);
                b.Volume = (45.0 + nextRand() * 240.0) * (1000.0 / MaxF64(1.0, anchorPrice * 0.01));
            }

            eng->CandleCounts[instIdx] = curCount + addCount;
            eng->CandleHistoryLoading[instIdx] = false;
            eng->CandleHistoryExhausted[instIdx] = (eng->CandleCounts[instIdx] >= MaxCandles);
            RecomputeTechnicals(eng, instIdx);
            return;
        }

        MarketPollContext* mkt = GetMarketPollContext();
        HistoryFetchContext* hist = GetHistoryFetchContext();
        if (!hist || !mkt) return;

        // Wait for initial 300-bar live snapshot before paginating backwards from synthetic seed timestamps
        if (!mkt->HasLiveCandles[instIdx] || !eng->HasLiveCandles[instIdx])
        {
            if (!mkt->OfflineFallbackActive && mkt->CandleReq == Http::InvalidRequestId && instIdx == eng->SelectedInstrument)
                RequestMarketRefresh(eng, true);
            return;
        }

        if (hist->ReqId != Http::InvalidRequestId)
        {
            if (hist->InstIndex == instIdx && hist->BarIndex == eng->SelectedBarIndex) return;
            const u32 prevIdx = hist->InstIndex;
            Http::Cancel(hist->ReqId);
            hist->ReqId = Http::InvalidRequestId;
            if (prevIdx < MaxInstruments) eng->CandleHistoryLoading[prevIdx] = false;
        }

        hist->Engine = eng;
        hist->InstIndex = instIdx;
        hist->BarIndex = eng->SelectedBarIndex;
        SStr_Copy(hist->InstId, eng->Instruments[instIdx].InstId);
        hist->AfterTsMs = eng->Candles[instIdx][0].TimestampMs;
        hist->TriedArchiveEndpoint = false;
        eng->CandleHistoryLoading[instIdx] = true;

        StartHistoryHttpRequest(hist);
    }

    void ApplyRawBookToEngine(EngineState* eng, u32 instIdx, const f64* askPx, const f64* askRawSz, u32 askCount, const f64* bidPx,
                              const f64* bidRawSz, u32 bidCount, u64 updatedMs, bool updateLastFromMid)
    {
        if (!eng || instIdx >= eng->InstrumentCount) return;
        OrderBookSnapshot& book = eng->Books[instIdx];
        const InstrumentSpec& spec = eng->Instruments[instIdx];
        const f64 ctFactor = (spec.Type == InstType::Swap) ? (spec.ContractVal > 0.0 ? spec.ContractVal : 1.0) : 1.0;

        book.AskCount = 0;
        f64 cumAsk = 0.0;
        for (u32 i = 0; i < askCount && book.AskCount < MaxBookLevels; i++)
        {
            if (askPx[i] <= 0.0 || askRawSz[i] <= 0.0) continue;
            const f64 sz = askRawSz[i] * ctFactor;
            cumAsk += sz;
            book.Asks[book.AskCount++] = {askPx[i], sz, cumAsk};
        }

        book.BidCount = 0;
        f64 cumBid = 0.0;
        for (u32 i = 0; i < bidCount && book.BidCount < MaxBookLevels; i++)
        {
            if (bidPx[i] <= 0.0 || bidRawSz[i] <= 0.0) continue;
            const f64 sz = bidRawSz[i] * ctFactor;
            cumBid += sz;
            book.Bids[book.BidCount++] = {bidPx[i], sz, cumBid};
        }

        if (book.AskCount > 0 || book.BidCount > 0) eng->HasLiveBook[instIdx] = true;
        FinalizeOrderBookMetrics(eng, instIdx, updatedMs, updateLastFromMid);
    }

    void FinalizeOrderBookMetrics(EngineState* eng, u32 instIdx, u64 updatedMs, bool updateLastFromMid)
    {
        OrderBookSnapshot& book = eng->Books[instIdx];
        SStr_Copy(book.InstId, eng->Instruments[instIdx].InstId);
        if (updatedMs >= MinValidEpochMs && updatedMs > book.UpdatedMs) book.UpdatedMs = updatedMs;

        if (book.AskCount > 0 && book.BidCount > 0)
        {
            book.Spread = book.Asks[0].Price - book.Bids[0].Price;
            const f64 mid = (book.Asks[0].Price + book.Bids[0].Price) * 0.5;
            book.SpreadBps = mid > 0.0 ? (book.Spread / mid) * 10000.0 : 0.0;
            const f64 totA = book.Asks[book.AskCount - 1].CumSize;
            const f64 totB = book.Bids[book.BidCount - 1].CumSize;
            book.ImbalancePct = (totA + totB) > 1e-9 ? ((totB - totA) / (totA + totB)) * 100.0 : 0.0;
            if (updateLastFromMid || eng->Instruments[instIdx].LastPrice <= 0.0)
            {
                eng->Instruments[instIdx].LastPrice = mid;
                if (eng->Instruments[instIdx].MarkPrice <= 0.0) eng->Instruments[instIdx].MarkPrice = mid;
            }
        }
    }

    void RestOnBarChanged(EngineState* eng)
    {
        HistoryFetchContext* hist = GetHistoryFetchContext();
        if (hist && hist->ReqId != Http::InvalidRequestId)
        {
            Http::Cancel(hist->ReqId);
            hist->ReqId = Http::InvalidRequestId;
        }
        MarketPollContext* mkt = GetMarketPollContext();
        if (mkt && eng)
        {
            for (u32 i = 0; i < MaxInstruments; i++)
            {
                mkt->HasLiveCandles[i] = false;
                eng->HasLiveCandles[i] = false;
                eng->CandleResetRevision[i]++;
                eng->CandleHistoryLoading[i] = false;
                eng->CandleHistoryExhausted[i] = false;
            }
        }
    }
} // namespace Trade::Bridge::Detail
