#include "loopui/loopui.h"
#include "services/okx/okx_internal.h"

#include <cmath>
#include <string.h>

namespace Trade::Bridge::Detail
{
    namespace
    {
        void UpdateTipCandleFromPrice(EngineState* eng, u32 instIdx, f64 price, f64 baseVolDelta, u64 tsMs, bool* outTouchedCandles)
        {
            const u32 cc = eng->CandleCounts[instIdx];
            if (!eng->HasLiveCandles[instIdx] || cc == 0 || price <= 0.0) return;

            CandleBar* tip = &eng->Candles[instIdx][cc - 1];
            const u64 barTs = AlignTimestampToBarBucket(tsMs, eng->SelectedBarIndex, tip->TimestampMs);
            if (barTs == tip->TimestampMs)
            {
                tip->Close = price;
                if (price > tip->High) tip->High = price;
                if (tip->Low <= 0.0 || price < tip->Low) tip->Low = price;
                if (baseVolDelta > 0.0) tip->Volume += baseVolDelta;
                if (outTouchedCandles) *outTouchedCandles = true;
            }
            else if (barTs > tip->TimestampMs)
            {
                const u64 barDurMs = BarIntervalDurationMs(eng->SelectedBarIndex);
                if (barDurMs == 0 || barTs <= tip->TimestampMs + barDurMs * 8ull)
                {
                    const f64 openPx = tip->Close > 0.0 ? tip->Close : price;
                    const CandleBar newBar = {
                        barTs, openPx, MaxF64(openPx, price), MinF64(openPx, price), price, baseVolDelta > 0.0 ? baseVolDelta : 0.0};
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
    } // namespace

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
            eng->BatchEnvelope[instIdx] = {};
            eng->BookDepletion[instIdx] = {};
            eng->Instruments[instIdx].LastTickDir = 0;
            eng->Instruments[instIdx].MomentumBps = 0.0f;
            eng->Instruments[instIdx].TradeRateTps = 0.0f;
            eng->Instruments[instIdx].AggrBuyRatio = 0.5f;
        }
        else if (!eng->HasLiveCandles[instIdx])
            ctx->HasLiveCandles[instIdx] = false;
    }

    void ApplyTickerToEngine(EngineState* eng, const SChar* instId, bool isSwapHint, f64 last, f64 open24, f64 high24, f64 low24,
                             f64 vol24Raw, f64 volCcy24Raw, u64 tickerTsMs, bool fromWs, bool* outTouchedSelectedCandles, f64 askPx,
                             f64 askRawSz, f64 bidPx, f64 bidRawSz)
    {
        if (!eng || !instId || !instId[0]) return;
        MarketPollContext* mkt = GetMarketPollContext();

        const i32 idx = FindInstrumentIndex(eng, instId);
        if (idx >= 0)
        {
            SyncMarketPollSlot(mkt, eng, (u32)idx);
            InstrumentSpec& s = eng->Instruments[idx];
            const bool isSwap = (s.Type == InstType::Swap);
            const bool staleVsTrade = mkt && tickerTsMs > 0 && mkt->LastPriceTsMs[idx] > 0 && tickerTsMs < mkt->LastPriceTsMs[idx];
            if (last > 0.0 && !staleVsTrade)
            {
                const f64 dirEps = MaxF64(1e-12, s.TickSize * 0.25);
                if (s.LastPrice > 0.0 && last > s.LastPrice + dirEps)
                    s.LastTickDir = 1;
                else if (s.LastPrice > 0.0 && last < s.LastPrice - dirEps)
                    s.LastTickDir = -1;
                s.LastPrice = last;
                if (mkt)
                {
                    if (!mkt->HasLiveTicker[idx] && !mkt->HasLiveTrades[idx] && !eng->HasLiveBook[idx]) eng->BatchEnvelope[idx] = {};
                    mkt->HasLiveTicker[idx] = true;
                    if (tickerTsMs > mkt->LastPriceTsMs[idx]) mkt->LastPriceTsMs[idx] = tickerTsMs;
                }
                const bool hasWsSwapMark = isSwap && IsWebSocketConnected() && mkt && mkt->HasLiveMarkPrice[idx];
                if (s.Type == InstType::Spot || s.MarkPrice <= 0.0 || (!fromWs && !hasWsSwapMark)) s.MarkPrice = last;

                if ((u32)idx == eng->SelectedInstrument)
                {
                    UpdateTipCandleFromPrice(eng, (u32)idx, last, 0.0, tickerTsMs, outTouchedSelectedCandles);
                }
                CandleCacheOnLiveTick(eng, (u32)idx, last, 0.0, tickerTsMs);
            }
            else if (last > 0.0 && mkt)
            {
                mkt->HasLiveTicker[idx] = true;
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
            NoteMarketPriceSample(eng, (u32)idx, s.LastPrice, s.MarkPrice);
            if ((u32)idx != eng->SelectedInstrument)
            {
                if (askPx > 0.0 && bidPx > 0.0 && askPx >= bidPx)
                {
                    ApplyTopOfBookQuoteToEngine(eng, (u32)idx, askPx, askRawSz, bidPx, bidRawSz, tickerTsMs);
                }
                else if (!eng->HasLiveBook[idx])
                {
                    SynthesizeOrderBookFromPrice(eng, (u32)idx);
                }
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
                const bool hasWsSwapIndex = IsWebSocketConnected() && mkt && mkt->HasLiveIndexPrice[i];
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

        if (book.AskCount > 0 || book.BidCount > 0)
        {
            if (!eng->HasLiveBook[instIdx])
            {
                eng->BatchEnvelope[instIdx] = {};
                eng->BookDepletion[instIdx] = {};
            }
            eng->HasLiveBook[instIdx] = true;
        }
        FinalizeOrderBookMetrics(eng, instIdx, updatedMs, updateLastFromMid);
        NoteOrderBookUpdated(eng, instIdx, updatedMs > 0 ? updatedMs : book.UpdatedMs);
    }

    void ApplyTopOfBookQuoteToEngine(EngineState* eng, u32 instIdx, f64 askPx, f64 askRawSz, f64 bidPx, f64 bidRawSz, u64 updatedMs)
    {
        if (!eng || instIdx >= eng->InstrumentCount) return;
        const bool validAsk = (askPx > 0.0 && std::isfinite(askPx));
        const bool validBid = (bidPx > 0.0 && std::isfinite(bidPx));
        if (!validAsk && !validBid) return;
        if (validAsk && validBid && askPx < bidPx) return;

        OrderBookSnapshot& book = eng->Books[instIdx];
        const InstrumentSpec& spec = eng->Instruments[instIdx];
        const f64 ctFactor = (spec.Type == InstType::Swap) ? (spec.ContractVal > 0.0 ? spec.ContractVal : 1.0) : 1.0;
        const f64 tick = (std::isfinite(spec.TickSize) && spec.TickSize > 0.0) ? spec.TickSize : 0.01;
        const f64 askSz = (validAsk && askRawSz > 0.0) ? (askRawSz * ctFactor) : (book.AskCount > 0 ? book.Asks[0].Size : 1.0);
        const f64 bidSz = (validBid && bidRawSz > 0.0) ? (bidRawSz * ctFactor) : (book.BidCount > 0 ? book.Bids[0].Size : 1.0);

        if (validAsk)
        {
            book.Asks[0] = {askPx, askSz, askSz};
            if (book.AskCount < 2)
            {
                book.AskCount = 1;
                f64 cum = askSz;
                for (u32 i = 1; i < 10 && book.AskCount < MaxBookLevels; i++)
                {
                    const f64 px = askPx + tick * (f64)i;
                    const f64 sz = askSz * (1.0 + (f64)i * 0.25);
                    cum += sz;
                    book.Asks[book.AskCount++] = {px, sz, cum};
                }
            }
            else
            {
                f64 cum = askSz;
                for (u32 i = 1; i < book.AskCount; i++)
                {
                    if (book.Asks[i].Price <= askPx) book.Asks[i].Price = askPx + tick * (f64)i;
                    cum += book.Asks[i].Size;
                    book.Asks[i].CumSize = cum;
                }
            }
        }
        if (validBid)
        {
            book.Bids[0] = {bidPx, bidSz, bidSz};
            if (book.BidCount < 2)
            {
                book.BidCount = 1;
                f64 cum = bidSz;
                for (u32 i = 1; i < 10 && book.BidCount < MaxBookLevels; i++)
                {
                    const f64 px = bidPx - tick * (f64)i;
                    if (px <= 0.0) break;
                    const f64 sz = bidSz * (1.0 + (f64)i * 0.25);
                    cum += sz;
                    book.Bids[book.BidCount++] = {px, sz, cum};
                }
            }
            else
            {
                f64 cum = bidSz;
                for (u32 i = 1; i < book.BidCount; i++)
                {
                    if (book.Bids[i].Price >= bidPx) book.Bids[i].Price = MaxF64(tick, bidPx - tick * (f64)i);
                    cum += book.Bids[i].Size;
                    book.Bids[i].CumSize = cum;
                }
            }
        }

        eng->HasLiveBook[instIdx] = true;
        FinalizeOrderBookMetrics(eng, instIdx, updatedMs, false);
        NoteOrderBookUpdated(eng, instIdx, updatedMs > 0 ? updatedMs : book.UpdatedMs);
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

    void ApplyLiveTradeToEngine(EngineState* eng, u32 instIdx, f64 price, f64 rawSize, OrderSide side, u64 tsMs, u64 tradeId, bool fromWs,
                                bool* outTouchedCandles)
    {
        if (!eng || instIdx >= eng->InstrumentCount || price <= 0.0 || rawSize <= 0.0) return;
        MarketPollContext* mkt = GetMarketPollContext();

        bool hadLiveBefore = true;
        if (mkt)
        {
            SyncMarketPollSlot(mkt, eng, instIdx);
            hadLiveBefore = mkt->HasLiveTrades[instIdx];
            if (!hadLiveBefore)
            {
                eng->RecentTradeCounts[instIdx] = 0;
                if (!mkt->HasLiveTicker[instIdx] && !eng->HasLiveBook[instIdx]) eng->BatchEnvelope[instIdx] = {};
                mkt->HasLiveTrades[instIdx] = true;
            }
            else if (tradeId > 0 && mkt->LastTradeId[instIdx] > 0)
            {
                if (tradeId <= mkt->LastTradeId[instIdx]) return;
            }
            else if (tsMs > 0 && mkt->LastTradeTsMs[instIdx] > 0)
            {
                if (fromWs ? (tsMs < mkt->LastTradeTsMs[instIdx]) : (tsMs <= mkt->LastTradeTsMs[instIdx])) return;
            }

            if (tradeId > mkt->LastTradeId[instIdx]) mkt->LastTradeId[instIdx] = tradeId;
            if (tsMs > mkt->LastTradeTsMs[instIdx]) mkt->LastTradeTsMs[instIdx] = tsMs;
        }

        InstrumentSpec& s = eng->Instruments[instIdx];
        const f64 ctFactor = (s.Type == InstType::Swap) ? (s.ContractVal > 0.0 ? s.ContractVal : 1.0) : 1.0;
        const f64 baseSize = rawSize * ctFactor;
        PushRecentMarketTrade(eng, instIdx, price, baseSize, side, tsMs);

        if (fromWs || !mkt || tsMs >= mkt->LastPriceTsMs[instIdx])
        {
            const u64 nowUs = UI::GetFrameTimeUs();
            f64 decay = 1.0;
            if (mkt)
            {
                if (mkt->LastMomUpdateUs[instIdx] > 0 && nowUs > mkt->LastMomUpdateUs[instIdx])
                {
                    const f64 dtSec = MinF64(10.0, (f64)(nowUs - mkt->LastMomUpdateUs[instIdx]) * 1e-6);
                    decay = std::exp(-dtSec / 1.8);
                }
                mkt->LastMomUpdateUs[instIdx] = nowUs;
                mkt->MomBuyVol[instIdx] = mkt->MomBuyVol[instIdx] * decay + (side == OrderSide::Buy ? baseSize : 0.0);
                mkt->MomSellVol[instIdx] = mkt->MomSellVol[instIdx] * decay + (side == OrderSide::Sell ? baseSize : 0.0);
                const f64 totVol = mkt->MomBuyVol[instIdx] + mkt->MomSellVol[instIdx];
                s.AggrBuyRatio = totVol > 1e-12 ? (f32)(mkt->MomBuyVol[instIdx] / totVol) : 0.5f;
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
            const bool hasWsSwapMark = (s.Type == InstType::Swap) && IsWebSocketConnected() && mkt && mkt->HasLiveMarkPrice[instIdx];
            if (s.Type == InstType::Spot || s.MarkPrice <= 0.0 || !hasWsSwapMark) s.MarkPrice = price;
            if (s.Open24h > 0.0) s.Change24hPct = ((price - s.Open24h) / s.Open24h) * 100.0;
            if (price > s.High24h) s.High24h = price;
            if (s.Low24h <= 0.0 || price < s.Low24h) s.Low24h = price;

            if (mkt)
            {
                if (tsMs > mkt->LastPriceTsMs[instIdx]) mkt->LastPriceTsMs[instIdx] = tsMs;
                if (fromWs) mkt->LastWsTradeUs[instIdx] = nowUs;
            }

            UpdateTipCandleFromPrice(eng, instIdx, price, baseSize, tsMs, outTouchedCandles);
            CandleCacheOnLiveTick(eng, instIdx, price, baseSize, tsMs);
            NoteMarketPriceSample(eng, instIdx, s.LastPrice, s.MarkPrice);
        }
    }

    void ApplyBboCrossingToEngine(EngineState* eng, u32 instIdx, f64 bestBid, f64 bestAsk, u64 tsMs, bool* outTouchedCandles)
    {
        if (!eng || instIdx >= eng->InstrumentCount || bestBid <= 0.0 || bestAsk <= bestBid) return;
        MarketPollContext* mkt = GetMarketPollContext();
        InstrumentSpec& s = eng->Instruments[instIdx];
        if (s.LastPrice <= 0.0) return;

        if (mkt && tsMs > 0 && mkt->LastPriceTsMs[instIdx] > 0 && tsMs < mkt->LastPriceTsMs[instIdx]) return;

        const f64 dirEps = MaxF64(1e-12, s.TickSize * 0.25);
        f64 newPx = 0.0;
        i8 newDir = 0;
        if (bestBid > s.LastPrice + dirEps)
        {
            newPx = bestBid;
            newDir = 1;
        }
        else if (bestAsk < s.LastPrice - dirEps)
        {
            newPx = bestAsk;
            newDir = -1;
        }
        else
        {
            return;
        }

        s.LastPrice = newPx;
        s.LastTickDir = newDir;
        const bool hasWsSwapMark = (s.Type == InstType::Swap) && IsWebSocketConnected() && mkt && mkt->HasLiveMarkPrice[instIdx];
        if (s.Type == InstType::Spot || s.MarkPrice <= 0.0 || !hasWsSwapMark) s.MarkPrice = newPx;
        if (s.Open24h > 0.0) s.Change24hPct = ((newPx - s.Open24h) / s.Open24h) * 100.0;
        if (newPx > s.High24h) s.High24h = newPx;
        if (s.Low24h <= 0.0 || newPx < s.Low24h) s.Low24h = newPx;
        if (mkt && tsMs > mkt->LastPriceTsMs[instIdx]) mkt->LastPriceTsMs[instIdx] = tsMs;

        // Zero added volume: BBO crossing moves the live tip anchor without double-counting trade volume.
        UpdateTipCandleFromPrice(eng, instIdx, newPx, 0.0, tsMs, outTouchedCandles);
        CandleCacheOnLiveTick(eng, instIdx, newPx, 0.0, tsMs);
        NoteMarketPriceSample(eng, instIdx, newPx, s.MarkPrice);
    }

    void ApplyWsCandleToEngine(EngineState* eng, const SChar* instId, const SChar* barName, const CandleBar& rawBar, bool isSwapRawUnits,
                               u64 frameTimeUs, bool* outTouchedCandles, u32* outTouchedInstIdx)
    {
        if (outTouchedCandles) *outTouchedCandles = false;
        if (!eng || !instId || !barName) return;
        const i32 barIdxI = BarIndexFromName(barName);
        if (barIdxI < 0) return;
        const u32 barIdx = (u32)barIdxI;
        const i32 idx = FindInstrumentIndex(eng, instId);
        if (idx < 0)
        {
            CandleCacheOnWsBar(eng, instId, barIdx, rawBar, isSwapRawUnits, false, nullptr);
            return;
        }

        MarketPollContext* mkt = GetMarketPollContext();
        const u32 instIdx = (u32)idx;
        SyncMarketPollSlot(mkt, eng, instIdx);
        const bool freshWsTrade = mkt && mkt->LastWsTradeUs[instIdx] > 0 && (frameTimeUs >= mkt->LastWsTradeUs[instIdx]) &&
                                  (frameTimeUs - mkt->LastWsTradeUs[instIdx] < 2000000ull);
        CandleCacheOnWsBar(eng, instId, barIdx, rawBar, isSwapRawUnits, freshWsTrade, nullptr);
        if (barIdx != eng->SelectedBarIndex) return;

        InstrumentSpec& s = eng->Instruments[instIdx];
        CandleBar bar = rawBar;
        if (s.Type == InstType::Swap && isSwapRawUnits)
        {
            const f64 ctVal = s.ContractVal > 0.0 ? s.ContractVal : 1.0;
            bar.Volume *= ctVal;
        }

        u32 cc = eng->CandleCounts[instIdx];
        if (eng->HasLiveCandles[instIdx] && cc > 0)
        {
            CandleBar& tip = eng->Candles[instIdx][cc - 1];
            if (bar.TimestampMs == tip.TimestampMs)
            {
                tip.Open = bar.Open;
                tip.High = MaxF64(bar.High, tip.High);
                tip.Low = (tip.Low > 0.0) ? MinF64(bar.Low, tip.Low) : bar.Low;
                tip.Volume = MaxF64(bar.Volume, tip.Volume);
                if (!freshWsTrade && bar.Close > 0.0)
                {
                    tip.Close = bar.Close;
                    s.LastPrice = bar.Close;
                    if (s.Type == InstType::Spot || s.MarkPrice <= 0.0) s.MarkPrice = bar.Close;
                }
                if (outTouchedCandles) *outTouchedCandles = true;
                if (outTouchedInstIdx) *outTouchedInstIdx = instIdx;
            }
            else if (bar.TimestampMs > tip.TimestampMs)
            {
                if (!freshWsTrade && bar.Close > 0.0)
                {
                    s.LastPrice = bar.Close;
                    if (s.Type == InstType::Spot || s.MarkPrice <= 0.0) s.MarkPrice = bar.Close;
                }
                if (cc < MaxCandles)
                {
                    eng->Candles[instIdx][cc] = bar;
                    eng->CandleCounts[instIdx] = cc + 1;
                }
                else
                {
                    memmove(&eng->Candles[instIdx][0], &eng->Candles[instIdx][1], (MaxCandles - 1) * sizeof(CandleBar));
                    eng->Candles[instIdx][MaxCandles - 1] = bar;
                }
                if (outTouchedCandles) *outTouchedCandles = true;
                if (outTouchedInstIdx) *outTouchedInstIdx = instIdx;
            }
            else if (cc >= 2 && bar.TimestampMs == eng->Candles[instIdx][cc - 2].TimestampMs)
            {
                eng->Candles[instIdx][cc - 2] = bar;
                if (outTouchedCandles) *outTouchedCandles = true;
                if (outTouchedInstIdx) *outTouchedInstIdx = instIdx;
            }
        }
        else if (mkt && !eng->HasLiveCandles[instIdx])
        {
            if (bar.Close > 0.0 && !mkt->HasLiveTicker[instIdx] && !eng->HasLiveBook[instIdx] && !mkt->HasLiveTrades[instIdx])
            {
                s.LastPrice = bar.Close;
                if (s.Type == InstType::Spot || s.MarkPrice <= 0.0) s.MarkPrice = bar.Close;
            }
            if (instIdx == eng->SelectedInstrument && mkt->CandleReq == Http::InvalidRequestId)
            {
                const u64 elapsedCandleUs = frameTimeUs >= mkt->LastCandlePollUs ? (frameTimeUs - mkt->LastCandlePollUs) : 0ull;
                if (elapsedCandleUs >= 3000000ull)
                {
                    mkt->LastCandlePollUs = frameTimeUs;
                    StartCandleSnapshotRequest(mkt, eng, s);
                }
                else
                {
                    UI::RequestFrameAfter(3000000ull - elapsedCandleUs);
                }
            }
        }
    }
} // namespace Trade::Bridge::Detail
