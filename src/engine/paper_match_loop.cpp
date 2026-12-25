#include "engine/engine_internal.h"
#include <cmath>

namespace Trade
{
    using EngineDetail::BookWalkResult;
    using EngineDetail::ContraTopPrice;
    using EngineDetail::FloorQtyToLot;
    using EngineDetail::IsMarketableLimit;
    using EngineDetail::MatchingBasisPriceFor;
    using EngineDetail::MatchingCommitTakerFillSlice;
    using EngineDetail::MatchingFindOpenOrderIndexById;
    using EngineDetail::MatchingNotifyFillToast;
    using EngineDetail::MatchingPostOnlyRejectToast;
    using EngineDetail::MatchingRemoveOpenOrderAt;
    using EngineDetail::ValidateReduceOnlyAndHoldings;
    using EngineDetail::ValidateTpSlDirectional;

    bool AmendSimOrder(EngineState* eng, u64 orderId, f64 newLimitPrice, f64 newTpPrice, f64 newSlPrice, u64 nowSec, f64 newTriggerPrice)
    {
        if (!eng || eng->Mode == TradingMode::Live) return false;
        if (!std::isfinite(newLimitPrice) || !std::isfinite(newTriggerPrice) || !std::isfinite(newTpPrice) || !std::isfinite(newSlPrice))
            return false;
        if (newTpPrice < 0.0 || newSlPrice < 0.0 || newTriggerPrice < 0.0) return false;
        PaperLedger& ledger = ActiveLedger(eng);

        const i32 ordIdx = MatchingFindOpenOrderIndexById(ledger, orderId);
        if (ordIdx < 0) return false;
        PaperOrder ord = ledger.OpenOrders[ordIdx];
        const i32 instIdx = FindInstrumentIndex(eng, ord.InstId);
        const u64 resolvedTsMs = EngineDetail::ResolveExecutionTsMs(eng, instIdx, nowSec);
        const u64 depNowMs = EngineDetail::ResolveDepletionNowMs(eng, instIdx, nowSec);
        const u64 effNowSec = (nowSec >= 1700000000ull) ? nowSec : (resolvedTsMs / 1000ull);
        const f64 tick = (instIdx >= 0 && eng->Instruments[instIdx].TickSize > 0.0) ? eng->Instruments[instIdx].TickSize : 0.01;
        const f64 lot = (instIdx >= 0 && eng->Instruments[instIdx].LotSize > 0.0) ? eng->Instruments[instIdx].LotSize : 0.0;
        const f64 snappedTp = newTpPrice > 0.0 ? SnapPriceToTick(newTpPrice, tick) : 0.0;
        const f64 snappedSl = newSlPrice > 0.0 ? SnapPriceToTick(newSlPrice, tick) : 0.0;

        if (ord.IsTriggerOrder)
        {
            const f64 rawTrig = newTriggerPrice > 0.0 ? newTriggerPrice : newLimitPrice;
            if (rawTrig <= 0.0) return false;
            const f64 snappedTrig = SnapPriceToTick(rawTrig, tick);
            const f64 snappedPx = (ord.OrdType == OrderType::Limit && newTriggerPrice > 0.0 && newLimitPrice > 0.0)
                                      ? SnapPriceToTick(newLimitPrice, tick)
                                      : ord.Price;
            const f64 refPx = (ord.OrdType == OrderType::Limit) ? snappedPx : snappedTrig;
            if (!ValidateTpSlDirectional(eng, ord.Type, ord.Side == OrderSide::Buy,
                                         ord.Type == InstType::Spot && ord.Side == OrderSide::Sell, ord.ReduceOnly, refPx, refPx, snappedTp,
                                         snappedSl))
                return false;
            ord.TriggerPrice = snappedTrig;
            if (instIdx >= 0) ord.TriggerAbove = (snappedTrig >= MatchingBasisPriceFor(eng->Instruments[instIdx], ord.TriggerBasis));
            ord.Price = (ord.OrdType == OrderType::Limit) ? snappedPx : snappedTrig;
            ord.TpPrice = snappedTp;
            ord.SlPrice = snappedSl;
            ledger.OpenOrders[ordIdx] = ord;
            ledger.TableRevision++;
            SaveEngineState(eng);
            EngineDetail::PushToast(eng, 1, EngineDetail::PickLang(eng, S("计划委托已修改"), S("STOP ORDER AMENDED")), ord.InstId);
            return true;
        }

        if (newLimitPrice <= 0.0) return false;
        const f64 snappedPx = SnapPriceToTick(newLimitPrice, tick);
        if (snappedPx <= 0.0) return false;
        const f64 oldLocked = EngineDetail::OrderLockedCash(ord);
        const f64 availAfterUnlock = ledger.CashUsdt + oldLocked;
        const bool pxChanged = EngineDetail::Abs64(snappedPx - ord.Price) > EngineDetail::Max64(1e-12, tick * 0.25);

        PaperOrder updated = ord;
        updated.Price = snappedPx;
        updated.TpPrice = snappedTp;
        updated.SlPrice = snappedSl;

        if (instIdx >= 0 && IsMarketableLimit(eng, (u32)instIdx, updated.Side, snappedPx))
        {
            if (updated.PostOnly)
            {
                MatchingPostOnlyRejectToast(eng);
                return false;
            }
            const InstrumentSpec& spec = eng->Instruments[instIdx];
            if (!ValidateReduceOnlyAndHoldings(eng, ledger, spec, updated.Side, updated.OrdType, updated.Quantity, updated.ReduceOnly,
                                               updated.OrderId))
                return false;
            if (!EngineDetail::HasPositionSlotForOrder(ledger, updated.InstId, updated.Type, updated.Side, updated.ReduceOnly, false,
                                                       updated.OrderId))
            {
                EngineDetail::PushToast(
                    eng, 4, EngineDetail::PickLang(eng, S("持仓数量已达上限"), S("POSITION LIMIT REACHED")),
                    EngineDetail::PickLang(eng, S("最多同时持有 24 个模拟仓位。"), S("Maximum 24 concurrent positions reached.")));
                return false;
            }
            BookWalkResult probe = {};
            EngineDetail::WalkOrderBookLiquidity(eng, (u32)instIdx, updated.Side, updated.Quantity, snappedPx, depNowMs, false, &probe);
            const f64 takerQty = (probe.FilledQty + 1e-9 >= updated.Quantity) ? updated.Quantity : FloorQtyToLot(probe.FilledQty, lot);
            if (takerQty > 1e-9)
            {
                const f64 fillPx = probe.AvgFillPx;
                const f64 feeRate = EngineDetail::LookupFeeRate(eng, updated.Type, false);
                const f64 reqCash =
                    EngineDetail::ComputeImmediateCashNeeded(ledger, updated.Type, updated.InstId, updated.Side, fillPx, takerQty,
                                                             updated.Leverage, fillPx * takerQty * feeRate, updated.ReduceOnly);
                if (reqCash > availAfterUnlock + 1e-4)
                {
                    EngineDetail::PushToast(
                        eng, 4, EngineDetail::PickLang(eng, S("改单保证金不足"), S("AMEND MARGIN INSUFFICIENT")),
                        EngineDetail::PickLang(eng, S("可用模拟 USDT 不足以覆盖改单即时成交所需资金与手续费。"),
                                               S("Available simulated USDT is insufficient for immediate amended fill.")));
                    return false;
                }
                const f64 mktPx = spec.LastPrice > 0.0 ? spec.LastPrice : fillPx;
                if (!ValidateTpSlDirectional(eng, updated.Type, updated.Side == OrderSide::Buy,
                                             updated.Type == InstType::Spot && updated.Side == OrderSide::Sell, updated.ReduceOnly,
                                             EngineDetail::Min64(fillPx, mktPx), EngineDetail::Max64(fillPx, mktPx), snappedTp, snappedSl))
                    return false;

                f64 remQty = (updated.Tif == TimeInForce::GTC) ? EngineDetail::Max64(0.0, updated.Quantity - takerQty) : 0.0;
                if (lot > 0.0 && remQty < lot - 1e-12) remQty = 0.0;
                ledger.CashUsdt = availAfterUnlock;
                updated.LockedCash = 0.0;
                if (remQty <= 1e-9)
                {
                    MatchingRemoveOpenOrderAt(&ledger, (u32)ordIdx);
                }
                else
                {
                    f64 lvlQty = 0.0;
                    const f64 qAhead =
                        EngineDetail::EstimateInitialQueueAhead(eng, (u32)instIdx, updated.Side, snappedPx, resolvedTsMs, &lvlQty);
                    updated.Quantity = remQty;
                    updated.FilledQuantity += takerQty;
                    updated.QueueAheadQty = qAhead;
                    updated.LastObservedLevelQty = lvlQty;
                    updated.PendingTradeFillQty = 0.0;
                    ledger.OpenOrders[ordIdx] = updated;
                }

                BookWalkResult committed = {};
                EngineDetail::WalkOrderBookLiquidity(eng, (u32)instIdx, updated.Side, takerQty, snappedPx, depNowMs, true, &committed);
                const f64 effFillPx = committed.AvgFillPx > 0.0 ? committed.AvgFillPx : fillPx;
                MatchingCommitTakerFillSlice(eng, &ledger, (u32)instIdx, updated, takerQty, effFillPx,
                                             updated.InitialQuantity > 0.0 ? updated.InitialQuantity : (takerQty + remQty), effNowSec,
                                             resolvedTsMs, nullptr);
                if (remQty > 1e-9)
                {
                    const i32 remIdx = MatchingFindOpenOrderIndexById(ledger, updated.OrderId);
                    if (remIdx >= 0)
                    {
                        const f64 remLock = EngineDetail::ComputeRestingOrderLock(eng, ledger, ledger.OpenOrders[remIdx], updated.OrderId);
                        if (remLock <= ledger.CashUsdt + 1e-4)
                        {
                            ledger.CashUsdt = EngineDetail::Max64(0.0, ledger.CashUsdt - remLock);
                            ledger.OpenOrders[remIdx].LockedCash = remLock;
                        }
                        else
                        {
                            MatchingRemoveOpenOrderAt(&ledger, (u32)remIdx);
                        }
                    }
                }
                EngineDetail::RefreshLedgerValuation(eng, &ledger);
                EngineDetail::PushEquityPoint(&ledger, ledger.TotalEquityUsdt, ledger.InitialEquityUsdt);
                SaveEngineState(eng);
                MatchingNotifyFillToast(eng, spec, updated.Side, takerQty, effFillPx, remQty > 1e-9 ? S("改单部分成交") : S("改单即时成交"),
                                        remQty > 1e-9 ? S("AMEND PARTIAL") : S("AMEND FILLED"));
                return true;
            }
        }

        if (!ValidateTpSlDirectional(eng, updated.Type, updated.Side == OrderSide::Buy,
                                     updated.Type == InstType::Spot && updated.Side == OrderSide::Sell, updated.ReduceOnly, snappedPx,
                                     snappedPx, snappedTp, snappedSl))
            return false;

        const f64 newLocked = EngineDetail::ComputeRestingOrderLock(eng, ledger, updated, updated.OrderId);
        if (newLocked > availAfterUnlock + 1e-4)
        {
            EngineDetail::PushToast(eng, 4, EngineDetail::PickLang(eng, S("改单保证金不足"), S("AMEND MARGIN INSUFFICIENT")),
                                    EngineDetail::PickLang(eng, S("可用模拟 USDT 不足以覆盖修改后的委托价格与手续费。"),
                                                           S("Available simulated USDT is insufficient for amended limit price + fee.")));
            return false;
        }
        if (pxChanged && instIdx >= 0)
        {
            f64 lvlQty = 0.0;
            updated.QueueAheadQty =
                EngineDetail::EstimateInitialQueueAhead(eng, (u32)instIdx, updated.Side, snappedPx, resolvedTsMs, &lvlQty);
            updated.LastObservedLevelQty = lvlQty;
            updated.PendingTradeFillQty = 0.0;
        }
        if (updated.CreatedSec < 1700000000ull) updated.CreatedSec = effNowSec;
        ledger.CashUsdt = EngineDetail::Max64(0.0, availAfterUnlock - newLocked);
        updated.LockedCash = newLocked;
        ledger.OpenOrders[ordIdx] = updated;
        ledger.TableRevision++;
        EngineDetail::RefreshLedgerValuation(eng, &ledger);
        EngineDetail::PushEquityPoint(&ledger, ledger.TotalEquityUsdt, ledger.InitialEquityUsdt);
        SaveEngineState(eng);

        SChar msg[160], pxBuf[32];
        FormatPrice(pxBuf, 32, updated.Price, tick);
        if (eng->Language == UiLang::EnUS)
            SStr_Format(msg, S("#%llu %s -> %s USDT"), (unsigned long long)updated.OrderId, updated.InstId, pxBuf);
        else
            SStr_Format(msg, S("#%llu %s 新限价 -> %s USDT"), (unsigned long long)updated.OrderId, updated.InstId, pxBuf);
        EngineDetail::PushToast(eng, 1, EngineDetail::PickLang(eng, S("限价挂单已修改"), S("LIMIT ORDER AMENDED")), msg);
        return true;
    }

    void StepMarketAndMatching(EngineState* eng, u64 nowSec)
    {
        if (!eng) return;
        bool changed = false;
        PaperLedger& ledger = eng->SimLedger;

        // Synthesize a live public tape trade on offline simulation ticks so TRADES panel updates smoothly
        if (eng->MarketStreamMode == StreamMode::OfflineSim && eng->SelectedInstrument < eng->InstrumentCount)
        {
            const u32 sel = eng->SelectedInstrument;
            const InstrumentSpec& selSpec = eng->Instruments[sel];
            if (selSpec.LastPrice > 0.0)
            {
                u32 h = (u32)(nowSec * 2654435761ull) ^ (sel * 2246822519u + eng->RecentTradeCounts[sel] * 3266489917u);
                h ^= h >> 16;
                const OrderSide tSide = (h & 1u) ? OrderSide::Buy : OrderSide::Sell;
                const f64 tick = selSpec.TickSize > 0.0 ? selSpec.TickSize : 0.01;
                const f64 lot = selSpec.LotSize > 0.0 ? selSpec.LotSize : 0.001;
                const f64 minQty = EngineDetail::Max64(lot, selSpec.MinOrderQty > 0.0 ? selSpec.MinOrderQty : lot);
                const f64 quotePx = ContraTopPrice(eng, sel, tSide);
                const f64 px = SnapPriceToTick(quotePx > 0.0 ? quotePx : selSpec.LastPrice, tick);
                const f64 unit = EngineDetail::Max64(minQty, 750.0 / EngineDetail::Max64(1e-8, selSpec.LastPrice));
                const f64 mult = 0.30 + ((f64)((h >> 3) & 0xFFu) / 255.0) * 1.60;
                const f64 sz = EngineDetail::Max64(minQty, SnapQtyToLot(unit * mult, lot));
                const u64 tsMs = (nowSec >= 1000000000ull) ? (nowSec * 1000ull) : eng->LastMarketUpdateMs;
                PushRecentMarketTrade(eng, sel, px, sz, tSide, tsMs);
            }
        }

        // Phase 0: Activate conditional Stop-Market / Stop-Limit orders (ascending OrderId FIFO)
        u32 trigIdx[MaxOrders] = {};
        const u32 trigCount = EngineDetail::BuildPriceTimeOrderIndices(ledger, true, trigIdx);
        u64 trigIds[MaxOrders] = {};
        for (u32 k = 0; k < trigCount; k++)
            trigIds[k] = ledger.OpenOrders[trigIdx[k]].OrderId;
        for (u32 k = 0; k < trigCount; k++)
        {
            const i32 oi = MatchingFindOpenOrderIndexById(ledger, trigIds[k]);
            if (oi < 0) continue;
            const PaperOrder ord = ledger.OpenOrders[oi];
            const i32 instIdx = FindInstrumentIndex(eng, ord.InstId);
            if (instIdx < 0) continue;
            const InstrumentSpec& spec = eng->Instruments[instIdx];
            const IntraBatchEnvelope& env = eng->BatchEnvelope[instIdx];
            const bool useMark = (spec.Type == InstType::Swap && ord.TriggerBasis == TriggerPriceBasis::Mark);
            const f64 curPx = useMark ? (spec.MarkPrice > 0.0 ? spec.MarkPrice : spec.LastPrice) : spec.LastPrice;
            const f64 loPx = useMark ? (env.HasMark ? EngineDetail::Min64(curPx, env.MinMarkPx) : curPx)
                                     : (env.HasPrice ? EngineDetail::Min64(curPx, env.MinLastPx) : curPx);
            const f64 hiPx = useMark ? (env.HasMark ? EngineDetail::Max64(curPx, env.MaxMarkPx) : curPx)
                                     : (env.HasPrice ? EngineDetail::Max64(curPx, env.MaxLastPx) : curPx);
            const bool fired = ord.TriggerAbove ? (hiPx >= ord.TriggerPrice - 1e-12) : (loPx > 0.0 && loPx <= ord.TriggerPrice + 1e-12);
            if (!fired) continue;

            MatchingRemoveOpenOrderAt(&ledger, (u32)oi);
            ledger.TableRevision++;
            OrderSubmitParams execP = {};
            execP.InstIdx = (u32)instIdx;
            execP.Side = ord.Side;
            execP.OrdType = ord.OrdType;
            execP.Tif = ord.Tif;
            execP.LimitPrice = ord.Price;
            execP.Quantity = ord.Quantity;
            execP.Leverage = ord.Leverage;
            execP.TpPrice = ord.TpPrice;
            execP.SlPrice = ord.SlPrice;
            execP.TpSlBasis = ord.TpSlBasis;
            execP.ReduceOnly = ord.ReduceOnly;
            execP.PostOnly = false;
            execP.Source = ord.Source;
            execP.NowSec = nowSec;
            ExecuteOrderNowEx(eng, execP);
            changed = true;
        }

        // Phase 1: Match resting limit orders in strict Price-Time Priority (FIFO) with Queue-Ahead & Partial Fills
        u32 workIdx[MaxOrders] = {};
        const u32 workCount = EngineDetail::BuildPriceTimeOrderIndices(ledger, false, workIdx);
        u64 workIds[MaxOrders] = {};
        for (u32 k = 0; k < workCount; k++)
            workIds[k] = ledger.OpenOrders[workIdx[k]].OrderId;
        for (u32 k = 0; k < workCount; k++)
        {
            const i32 oi = MatchingFindOpenOrderIndexById(ledger, workIds[k]);
            if (oi < 0) continue;
            PaperOrder ord = ledger.OpenOrders[oi];
            const i32 instIdx = FindInstrumentIndex(eng, ord.InstId);
            if (instIdx < 0) continue;
            const InstrumentSpec& spec = eng->Instruments[instIdx];
            const IntraBatchEnvelope& env = eng->BatchEnvelope[instIdx];
            const f64 tick = spec.TickSize > 0.0 ? spec.TickSize : 0.01;
            const f64 lot = spec.LotSize > 0.0 ? spec.LotSize : 0.0;
            const f64 eps = EngineDetail::Max64(1e-12, tick * 0.25);
            const u64 execTsMs = EngineDetail::ResolveExecutionTsMs(eng, instIdx, nowSec);
            const u64 depNowMs = EngineDetail::ResolveDepletionNowMs(eng, instIdx, nowSec);
            const f64 contraTop = ContraTopPrice(eng, (u32)instIdx, ord.Side);
            const bool isBuy = (ord.Side == OrderSide::Buy);

            const f64 minAskOrTrade =
                isBuy ? EngineDetail::Min64(contraTop > 0.0 ? contraTop : 1e30,
                                            EngineDetail::Min64(env.HasAsk ? env.MinAskPx : 1e30, env.HasPrice ? env.MinLastPx : 1e30))
                      : 0.0;
            const f64 maxBidOrTrade =
                !isBuy ? EngineDetail::Max64(contraTop > 0.0 ? contraTop : 0.0,
                                             EngineDetail::Max64(env.HasBid ? env.MaxBidPx : 0.0, env.HasPrice ? env.MaxLastPx : 0.0))
                       : 0.0;
            const bool throughCross = isBuy ? (minAskOrTrade > 0.0 && minAskOrTrade < ord.Price - eps) : (maxBidOrTrade > ord.Price + eps);

            f64 fillableRaw = ord.PendingTradeFillQty;
            f64 touchCommitAvail = 0.0;
            ord.PendingTradeFillQty = 0.0;
            if (throughCross)
            {
                ord.QueueAheadQty = 0.0;
                fillableRaw = ord.Quantity;
            }
            else
            {
                BookWalkResult touchProbe = {};
                EngineDetail::WalkOrderBookLiquidity(eng, (u32)instIdx, ord.Side, ord.Quantity + ord.QueueAheadQty, ord.Price, depNowMs,
                                                     false, &touchProbe);
                if (touchProbe.FilledQty > 1e-12)
                {
                    const f64 qTake = EngineDetail::Min64(ord.QueueAheadQty, touchProbe.FilledQty);
                    ord.QueueAheadQty = EngineDetail::Max64(0.0, ord.QueueAheadQty - qTake);
                    if (qTake > 1e-12)
                        EngineDetail::RecordBookDepletion(&eng->BookDepletion[instIdx], isBuy, ord.Price, tick, qTake, depNowMs);
                    touchCommitAvail = EngineDetail::Max64(0.0, touchProbe.FilledQty - qTake);
                    fillableRaw += touchCommitAvail;
                }
            }

            f64 sliceQty = 0.0;
            if (fillableRaw >= ord.Quantity - 1e-9)
                sliceQty = ord.Quantity;
            else if (fillableRaw > 1e-9)
            {
                sliceQty = FloorQtyToLot(EngineDetail::Min64(ord.Quantity, fillableRaw), lot);
                if (ord.Quantity - sliceQty > 1e-9 && lot > 0.0 && (ord.Quantity - sliceQty) < lot - 1e-12) sliceQty = ord.Quantity;
            }
            if (sliceQty <= 1e-9)
            {
                ledger.OpenOrders[oi] = ord;
                continue;
            }

            // Unlock reserved cash, validate slice, mutate OpenOrders BEFORE ApplyFillToPositions (prevents double-trim)
            ledger.CashUsdt += EngineDetail::OrderLockedCash(ord);
            ord.LockedCash = 0.0;

            if (!EngineDetail::HasPositionSlotForOrder(ledger, ord.InstId, ord.Type, ord.Side, ord.ReduceOnly, false))
            {
                MatchingRemoveOpenOrderAt(&ledger, (u32)oi);
                ledger.TableRevision++;
                changed = true;
                if (eng->Mode == TradingMode::Sim)
                    EngineDetail::PushToast(eng, 3, EngineDetail::PickLang(eng, S("持仓已满自动撤单"), S("ORDER CANCELLED: MAX POSITIONS")),
                                            ord.InstId);
                continue;
            }
            if (ord.Type == InstType::Spot && ord.Side == OrderSide::Sell && EngineDetail::HeldSpotQty(ledger, ord.InstId) <= 1e-7)
            {
                MatchingRemoveOpenOrderAt(&ledger, (u32)oi);
                ledger.TableRevision++;
                changed = true;
                continue;
            }
            if (ord.Type == InstType::Swap && ord.ReduceOnly)
            {
                const i32 pIdx = EngineDetail::FindLedgerPositionIndex(ledger, ord.InstId, InstType::Swap);
                const PosSide reqSide = isBuy ? PosSide::Short : PosSide::Long;
                if (pIdx < 0 || ledger.Positions[pIdx].Side != reqSide)
                {
                    MatchingRemoveOpenOrderAt(&ledger, (u32)oi);
                    ledger.TableRevision++;
                    changed = true;
                    continue;
                }
            }

            const f64 makerFee = ord.Price * sliceQty * EngineDetail::LookupFeeRate(eng, ord.Type, true);
            const f64 reqCash = EngineDetail::ComputeImmediateCashNeeded(ledger, ord.Type, ord.InstId, ord.Side, ord.Price, sliceQty,
                                                                         ord.Leverage, makerFee, ord.ReduceOnly);
            if (reqCash > ledger.CashUsdt + 1e-4)
            {
                MatchingRemoveOpenOrderAt(&ledger, (u32)oi);
                ledger.TableRevision++;
                changed = true;
                if (eng->Mode == TradingMode::Sim)
                    EngineDetail::PushToast(eng, 3, EngineDetail::PickLang(eng, S("资金不足挂单已撤"), S("ORDER CANCELLED: LOW MARGIN")),
                                            ord.InstId);
                continue;
            }

            const f64 commitDeplete = EngineDetail::Min64(sliceQty, touchCommitAvail);
            if (commitDeplete > 1e-12)
                EngineDetail::RecordBookDepletion(&eng->BookDepletion[instIdx], isBuy, ord.Price, tick, commitDeplete, depNowMs);

            f64 remAfter = EngineDetail::Max64(0.0, ord.Quantity - sliceQty);
            if (lot > 0.0 && remAfter < lot * 0.5) remAfter = 0.0;
            const f64 initQty = ord.InitialQuantity > 0.0 ? ord.InitialQuantity : ord.Quantity;
            if (remAfter <= 1e-9)
            {
                MatchingRemoveOpenOrderAt(&ledger, (u32)oi);
            }
            else
            {
                const f64 prevFilled = ord.FilledQuantity;
                ord.FilledQuantity = prevFilled + sliceQty;
                ord.FilledPrice = (ord.FilledPrice * prevFilled + ord.Price * sliceQty) / ord.FilledQuantity;
                ord.Quantity = remAfter;
                ord.LockedCash = 0.0;
                ledger.OpenOrders[oi] = ord;
            }

            PaperOrder slice = ord;
            slice.Quantity = sliceQty;
            slice.InitialQuantity = initQty;
            slice.FilledQuantity = sliceQty;
            slice.FilledPrice = ord.Price;
            slice.FeeUsdt = makerFee;
            slice.Status = OrderStatus::Filled;
            slice.FilledTsMs = execTsMs;
            if (slice.CreatedSec < 1700000000ull) slice.CreatedSec = (nowSec >= 1700000000ull) ? nowSec : (execTsMs / 1000ull);
            EngineDetail::ApplyFillToPositions(eng, &ledger, &slice);
            EngineDetail::RecordFill(&ledger, slice);

            if (remAfter > 1e-9)
            {
                const i32 remIdx = MatchingFindOpenOrderIndexById(ledger, ord.OrderId);
                if (remIdx >= 0)
                {
                    const f64 remLock = EngineDetail::ComputeRestingOrderLock(eng, ledger, ledger.OpenOrders[remIdx], ord.OrderId);
                    if (remLock <= ledger.CashUsdt + 1e-4)
                    {
                        ledger.CashUsdt = EngineDetail::Max64(0.0, ledger.CashUsdt - remLock);
                        ledger.OpenOrders[remIdx].LockedCash = remLock;
                    }
                    else
                    {
                        MatchingRemoveOpenOrderAt(&ledger, (u32)remIdx);
                    }
                }
            }
            changed = true;
            if (eng->Mode == TradingMode::Sim)
            {
                EngineDetail::PushToast(eng, 2,
                                        remAfter > 1e-9 ? EngineDetail::PickLang(eng, S("限价挂单部分成交"), S("LIMIT ORDER PARTIAL FILL"))
                                                        : EngineDetail::PickLang(eng, S("限价挂单已成交"), S("LIMIT ORDER FILLED")),
                                        ord.InstId);
            }
        }

        // Phase 2: Refresh MarkPrice & EstLiqPrice before 8h funding settlement, TP/SL, and forced liquidation
        EngineDetail::RefreshLedgerValuation(eng, &ledger);
        if (EngineDetail::SettleSwapFundingIfDue(eng, &ledger, nowSec)) changed = true;
        if (EngineDetail::StepPositionTriggersAndLiquidation(eng, &ledger, nowSec)) changed = true;
        EngineDetail::RefreshLedgerValuation(eng, &ledger);
        EngineDetail::ResetAllBatchEnvelopes(eng);

        const f64 lastSample = ledger.CurveCount > 0 ? ledger.EquityCurve[ledger.CurveCount - 1] : -1.0;
        if (changed || ledger.CurveCount == 0 || EngineDetail::Abs64(ledger.TotalEquityUsdt - lastSample) >= 0.01)
            EngineDetail::PushEquityPoint(&ledger, ledger.TotalEquityUsdt, ledger.InitialEquityUsdt);

        if (changed)
        {
            if (eng->MarketStreamMode == StreamMode::WebSocketLive)
                EngineDetail::MarkEngineStateDirty(eng);
            else
                SaveEngineState(eng);
        }
    }
} // namespace Trade
