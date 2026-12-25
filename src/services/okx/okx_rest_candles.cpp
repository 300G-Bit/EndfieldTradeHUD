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
            const u64 nowUs = UI::GetFrameTimeUs();

            CandleCacheOnRestBars(eng, instIdx, ctx->CandleReqBarIndex, incoming, inCount, true, false, nowUs);
            if (!hadLiveCandles)
            {
                ctx->HasLiveCandles[instIdx] = true;
                eng->HasLiveCandles[instIdx] = true;
                eng->CandleHistoryExhausted[instIdx] = false;
                eng->CandleResetRevision[instIdx]++;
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
            const SChar* baseUrl = OkxRestBaseUrl(hctx->Engine->Prefs.Site);
            const SChar* path = hctx->TriedArchiveEndpoint ? S("/api/v5/market/history-candles") : S("/api/v5/market/candles");
            const u32 reqLimit = hctx->TriedArchiveEndpoint ? 100u : 300u;
            SStr_Format(url, S("%s%s?instId=%s&bar=%s&after=%llu&limit=%u"), baseUrl, path, hctx->InstId, BarIntervalName(hctx->BarIndex),
                        (unsigned long long)hctx->AfterTsMs, reqLimit);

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
                    CandleCacheOnRestBars(eng, instIdx, hc->BarIndex, parsed + (parsedCount - take), take, false,
                                          eng->CandleCounts[instIdx] + take >= MaxCandles, UI::GetFrameTimeUs());
                }
                else if (eng->CandleCounts[instIdx] >= MaxCandles)
                {
                    eng->CandleHistoryExhausted[instIdx] = true;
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
            SChar url[256];
            SStr_Format(url, S("%s/api/v5/market/candles?instId=%s&bar=%s&limit=300"), OkxRestBaseUrl(eng->Prefs.Site), spec.InstId,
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
                eng->CandleHistoryLoading[i] = false;
                eng->CandleHistoryExhausted[i] = false;
            }
        }
    }
} // namespace Trade::Bridge::Detail
