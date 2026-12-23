#include "loopui/loopui.h"
#include "services/okx/okx_internal.h"

#include <cmath>
#include <stdint.h>
#include <string.h>

namespace Trade::Bridge::Detail
{
    namespace
    {
        MarketPollContext* g_mkt = nullptr;
        HistoryFetchContext* g_hist = nullptr;

        void StartTickerPoll(bool isSwap);

        void CancelHttpReqSlot(Http::RequestId* ioSlot)
        {
            if (ioSlot && *ioSlot != Http::InvalidRequestId)
            {
                Http::Cancel(*ioSlot);
                *ioSlot = Http::InvalidRequestId;
            }
        }

        void StartScopedInstGet(Http::RequestId* ioSlot, SChar* slotInstId, const SChar* wantInstId, const SChar* url, Http::ResponseFn cb)
        {
            if (*ioSlot != Http::InvalidRequestId && SStr_CompareIgnoreCaseAscii(slotInstId, wantInstId) != 0) CancelHttpReqSlot(ioSlot);

            if (*ioSlot == Http::InvalidRequestId)
            {
                SStr_Copy(slotInstId, 32, wantInstId);
                Http::Request req = {};
                req.Method = Http::Method::Get;
                req.Url = url;
                req.ResponseCallback = cb;
                req.UserData = g_mkt;
                *ioSlot = Http::Start(req);
            }
        }

        bool ClaimMarketJsonArray(Http::Response* resp, Http::RequestId MarketPollContext::* reqMember, Json::Value* outRoot,
                                  MarketPollContext** outCtx, EngineState** outEng, const Json::Value** outArr)
        {
            if (!resp || !outRoot) return false;
            MarketPollContext* ctx = (MarketPollContext*)resp->UserData;
            if (!ctx || resp->Id == Http::InvalidRequestId || resp->Id != ctx->*reqMember) return false;
            ctx->*reqMember = Http::InvalidRequestId;
            if (!ctx->Engine) return false;

            bool ok = false;
            ParseUtf8HttpBody(resp, outRoot, &ok);
            if (!ok) return false;

            const Json::Value* arr = UnwrapOkxData(outRoot);
            if (!Json::IsArray(arr) || arr->ArrayValue.Count == 0) return false;

            *outCtx = ctx;
            *outEng = ctx->Engine;
            *outArr = arr;
            return true;
        }

        void HandleTickersHttpResponse(Http::Response* resp, bool isSwap)
        {
            Json::Value root = {};
            MarketPollContext* ctx = nullptr;
            EngineState* eng = nullptr;
            const Json::Value* arr = nullptr;
            if (!ClaimMarketJsonArray(resp, isSwap ? &MarketPollContext::TickerSwapReq : &MarketPollContext::TickerSpotReq, &root, &ctx,
                                      &eng, &arr))
                return;

            bool touchedSelCandles = false;
            u64 latestTs = 0;

            for (u32 i = 0; i < arr->ArrayValue.Count; i++)
            {
                const Json::Value* item = &arr->ArrayValue.Items[i];
                if (!Json::IsObject(item)) continue;
                const SChar* instId = Json::AsString(Json::Get(item, S("instId")));
                if (!instId || !instId[0]) continue;

                const f64 last = ParseJsonNumberFlexible(Json::Get(item, S("last")), 0.0);
                const f64 open24 = ParseJsonNumberFlexible(Json::Get(item, S("open24h")), 0.0);
                const f64 high24 = ParseJsonNumberFlexible(Json::Get(item, S("high24h")), 0.0);
                const f64 low24 = ParseJsonNumberFlexible(Json::Get(item, S("low24h")), 0.0);
                const f64 vol24 = ParseJsonNumberFlexible(Json::Get(item, S("vol24h")), 0.0);
                const f64 volCcy24 = ParseJsonNumberFlexible(Json::Get(item, S("volCcy24h")), 0.0);
                const u64 ts = ParseJsonU64Flexible(Json::Get(item, S("ts")), 0);
                if (ts >= MinValidEpochMs && ts > latestTs) latestTs = ts;

                ApplyTickerToEngine(eng, instId, isSwap, last, open24, high24, low24, vol24, volCcy24, ts, false, &touchedSelCandles);
            }

            NoteLiveMarketTimestampMs(eng, latestTs);
            if (touchedSelCandles && eng->SelectedInstrument < eng->InstrumentCount) RecomputeTechnicals(eng, eng->SelectedInstrument);
            StepMarketAndMatching(eng, EffectiveMarketNowSec(UI::GetFrameTimeUs()));
        }

        void OnSwapTickersResponse(Http::Response* resp)
        {
            HandleTickersHttpResponse(resp, true);
        }
        void OnSpotTickersResponse(Http::Response* resp)
        {
            HandleTickersHttpResponse(resp, false);
        }

        void StartTickerPoll(bool isSwap)
        {
            if (!g_mkt || UI::IsAutomated()) return;
            Http::RequestId& reqSlot = isSwap ? g_mkt->TickerSwapReq : g_mkt->TickerSpotReq;
            if (reqSlot != Http::InvalidRequestId) return;

            Http::Request req = {};
            req.Method = Http::Method::Get;
            req.Url = isSwap ? S("https://www.okx.com/api/v5/market/tickers?instType=SWAP")
                             : S("https://www.okx.com/api/v5/market/tickers?instType=SPOT");
            req.ResponseCallback = isSwap ? OnSwapTickersResponse : OnSpotTickersResponse;
            req.UserData = g_mkt;
            reqSlot = Http::Start(req);
        }

        void OnOrderBookResponse(Http::Response* resp)
        {
            Json::Value root = {};
            MarketPollContext* ctx = nullptr;
            EngineState* eng = nullptr;
            const Json::Value* arr = nullptr;
            if (!ClaimMarketJsonArray(resp, &MarketPollContext::BookReq, &root, &ctx, &eng, &arr)) return;

            const i32 foundIdx = FindInstrumentIndex(eng, ctx->BookReqInstId);
            if (foundIdx < 0) return;

            const u32 instIdx = (u32)foundIdx;
            const Json::Value* bObj = &arr->ArrayValue.Items[0];
            if (!Json::IsObject(bObj)) return;

            const u64 ts = ParseJsonU64Flexible(Json::Get(bObj, S("ts")), 0);
            const OrderBookSnapshot& curBook = eng->Books[instIdx];
            if (SStr_CompareIgnoreCaseAscii(curBook.InstId, eng->Instruments[instIdx].InstId) == 0 && curBook.AskCount >= 5 &&
                curBook.BidCount >= 5 && curBook.UpdatedMs >= MinValidEpochMs && ts >= MinValidEpochMs && ts < curBook.UpdatedMs)
            {
                return;
            }

            f64 askPx[MaxBookLevels] = {}, askRaw[MaxBookLevels] = {};
            f64 bidPx[MaxBookLevels] = {}, bidRaw[MaxBookLevels] = {};
            u32 askCount = 0, bidCount = 0;
            ParseJsonBookSideSorted(Json::Get(bObj, S("asks")), true, askPx, askRaw, MaxBookLevels, &askCount);
            ParseJsonBookSideSorted(Json::Get(bObj, S("bids")), false, bidPx, bidRaw, MaxBookLevels, &bidCount);
            if (askCount == 0 && bidCount == 0) return;

            NoteLiveMarketTimestampMs(eng, ts);
            const u64 effectiveBookTs = ts >= MinValidEpochMs ? ts : GetMaxLiveMarketTimestampMs();
            ApplyRawBookToEngine(eng, instIdx, askPx, askRaw, askCount, bidPx, bidRaw, bidCount, effectiveBookTs, !IsWebSocketConnected());
            StepMarketAndMatching(eng, EffectiveMarketNowSec(UI::GetFrameTimeUs()));
        }

        void OnTradesResponse(Http::Response* resp)
        {
            Json::Value root = {};
            MarketPollContext* ctx = nullptr;
            EngineState* eng = nullptr;
            const Json::Value* arr = nullptr;
            if (!ClaimMarketJsonArray(resp, &MarketPollContext::TradesReq, &root, &ctx, &eng, &arr)) return;

            const i32 foundIdx = FindInstrumentIndex(eng, ctx->TradesReqInstId);
            if (foundIdx < 0) return;
            const u32 instIdx = (u32)foundIdx;
            SyncMarketPollSlot(ctx, eng, instIdx);

            ParsedRawTrade items[MaxRecentTrades] = {};
            u32 count = 0;
            for (u32 i = 0; i < arr->ArrayValue.Count && count < MaxRecentTrades; i++)
            {
                ParsedRawTrade tr = {};
                if (ParseOkxTradeObject(&arr->ArrayValue.Items[i], ctx->TradesReqInstId, &tr)) items[count++] = tr;
            }
            if (count == 0) return;

            const bool newestFirst = (count > 1) && ((items[0].TradeId > 0 && items[count - 1].TradeId > 0)
                                                         ? (items[0].TradeId > items[count - 1].TradeId)
                                                         : (items[0].TimestampMs > items[count - 1].TimestampMs));
            if (newestFirst)
            {
                for (u32 l = 0, r = count - 1; l < r; l++, r--)
                {
                    const ParsedRawTrade tmp = items[l];
                    items[l] = items[r];
                    items[r] = tmp;
                }
            }

            const bool hadLiveTrades = ctx->HasLiveTrades[instIdx];
            const u32 preCount = eng->RecentTradeCounts[instIdx];
            const u64 oldestLiveTs = (hadLiveTrades && preCount > 0) ? eng->RecentTrades[instIdx][preCount - 1].TimestampMs : UINT64_MAX;

            u64 latestTs = 0;
            bool touchedCandles = false;
            for (u32 k = 0; k < count; k++)
            {
                if (items[k].TimestampMs >= MinValidEpochMs && items[k].TimestampMs > latestTs) latestTs = items[k].TimestampMs;
                ApplyLiveTradeToEngine(eng, instIdx, items[k].Price, items[k].RawSize, items[k].Side, items[k].TimestampMs,
                                       items[k].TradeId, false, &touchedCandles);
            }

            if (hadLiveTrades && oldestLiveTs < UINT64_MAX && eng->RecentTradeCounts[instIdx] < MaxRecentTrades)
            {
                const InstrumentSpec& s = eng->Instruments[instIdx];
                const f64 ctFactor = (s.Type == InstType::Swap) ? (s.ContractVal > 0.0 ? s.ContractVal : 1.0) : 1.0;
                for (i32 k = (i32)count - 1; k >= 0 && eng->RecentTradeCounts[instIdx] < MaxRecentTrades; k--)
                {
                    if (items[k].TimestampMs > 0 && items[k].TimestampMs < oldestLiveTs)
                    {
                        const u32 slot = eng->RecentTradeCounts[instIdx]++;
                        eng->RecentTrades[instIdx][slot] = {items[k].Price, items[k].RawSize * ctFactor, items[k].Side,
                                                            items[k].TimestampMs};
                    }
                }
            }

            NoteLiveMarketTimestampMs(eng, latestTs);
            if (touchedCandles) RecomputeTechnicals(eng, instIdx);
            StepMarketAndMatching(eng, EffectiveMarketNowSec(UI::GetFrameTimeUs()));
        }

        void OnFundingRateResponse(Http::Response* resp)
        {
            Json::Value root = {};
            MarketPollContext* ctx = nullptr;
            EngineState* eng = nullptr;
            const Json::Value* arr = nullptr;
            if (!ClaimMarketJsonArray(resp, &MarketPollContext::FundingReq, &root, &ctx, &eng, &arr)) return;

            const Json::Value* item = &arr->ArrayValue.Items[0];
            if (!Json::IsObject(item)) return;

            const SChar* instId = Json::AsString(Json::Get(item, S("instId")), ctx->FundingReqInstId);
            const i32 idx = FindInstrumentIndex(eng, instId);
            if (idx < 0) return;

            InstrumentSpec& s = eng->Instruments[idx];
            f64 curRate = 0.0;
            if (TryParseJsonNumberFlexible(Json::Get(item, S("fundingRate")), &curRate))
            {
                s.FundingRate = curRate;
                f64 nextRate = 0.0;
                s.NextFundingRate = TryParseJsonNumberFlexible(Json::Get(item, S("nextFundingRate")), &nextRate) ? nextRate : curRate;
            }
            const u64 fTime = ParseJsonU64Flexible(Json::Get(item, S("fundingTime")), 0);
            if (fTime >= MinValidEpochMs) s.NextFundingTimeMs = fTime;
            ctx->HasLiveSwapAux[idx] = true;
        }

        void OnOpenInterestResponse(Http::Response* resp)
        {
            Json::Value root = {};
            MarketPollContext* ctx = nullptr;
            EngineState* eng = nullptr;
            const Json::Value* arr = nullptr;
            if (!ClaimMarketJsonArray(resp, &MarketPollContext::OpenInterestReq, &root, &ctx, &eng, &arr)) return;

            const Json::Value* item = &arr->ArrayValue.Items[0];
            if (!Json::IsObject(item)) return;

            const SChar* instId = Json::AsString(Json::Get(item, S("instId")), ctx->OiReqInstId);
            const i32 idx = FindInstrumentIndex(eng, instId);
            if (idx < 0) return;

            InstrumentSpec& s = eng->Instruments[idx];
            const f64 ctVal = s.ContractVal > 0.0 ? s.ContractVal : 1.0;
            const f64 oiCcy = ParseJsonNumberFlexible(Json::Get(item, S("oiCcy")), 0.0);
            const f64 oiRaw = ParseJsonNumberFlexible(Json::Get(item, S("oi")), 0.0);
            const f64 oiUsd = ParseJsonNumberFlexible(Json::Get(item, S("oiUsd")), 0.0);
            const f64 oiBase = oiCcy > 0.0 ? oiCcy : (oiRaw * ctVal);
            if (oiBase > 0.0)
            {
                s.OpenInterestBase = oiBase;
                s.OpenInterestUsd = oiUsd > 0.0 ? oiUsd : (oiBase * s.LastPrice);
                ctx->HasLiveSwapAux[idx] = true;
            }
        }

        void HandleCatalogInstrumentsResponse(Http::Response* resp, bool isSwap)
        {
            Json::Value root = {};
            MarketPollContext* ctx = nullptr;
            EngineState* eng = nullptr;
            const Json::Value* arr = nullptr;
            if (!ClaimMarketJsonArray(resp, isSwap ? &MarketPollContext::CatalogSwapReq : &MarketPollContext::CatalogSpotReq, &root, &ctx,
                                      &eng, &arr))
                return;
            (void)ctx;

            auto parseInstCategory = [](const Json::Value* v) -> InstCategory
            {
                const u32 code = (u32)ParseJsonU64Flexible(v, 0);
                if (code == 3) return InstCategory::UsStock;
                if (code == 4) return InstCategory::Metals;
                if (code == 5) return InstCategory::Commodity;
                if (code == 6) return InstCategory::Forex;
                if (code == 7) return InstCategory::Bonds;
                return InstCategory::Crypto;
            };

            for (u32 i = 0; i < arr->ArrayValue.Count; i++)
            {
                const Json::Value* item = &arr->ArrayValue.Items[i];
                if (!Json::IsObject(item)) continue;

                const SChar* state = Json::AsString(Json::Get(item, S("state")));
                if (SStr_CompareIgnoreCaseAscii(state, S("live")) != 0) continue;

                const SChar* instId = Json::AsString(Json::Get(item, S("instId")));
                if (!instId || !instId[0]) continue;

                SChar baseCcy[16] = {};
                SChar quoteCcy[12] = {};
                const InstCategory category = parseInstCategory(Json::Get(item, S("instCategory")));
                const f64 tickSz = ParseJsonNumberFlexible(Json::Get(item, S("tickSz")), 0.0);
                const f64 lotRaw = ParseJsonNumberFlexible(Json::Get(item, S("lotSz")), 0.0);
                f64 ctVal = 1.0;

                if (isSwap)
                {
                    const SChar* ctType = Json::AsString(Json::Get(item, S("ctType")));
                    const SChar* settleCcy = Json::AsString(Json::Get(item, S("settleCcy")));
                    if (SStr_CompareIgnoreCaseAscii(ctType, S("linear")) != 0 || SStr_CompareIgnoreCaseAscii(settleCcy, S("USDT")) != 0)
                        continue;
                    ctVal = ParseJsonNumberFlexible(Json::Get(item, S("ctVal")), 1.0);
                    if (ctVal <= 0.0) ctVal = 1.0;
                }
                else if (SStr_CompareIgnoreCaseAscii(Json::AsString(Json::Get(item, S("quoteCcy"))), S("USDT")) != 0)
                {
                    continue;
                }

                const SChar* rawBase = Json::AsString(Json::Get(item, isSwap ? S("ctValCcy") : S("baseCcy")));
                if (rawBase && rawBase[0])
                    SStr_Copy(baseCcy, rawBase);
                else
                    ExtractBaseBeforeDash(instId, baseCcy, 16);
                SStr_Copy(quoteCcy, S("USDT"));

                if (!baseCcy[0] || tickSz <= 0.0) continue;
                const f64 lotBase = (lotRaw > 0.0 ? lotRaw : 1.0) * ctVal;

                f64 minRaw = 0.0;
                const bool hasMinSz = TryParseJsonNumberFlexible(Json::Get(item, S("minSz")), &minRaw) && minRaw > 0.0;
                const f64 minOrderBase = hasMinSz ? MaxF64(lotBase, minRaw * ctVal) : lotBase;

                f64 maxLever = 1.0;
                if (isSwap)
                {
                    f64 rawLever = 0.0;
                    maxLever = (TryParseJsonNumberFlexible(Json::Get(item, S("lever")), &rawLever) && rawLever > 0.0)
                                   ? MinF64(100.0, MaxF64(1.0, rawLever))
                                   : 20.0;
                }

                const i32 activeIdx = FindInstrumentIndex(eng, instId);
                if (activeIdx >= 0)
                {
                    InstrumentSpec& active = eng->Instruments[activeIdx];
                    active.Category = category;
                    active.TickSize = tickSz;
                    active.ContractVal = ctVal;
                    if (lotBase > 0.0) active.LotSize = lotBase;
                    active.MinOrderQty = minOrderBase;
                    active.MaxLeverage = maxLever;
                }

                CatalogInstrument* dstCat = nullptr;
                const i32 existingCat = FindCatalogIndex(eng, instId);
                if (existingCat >= 0)
                {
                    dstCat = &eng->Catalog[existingCat];
                }
                else if (eng->CatalogCount < MaxCatalogItems)
                {
                    dstCat = &eng->Catalog[eng->CatalogCount++];
                    *dstCat = {};
                    SStr_Copy(dstCat->InstId, instId);
                }

                if (dstCat)
                {
                    SStr_Copy(dstCat->BaseCcy, baseCcy);
                    SStr_Copy(dstCat->QuoteCcy, quoteCcy);
                    dstCat->Type = isSwap ? InstType::Swap : InstType::Spot;
                    dstCat->Category = category;
                    dstCat->TickSize = tickSz;
                    dstCat->LotSize = lotBase;
                    dstCat->ContractVal = ctVal;
                    dstCat->MinOrderQty = minOrderBase;
                    dstCat->MaxLeverage = maxLever;
                }
            }

            StartTickerPoll(isSwap);
        }

        void OnCatalogSwapResponse(Http::Response* resp)
        {
            HandleCatalogInstrumentsResponse(resp, true);
        }
        void OnCatalogSpotResponse(Http::Response* resp)
        {
            HandleCatalogInstrumentsResponse(resp, false);
        }
    } // namespace

    void RestInitialize(SArena* permanentArena, EngineState* eng)
    {
        g_mkt = SArena_Push<MarketPollContext>(permanentArena);
        g_mkt->Engine = eng;
        g_mkt->LastPolledInst = UINT32_MAX;
        g_mkt->LastPolledBar = UINT32_MAX;

        g_hist = SArena_Push<HistoryFetchContext>(permanentArena);
        g_hist->Engine = eng;
        g_hist->ReqId = Http::InvalidRequestId;
    }

    void RestShutdown()
    {
        if (g_hist) CancelHttpReqSlot(&g_hist->ReqId);
        if (g_mkt)
        {
            CancelHttpReqSlot(&g_mkt->TickerSwapReq);
            CancelHttpReqSlot(&g_mkt->TickerSpotReq);
            CancelHttpReqSlot(&g_mkt->BookReq);
            CancelHttpReqSlot(&g_mkt->TradesReq);
            CancelHttpReqSlot(&g_mkt->CandleReq);
            CancelHttpReqSlot(&g_mkt->FundingReq);
            CancelHttpReqSlot(&g_mkt->OpenInterestReq);
            CancelHttpReqSlot(&g_mkt->CatalogSwapReq);
            CancelHttpReqSlot(&g_mkt->CatalogSpotReq);
        }
    }

    MarketPollContext* GetMarketPollContext()
    {
        return g_mkt;
    }
    HistoryFetchContext* GetHistoryFetchContext()
    {
        return g_hist;
    }

    void SyncMarketPollSlot(MarketPollContext* ctx, EngineState* eng, u32 instIdx)
    {
        if (!ctx || !eng || instIdx >= eng->InstrumentCount) return;
        const SChar* curId = eng->Instruments[instIdx].InstId;
        if (SStr_CompareIgnoreCaseAscii(ctx->TrackedInstId[instIdx], curId) != 0)
        {
            SStr_Copy(ctx->TrackedInstId[instIdx], curId);
            ctx->HasLiveTicker[instIdx] = ctx->HasLiveMarkPrice[instIdx] = ctx->HasLiveIndexPrice[instIdx] = false;
            ctx->HasLiveCandles[instIdx] = ctx->HasLiveTrades[instIdx] = ctx->HasLiveSwapAux[instIdx] = false;
            ctx->LastTradeId[instIdx] = ctx->LastTradeTsMs[instIdx] = ctx->LastPriceTsMs[instIdx] = 0;
            ctx->LastWsTradeUs[instIdx] = ctx->LastMomUpdateUs[instIdx] = 0;
            ctx->MomBuyVol[instIdx] = ctx->MomSellVol[instIdx] = 0.0;
            eng->HasLiveCandles[instIdx] = eng->HasLiveBook[instIdx] = false;
            eng->Instruments[instIdx].LastTickDir = 0;
            eng->Instruments[instIdx].MomentumBps = 0.0f;
            eng->Instruments[instIdx].TradeRateTps = 0.0f;
            eng->Instruments[instIdx].AggrBuyRatio = 0.5f;
        }
        else if (!eng->HasLiveCandles[instIdx])
            ctx->HasLiveCandles[instIdx] = false;
    }

    void ApplyTickerToEngine(EngineState* eng, const SChar* instId, bool isSwapHint, f64 last, f64 open24, f64 high24, f64 low24,
                             f64 vol24Raw, f64 volCcy24Raw, u64 tickerTsMs, bool fromWs, bool* outTouchedSelectedCandles)
    {
        if (!eng || !instId || !instId[0]) return;

        const i32 idx = FindInstrumentIndex(eng, instId);
        if (idx >= 0)
        {
            SyncMarketPollSlot(g_mkt, eng, (u32)idx);
            InstrumentSpec& s = eng->Instruments[idx];
            const bool isSwap = (s.Type == InstType::Swap);
            const bool staleVsTrade = g_mkt && tickerTsMs > 0 && g_mkt->LastPriceTsMs[idx] > 0 && tickerTsMs < g_mkt->LastPriceTsMs[idx];
            if (last > 0.0 && !staleVsTrade)
            {
                const f64 dirEps = MaxF64(1e-12, s.TickSize * 0.25);
                if (s.LastPrice > 0.0 && last > s.LastPrice + dirEps)
                    s.LastTickDir = 1;
                else if (s.LastPrice > 0.0 && last < s.LastPrice - dirEps)
                    s.LastTickDir = -1;
                s.LastPrice = last;
                if (g_mkt)
                {
                    g_mkt->HasLiveTicker[idx] = true;
                    if (tickerTsMs > g_mkt->LastPriceTsMs[idx]) g_mkt->LastPriceTsMs[idx] = tickerTsMs;
                }
                const bool hasWsSwapMark = isSwap && IsWebSocketConnected() && g_mkt && g_mkt->HasLiveMarkPrice[idx];
                if (s.Type == InstType::Spot || s.MarkPrice <= 0.0 || (!fromWs && !hasWsSwapMark)) s.MarkPrice = last;

                // Never mutate synthetic seed bars with live ticker prices before HasLiveCandles is true
                const u32 cc = eng->CandleCounts[idx];
                if (eng->HasLiveCandles[idx] && cc > 0 && (u32)idx == eng->SelectedInstrument)
                {
                    CandleBar& tip = eng->Candles[idx][cc - 1];
                    const u64 barDurMs = BarIntervalDurationMs(eng->SelectedBarIndex);
                    const u64 tickBarTs =
                        (barDurMs > 0 && tickerTsMs >= MinValidEpochMs) ? ((tickerTsMs / barDurMs) * barDurMs) : tip.TimestampMs;
                    if (tickBarTs == tip.TimestampMs)
                    {
                        tip.Close = last;
                        if (last > tip.High) tip.High = last;
                        if (tip.Low <= 0.0 || last < tip.Low) tip.Low = last;
                        if (outTouchedSelectedCandles) *outTouchedSelectedCandles = true;
                    }
                    else if (tickBarTs > tip.TimestampMs && (barDurMs == 0 || tickBarTs <= tip.TimestampMs + barDurMs * 8ull))
                    {
                        const f64 openPx = tip.Close > 0.0 ? tip.Close : last;
                        const CandleBar newBar = {tickBarTs, openPx, MaxF64(openPx, last), MinF64(openPx, last), last, 0.0};
                        if (cc < MaxCandles)
                        {
                            eng->Candles[idx][cc] = newBar;
                            eng->CandleCounts[idx] = cc + 1;
                        }
                        else
                        {
                            memmove(&eng->Candles[idx][0], &eng->Candles[idx][1], (MaxCandles - 1) * sizeof(CandleBar));
                            eng->Candles[idx][MaxCandles - 1] = newBar;
                        }
                        if (outTouchedSelectedCandles) *outTouchedSelectedCandles = true;
                    }
                }
            }
            else if (last > 0.0 && g_mkt)
            {
                g_mkt->HasLiveTicker[idx] = true;
            }
            if (open24 > 0.0)
            {
                s.Open24h = open24;
                if (s.LastPrice > 0.0) s.Change24hPct = ((s.LastPrice - open24) / open24) * 100.0;
            }
            if (high24 > 0.0) s.High24h = s.LastPrice > high24 ? s.LastPrice : high24;
            if (low24 > 0.0) s.Low24h = (s.LastPrice > 0.0 && s.LastPrice < low24) ? s.LastPrice : low24;

            const f64 px = s.LastPrice > 0.0 ? s.LastPrice : last;
            const f64 ctVal = isSwap ? (s.ContractVal > 0.0 ? s.ContractVal : 1.0) : 1.0;
            const f64 baseVol = isSwap ? (volCcy24Raw > 0.0 ? volCcy24Raw : (vol24Raw * ctVal)) : vol24Raw;
            const f64 usdVol = (!isSwap && volCcy24Raw > 0.0) ? volCcy24Raw : ((baseVol > 0.0 && px > 0.0) ? (baseVol * px) : 0.0);
            if (baseVol > 0.0) s.VolBase24h = baseVol;
            if (usdVol > 0.0) s.VolUsd24h = usdVol;
            if (!isSwap && last > 0.0) s.IndexPrice = last;
            if ((u32)idx != eng->SelectedInstrument)
            {
                SynthesizeOrderBookFromPrice(eng, (u32)idx);
                eng->HasLiveBook[idx] = false;
            }
        }

        if (!isSwapHint && last > 0.0)
        {
            for (u32 i = 0; i < eng->InstrumentCount; i++)
            {
                InstrumentSpec& sw = eng->Instruments[i];
                if (sw.Type != InstType::Swap) continue;
                SChar spotId[32];
                SStr_Format(spotId, S("%s-USDT"), sw.BaseCcy);
                const bool hasWsSwapIndex = IsWebSocketConnected() && g_mkt && g_mkt->HasLiveIndexPrice[i];
                if (SStr_CompareIgnoreCaseAscii(spotId, instId) == 0 && (sw.IndexPrice <= 0.0 || (!fromWs && !hasWsSwapIndex)))
                    sw.IndexPrice = last;
            }
        }

        const i32 cIdx = FindCatalogIndex(eng, instId);
        if (cIdx >= 0)
        {
            CatalogInstrument& c = eng->Catalog[cIdx];
            if (last > 0.0) c.LastPrice = last;
            if (open24 > 0.0 && c.LastPrice > 0.0) c.Change24hPct = ((c.LastPrice - open24) / open24) * 100.0;
            const f64 px = c.LastPrice > 0.0 ? c.LastPrice : last;
            const bool cSwap = (c.Type == InstType::Swap);
            const f64 ctVal = cSwap ? (c.ContractVal > 0.0 ? c.ContractVal : 1.0) : 1.0;
            const f64 baseVol = cSwap ? (volCcy24Raw > 0.0 ? volCcy24Raw : (vol24Raw * ctVal)) : vol24Raw;
            const f64 usdVol = (!cSwap && volCcy24Raw > 0.0) ? volCcy24Raw : ((baseVol > 0.0 && px > 0.0) ? (baseVol * px) : 0.0);
            if (usdVol > 0.0) c.VolUsd24h = usdVol;
        }
    }

    void ApplyLiveTradeToEngine(EngineState* eng, u32 instIdx, f64 price, f64 rawSize, OrderSide side, u64 tsMs, u64 tradeId, bool fromWs,
                                bool* outTouchedCandles)
    {
        if (!eng || instIdx >= eng->InstrumentCount || price <= 0.0 || rawSize <= 0.0) return;

        bool hadLiveBefore = true;
        if (g_mkt)
        {
            SyncMarketPollSlot(g_mkt, eng, instIdx);
            hadLiveBefore = g_mkt->HasLiveTrades[instIdx];
            if (!hadLiveBefore)
            {
                eng->RecentTradeCounts[instIdx] = 0;
                g_mkt->HasLiveTrades[instIdx] = true;
            }
            else if (tradeId > 0 && g_mkt->LastTradeId[instIdx] > 0)
            {
                if (tradeId <= g_mkt->LastTradeId[instIdx]) return;
            }
            else if (tsMs > 0 && g_mkt->LastTradeTsMs[instIdx] > 0)
            {
                if (fromWs ? (tsMs < g_mkt->LastTradeTsMs[instIdx]) : (tsMs <= g_mkt->LastTradeTsMs[instIdx])) return;
            }

            if (tradeId > g_mkt->LastTradeId[instIdx]) g_mkt->LastTradeId[instIdx] = tradeId;
            if (tsMs > g_mkt->LastTradeTsMs[instIdx]) g_mkt->LastTradeTsMs[instIdx] = tsMs;
        }

        InstrumentSpec& s = eng->Instruments[instIdx];
        const f64 ctFactor = (s.Type == InstType::Swap) ? (s.ContractVal > 0.0 ? s.ContractVal : 1.0) : 1.0;
        const f64 baseSize = rawSize * ctFactor;
        PushRecentMarketTrade(eng, instIdx, price, baseSize, side, tsMs);

        if (fromWs || !g_mkt || tsMs >= g_mkt->LastPriceTsMs[instIdx])
        {
            const u64 nowUs = UI::GetFrameTimeUs();
            f64 decay = 1.0;
            if (g_mkt)
            {
                if (g_mkt->LastMomUpdateUs[instIdx] > 0 && nowUs > g_mkt->LastMomUpdateUs[instIdx])
                {
                    const f64 dtSec = MinF64(10.0, (f64)(nowUs - g_mkt->LastMomUpdateUs[instIdx]) * 1e-6);
                    decay = std::exp(-dtSec / 1.8);
                }
                g_mkt->LastMomUpdateUs[instIdx] = nowUs;
                g_mkt->MomBuyVol[instIdx] = g_mkt->MomBuyVol[instIdx] * decay + (side == OrderSide::Buy ? baseSize : 0.0);
                g_mkt->MomSellVol[instIdx] = g_mkt->MomSellVol[instIdx] * decay + (side == OrderSide::Sell ? baseSize : 0.0);
                const f64 totVol = g_mkt->MomBuyVol[instIdx] + g_mkt->MomSellVol[instIdx];
                s.AggrBuyRatio = totVol > 1e-12 ? (f32)(g_mkt->MomBuyVol[instIdx] / totVol) : 0.5f;
            }

            const f64 prevPx = s.LastPrice;
            const f64 dirEps = MaxF64(1e-12, s.TickSize * 0.25);
            if (prevPx > 0.0 && price > prevPx + dirEps)
                s.LastTickDir = 1;
            else if (prevPx > 0.0 && price < prevPx - dirEps)
                s.LastTickDir = -1;
            else if (s.LastTickDir == 0)
                s.LastTickDir = (side == OrderSide::Buy) ? (i8)1 : (i8)-1;
            if (fromWs || hadLiveBefore)
            {
                const f64 deltaBps = (prevPx > 0.0) ? ((price - prevPx) / prevPx) * 10000.0 : 0.0;
                const f64 nextMom = (f64)s.MomentumBps * decay + deltaBps;
                s.MomentumBps = (f32)(nextMom < -999.0 ? -999.0 : (nextMom > 999.0 ? 999.0 : nextMom));
                const f64 nextTps = (f64)s.TradeRateTps * decay + (1.0 / 1.8);
                s.TradeRateTps = (f32)(nextTps < 0.0 ? 0.0 : (nextTps > 999.0 ? 999.0 : nextTps));
            }

            s.LastPrice = price;
            const bool hasWsSwapMark = (s.Type == InstType::Swap) && IsWebSocketConnected() && g_mkt && g_mkt->HasLiveMarkPrice[instIdx];
            if (s.Type == InstType::Spot || s.MarkPrice <= 0.0 || !hasWsSwapMark) s.MarkPrice = price;
            if (s.Open24h > 0.0) s.Change24hPct = ((price - s.Open24h) / s.Open24h) * 100.0;
            if (price > s.High24h) s.High24h = price;
            if (s.Low24h <= 0.0 || price < s.Low24h) s.Low24h = price;

            if (g_mkt)
            {
                if (tsMs > g_mkt->LastPriceTsMs[instIdx]) g_mkt->LastPriceTsMs[instIdx] = tsMs;
                if (fromWs) g_mkt->LastWsTradeUs[instIdx] = nowUs;
            }

            const u32 cc = eng->CandleCounts[instIdx];
            if (eng->HasLiveCandles[instIdx] && cc > 0)
            {
                const u64 barDurMs = BarIntervalDurationMs(eng->SelectedBarIndex);
                CandleBar* tip = &eng->Candles[instIdx][cc - 1];
                const u64 tradeBarTs = (barDurMs > 0 && tsMs >= MinValidEpochMs) ? ((tsMs / barDurMs) * barDurMs) : tip->TimestampMs;
                if (tradeBarTs == tip->TimestampMs)
                {
                    tip->Close = price;
                    if (price > tip->High) tip->High = price;
                    if (tip->Low <= 0.0 || price < tip->Low) tip->Low = price;
                    tip->Volume += baseSize;
                    if (outTouchedCandles) *outTouchedCandles = true;
                }
                else if (tradeBarTs > tip->TimestampMs && (barDurMs == 0 || tradeBarTs <= tip->TimestampMs + barDurMs * 8ull))
                {
                    const f64 openPx = tip->Close > 0.0 ? tip->Close : price;
                    const CandleBar newBar = {tradeBarTs, openPx, MaxF64(openPx, price), MinF64(openPx, price), price, baseSize};
                    if (cc < MaxCandles)
                    {
                        eng->Candles[instIdx][cc] = newBar;
                        eng->CandleCounts[instIdx] = cc + 1;
                    }
                    else
                    {
                        memmove(&eng->Candles[instIdx][0], &eng->Candles[instIdx][1], (MaxCandles - 1) * sizeof(CandleBar));
                        eng->Candles[instIdx][MaxCandles - 1] = newBar;
                    }
                    if (outTouchedCandles) *outTouchedCandles = true;
                }
            }
        }
    }

    void RestRequestCatalogRefresh(EngineState* eng)
    {
        if (!g_mkt || !eng || UI::IsAutomated()) return;
        g_mkt->Engine = eng;
        auto startCat = [](Http::RequestId* slot, const SChar* url, Http::ResponseFn cb)
        {
            if (*slot != Http::InvalidRequestId) return;
            Http::Request req = {};
            req.Method = Http::Method::Get;
            req.Url = url;
            req.ResponseCallback = cb;
            req.UserData = g_mkt;
            *slot = Http::Start(req);
        };
        startCat(&g_mkt->CatalogSwapReq, S("https://www.okx.com/api/v5/public/instruments?instType=SWAP"), OnCatalogSwapResponse);
        startCat(&g_mkt->CatalogSpotReq, S("https://www.okx.com/api/v5/public/instruments?instType=SPOT"), OnCatalogSpotResponse);
    }

    void RestRequestMarketRefresh(EngineState* eng, bool includeCandles)
    {
        if (!g_mkt || !eng || eng->InstrumentCount == 0 || UI::IsAutomated()) return;
        g_mkt->Engine = eng;

        const u32 instIdx = eng->SelectedInstrument < eng->InstrumentCount ? eng->SelectedInstrument : 0;
        SyncMarketPollSlot(g_mkt, eng, instIdx);
        const InstrumentSpec& spec = eng->Instruments[instIdx];

        if (!IsWebSocketConnected())
        {
            StartTickerPoll(true);
            StartTickerPoll(false);
        }

        SChar bookUrl[192];
        SStr_Format(bookUrl, S("https://www.okx.com/api/v5/market/books?instId=%s&sz=50"), spec.InstId);
        StartScopedInstGet(&g_mkt->BookReq, g_mkt->BookReqInstId, spec.InstId, bookUrl, OnOrderBookResponse);

        if (g_mkt->TradesReq != Http::InvalidRequestId && SStr_CompareIgnoreCaseAscii(g_mkt->TradesReqInstId, spec.InstId) != 0)
            CancelHttpReqSlot(&g_mkt->TradesReq);
        if (includeCandles || !IsWebSocketConnected() || !g_mkt->HasLiveTrades[instIdx])
        {
            SChar tradesUrl[192];
            SStr_Format(tradesUrl, S("https://www.okx.com/api/v5/market/trades?instId=%s&limit=32"), spec.InstId);
            StartScopedInstGet(&g_mkt->TradesReq, g_mkt->TradesReqInstId, spec.InstId, tradesUrl, OnTradesResponse);
        }

        if (includeCandles) StartCandleSnapshotRequest(g_mkt, eng, spec);

        if (spec.Type == InstType::Swap && (!IsWebSocketConnected() || !g_mkt->HasLiveSwapAux[instIdx]))
        {
            SChar fundUrl[192];
            SStr_Format(fundUrl, S("https://www.okx.com/api/v5/public/funding-rate?instId=%s"), spec.InstId);
            StartScopedInstGet(&g_mkt->FundingReq, g_mkt->FundingReqInstId, spec.InstId, fundUrl, OnFundingRateResponse);

            SChar oiUrl[192];
            SStr_Format(oiUrl, S("https://www.okx.com/api/v5/public/open-interest?instType=SWAP&instId=%s"), spec.InstId);
            StartScopedInstGet(&g_mkt->OpenInterestReq, g_mkt->OiReqInstId, spec.InstId, oiUrl, OnOpenInterestResponse);
        }
    }

    void RestRequestSelectedBook(EngineState* eng)
    {
        if (!g_mkt || !eng || eng->InstrumentCount == 0 || UI::IsAutomated()) return;
        g_mkt->Engine = eng;
        const u32 instIdx = eng->SelectedInstrument < eng->InstrumentCount ? eng->SelectedInstrument : 0;
        SyncMarketPollSlot(g_mkt, eng, instIdx);
        const InstrumentSpec& spec = eng->Instruments[instIdx];
        SChar bookUrl[192];
        SStr_Format(bookUrl, S("https://www.okx.com/api/v5/market/books?instId=%s&sz=50"), spec.InstId);
        StartScopedInstGet(&g_mkt->BookReq, g_mkt->BookReqInstId, spec.InstId, bookUrl, OnOrderBookResponse);
    }

    bool RestIsMarketPollInFlight()
    {
        return g_mkt && (g_mkt->TickerSwapReq != Http::InvalidRequestId || g_mkt->TickerSpotReq != Http::InvalidRequestId ||
                         g_mkt->BookReq != Http::InvalidRequestId || g_mkt->TradesReq != Http::InvalidRequestId ||
                         g_mkt->CandleReq != Http::InvalidRequestId);
    }
} // namespace Trade::Bridge::Detail
