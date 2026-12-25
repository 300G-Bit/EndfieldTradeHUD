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
                const f64 askPx = ParseJsonNumberFlexible(Json::Get(item, S("askPx")), 0.0);
                const f64 askSz = ParseJsonNumberFlexible(Json::Get(item, S("askSz")), 0.0);
                const f64 bidPx = ParseJsonNumberFlexible(Json::Get(item, S("bidPx")), 0.0);
                const f64 bidSz = ParseJsonNumberFlexible(Json::Get(item, S("bidSz")), 0.0);
                const u64 ts = ParseJsonU64Flexible(Json::Get(item, S("ts")), 0);
                if (ts >= MinValidEpochMs && ts > latestTs) latestTs = ts;

                ApplyTickerToEngine(eng, instId, isSwap, last, open24, high24, low24, vol24, volCcy24, ts, false, &touchedSelCandles, askPx,
                                    askSz, bidPx, bidSz);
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

            const SChar* baseUrl = g_mkt->Engine ? OkxRestBaseUrl(g_mkt->Engine->Prefs.Site) : OkxRestBaseUrl(OkxSite::Global);
            SChar url[160];
            SStr_Format(url, S("%s/api/v5/market/tickers?instType=%s"), baseUrl, isSwap ? S("SWAP") : S("SPOT"));
            Http::Request req = {};
            req.Method = Http::Method::Get;
            req.Url = url;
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
            if (IsWebSocketConnected() && WsHasLiveBookForInst(eng->Instruments[instIdx].InstId)) return;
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

    void RestRequestCatalogRefresh(EngineState* eng)
    {
        if (!g_mkt || !eng || UI::IsAutomated()) return;
        g_mkt->Engine = eng;
        const SChar* baseUrl = OkxRestBaseUrl(eng->Prefs.Site);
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
        SChar swapUrl[192], spotUrl[192];
        SStr_Format(swapUrl, S("%s/api/v5/public/instruments?instType=SWAP"), baseUrl);
        SStr_Format(spotUrl, S("%s/api/v5/public/instruments?instType=SPOT"), baseUrl);
        startCat(&g_mkt->CatalogSwapReq, swapUrl, OnCatalogSwapResponse);
        startCat(&g_mkt->CatalogSpotReq, spotUrl, OnCatalogSpotResponse);
    }

    void RestRequestMarketRefresh(EngineState* eng, bool includeCandles)
    {
        if (!g_mkt || !eng || eng->InstrumentCount == 0 || UI::IsAutomated()) return;
        g_mkt->Engine = eng;
        const SChar* baseUrl = OkxRestBaseUrl(eng->Prefs.Site);

        const u32 instIdx = eng->SelectedInstrument < eng->InstrumentCount ? eng->SelectedInstrument : 0;
        SyncMarketPollSlot(g_mkt, eng, instIdx);
        const InstrumentSpec& spec = eng->Instruments[instIdx];

        if (!IsWebSocketConnected())
        {
            StartTickerPoll(true);
            StartTickerPoll(false);
        }

        SChar bookUrl[192];
        SStr_Format(bookUrl, S("%s/api/v5/market/books?instId=%s&sz=50"), baseUrl, spec.InstId);
        if (!IsWebSocketConnected() || !WsHasLiveBookForInst(spec.InstId))
            StartScopedInstGet(&g_mkt->BookReq, g_mkt->BookReqInstId, spec.InstId, bookUrl, OnOrderBookResponse);

        if (g_mkt->TradesReq != Http::InvalidRequestId && SStr_CompareIgnoreCaseAscii(g_mkt->TradesReqInstId, spec.InstId) != 0)
            CancelHttpReqSlot(&g_mkt->TradesReq);
        if (includeCandles || !IsWebSocketConnected() || !g_mkt->HasLiveTrades[instIdx])
        {
            SChar tradesUrl[192];
            SStr_Format(tradesUrl, S("%s/api/v5/market/trades?instId=%s&limit=32"), baseUrl, spec.InstId);
            StartScopedInstGet(&g_mkt->TradesReq, g_mkt->TradesReqInstId, spec.InstId, tradesUrl, OnTradesResponse);
        }

        if (includeCandles)
        {
            const bool needSnap = CandleCacheActivateSelection(eng);
            if (needSnap || !eng->HasLiveCandles[instIdx]) StartCandleSnapshotRequest(g_mkt, eng, spec);
        }

        if (spec.Type == InstType::Swap && (!IsWebSocketConnected() || !g_mkt->HasLiveSwapAux[instIdx]))
        {
            SChar fundUrl[192];
            SStr_Format(fundUrl, S("%s/api/v5/public/funding-rate?instId=%s"), baseUrl, spec.InstId);
            StartScopedInstGet(&g_mkt->FundingReq, g_mkt->FundingReqInstId, spec.InstId, fundUrl, OnFundingRateResponse);

            SChar oiUrl[192];
            SStr_Format(oiUrl, S("%s/api/v5/public/open-interest?instType=SWAP&instId=%s"), baseUrl, spec.InstId);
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
        SStr_Format(bookUrl, S("%s/api/v5/market/books?instId=%s&sz=50"), OkxRestBaseUrl(eng->Prefs.Site), spec.InstId);
        StartScopedInstGet(&g_mkt->BookReq, g_mkt->BookReqInstId, spec.InstId, bookUrl, OnOrderBookResponse);
    }

    bool RestIsMarketPollInFlight()
    {
        return g_mkt && (g_mkt->TickerSwapReq != Http::InvalidRequestId || g_mkt->TickerSpotReq != Http::InvalidRequestId ||
                         g_mkt->BookReq != Http::InvalidRequestId || g_mkt->TradesReq != Http::InvalidRequestId ||
                         g_mkt->CandleReq != Http::InvalidRequestId);
    }
} // namespace Trade::Bridge::Detail
