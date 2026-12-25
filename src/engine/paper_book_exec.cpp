#include "engine/engine_internal.h"
#include <cmath>
#include <string.h>

namespace Trade
{
    namespace
    {
        f64 SafeTick(const InstrumentSpec& spec)
        {
            return (std::isfinite(spec.TickSize) && spec.TickSize > 0.0) ? spec.TickSize : 0.01;
        }

        f64 FindOwnSideLevelSize(const EngineState* eng, u32 instIdx, OrderSide side, f64 limitPx, f64 tick, u64 nowMs, f64* outRawSz)
        {
            if (outRawSz) *outRawSz = 0.0;
            if (!eng || instIdx >= eng->InstrumentCount || limitPx <= 0.0) return 0.0;
            const OrderBookSnapshot& book = eng->Books[instIdx];
            const bool isBuy = (side == OrderSide::Buy);
            const BookLevel* levels = isBuy ? book.Bids : book.Asks;
            const u32 count = isBuy ? book.BidCount : book.AskCount;
            const f64 eps = EngineDetail::Max64(1e-12, tick * 0.25);

            for (u32 i = 0; i < count; i++)
            {
                if (EngineDetail::Abs64(levels[i].Price - limitPx) <= eps)
                {
                    const f64 rawSz = EngineDetail::Max64(0.0, levels[i].Size);
                    if (outRawSz) *outRawSz = rawSz;
                    const f64 dep = EngineDetail::QueryDepletedQty(eng->BookDepletion[instIdx], !isBuy, levels[i].Price, tick, nowMs);
                    return EngineDetail::Max64(0.0, rawSz - dep);
                }
            }
            return 0.0;
        }

        bool CompareWorkingOrders(const PaperOrder& a, const PaperOrder& b)
        {
            const i32 symCmp = SStr_CompareIgnoreCaseAscii(a.InstId, b.InstId);
            if (symCmp != 0) return symCmp < 0;
            if (a.Side != b.Side) return (u8)a.Side < (u8)b.Side;
            if (a.Side == OrderSide::Buy)
            {
                if (EngineDetail::Abs64(a.Price - b.Price) > 1e-12) return a.Price > b.Price;
            }
            else
            {
                if (EngineDetail::Abs64(a.Price - b.Price) > 1e-12) return a.Price < b.Price;
            }
            return a.OrderId < b.OrderId;
        }
    } // namespace

    namespace EngineDetail
    {
        f64 LookupSwapTierMmr(f64 notionalUsdt, f64 maxInstLev)
        {
            const f64 n = (std::isfinite(notionalUsdt) && notionalUsdt > 0.0) ? notionalUsdt : 0.0;
            const f64 base = (maxInstLev < 15.0) ? 0.0100 : ((maxInstLev >= 50.0) ? 0.0040 : 0.0045);
            if (n <= 250000.0) return base;
            if (n <= 1000000.0) return (base >= 0.0100) ? 0.0125 : Max64(base, 0.0065);
            if (n <= 5000000.0) return (base >= 0.0100) ? 0.0200 : Max64(base, 0.0100);
            if (n <= 20000000.0) return 0.0250;
            return 0.0500;
        }

        u64 ResolveDepletionNowMs(const EngineState* eng, i32 instIdx, u64 nowSec)
        {
            if (eng && eng->AutomationMode && nowSec >= 1700000000ull) return nowSec * 1000ull;
            return ResolveExecutionTsMs(eng, instIdx, nowSec);
        }

        f64 QueryDepletedQty(const BookDepletionOverlay& ov, bool isAskSide, f64 price, f64 tick, u64 nowMs)
        {
            if (price <= 0.0) return 0.0;
            const DepletedPriceLevel* list = isAskSide ? ov.Asks : ov.Bids;
            const u32 count = isAskSide ? ov.AskCount : ov.BidCount;
            const f64 eps = Max64(1e-12, tick * 0.25);

            for (u32 i = 0; i < count && i < MaxDepletedLevels; i++)
            {
                if (Abs64(list[i].Price - price) > eps) continue;
                if (list[i].ConsumedQty <= 1e-12) return 0.0;
                if (nowMs == 0 || nowMs <= list[i].ConsumedTsMs) return list[i].ConsumedQty;
                const u64 dt = nowMs - list[i].ConsumedTsMs;
                if (dt >= kDepletionReplenishMs) return 0.0;
                return list[i].ConsumedQty * (1.0 - ((f64)dt / (f64)kDepletionReplenishMs));
            }
            return 0.0;
        }

        void RecordBookDepletion(BookDepletionOverlay* ov, bool isAskSide, f64 price, f64 tick, f64 consumedQty, u64 nowMs)
        {
            if (!ov || price <= 0.0 || !std::isfinite(consumedQty) || consumedQty <= 1e-12) return;
            DepletedPriceLevel* list = isAskSide ? ov->Asks : ov->Bids;
            u32* ioCount = isAskSide ? &ov->AskCount : &ov->BidCount;
            const f64 eps = Max64(1e-12, tick * 0.25);

            u32 w = 0;
            for (u32 i = 0; i < *ioCount && i < MaxDepletedLevels; i++)
            {
                const bool expired = (nowMs > list[i].ConsumedTsMs) && ((nowMs - list[i].ConsumedTsMs) >= kDepletionReplenishMs);
                if (!expired && list[i].ConsumedQty > 1e-12)
                {
                    if (w != i) list[w] = list[i];
                    w++;
                }
            }
            *ioCount = w;

            for (u32 i = 0; i < *ioCount; i++)
            {
                if (Abs64(list[i].Price - price) <= eps)
                {
                    f64 rem = list[i].ConsumedQty;
                    if (nowMs > list[i].ConsumedTsMs)
                    {
                        const u64 dt = nowMs - list[i].ConsumedTsMs;
                        rem = (dt >= kDepletionReplenishMs) ? 0.0 : (rem * (1.0 - (f64)dt / (f64)kDepletionReplenishMs));
                    }
                    list[i].Price = price;
                    list[i].ConsumedQty = rem + consumedQty;
                    list[i].ConsumedTsMs = nowMs;
                    return;
                }
            }

            if (*ioCount < MaxDepletedLevels)
            {
                list[*ioCount] = {price, consumedQty, nowMs};
                (*ioCount)++;
                return;
            }

            u32 oldest = 0;
            for (u32 i = 1; i < MaxDepletedLevels; i++)
            {
                if (list[i].ConsumedTsMs < list[oldest].ConsumedTsMs) oldest = i;
            }
            list[oldest] = {price, consumedQty, nowMs};
        }

        void OnLiveBookSnapshotReplenish(BookDepletionOverlay* ov, const OrderBookSnapshot& book, f64 tick, u64 updatedMs)
        {
            if (!ov) return;
            const f64 eps = Max64(1e-12, tick * 0.25);

            auto pruneSide = [&](DepletedPriceLevel* list, u32* ioCount, bool isAsk)
            {
                u32 w = 0;
                for (u32 i = 0; i < *ioCount && i < MaxDepletedLevels; i++)
                {
                    const bool staleTime = (updatedMs >= list[i].ConsumedTsMs + 80ull);
                    const bool sweptAsk = isAsk && book.AskCount > 0 && (list[i].Price < book.Asks[0].Price - eps);
                    const bool sweptBid = !isAsk && book.BidCount > 0 && (list[i].Price > book.Bids[0].Price + eps);
                    if (!staleTime && !sweptAsk && !sweptBid && list[i].ConsumedQty > 1e-12)
                    {
                        if (w != i) list[w] = list[i];
                        w++;
                    }
                }
                *ioCount = w;
            };

            pruneSide(ov->Asks, &ov->AskCount, true);
            pruneSide(ov->Bids, &ov->BidCount, false);
        }

        void WalkOrderBookLiquidity(EngineState* eng, u32 instIdx, OrderSide side, f64 qty, f64 limitCapPx, u64 nowMs, bool commitDepletion,
                                    BookWalkResult* out)
        {
            if (!out) return;
            *out = {};
            if (!eng || instIdx >= eng->InstrumentCount || !std::isfinite(qty) || qty <= 0.0) return;

            const InstrumentSpec& spec = eng->Instruments[instIdx];
            const OrderBookSnapshot& book = eng->Books[instIdx];
            const bool isBuy = (side == OrderSide::Buy);
            const BookLevel* levels = isBuy ? book.Asks : book.Bids;
            const u32 count = isBuy ? book.AskCount : book.BidCount;
            const f64 tick = SafeTick(spec);

            if (count == 0)
            {
                const f64 fallbackPx = (spec.LastPrice > 0.0) ? spec.LastPrice : limitCapPx;
                if (fallbackPx <= 0.0) return;
                if (limitCapPx > 0.0)
                {
                    const bool ok = isBuy ? (fallbackPx <= limitCapPx + 1e-12) : (fallbackPx >= limitCapPx - 1e-12);
                    if (!ok) return;
                }
                out->FilledQty = qty;
                out->AvgFillPx = fallbackPx;
                out->TotalNotional = qty * fallbackPx;
                out->LevelsConsumed = 1;
                return;
            }

            f64 remaining = qty;
            f64 filled = 0.0;
            f64 cost = 0.0;
            f64 lastValidPx = 0.0;
            f64 lastCumSize = 0.0;
            u32 usedLevels = 0;

            for (u32 i = 0; i < count && remaining > 1e-12; i++)
            {
                const f64 lvlPx = levels[i].Price;
                const f64 lvlSz = levels[i].Size;
                if (lvlPx <= 0.0 || lvlSz <= 0.0) continue;
                lastValidPx = lvlPx;
                if (levels[i].CumSize > lastCumSize) lastCumSize = levels[i].CumSize;

                if (limitCapPx > 0.0)
                {
                    if (isBuy && lvlPx > limitCapPx + 1e-12) break;
                    if (!isBuy && lvlPx < limitCapPx - 1e-12) break;
                }

                const f64 dep = QueryDepletedQty(eng->BookDepletion[instIdx], isBuy, lvlPx, tick, nowMs);
                const f64 avail = Max64(0.0, lvlSz - dep);
                if (avail <= 1e-12) continue;

                const f64 take = Min64(remaining, avail);
                cost += take * lvlPx;
                filled += take;
                remaining -= take;
                usedLevels++;
                if (commitDepletion)
                {
                    RecordBookDepletion(&eng->BookDepletion[instIdx], isBuy, lvlPx, tick, take, nowMs);
                }
            }

            // NEVER fabricate tail liquidity for Limit orders (limitCapPx > 0.0)
            if (remaining > 1e-9 && limitCapPx <= 0.0)
            {
                const f64 totalSideDepth = Max64(qty * 0.25, lastCumSize > 0.0 ? lastCumSize : filled);
                const f64 impactBps = Min64(250.0, 5.0 + 12.0 * (remaining / Max64(1e-9, totalSideDepth)));
                const f64 anchorPx = lastValidPx > 0.0 ? lastValidPx : (spec.LastPrice > 0.0 ? spec.LastPrice : 1.0);
                const f64 tailPx = anchorPx * (isBuy ? (1.0 + impactBps * 1e-4) : Max64(0.01, 1.0 - impactBps * 1e-4));
                cost += remaining * tailPx;
                filled += remaining;
                usedLevels++;
            }

            out->FilledQty = filled;
            out->TotalNotional = cost;
            out->AvgFillPx = filled > 1e-12 ? (cost / filled) : 0.0;
            out->LevelsConsumed = usedLevels;
        }

        u32 BuildPriceTimeOrderIndices(const PaperLedger& ledger, bool triggersOnly, u32 outIndices[MaxOrders])
        {
            u32 count = 0;
            for (u32 i = 0; i < ledger.OpenOrderCount && i < MaxOrders; i++)
            {
                const PaperOrder& o = ledger.OpenOrders[i];
                if (o.Status != OrderStatus::Open) continue;
                if (o.IsTriggerOrder != triggersOnly) continue;
                outIndices[count++] = i;
            }

            for (u32 i = 1; i < count; i++)
            {
                const u32 keyIdx = outIndices[i];
                const PaperOrder& keyOrd = ledger.OpenOrders[keyIdx];
                u32 j = i;
                while (j > 0)
                {
                    const PaperOrder& prevOrd = ledger.OpenOrders[outIndices[j - 1]];
                    const bool comesBefore = triggersOnly ? (keyOrd.OrderId < prevOrd.OrderId) : CompareWorkingOrders(keyOrd, prevOrd);
                    if (!comesBefore) break;
                    outIndices[j] = outIndices[j - 1];
                    j--;
                }
                outIndices[j] = keyIdx;
            }
            return count;
        }

        f64 EstimateInitialQueueAhead(const EngineState* eng, u32 instIdx, OrderSide side, f64 limitPx, u64 nowMs, f64* outLevelQty)
        {
            if (!eng || instIdx >= eng->InstrumentCount || limitPx <= 0.0)
            {
                if (outLevelQty) *outLevelQty = 0.0;
                return 0.0;
            }
            const f64 tick = SafeTick(eng->Instruments[instIdx]);
            return FindOwnSideLevelSize(eng, instIdx, side, limitPx, tick, nowMs, outLevelQty);
        }

        void OnBookUpdatedQueueAdvance(EngineState* eng, u32 instIdx, u64 updatedMs)
        {
            if (!eng || instIdx >= eng->InstrumentCount) return;
            const InstrumentSpec& spec = eng->Instruments[instIdx];
            const OrderBookSnapshot& book = eng->Books[instIdx];
            const f64 tick = SafeTick(spec);
            const f64 eps = Max64(1e-12, tick * 0.25);

            IntraBatchEnvelope& env = eng->BatchEnvelope[instIdx];
            if (book.AskCount > 0 && book.Asks[0].Price > 0.0)
            {
                const f64 askPx = book.Asks[0].Price;
                const f64 askAvail =
                    Max64(0.0, book.Asks[0].Size - QueryDepletedQty(eng->BookDepletion[instIdx], true, askPx, tick, updatedMs));
                if (!env.HasAsk || askPx < env.MinAskPx)
                {
                    env.HasAsk = true;
                    env.MinAskPx = askPx;
                    env.MinAskAvailSz = askAvail;
                }
                else if (Abs64(askPx - env.MinAskPx) <= eps && askAvail > env.MinAskAvailSz)
                {
                    env.MinAskAvailSz = askAvail;
                }
            }
            if (book.BidCount > 0 && book.Bids[0].Price > 0.0)
            {
                const f64 bidPx = book.Bids[0].Price;
                const f64 bidAvail =
                    Max64(0.0, book.Bids[0].Size - QueryDepletedQty(eng->BookDepletion[instIdx], false, bidPx, tick, updatedMs));
                if (!env.HasBid || bidPx > env.MaxBidPx)
                {
                    env.HasBid = true;
                    env.MaxBidPx = bidPx;
                    env.MaxBidAvailSz = bidAvail;
                }
                else if (Abs64(bidPx - env.MaxBidPx) <= eps && bidAvail > env.MaxBidAvailSz)
                {
                    env.MaxBidAvailSz = bidAvail;
                }
            }

            PaperLedger& ledger = eng->SimLedger;
            for (u32 i = 0; i < ledger.OpenOrderCount; i++)
            {
                PaperOrder& ord = ledger.OpenOrders[i];
                if (ord.Status != OrderStatus::Open || ord.IsTriggerOrder) continue;
                if (SStr_CompareIgnoreCaseAscii(ord.InstId, spec.InstId) != 0) continue;

                f64 rawSz = 0.0;
                const f64 curSz = FindOwnSideLevelSize(eng, instIdx, ord.Side, ord.Price, tick, updatedMs, &rawSz);
                const bool isBuy = (ord.Side == OrderSide::Buy);
                const bool ownBestCrossed = isBuy ? (book.BidCount > 0 && book.Bids[0].Price > 0.0 && ord.Price > book.Bids[0].Price + eps)
                                                  : (book.AskCount > 0 && book.Asks[0].Price > 0.0 && ord.Price < book.Asks[0].Price - eps);
                if (ownBestCrossed)
                {
                    ord.QueueAheadQty = 0.0;
                    ord.LastObservedLevelQty = 0.0;
                    continue;
                }
                if (rawSz <= 1e-12) continue;

                if (ord.LastObservedLevelQty > 1e-9 && curSz < ord.LastObservedLevelQty)
                {
                    const f64 ratio = curSz / ord.LastObservedLevelQty;
                    ord.QueueAheadQty = Min64(curSz, ord.QueueAheadQty * (0.5 + 0.5 * ratio));
                }
                ord.LastObservedLevelQty = rawSz;
            }
        }

        void OnPublicTradeQueueAdvance(EngineState* eng, u32 instIdx, f64 tradePx, f64 baseSize, OrderSide aggSide)
        {
            if (!eng || instIdx >= eng->InstrumentCount || tradePx <= 0.0 || baseSize <= 0.0) return;
            NoteMarketPriceSample(eng, instIdx, tradePx, 0.0);

            const InstrumentSpec& spec = eng->Instruments[instIdx];
            const f64 tick = SafeTick(spec);
            const f64 eps = Max64(1e-12, tick * 0.25);

            PaperLedger& ledger = eng->SimLedger;
            u32 orderIdx[MaxOrders] = {};
            const u32 workCount = BuildPriceTimeOrderIndices(ledger, false, orderIdx);

            f64 remBuyMatchVol = (aggSide == OrderSide::Sell) ? baseSize : 0.0;
            f64 remSellMatchVol = (aggSide == OrderSide::Buy) ? baseSize : 0.0;

            auto drainSide = [&](PaperOrder& ord, f64& remVol, bool isBuy)
            {
                const bool through = isBuy ? (tradePx < ord.Price - eps) : (tradePx > ord.Price + eps);
                if (through)
                {
                    ord.QueueAheadQty = 0.0;
                    ord.PendingTradeFillQty = ord.Quantity;
                }
                else if (Abs64(tradePx - ord.Price) <= eps && remVol > 1e-12)
                {
                    const f64 qDrain = Min64(ord.QueueAheadQty, remVol);
                    ord.QueueAheadQty = Max64(0.0, ord.QueueAheadQty - qDrain);
                    remVol -= qDrain;
                    if (remVol > 1e-12)
                    {
                        const f64 fillAdd = Min64(Max64(0.0, ord.Quantity - ord.PendingTradeFillQty), remVol);
                        ord.PendingTradeFillQty += fillAdd;
                        remVol -= fillAdd;
                    }
                }
            };
            for (u32 k = 0; k < workCount; k++)
            {
                PaperOrder& ord = ledger.OpenOrders[orderIdx[k]];
                if (SStr_CompareIgnoreCaseAscii(ord.InstId, spec.InstId) != 0) continue;
                if (ord.Side == OrderSide::Buy)
                    drainSide(ord, remBuyMatchVol, true);
                else
                    drainSide(ord, remSellMatchVol, false);
            }
        }

        void ResetAllBatchEnvelopes(EngineState* eng)
        {
            if (!eng) return;
            memset(eng->BatchEnvelope, 0, sizeof(eng->BatchEnvelope));
        }

        void MarkEngineStateDirty(EngineState* eng)
        {
            if (eng) eng->PersistDirty = true;
        }

        void UpdateSymbolStatsFromFill(PaperLedger* ledger, const PaperOrder& filled)
        {
            if (!ledger || !filled.InstId[0]) return;
            i32 found = -1;
            for (u32 i = 0; i < ledger->SymbolStatCount && i < MaxLedgerSymbolStats; i++)
            {
                if (SStr_CompareIgnoreCaseAscii(ledger->SymbolStats[i].InstId, filled.InstId) == 0)
                {
                    found = (i32)i;
                    break;
                }
            }
            if (found < 0)
            {
                if (ledger->SymbolStatCount >= MaxLedgerSymbolStats) return;
                found = (i32)ledger->SymbolStatCount++;
                memset(&ledger->SymbolStats[found], 0, sizeof(SymbolPnlStat));
                SStr_Copy(ledger->SymbolStats[found].InstId, filled.InstId);
            }

            SymbolPnlStat& st = ledger->SymbolStats[found];
            if (std::isfinite(filled.FeeUsdt)) st.FeesUsdt += filled.FeeUsdt;
            if (std::isfinite(filled.RealizedPnl)) st.RealizedPnlUsdt += filled.RealizedPnl;

            const bool isCloseTrade =
                filled.Source != OrderSource::Funding && (Abs64(filled.RealizedPnl) > 1e-9 || filled.ReduceOnly ||
                                                          filled.Source == OrderSource::TpSl || filled.Source == OrderSource::Liquidation);
            if (isCloseTrade)
            {
                st.TradeCount++;
                if (filled.RealizedPnl > 0.0) st.WinCount++;
            }
        }

        void RebuildSymbolStatsFromFillHistory(PaperLedger* ledger)
        {
            if (!ledger) return;
            ledger->SymbolStatCount = 0;
            memset(ledger->SymbolStats, 0, sizeof(ledger->SymbolStats));
            for (u32 i = 0; i < ledger->FillCount && i < MaxFills; i++)
            {
                UpdateSymbolStatsFromFill(ledger, ledger->FillHistory[i]);
            }
        }
    } // namespace EngineDetail

    void NoteMarketPriceSample(EngineState* eng, u32 instIdx, f64 lastPx, f64 markPx)
    {
        if (!eng || instIdx >= eng->InstrumentCount) return;
        IntraBatchEnvelope& env = eng->BatchEnvelope[instIdx];
        if (std::isfinite(lastPx) && lastPx > 0.0)
        {
            if (!env.HasPrice)
            {
                env.HasPrice = true;
                env.MinLastPx = lastPx;
                env.MaxLastPx = lastPx;
            }
            else
            {
                if (lastPx < env.MinLastPx) env.MinLastPx = lastPx;
                if (lastPx > env.MaxLastPx) env.MaxLastPx = lastPx;
            }
        }
        if (std::isfinite(markPx) && markPx > 0.0)
        {
            if (!env.HasMark)
            {
                env.HasMark = true;
                env.MinMarkPx = markPx;
                env.MaxMarkPx = markPx;
            }
            else
            {
                if (markPx < env.MinMarkPx) env.MinMarkPx = markPx;
                if (markPx > env.MaxMarkPx) env.MaxMarkPx = markPx;
            }
        }
    }

    void NoteOrderBookUpdated(EngineState* eng, u32 instIdx, u64 updatedMs)
    {
        if (!eng || instIdx >= eng->InstrumentCount) return;
        const f64 tick = SafeTick(eng->Instruments[instIdx]);
        EngineDetail::OnLiveBookSnapshotReplenish(&eng->BookDepletion[instIdx], eng->Books[instIdx], tick, updatedMs);
        EngineDetail::OnBookUpdatedQueueAdvance(eng, instIdx, updatedMs);
    }

    void BuildEffectiveOrderBook(const EngineState* eng, u32 instIdx, u64 nowMs, OrderBookSnapshot* outBook, bool* outHasActiveDepletion)
    {
        if (outHasActiveDepletion) *outHasActiveDepletion = false;
        if (!eng || instIdx >= eng->InstrumentCount || !outBook) return;
        const OrderBookSnapshot& src = eng->Books[instIdx];
        const BookDepletionOverlay& ov = eng->BookDepletion[instIdx];
        if (ov.AskCount == 0 && ov.BidCount == 0)
        {
            *outBook = src;
            return;
        }

        const f64 tick = SafeTick(eng->Instruments[instIdx]);
        const u64 effNowMs = nowMs > 0 ? nowMs : (eng->LiveServerEpochMs > 0 ? eng->LiveServerEpochMs : src.UpdatedMs);
        memset(outBook, 0, sizeof(*outBook));
        SStr_Copy(outBook->InstId, src.InstId);
        outBook->UpdatedMs = src.UpdatedMs;

        bool anyDep = false;
        auto filterSide = [&](const BookLevel* srcLvls, u32 srcCnt, BookLevel* dstLvls, u32* outCnt, bool isAsk) -> f64
        {
            f64 cum = 0.0;
            u32 w = 0;
            for (u32 i = 0; i < srcCnt && w < MaxBookLevels; i++)
            {
                if (srcLvls[i].Price <= 0.0 || srcLvls[i].Size <= 0.0) continue;
                const f64 dep = EngineDetail::QueryDepletedQty(ov, isAsk, srcLvls[i].Price, tick, effNowMs);
                if (dep > 1e-9) anyDep = true;
                const f64 avail = EngineDetail::Max64(0.0, srcLvls[i].Size - dep);
                if (avail <= 1e-9) continue;
                cum += avail;
                dstLvls[w++] = {srcLvls[i].Price, avail, cum};
            }
            *outCnt = w;
            return cum;
        };
        const f64 cumAsk = filterSide(src.Asks, src.AskCount, outBook->Asks, &outBook->AskCount, true);
        const f64 cumBid = filterSide(src.Bids, src.BidCount, outBook->Bids, &outBook->BidCount, false);

        if (outBook->AskCount > 0 && outBook->BidCount > 0)
        {
            outBook->Spread = EngineDetail::Max64(0.0, outBook->Asks[0].Price - outBook->Bids[0].Price);
            const f64 mid = (outBook->Asks[0].Price + outBook->Bids[0].Price) * 0.5;
            outBook->SpreadBps = mid > 0.0 ? (outBook->Spread / mid) * 10000.0 : 0.0;
        }
        outBook->ImbalancePct = (cumBid + cumAsk) > 1e-9 ? ((cumBid - cumAsk) / (cumBid + cumAsk)) * 100.0 : 0.0;
        if (outHasActiveDepletion) *outHasActiveDepletion = anyDep;
    }

    void PreviewOrderExecution(const EngineState* eng, const OrderSubmitParams& p, u64 nowMs, OrderExecutionPreview* outPreview)
    {
        if (!outPreview) return;
        *outPreview = {};
        if (!eng || p.InstIdx >= eng->InstrumentCount || !std::isfinite(p.Quantity) || p.Quantity <= 0.0) return;

        const InstrumentSpec& spec = eng->Instruments[p.InstIdx];
        const f64 tick = SafeTick(spec);
        const f64 lot = (std::isfinite(spec.LotSize) && spec.LotSize > 0.0) ? spec.LotSize : 0.0;
        const f64 snappedQty = lot > 0.0 ? SnapQtyToLot(p.Quantity, lot) : p.Quantity;
        if (!std::isfinite(snappedQty) || snappedQty <= 0.0) return;

        const f64 cleanTrigPx = (std::isfinite(p.TriggerPrice) && p.TriggerPrice > 0.0) ? SnapPriceToTick(p.TriggerPrice, tick) : 0.0;
        const bool isTrigger = (cleanTrigPx > 0.0);
        const f64 limPx = (p.OrdType == OrderType::Limit && std::isfinite(p.LimitPrice) && p.LimitPrice > 0.0)
                              ? SnapPriceToTick(p.LimitPrice, tick)
                              : 0.0;
        if (p.OrdType == OrderType::Limit && limPx <= 0.0) return;
        const f64 refPx = (p.OrdType == OrderType::Limit) ? limPx : (isTrigger ? cleanTrigPx : spec.LastPrice);
        if (!std::isfinite(refPx) || refPx <= 0.0) return;

        const u64 effNowMs = nowMs > 0 ? nowMs : (eng->LiveServerEpochMs > 0 ? eng->LiveServerEpochMs : eng->Books[p.InstIdx].UpdatedMs);
        OrderBookSnapshot effBook = {};
        BuildEffectiveOrderBook(eng, p.InstIdx, effNowMs, &effBook, nullptr);
        const bool isBuy = (p.Side == OrderSide::Buy);
        f64 contraTop = isBuy ? (effBook.AskCount > 0 ? effBook.Asks[0].Price : spec.LastPrice)
                              : (effBook.BidCount > 0 ? effBook.Bids[0].Price : spec.LastPrice);
        if (!std::isfinite(contraTop) || contraTop <= 0.0) contraTop = refPx;

        const bool effPostOnly = !isTrigger && (p.OrdType == OrderType::Limit) && p.PostOnly;
        const TimeInForce effTif = (p.OrdType == OrderType::Limit && !effPostOnly) ? p.Tif : TimeInForce::GTC;
        const bool marketableLimit =
            !isTrigger && (p.OrdType == OrderType::Limit) && (isBuy ? (limPx >= contraTop - 1e-12) : (limPx <= contraTop + 1e-12));

        const f64 maxInstLev =
            (spec.Type == InstType::Spot)
                ? 1.0
                : ((std::isfinite(spec.MaxLeverage) && spec.MaxLeverage >= 1.0) ? EngineDetail::Min64(100.0, spec.MaxLeverage) : 20.0);
        const f64 lev = (spec.Type == InstType::Spot)
                            ? 1.0
                            : ((!std::isfinite(p.Leverage) || p.Leverage < 1.0) ? 1.0 : EngineDetail::Min64(maxInstLev, p.Leverage));

        const PaperLedger& ledger = ActiveLedger(eng);
        f64 effQty = snappedQty;
        if (!isTrigger && spec.Type == InstType::Swap && p.ReduceOnly && p.OrdType == OrderType::Market)
        {
            const i32 posIdx = EngineDetail::FindLedgerPositionIndex(ledger, spec.InstId, InstType::Swap);
            const PosSide reqSide = isBuy ? PosSide::Short : PosSide::Long;
            if (posIdx >= 0 && ledger.Positions[posIdx].Side == reqSide && ledger.Positions[posIdx].Quantity > 1e-7)
                effQty = EngineDetail::Min64(effQty, ledger.Positions[posIdx].Quantity);
        }

        const f64 takerFeeRate = EngineDetail::Max64(0.0, EngineDetail::LookupFeeRate(eng, spec.Type, false));
        const f64 makerFeeRate = EngineDetail::Max64(0.0, EngineDetail::LookupFeeRate(eng, spec.Type, true));

        outPreview->Valid = true;
        outPreview->ContraTopPx = contraTop;
        outPreview->PostOnlyWouldCross = effPostOnly && marketableLimit;

        const bool immediateExec = !isTrigger && ((p.OrdType == OrderType::Market) || marketableLimit);
        EngineDetail::BookWalkResult walk = {};
        if (isTrigger)
        {
            outPreview->EstAvgFillPx = refPx;
            outPreview->ImmediateTakerQty = (p.OrdType == OrderType::Market) ? effQty : 0.0;
            outPreview->RestingMakerQty = (p.OrdType == OrderType::Limit) ? effQty : 0.0;
            outPreview->EstNotionalUsdt = refPx * effQty;
            outPreview->EstFeeUsdt = outPreview->EstNotionalUsdt * ((p.OrdType == OrderType::Market) ? takerFeeRate : makerFeeRate);
        }
        else if (p.OrdType == OrderType::Market)
        {
            EngineDetail::WalkOrderBookLiquidity(const_cast<EngineState*>(eng), p.InstIdx, p.Side, effQty, 0.0, effNowMs, false, &walk);
            outPreview->ImmediateTakerQty = walk.FilledQty;
            outPreview->EstAvgFillPx = walk.AvgFillPx > 0.0 ? walk.AvgFillPx : contraTop;
            outPreview->EstNotionalUsdt = walk.TotalNotional > 0.0 ? walk.TotalNotional : (outPreview->EstAvgFillPx * effQty);
            outPreview->EstFeeUsdt = outPreview->EstNotionalUsdt * takerFeeRate;
        }
        else if (marketableLimit)
        {
            EngineDetail::WalkOrderBookLiquidity(const_cast<EngineState*>(eng), p.InstIdx, p.Side, effQty, limPx, effNowMs, false, &walk);
            const f64 takeQty = walk.FilledQty;
            const f64 remQty = EngineDetail::Max64(0.0, effQty - takeQty);
            outPreview->FokInsufficientLiquidity = (effTif == TimeInForce::FOK) && (remQty > (lot > 0.0 ? lot * 0.5 : 1e-7));
            outPreview->ImmediateTakerQty = takeQty;
            outPreview->RestingMakerQty = (effTif == TimeInForce::GTC) ? remQty : 0.0;
            if (effTif == TimeInForce::GTC && remQty > 1e-12)
            {
                outPreview->EstNotionalUsdt = walk.TotalNotional + remQty * limPx;
                outPreview->EstAvgFillPx = outPreview->EstNotionalUsdt / effQty;
                outPreview->EstFeeUsdt = walk.TotalNotional * takerFeeRate + remQty * limPx * makerFeeRate;
            }
            else
            {
                outPreview->EstNotionalUsdt = walk.TotalNotional;
                outPreview->EstAvgFillPx = takeQty > 1e-12 ? (walk.TotalNotional / takeQty) : limPx;
                outPreview->EstFeeUsdt = walk.TotalNotional * takerFeeRate;
            }
        }
        else
        {
            outPreview->RestingMakerQty = effQty;
            outPreview->EstAvgFillPx = limPx;
            outPreview->EstNotionalUsdt = limPx * effQty;
            outPreview->EstFeeUsdt = outPreview->EstNotionalUsdt * makerFeeRate;
        }

        if (immediateExec && outPreview->ImmediateTakerQty > 1e-12 && contraTop > 0.0)
        {
            const f64 takerAvg = walk.FilledQty > 1e-12 ? walk.AvgFillPx : contraTop;
            const f64 slip = isBuy ? ((takerAvg - contraTop) / contraTop) * 10000.0 : ((contraTop - takerAvg) / contraTop) * 10000.0;
            outPreview->SlippageBps = slip > 0.0 ? slip : 0.0;
        }

        const f64 execAnchorPx = outPreview->EstAvgFillPx > 0.0 ? outPreview->EstAvgFillPx : refPx;
        outPreview->EstMarginUsdt = p.ReduceOnly ? 0.0 : (outPreview->EstNotionalUsdt / lev);

        if (spec.Type == InstType::Swap && !p.ReduceOnly)
        {
            const PosSide orderDir = isBuy ? PosSide::Long : PosSide::Short;
            const i32 posIdx = EngineDetail::FindLedgerPositionIndex(ledger, spec.InstId, InstType::Swap);
            f64 totalNotional = refPx * effQty;
            if (posIdx >= 0 && ledger.Positions[posIdx].Side == orderDir)
            {
                const PaperPosition& cur = ledger.Positions[posIdx];
                totalNotional += cur.Quantity * (cur.MarkPrice > 0.0 ? cur.MarkPrice : cur.AvgEntry);
            }
            outPreview->TierMmr = EngineDetail::LookupSwapTierMmr(totalNotional, maxInstLev);
            outPreview->TierMaxLeverage = EngineDetail::Min64(maxInstLev, 1.0 / EngineDetail::Max64(0.01, 2.0 * outPreview->TierMmr));
            outPreview->TierLeverageExceeded = (lev > outPreview->TierMaxLeverage + 1e-6);

            f64 posQty = 0.0;
            f64 posAvg = execAnchorPx;
            f64 posMargin = 0.0;
            if (posIdx >= 0 && ledger.Positions[posIdx].Side == orderDir)
            {
                const PaperPosition& cur = ledger.Positions[posIdx];
                posQty = cur.Quantity + effQty;
                posAvg = (cur.AvgEntry * cur.Quantity + execAnchorPx * effQty) / posQty;
                posMargin = cur.MarginUsed + (execAnchorPx * effQty) / lev;
            }
            else if (posIdx >= 0)
            {
                const PaperPosition& cur = ledger.Positions[posIdx];
                if (effQty > cur.Quantity + 1e-9)
                {
                    posQty = effQty - cur.Quantity;
                    posAvg = execAnchorPx;
                    posMargin = (execAnchorPx * posQty) / lev;
                }
            }
            else
            {
                posQty = effQty;
                posAvg = execAnchorPx;
                posMargin = (execAnchorPx * effQty) / lev;
            }

            if (posQty > 1e-12 && posMargin > 0.0)
            {
                const f64 posNotional = posQty * posAvg;
                const f64 posLev = EngineDetail::Max64(1.0, posNotional / posMargin);
                const f64 posRawMmr = EngineDetail::LookupSwapTierMmr(posNotional, maxInstLev);
                const f64 mmr = (posNotional <= 250000.0) ? EngineDetail::Min64(posRawMmr, (1.0 / posLev) * 0.5) : posRawMmr;
                const f64 marginPerUnit = posMargin / posQty;
                if (orderDir == PosSide::Long)
                {
                    const f64 num = posAvg - marginPerUnit;
                    outPreview->EstLiqPrice = (num <= 0.0) ? 0.0 : (num / EngineDetail::Max64(0.05, 1.0 - mmr - takerFeeRate));
                }
                else
                {
                    const f64 num = posAvg + marginPerUnit;
                    outPreview->EstLiqPrice = num / (1.0 + mmr + takerFeeRate);
                }
            }
        }

        if (!isTrigger)
        {
            if (spec.Type == InstType::Spot && !isBuy)
            {
                const f64 held = EngineDetail::HeldSpotQty(ledger, spec.InstId);
                const f64 reserved =
                    (p.OrdType == OrderType::Market && p.ReduceOnly) ? 0.0 : EngineDetail::ReservedSpotSellQty(ledger, spec.InstId);
                outPreview->InsufficientCashOrHoldings = (EngineDetail::Max64(0.0, held - reserved) + 1e-7 < effQty);
            }
            else if (spec.Type == InstType::Swap && p.ReduceOnly)
            {
                const i32 posIdx = EngineDetail::FindLedgerPositionIndex(ledger, spec.InstId, InstType::Swap);
                const PosSide reqSide = isBuy ? PosSide::Short : PosSide::Long;
                if (posIdx < 0 || ledger.Positions[posIdx].Side != reqSide)
                    outPreview->InsufficientCashOrHoldings = true;
                else if (p.OrdType == OrderType::Limit)
                {
                    const f64 reservedRo = EngineDetail::ReservedSwapReduceOnlyQty(ledger, spec.InstId, p.Side);
                    outPreview->InsufficientCashOrHoldings =
                        (EngineDetail::Max64(0.0, ledger.Positions[posIdx].Quantity - reservedRo) + 1e-7 < effQty);
                }
                else
                    outPreview->InsufficientCashOrHoldings = (ledger.Positions[posIdx].Quantity <= 1e-7);
            }
            else
            {
                f64 reqCash = 0.0;
                if (immediateExec)
                {
                    reqCash = EngineDetail::ComputeImmediateCashNeeded(ledger, spec.Type, spec.InstId, p.Side, execAnchorPx, effQty, lev,
                                                                       outPreview->EstFeeUsdt, p.ReduceOnly);
                }
                else
                {
                    PaperOrder probe = {};
                    SStr_Copy(probe.InstId, spec.InstId);
                    probe.Type = spec.Type;
                    probe.Side = p.Side;
                    probe.OrdType = p.OrdType;
                    probe.Price = refPx;
                    probe.Quantity = effQty;
                    probe.Leverage = lev;
                    probe.ReduceOnly = p.ReduceOnly;
                    reqCash = EngineDetail::ComputeRestingOrderLock(const_cast<EngineState*>(eng), ledger, probe);
                }
                outPreview->InsufficientCashOrHoldings = (reqCash > ledger.CashUsdt + 1e-6);
            }
        }
    }

    void FlushDirtyEngineStateIfDue(EngineState* eng, u64 nowUs, bool forceNow)
    {
        if (!eng || !eng->PersistDirty || eng->AutomationMode) return;
        const bool due = forceNow || eng->MarketStreamMode == StreamMode::OfflineSim || nowUs == 0 || eng->LastPersistSaveUs == 0 ||
                         nowUs >= eng->LastPersistSaveUs + 1500000ull;
        if (!due) return;
        eng->PersistDirty = false;
        eng->LastPersistSaveUs = nowUs;
        SaveEngineState(eng);
    }
} // namespace Trade
