#include "loopui/loopui.h"
#include "services/okx/okx_internal.h"

#include <stdint.h>

namespace Trade::Bridge::Detail
{
    namespace
    {
        MarketPollContext* g_mkt = nullptr;
        HistoryFetchContext* g_hist = nullptr;

        void StartTickerPoll(bool isSwap);

        void HandleTickersHttpResponse(Http::Response* resp, bool isSwap)
        {
            if (!resp) return;
            MarketPollContext* ctx = (MarketPollContext*)resp->UserData;
            if (!ctx) return;
            Http::RequestId& reqSlot = isSwap ? ctx->TickerSwapReq : ctx->TickerSpotReq;
            if (resp->Id == Http::InvalidRequestId || resp->Id != reqSlot) return;
            reqSlot = Http::InvalidRequestId;

            Json::Value root = {};
            bool ok = false;
            ParseUtf8HttpBody(resp, &root, &ok);
            if (!ok) return;

            const Json::Value* arr = UnwrapOkxData(&root);
            if (!Json::IsArray(arr)) return;

            EngineState* eng = ctx->Engine;
            if (!eng) return;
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
            StepMarketAndMatching(eng, UI::GetFrameTimeUs() / 1000000ull);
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
            if (!resp) return;
            MarketPollContext* ctx = (MarketPollContext*)resp->UserData;
            if (!ctx || resp->Id == Http::InvalidRequestId || resp->Id != ctx->BookReq) return;
            ctx->BookReq = Http::InvalidRequestId;

            Json::Value root = {};
            bool ok = false;
            ParseUtf8HttpBody(resp, &root, &ok);
            if (!ok) return;

            const Json::Value* arr = UnwrapOkxData(&root);
            if (!Json::IsArray(arr) || arr->ArrayValue.Count == 0) return;

            EngineState* eng = ctx->Engine;
            if (!eng) return;
            const i32 foundIdx = FindInstrumentIndex(eng, ctx->BookReqInstId);
            if (foundIdx < 0) return;

            const u32 instIdx = (u32)foundIdx;
            const Json::Value* bObj = &arr->ArrayValue.Items[0];
            if (!Json::IsObject(bObj)) return;
            OrderBookSnapshot& book = eng->Books[instIdx];
            const f64 ctFactor = eng->Instruments[instIdx].Type == InstType::Swap
                                     ? (eng->Instruments[instIdx].ContractVal > 0.0 ? eng->Instruments[instIdx].ContractVal : 1.0)
                                     : 1.0;

            if (const Json::Value* asks = Json::Get(bObj, S("asks")); Json::IsArray(asks))
            {
                book.AskCount = 0;
                f64 cum = 0.0;
                for (u32 i = 0; i < asks->ArrayValue.Count && book.AskCount < 5 && book.AskCount < MaxBookLevels; i++)
                {
                    const Json::Value* row = &asks->ArrayValue.Items[i];
                    if (!Json::IsArray(row) || row->ArrayValue.Count < 2) continue;
                    const f64 px = ParseJsonNumberFlexible(&row->ArrayValue.Items[0], 0.0);
                    const f64 sz = ParseJsonNumberFlexible(&row->ArrayValue.Items[1], 0.0) * ctFactor;
                    if (px <= 0.0) continue;
                    cum += sz;
                    book.Asks[book.AskCount++] = {px, sz, cum};
                }
            }

            if (const Json::Value* bids = Json::Get(bObj, S("bids")); Json::IsArray(bids))
            {
                book.BidCount = 0;
                f64 cum = 0.0;
                for (u32 i = 0; i < bids->ArrayValue.Count && book.BidCount < 5 && book.BidCount < MaxBookLevels; i++)
                {
                    const Json::Value* row = &bids->ArrayValue.Items[i];
                    if (!Json::IsArray(row) || row->ArrayValue.Count < 2) continue;
                    const f64 px = ParseJsonNumberFlexible(&row->ArrayValue.Items[0], 0.0);
                    const f64 sz = ParseJsonNumberFlexible(&row->ArrayValue.Items[1], 0.0) * ctFactor;
                    if (px <= 0.0) continue;
                    cum += sz;
                    book.Bids[book.BidCount++] = {px, sz, cum};
                }
            }

            const u64 ts = ParseJsonU64Flexible(Json::Get(bObj, S("ts")), 0);
            NoteLiveMarketTimestampMs(eng, ts);
            const u64 effectiveBookTs = ts >= MinValidEpochMs ? ts : GetMaxLiveMarketTimestampMs();
            FinalizeOrderBookMetrics(eng, instIdx, effectiveBookTs, !IsWebSocketConnected());
            StepMarketAndMatching(eng, UI::GetFrameTimeUs() / 1000000ull);
        }

        void OnFundingRateResponse(Http::Response* resp)
        {
            if (!resp) return;
            MarketPollContext* ctx = (MarketPollContext*)resp->UserData;
            if (!ctx || resp->Id == Http::InvalidRequestId || resp->Id != ctx->FundingReq) return;
            ctx->FundingReq = Http::InvalidRequestId;

            Json::Value root = {};
            bool ok = false;
            ParseUtf8HttpBody(resp, &root, &ok);
            if (!ok) return;

            const Json::Value* arr = UnwrapOkxData(&root);
            if (!Json::IsArray(arr) || arr->ArrayValue.Count == 0) return;

            EngineState* eng = ctx->Engine;
            if (!eng) return;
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
            if (!resp) return;
            MarketPollContext* ctx = (MarketPollContext*)resp->UserData;
            if (!ctx || resp->Id == Http::InvalidRequestId || resp->Id != ctx->OpenInterestReq) return;
            ctx->OpenInterestReq = Http::InvalidRequestId;

            Json::Value root = {};
            bool ok = false;
            ParseUtf8HttpBody(resp, &root, &ok);
            if (!ok) return;

            const Json::Value* arr = UnwrapOkxData(&root);
            if (!Json::IsArray(arr) || arr->ArrayValue.Count == 0) return;

            EngineState* eng = ctx->Engine;
            if (!eng) return;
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
            if (!resp) return;
            MarketPollContext* ctx = (MarketPollContext*)resp->UserData;
            if (!ctx) return;
            Http::RequestId& reqSlot = isSwap ? ctx->CatalogSwapReq : ctx->CatalogSpotReq;
            if (resp->Id == Http::InvalidRequestId || resp->Id != reqSlot) return;
            reqSlot = Http::InvalidRequestId;

            Json::Value root = {};
            bool ok = false;
            ParseUtf8HttpBody(resp, &root, &ok);
            if (!ok) return;

            const Json::Value* arr = UnwrapOkxData(&root);
            if (!Json::IsArray(arr)) return;

            EngineState* eng = ctx->Engine;
            if (!eng) return;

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
                f64 tickSz = ParseJsonNumberFlexible(Json::Get(item, S("tickSz")), 0.0);
                f64 lotRaw = ParseJsonNumberFlexible(Json::Get(item, S("lotSz")), 0.0);
                f64 ctVal = 1.0;

                if (isSwap)
                {
                    const SChar* ctType = Json::AsString(Json::Get(item, S("ctType")));
                    const SChar* settleCcy = Json::AsString(Json::Get(item, S("settleCcy")));
                    if (SStr_CompareIgnoreCaseAscii(ctType, S("linear")) != 0 || SStr_CompareIgnoreCaseAscii(settleCcy, S("USDT")) != 0)
                        continue;

                    const SChar* ctValCcy = Json::AsString(Json::Get(item, S("ctValCcy")));
                    if (ctValCcy && ctValCcy[0])
                        SStr_Copy(baseCcy, ctValCcy);
                    else
                        ExtractBaseBeforeDash(instId, baseCcy, 16);
                    SStr_Copy(quoteCcy, S("USDT"));

                    ctVal = ParseJsonNumberFlexible(Json::Get(item, S("ctVal")), 1.0);
                    if (ctVal <= 0.0) ctVal = 1.0;
                }
                else
                {
                    const SChar* bCcy = Json::AsString(Json::Get(item, S("baseCcy")));
                    const SChar* qCcy = Json::AsString(Json::Get(item, S("quoteCcy")));
                    if (SStr_CompareIgnoreCaseAscii(qCcy, S("USDT")) != 0) continue;
                    if (bCcy && bCcy[0])
                        SStr_Copy(baseCcy, bCcy);
                    else
                        ExtractBaseBeforeDash(instId, baseCcy, 16);
                    SStr_Copy(quoteCcy, S("USDT"));
                    ctVal = 1.0;
                }

                if (!baseCcy[0] || tickSz <= 0.0) continue;
                const f64 lotBase = (lotRaw > 0.0 ? lotRaw : 1.0) * ctVal;

                // Also refine precision & category on active watchlist instruments if present
                const i32 activeIdx = FindInstrumentIndex(eng, instId);
                if (activeIdx >= 0)
                {
                    eng->Instruments[activeIdx].Category = category;
                    eng->Instruments[activeIdx].TickSize = tickSz;
                    eng->Instruments[activeIdx].ContractVal = ctVal;
                    if (lotBase > 0.0) eng->Instruments[activeIdx].LotSize = lotBase;
                }

                const i32 existingCat = FindCatalogIndex(eng, instId);
                if (existingCat >= 0)
                {
                    CatalogInstrument& c = eng->Catalog[existingCat];
                    SStr_Copy(c.BaseCcy, baseCcy);
                    SStr_Copy(c.QuoteCcy, quoteCcy);
                    c.Type = isSwap ? InstType::Swap : InstType::Spot;
                    c.Category = category;
                    c.TickSize = tickSz;
                    c.LotSize = lotBase;
                    c.ContractVal = ctVal;
                }
                else if (eng->CatalogCount < MaxCatalogItems)
                {
                    CatalogInstrument& c = eng->Catalog[eng->CatalogCount++];
                    c = {};
                    SStr_Copy(c.InstId, instId);
                    SStr_Copy(c.BaseCcy, baseCcy);
                    SStr_Copy(c.QuoteCcy, quoteCcy);
                    c.Type = isSwap ? InstType::Swap : InstType::Spot;
                    c.Category = category;
                    c.TickSize = tickSz;
                    c.LotSize = lotBase;
                    c.ContractVal = ctVal;
                }
            }

            // Enrich LastPrice / Change24hPct / VolUsd24h for newly inserted catalog instruments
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
        if (g_hist && g_hist->ReqId != Http::InvalidRequestId)
        {
            Http::Cancel(g_hist->ReqId);
            g_hist->ReqId = Http::InvalidRequestId;
        }

        if (g_mkt)
        {
            if (g_mkt->TickerSwapReq != Http::InvalidRequestId) Http::Cancel(g_mkt->TickerSwapReq);
            if (g_mkt->TickerSpotReq != Http::InvalidRequestId) Http::Cancel(g_mkt->TickerSpotReq);
            if (g_mkt->BookReq != Http::InvalidRequestId) Http::Cancel(g_mkt->BookReq);
            if (g_mkt->CandleReq != Http::InvalidRequestId) Http::Cancel(g_mkt->CandleReq);
            if (g_mkt->FundingReq != Http::InvalidRequestId) Http::Cancel(g_mkt->FundingReq);
            if (g_mkt->OpenInterestReq != Http::InvalidRequestId) Http::Cancel(g_mkt->OpenInterestReq);
            if (g_mkt->CatalogSwapReq != Http::InvalidRequestId) Http::Cancel(g_mkt->CatalogSwapReq);
            if (g_mkt->CatalogSpotReq != Http::InvalidRequestId) Http::Cancel(g_mkt->CatalogSpotReq);
            g_mkt->TickerSwapReq = Http::InvalidRequestId;
            g_mkt->TickerSpotReq = Http::InvalidRequestId;
            g_mkt->BookReq = Http::InvalidRequestId;
            g_mkt->CandleReq = Http::InvalidRequestId;
            g_mkt->FundingReq = Http::InvalidRequestId;
            g_mkt->OpenInterestReq = Http::InvalidRequestId;
            g_mkt->CatalogSwapReq = Http::InvalidRequestId;
            g_mkt->CatalogSpotReq = Http::InvalidRequestId;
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

    void ApplyTickerToEngine(EngineState* eng, const SChar* instId, bool isSwapHint, f64 last, f64 open24, f64 high24, f64 low24,
                             f64 vol24Raw, f64 volCcy24Raw, u64 tickerTsMs, bool fromWs, bool* outTouchedSelectedCandles)
    {
        if (!eng || !instId || !instId[0]) return;

        const i32 idx = FindInstrumentIndex(eng, instId);
        if (idx >= 0)
        {
            InstrumentSpec& s = eng->Instruments[idx];
            const bool isSwap = (s.Type == InstType::Swap);
            if (last > 0.0)
            {
                s.LastPrice = last;
                if (!fromWs || s.Type == InstType::Spot || s.MarkPrice <= 0.0) s.MarkPrice = last;

                // Only track intra-bar tip updates on SelectedInstrument while tickerTsMs falls inside the active open candle window
                const u32 cc = eng->CandleCounts[idx];
                if (cc > 0 && (u32)idx == eng->SelectedInstrument)
                {
                    CandleBar& tip = eng->Candles[idx][cc - 1];
                    const u64 barDurMs = BarIntervalDurationMs(eng->SelectedBarIndex);
                    const bool inActiveBarWindow = (g_mkt && g_mkt->HasLiveCandles[idx]) ? (tickerTsMs >= tip.TimestampMs && barDurMs > 0 &&
                                                                                            tickerTsMs < tip.TimestampMs + barDurMs)
                                                                                         : true;
                    if (inActiveBarWindow)
                    {
                        tip.Close = last;
                        if (last > tip.High) tip.High = last;
                        if (last < tip.Low) tip.Low = last;
                        if (outTouchedSelectedCandles) *outTouchedSelectedCandles = true;
                    }
                }
            }
            if (open24 > 0.0)
            {
                s.Open24h = open24;
                if (s.LastPrice > 0.0) s.Change24hPct = ((s.LastPrice - open24) / open24) * 100.0;
            }
            if (high24 > 0.0) s.High24h = high24;
            if (low24 > 0.0) s.Low24h = low24;

            // OKX v5 units:
            // SPOT: vol24h = base qty, volCcy24h = quote (USDT) turnover
            // SWAP: vol24h = contracts, volCcy24h = base qty (ctValCcy)
            const f64 px = s.LastPrice > 0.0 ? s.LastPrice : last;
            if (isSwap)
            {
                const f64 ctVal = s.ContractVal > 0.0 ? s.ContractVal : 1.0;
                const f64 baseVol = volCcy24Raw > 0.0 ? volCcy24Raw : (vol24Raw * ctVal);
                if (baseVol > 0.0)
                {
                    s.VolBase24h = baseVol;
                    if (px > 0.0) s.VolUsd24h = baseVol * px;
                }
            }
            else
            {
                if (vol24Raw > 0.0) s.VolBase24h = vol24Raw;
                if (volCcy24Raw > 0.0)
                    s.VolUsd24h = volCcy24Raw;
                else if (vol24Raw > 0.0 && px > 0.0)
                    s.VolUsd24h = vol24Raw * px;

                if (last > 0.0) s.IndexPrice = last;
            }

            if ((u32)idx != eng->SelectedInstrument) SynthesizeOrderBookFromPrice(eng, (u32)idx);
        }

        // Enrich SWAP IndexPrice fallback from <Base>-USDT SPOT ticker if IndexPrice not yet set
        if (!isSwapHint && last > 0.0)
        {
            for (u32 i = 0; i < eng->InstrumentCount; i++)
            {
                InstrumentSpec& sw = eng->Instruments[i];
                if (sw.Type != InstType::Swap) continue;
                SChar spotId[32];
                SStr_Format(spotId, S("%s-USDT"), sw.BaseCcy);
                if (SStr_CompareIgnoreCaseAscii(spotId, instId) == 0 && (sw.IndexPrice <= 0.0 || !fromWs)) sw.IndexPrice = last;
            }
        }

        // Enrich public CatalogInstrument entry if present
        const i32 cIdx = FindCatalogIndex(eng, instId);
        if (cIdx >= 0)
        {
            CatalogInstrument& c = eng->Catalog[cIdx];
            if (last > 0.0) c.LastPrice = last;
            if (open24 > 0.0 && c.LastPrice > 0.0) c.Change24hPct = ((c.LastPrice - open24) / open24) * 100.0;

            const f64 px = c.LastPrice > 0.0 ? c.LastPrice : last;
            if (c.Type == InstType::Swap)
            {
                const f64 ctVal = c.ContractVal > 0.0 ? c.ContractVal : 1.0;
                const f64 baseVol = volCcy24Raw > 0.0 ? volCcy24Raw : (vol24Raw * ctVal);
                if (baseVol > 0.0 && px > 0.0) c.VolUsd24h = baseVol * px;
            }
            else
            {
                if (volCcy24Raw > 0.0)
                    c.VolUsd24h = volCcy24Raw;
                else if (vol24Raw > 0.0 && px > 0.0)
                    c.VolUsd24h = vol24Raw * px;
            }
        }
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

    void RestRequestCatalogRefresh(EngineState* eng)
    {
        if (!g_mkt || !eng || UI::IsAutomated()) return;
        g_mkt->Engine = eng;

        if (g_mkt->CatalogSwapReq == Http::InvalidRequestId)
        {
            Http::Request req = {};
            req.Method = Http::Method::Get;
            req.Url = S("https://www.okx.com/api/v5/public/instruments?instType=SWAP");
            req.ResponseCallback = OnCatalogSwapResponse;
            req.UserData = g_mkt;
            g_mkt->CatalogSwapReq = Http::Start(req);
        }

        if (g_mkt->CatalogSpotReq == Http::InvalidRequestId)
        {
            Http::Request req = {};
            req.Method = Http::Method::Get;
            req.Url = S("https://www.okx.com/api/v5/public/instruments?instType=SPOT");
            req.ResponseCallback = OnCatalogSpotResponse;
            req.UserData = g_mkt;
            g_mkt->CatalogSpotReq = Http::Start(req);
        }
    }

    void RestRequestMarketRefresh(EngineState* eng, bool includeCandles)
    {
        if (!g_mkt || !eng || eng->InstrumentCount == 0 || UI::IsAutomated()) return;
        g_mkt->Engine = eng;

        const u32 instIdx = eng->SelectedInstrument < eng->InstrumentCount ? eng->SelectedInstrument : 0;
        const InstrumentSpec& spec = eng->Instruments[instIdx];

        if (!IsWebSocketConnected())
        {
            StartTickerPoll(true);
            StartTickerPoll(false);
        }

        if (g_mkt->BookReq != Http::InvalidRequestId && SStr_CompareIgnoreCaseAscii(g_mkt->BookReqInstId, spec.InstId) != 0)
        {
            Http::Cancel(g_mkt->BookReq);
            g_mkt->BookReq = Http::InvalidRequestId;
        }

        if (g_mkt->BookReq == Http::InvalidRequestId)
        {
            SStr_Copy(g_mkt->BookReqInstId, spec.InstId);
            SChar url[192];
            // Align REST orderbook sz=5 with WS books5 (5 levels) so selection never flashes 10 -> 5 rows
            SStr_Format(url, S("https://www.okx.com/api/v5/market/books?instId=%s&sz=5"), spec.InstId);
            Http::Request req = {};
            req.Method = Http::Method::Get;
            req.Url = url;
            req.ResponseCallback = OnOrderBookResponse;
            req.UserData = g_mkt;
            g_mkt->BookReq = Http::Start(req);
        }

        if (includeCandles) StartCandleSnapshotRequest(g_mkt, eng, spec);

        // Enrich SWAP funding-rate & open-interest on first selection or when WS is disconnected
        if (spec.Type == InstType::Swap && (!IsWebSocketConnected() || !g_mkt->HasLiveSwapAux[instIdx]))
        {
            if (g_mkt->FundingReq != Http::InvalidRequestId && SStr_CompareIgnoreCaseAscii(g_mkt->FundingReqInstId, spec.InstId) != 0)
            {
                Http::Cancel(g_mkt->FundingReq);
                g_mkt->FundingReq = Http::InvalidRequestId;
            }
            if (g_mkt->FundingReq == Http::InvalidRequestId)
            {
                SStr_Copy(g_mkt->FundingReqInstId, spec.InstId);
                SChar url[192];
                SStr_Format(url, S("https://www.okx.com/api/v5/public/funding-rate?instId=%s"), spec.InstId);
                Http::Request req = {};
                req.Method = Http::Method::Get;
                req.Url = url;
                req.ResponseCallback = OnFundingRateResponse;
                req.UserData = g_mkt;
                g_mkt->FundingReq = Http::Start(req);
            }

            if (g_mkt->OpenInterestReq != Http::InvalidRequestId && SStr_CompareIgnoreCaseAscii(g_mkt->OiReqInstId, spec.InstId) != 0)
            {
                Http::Cancel(g_mkt->OpenInterestReq);
                g_mkt->OpenInterestReq = Http::InvalidRequestId;
            }
            if (g_mkt->OpenInterestReq == Http::InvalidRequestId)
            {
                SStr_Copy(g_mkt->OiReqInstId, spec.InstId);
                SChar url[192];
                SStr_Format(url, S("https://www.okx.com/api/v5/public/open-interest?instType=SWAP&instId=%s"), spec.InstId);
                Http::Request req = {};
                req.Method = Http::Method::Get;
                req.Url = url;
                req.ResponseCallback = OnOpenInterestResponse;
                req.UserData = g_mkt;
                g_mkt->OpenInterestReq = Http::Start(req);
            }
        }
    }

    bool RestIsMarketPollInFlight()
    {
        return g_mkt && (g_mkt->TickerSwapReq != Http::InvalidRequestId || g_mkt->TickerSpotReq != Http::InvalidRequestId ||
                         g_mkt->BookReq != Http::InvalidRequestId || g_mkt->CandleReq != Http::InvalidRequestId);
    }

    void RestOnBarChanged(EngineState* eng)
    {
        if (g_hist && g_hist->ReqId != Http::InvalidRequestId)
        {
            Http::Cancel(g_hist->ReqId);
            g_hist->ReqId = Http::InvalidRequestId;
        }
        if (g_mkt && eng)
        {
            for (u32 i = 0; i < MaxInstruments; i++)
            {
                g_mkt->HasLiveCandles[i] = false;
                eng->CandleHistoryLoading[i] = false;
                eng->CandleHistoryExhausted[i] = false;
            }
        }
    }
} // namespace Trade::Bridge::Detail
