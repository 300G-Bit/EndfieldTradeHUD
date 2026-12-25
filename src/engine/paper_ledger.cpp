#include "engine/engine_internal.h"
#include <string.h>

namespace Trade
{
    namespace EngineDetail
    {
        void PushEquityPoint(PaperLedger* ledger, f64 equity, f64 baseline)
        {
            if (equity <= 0.0) equity = 0.0;
            if (baseline <= 0.0) baseline = equity;
            if (ledger->CurveCount < MaxEquitySamples)
            {
                ledger->EquityCurve[ledger->CurveCount] = equity;
                ledger->BaselineCurve[ledger->CurveCount] = baseline;
                ledger->CurveCount++;
            }
            else
            {
                for (u32 i = 1; i < MaxEquitySamples; i++)
                {
                    ledger->EquityCurve[i - 1] = ledger->EquityCurve[i];
                    ledger->BaselineCurve[i - 1] = ledger->BaselineCurve[i];
                }
                ledger->EquityCurve[MaxEquitySamples - 1] = equity;
                ledger->BaselineCurve[MaxEquitySamples - 1] = baseline;
            }
        }

        void RecordFill(PaperLedger* ledger, const PaperOrder& filled)
        {
            if (ledger->FillCount >= MaxFills)
            {
                for (u32 i = 1; i < MaxFills; i++)
                    ledger->FillHistory[i - 1] = ledger->FillHistory[i];
                ledger->FillHistory[MaxFills - 1] = filled;
            }
            else
            {
                ledger->FillHistory[ledger->FillCount++] = filled;
            }
            UpdateSymbolStatsFromFill(ledger, filled);
            ledger->TableRevision++;
        }

        void AccumulateGrossTradePnl(PaperLedger* ledger, f64 netTradePnl)
        {
            if (!ledger || !std::isfinite(netTradePnl)) return;
            if (netTradePnl > 0.0)
                ledger->GrossProfitUsdt += netTradePnl;
            else if (netTradePnl < 0.0)
                ledger->GrossLossUsdt += -netTradePnl;
        }

        f64 LookupFeeRate(const EngineState* eng, InstType type, bool isMaker)
        {
            if (type == InstType::Spot) return isMaker ? eng->RealOkx.SpotMakerFee : eng->RealOkx.SpotTakerFee;
            return isMaker ? eng->RealOkx.SwapMakerFee : eng->RealOkx.SwapTakerFee;
        }

        f64 OrderLockedCash(const PaperOrder& ord)
        {
            return (std::isfinite(ord.LockedCash) && ord.LockedCash > 0.0) ? ord.LockedCash : 0.0;
        }

        namespace
        {
            f64 ClampSwapLeverage(const EngineState* eng, const SChar* instId, f64 leverage)
            {
                f64 maxLev = 20.0;
                const i32 idx = (eng && instId && instId[0]) ? FindInstrumentIndex(eng, instId) : -1;
                if (idx >= 0 && std::isfinite(eng->Instruments[idx].MaxLeverage) && eng->Instruments[idx].MaxLeverage >= 1.0)
                {
                    maxLev = Min64(100.0, eng->Instruments[idx].MaxLeverage);
                }
                if (!std::isfinite(leverage) || leverage < 1.0) return 1.0;
                return Min64(maxLev, leverage);
            }
        } // namespace

        i32 FindLedgerPositionIndex(const PaperLedger& ledger, const SChar* instId, InstType type)
        {
            if (!instId || !instId[0]) return -1;
            for (u32 i = 0; i < ledger.PositionCount; i++)
            {
                if (ledger.Positions[i].Type == type && SStr_Compare(ledger.Positions[i].InstId, instId) == 0) return (i32)i;
            }
            return -1;
        }

        f64 HeldSpotQty(const PaperLedger& ledger, const SChar* instId)
        {
            f64 held = 0.0;
            for (u32 i = 0; i < ledger.PositionCount; i++)
            {
                if (ledger.Positions[i].Type == InstType::Spot && SStr_Compare(ledger.Positions[i].InstId, instId) == 0)
                    held += ledger.Positions[i].Quantity;
            }
            return held;
        }

        f64 ReservedSpotSellQty(const PaperLedger& ledger, const SChar* instId, u64 excludeOrderId)
        {
            f64 reserved = 0.0;
            for (u32 i = 0; i < ledger.OpenOrderCount; i++)
            {
                const PaperOrder& o = ledger.OpenOrders[i];
                if (o.OrderId == excludeOrderId || o.IsTriggerOrder) continue;
                if (o.Type == InstType::Spot && o.Side == OrderSide::Sell && SStr_Compare(o.InstId, instId) == 0) reserved += o.Quantity;
            }
            return reserved;
        }

        f64 ReservedSwapReduceOnlyQty(const PaperLedger& ledger, const SChar* instId, OrderSide closeSide, u64 excludeOrderId)
        {
            f64 reserved = 0.0;
            for (u32 i = 0; i < ledger.OpenOrderCount; i++)
            {
                const PaperOrder& o = ledger.OpenOrders[i];
                if (o.OrderId == excludeOrderId || o.IsTriggerOrder) continue;
                if (o.Type == InstType::Swap && o.ReduceOnly && o.Side == closeSide && SStr_Compare(o.InstId, instId) == 0)
                    reserved += o.Quantity;
            }
            return reserved;
        }

        bool HasPositionSlotForOrder(const PaperLedger& ledger, const SChar* instId, InstType type, OrderSide side, bool reduceOnly,
                                     bool countOpenOrders, u64 excludeOrderId)
        {
            if (FindLedgerPositionIndex(ledger, instId, type) >= 0) return true;
            if (reduceOnly || (type == InstType::Spot && side == OrderSide::Sell)) return true;

            u32 usedSlots = ledger.PositionCount;
            if (countOpenOrders)
            {
                for (u32 i = 0; i < ledger.OpenOrderCount; i++)
                {
                    const PaperOrder& o = ledger.OpenOrders[i];
                    if (o.OrderId == excludeOrderId || o.IsTriggerOrder) continue;
                    if (o.ReduceOnly || (o.Type == InstType::Spot && o.Side == OrderSide::Sell)) continue;
                    if (o.Type == type && SStr_Compare(o.InstId, instId) == 0) continue;
                    if (FindLedgerPositionIndex(ledger, o.InstId, o.Type) >= 0) continue;

                    bool duplicateSym = false;
                    for (u32 prev = 0; prev < i; prev++)
                    {
                        const PaperOrder& po = ledger.OpenOrders[prev];
                        if (po.OrderId == excludeOrderId || po.IsTriggerOrder) continue;
                        if (po.ReduceOnly || (po.Type == InstType::Spot && po.Side == OrderSide::Sell)) continue;
                        if (po.Type == o.Type && SStr_Compare(po.InstId, o.InstId) == 0)
                        {
                            duplicateSym = true;
                            break;
                        }
                    }
                    if (!duplicateSym) usedSlots++;
                }
            }
            return usedSlots < MaxPositions;
        }

        f64 ComputeRestingOrderLock(const EngineState* eng, const PaperLedger& ledger, const PaperOrder& ord, u64 excludeOrderId)
        {
            if (ord.IsTriggerOrder || ord.ReduceOnly || ord.Price <= 0.0 || ord.Quantity <= 0.0) return 0.0;
            const f64 notional = ord.Price * ord.Quantity;
            const f64 makerFeeRate = Max64(0.0, LookupFeeRate(eng, ord.Type, true));
            const f64 makerFee = notional * makerFeeRate;

            if (ord.Type == InstType::Spot)
            {
                return (ord.Side == OrderSide::Buy) ? (notional + makerFee) : 0.0;
            }

            const f64 lev = ClampSwapLeverage(eng, ord.InstId, ord.Leverage);
            const PosSide orderDir = (ord.Side == OrderSide::Buy) ? PosSide::Long : PosSide::Short;
            const i32 posIdx = FindLedgerPositionIndex(ledger, ord.InstId, InstType::Swap);
            if (posIdx < 0)
            {
                return (notional / lev) + makerFee;
            }

            const PaperPosition& p = ledger.Positions[posIdx];
            if (p.Side == orderDir)
            {
                return (notional / lev) + makerFee;
            }

            // Opposite-side SWAP resting order: offset closing portion against uncovered opposite position qty strictly over preceding orders
            f64 priorOppQty = 0.0;
            for (u32 i = 0; i < ledger.OpenOrderCount; i++)
            {
                const PaperOrder& o = ledger.OpenOrders[i];
                if (ord.OrderId != 0 && o.OrderId == ord.OrderId) break;
                if (excludeOrderId != 0 && o.OrderId == excludeOrderId) continue;
                if (o.IsTriggerOrder) continue;
                if (o.Type == InstType::Swap && o.Side == ord.Side && SStr_Compare(o.InstId, ord.InstId) == 0) priorOppQty += o.Quantity;
            }
            const f64 availCover = Max64(0.0, p.Quantity - priorOppQty);
            const f64 closePart = Min64(ord.Quantity, availCover);
            const f64 excessFlipQty = Max64(0.0, ord.Quantity - closePart);

            if (excessFlipQty <= 1e-9) return 0.0;
            const f64 flipFee = makerFee * (excessFlipQty / ord.Quantity);
            return (ord.Price * excessFlipQty) / lev + flipFee;
        }

        f64 ComputeImmediateCashNeeded(const PaperLedger& ledger, InstType type, const SChar* instId, OrderSide side, f64 execPx, f64 qty,
                                       f64 leverage, f64 feeUsdt, bool reduceOnly)
        {
            if (execPx <= 0.0 || qty <= 0.0) return 0.0;
            if (type == InstType::Spot)
            {
                if (side == OrderSide::Buy) return reduceOnly ? 0.0 : (execPx * qty + Max64(0.0, feeUsdt));
                return Max64(0.0, feeUsdt - execPx * qty);
            }

            const f64 lev = Max64(1.0, std::isfinite(leverage) ? leverage : 1.0);
            const PosSide orderDir = (side == OrderSide::Buy) ? PosSide::Long : PosSide::Short;
            const i32 posIdx = FindLedgerPositionIndex(ledger, instId, InstType::Swap);
            if (posIdx < 0)
            {
                return reduceOnly ? 0.0 : ((execPx * qty) / lev + Max64(0.0, feeUsdt));
            }

            const PaperPosition& p = ledger.Positions[posIdx];
            if (p.Side == orderDir)
            {
                if (reduceOnly) return 0.0;
                return (execPx * qty) / lev + Max64(0.0, feeUsdt);
            }

            const f64 closeQty = Min64(p.Quantity, qty);
            const f64 remFlip = reduceOnly ? 0.0 : Max64(0.0, qty - closeQty);
            if (remFlip <= 1e-9) return 0.0;

            const f64 posCloseFrac = closeQty / Max64(1e-12, p.Quantity);
            const f64 ordCloseFrac = closeQty / Max64(1e-12, qty);
            const f64 releasedMargin = p.MarginUsed * posCloseFrac;
            const f64 rawPnl = (p.Side == PosSide::Long) ? (execPx - p.AvgEntry) * closeQty : (p.AvgEntry - execPx) * closeQty;
            const f64 rawCloseFee = Max64(0.0, feeUsdt * ordCloseFrac);
            const f64 closePayout = Max64(0.0, releasedMargin + rawPnl - rawCloseFee);
            const f64 flipOpenFee = Max64(0.0, feeUsdt - rawCloseFee);
            const f64 flipMargin = (execPx * remFlip) / lev;
            return Max64(0.0, flipMargin + flipOpenFee - closePayout);
        }

        void ReconcileOpenOrdersForInstrument(EngineState* eng, PaperLedger* ledger, const SChar* instId, InstType type)
        {
            if (!eng || !ledger || !instId || !instId[0]) return;

            const i32 instIdx = FindInstrumentIndex(eng, instId);
            const f64 lot = (instIdx >= 0 && std::isfinite(eng->Instruments[instIdx].LotSize) && eng->Instruments[instIdx].LotSize > 0.0)
                                ? eng->Instruments[instIdx].LotSize
                                : 0.0;
            const f64 minOrd =
                (instIdx >= 0 && std::isfinite(eng->Instruments[instIdx].MinOrderQty) && eng->Instruments[instIdx].MinOrderQty > 0.0)
                    ? eng->Instruments[instIdx].MinOrderQty
                    : 0.0;
            const f64 minReq = Max64(lot, minOrd);

            auto removeOpenOrderAt = [&](u32 idx)
            {
                ledger->CashUsdt += OrderLockedCash(ledger->OpenOrders[idx]);
                for (u32 k = idx + 1; k < ledger->OpenOrderCount; k++)
                    ledger->OpenOrders[k - 1] = ledger->OpenOrders[k];
                ledger->OpenOrderCount--;
            };

            if (type == InstType::Spot)
            {
                const f64 held = HeldSpotQty(*ledger, instId);
                f64 coveredSell = 0.0;
                u32 i = 0;
                while (i < ledger->OpenOrderCount)
                {
                    PaperOrder& o = ledger->OpenOrders[i];
                    if (o.Type != InstType::Spot || o.Side != OrderSide::Sell || SStr_Compare(o.InstId, instId) != 0)
                    {
                        i++;
                        continue;
                    }
                    const f64 room = Max64(0.0, held - coveredSell);
                    if (room <= 1e-7)
                    {
                        removeOpenOrderAt(i);
                        continue;
                    }
                    if (o.IsTriggerOrder)
                    {
                        i++;
                        continue;
                    }
                    if (o.Quantity > room + 1e-7)
                    {
                        const f64 trimmed = FloorQtyToLot(room, lot);
                        if (trimmed <= 1e-9 || (minReq > 0.0 && trimmed + 1e-12 < minReq))
                        {
                            removeOpenOrderAt(i);
                            continue;
                        }
                        o.Quantity = trimmed;
                    }
                    coveredSell += o.Quantity;
                    i++;
                }
                return;
            }

            // SWAP: 1. Trim or cancel orphaned ReduceOnly orders
            const i32 posIdx = FindLedgerPositionIndex(*ledger, instId, InstType::Swap);
            f64 coveredReduce = 0.0;
            u32 i = 0;
            while (i < ledger->OpenOrderCount)
            {
                PaperOrder& o = ledger->OpenOrders[i];
                if (o.Type != InstType::Swap || !o.ReduceOnly || SStr_Compare(o.InstId, instId) != 0)
                {
                    i++;
                    continue;
                }
                if (posIdx < 0)
                {
                    removeOpenOrderAt(i);
                    continue;
                }
                const PaperPosition& p = ledger->Positions[posIdx];
                const OrderSide validCloseSide = (p.Side == PosSide::Long) ? OrderSide::Sell : OrderSide::Buy;
                if (o.Side != validCloseSide)
                {
                    removeOpenOrderAt(i);
                    continue;
                }
                const f64 room = Max64(0.0, p.Quantity - coveredReduce);
                if (room <= 1e-7)
                {
                    removeOpenOrderAt(i);
                    continue;
                }
                if (o.IsTriggerOrder)
                {
                    i++;
                    continue;
                }
                if (o.Quantity > room + 1e-7)
                {
                    const f64 trimmed = FloorQtyToLot(room, lot);
                    if (trimmed <= 1e-9 || (minReq > 0.0 && trimmed + 1e-12 < minReq))
                    {
                        removeOpenOrderAt(i);
                        continue;
                    }
                    o.Quantity = trimmed;
                }
                coveredReduce += o.Quantity;
                i++;
            }

            // SWAP: 2. Ensure remaining non-ReduceOnly open orders stay fully collateralized if opposite position shrank
            i = 0;
            while (i < ledger->OpenOrderCount)
            {
                PaperOrder& o = ledger->OpenOrders[i];
                if (o.Type != InstType::Swap || o.ReduceOnly || o.IsTriggerOrder || SStr_Compare(o.InstId, instId) != 0)
                {
                    i++;
                    continue;
                }
                const f64 reqLock = ComputeRestingOrderLock(eng, *ledger, o, o.OrderId);
                const f64 curLock = OrderLockedCash(o);
                if (reqLock > curLock + 1e-4)
                {
                    const f64 extra = reqLock - curLock;
                    if (extra <= ledger->CashUsdt + 1e-4)
                    {
                        ledger->CashUsdt = Max64(0.0, ledger->CashUsdt - extra);
                        o.LockedCash = reqLock;
                    }
                    else
                    {
                        removeOpenOrderAt(i);
                        continue;
                    }
                }
                i++;
            }
        }

        void RefreshLedgerValuation(EngineState* eng, PaperLedger* ledger)
        {
            f64 totalMargin = 0.0;
            f64 totalSpotVal = 0.0;
            f64 totalUpnl = 0.0;

            for (u32 i = 0; i < ledger->PositionCount; i++)
            {
                PaperPosition& pos = ledger->Positions[i];
                const i32 idx = FindInstrumentIndex(eng, pos.InstId);
                if (idx >= 0)
                {
                    const f64 px =
                        eng->Instruments[idx].MarkPrice > 0.0 ? eng->Instruments[idx].MarkPrice : eng->Instruments[idx].LastPrice;
                    if (px > 0.0) pos.MarkPrice = px;
                }

                if (pos.Type == InstType::Spot)
                {
                    const f64 mktVal = pos.Quantity * pos.MarkPrice;
                    const f64 costVal = pos.Quantity * pos.AvgEntry;
                    pos.UnrealizedPnl = mktVal - costVal;
                    pos.MarginUsed = costVal;
                    pos.UnrealizedRoePct = costVal > 1e-6 ? (pos.UnrealizedPnl / costVal) * 100.0 : 0.0;
                    pos.EstLiqPrice = 0.0;
                    totalSpotVal += mktVal;
                    totalUpnl += pos.UnrealizedPnl;
                }
                else
                {
                    const f64 lev = Max64(1.0, pos.Leverage);
                    const f64 notional = pos.Quantity * pos.MarkPrice;
                    const f64 entryNotional = pos.Quantity * pos.AvgEntry;
                    if (!std::isfinite(pos.MarginUsed) || pos.MarginUsed < 0.0)
                    {
                        pos.MarginUsed = entryNotional / lev;
                    }
                    pos.UnrealizedPnl = (pos.Side == PosSide::Long) ? (notional - entryNotional) : (entryNotional - notional);
                    pos.UnrealizedRoePct = pos.MarginUsed > 1e-6 ? (pos.UnrealizedPnl / pos.MarginUsed) * 100.0 : 0.0;
                    // Exact algebraic EstLiqPrice derived from isolated MarginUsed, tiered MMR, and closing Taker fee buffer
                    const f64 maxInstLev =
                        (idx >= 0 && std::isfinite(eng->Instruments[idx].MaxLeverage) && eng->Instruments[idx].MaxLeverage >= 1.0)
                            ? Min64(100.0, eng->Instruments[idx].MaxLeverage)
                            : Max64(20.0, lev);
                    const f64 takerFee = Max64(0.0, LookupFeeRate(eng, InstType::Swap, false));
                    const f64 tierNotional = Max64(entryNotional, notional);
                    const f64 rawMmr = LookupSwapTierMmr(tierNotional, maxInstLev);
                    const f64 mmr = (tierNotional <= 250000.0) ? Min64(rawMmr, (1.0 / lev) * 0.5) : rawMmr;
                    const f64 marginPerUnit = pos.Quantity > 1e-12 ? (pos.MarginUsed / pos.Quantity) : 0.0;
                    if (pos.Side == PosSide::Long)
                    {
                        const f64 num = pos.AvgEntry - marginPerUnit;
                        pos.EstLiqPrice = (num <= 0.0) ? 0.0 : (num / Max64(0.05, 1.0 - mmr - takerFee));
                    }
                    else
                    {
                        const f64 num = pos.AvgEntry + marginPerUnit;
                        pos.EstLiqPrice = num / (1.0 + mmr + takerFee);
                    }
                    totalMargin += pos.MarginUsed;
                    totalUpnl += pos.UnrealizedPnl;
                }
            }

            // Include locked cash/margin in resting open orders
            f64 lockedOpenOrders = 0.0;
            for (u32 i = 0; i < ledger->OpenOrderCount; i++)
            {
                lockedOpenOrders += OrderLockedCash(ledger->OpenOrders[i]);
            }

            ledger->TotalMarginUsed = totalMargin + lockedOpenOrders;
            ledger->TotalSpotValue = totalSpotVal;
            ledger->TotalUnrealizedPnl = totalUpnl;
            ledger->TotalEquityUsdt = ledger->CashUsdt + totalSpotVal + totalMargin + lockedOpenOrders + totalUpnl;

            if (std::isfinite(ledger->TotalEquityUsdt))
            {
                if (!std::isfinite(ledger->PeakEquityUsdt) || ledger->PeakEquityUsdt <= 0.0)
                {
                    ledger->PeakEquityUsdt = Max64(0.0, ledger->InitialEquityUsdt);
                }
                if (ledger->TotalEquityUsdt > ledger->PeakEquityUsdt) ledger->PeakEquityUsdt = ledger->TotalEquityUsdt;
                if (ledger->PeakEquityUsdt > 0.0)
                {
                    const f64 dd = ((ledger->PeakEquityUsdt - ledger->TotalEquityUsdt) / ledger->PeakEquityUsdt) * 100.0;
                    if (dd > ledger->MaxDrawdownPct) ledger->MaxDrawdownPct = Min64(100.0, dd);
                }
            }
        }

        void ApplyFillToPositions(EngineState* eng, PaperLedger* ledger, PaperOrder* ord)
        {
            const f64 fillPx = ord->FilledPrice;
            const f64 qty = ord->Quantity;
            if (fillPx <= 0.0 || qty <= 1e-9) return;
            const f64 effLev = ord->Type == InstType::Spot ? 1.0 : ClampSwapLeverage(eng, ord->InstId, ord->Leverage);

            const i32 existingIdx = FindLedgerPositionIndex(*ledger, ord->InstId, ord->Type);

            if (ord->Type == InstType::Spot)
            {
                if (ord->Side == OrderSide::Buy)
                {
                    if (ord->ReduceOnly) return;
                    if (existingIdx < 0 && ledger->PositionCount >= MaxPositions) return;

                    const f64 cost = fillPx * qty + ord->FeeUsdt;
                    ledger->CashUsdt -= cost;
                    if (existingIdx >= 0)
                    {
                        PaperPosition& p = ledger->Positions[existingIdx];
                        const f64 totalQty = p.Quantity + qty;
                        p.AvgEntry = (p.AvgEntry * p.Quantity + fillPx * qty) / totalQty;
                        p.Quantity = totalQty;
                        p.UnamortizedOpenFee += ord->FeeUsdt;
                        if (ord->TpPrice > 0.0) p.TpPrice = ord->TpPrice;
                        if (ord->SlPrice > 0.0) p.SlPrice = ord->SlPrice;
                        if (ord->TpPrice > 0.0 || ord->SlPrice > 0.0) p.TpSlBasis = ord->TpSlBasis;
                    }
                    else
                    {
                        PaperPosition& p = ledger->Positions[ledger->PositionCount++];
                        p = {};
                        p.Id = ledger->NextPositionId++;
                        SStr_Copy(p.InstId, ord->InstId);
                        p.Type = InstType::Spot;
                        p.Side = PosSide::Long;
                        p.Quantity = qty;
                        p.AvgEntry = fillPx;
                        p.MarkPrice = fillPx;
                        p.Leverage = 1.0;
                        p.TpPrice = ord->TpPrice;
                        p.SlPrice = ord->SlPrice;
                        p.TpSlBasis = ord->TpSlBasis;
                        p.UnamortizedOpenFee = ord->FeeUsdt;
                    }
                    ord->RealizedPnl = 0.0;
                }
                else // SPOT Sell
                {
                    if (existingIdx < 0) return;
                    PaperPosition& p = ledger->Positions[existingIdx];
                    const f64 closeQty = Min64(p.Quantity, qty);
                    if (closeQty <= 1e-9) return;

                    if (closeQty + 1e-9 < qty)
                    {
                        ord->FeeUsdt *= (closeQty / qty);
                        ord->Quantity = closeQty;
                    }

                    const f64 posCloseFrac = closeQty / Max64(1e-12, p.Quantity);
                    const f64 entryFeeShare = p.UnamortizedOpenFee * posCloseFrac;
                    p.UnamortizedOpenFee = Max64(0.0, p.UnamortizedOpenFee - entryFeeShare);

                    const f64 grossProceeds = closeQty * fillPx;
                    const f64 pnl = (fillPx - p.AvgEntry) * closeQty - ord->FeeUsdt - entryFeeShare;
                    ledger->CashUsdt += grossProceeds - ord->FeeUsdt;
                    ledger->RealizedPnlUsdt += pnl;
                    AccumulateGrossTradePnl(ledger, pnl);
                    ord->RealizedPnl = pnl;
                    ledger->ClosedTrades++;
                    if (pnl > 0.0) ledger->WinningTrades++;

                    p.Quantity -= closeQty;
                    if (p.Quantity <= 1e-7)
                    {
                        for (u32 k = (u32)existingIdx + 1; k < ledger->PositionCount; k++)
                            ledger->Positions[k - 1] = ledger->Positions[k];
                        ledger->PositionCount--;
                    }
                    ReconcileOpenOrdersForInstrument(eng, ledger, ord->InstId, InstType::Spot);
                }
            }
            else // SWAP (Net-mode perpetual futures)
            {
                const PosSide orderDir = (ord->Side == OrderSide::Buy) ? PosSide::Long : PosSide::Short;
                if (existingIdx < 0)
                {
                    if (ord->ReduceOnly || ledger->PositionCount >= MaxPositions) return;

                    const f64 margin = (fillPx * qty) / effLev;
                    ledger->CashUsdt = Max64(0.0, ledger->CashUsdt - (margin + ord->FeeUsdt));
                    PaperPosition& p = ledger->Positions[ledger->PositionCount++];
                    p = {};
                    p.Id = ledger->NextPositionId++;
                    SStr_Copy(p.InstId, ord->InstId);
                    p.Type = InstType::Swap;
                    p.Side = orderDir;
                    p.Quantity = qty;
                    p.AvgEntry = fillPx;
                    p.MarkPrice = fillPx;
                    p.Leverage = effLev;
                    p.MarginUsed = margin;
                    p.TpPrice = ord->TpPrice;
                    p.SlPrice = ord->SlPrice;
                    p.TpSlBasis = ord->TpSlBasis;
                    p.UnamortizedOpenFee = ord->FeeUsdt;
                    ord->RealizedPnl = 0.0;
                }
                else
                {
                    PaperPosition& p = ledger->Positions[existingIdx];
                    if (p.Side == orderDir)
                    {
                        if (ord->ReduceOnly) return;

                        // Isolated incremental margin accounting: never release existing p.MarginUsed back to CashUsdt
                        const f64 addMargin = (fillPx * qty) / effLev;
                        const f64 newQty = p.Quantity + qty;
                        const f64 newNotional = p.AvgEntry * p.Quantity + fillPx * qty;
                        const f64 newTotalMargin = p.MarginUsed + addMargin;
                        const f64 impliedLev = newTotalMargin > 1e-9 ? (newNotional / newTotalMargin) : effLev;

                        ledger->CashUsdt = Max64(0.0, ledger->CashUsdt - (addMargin + ord->FeeUsdt));
                        p.AvgEntry = newNotional / newQty;
                        p.Quantity = newQty;
                        p.MarginUsed = newTotalMargin;
                        p.Leverage = ClampSwapLeverage(eng, ord->InstId, impliedLev);
                        p.UnamortizedOpenFee += ord->FeeUsdt;
                        if (ord->TpPrice > 0.0) p.TpPrice = ord->TpPrice;
                        if (ord->SlPrice > 0.0) p.SlPrice = ord->SlPrice;
                        if (ord->TpPrice > 0.0 || ord->SlPrice > 0.0) p.TpSlBasis = ord->TpSlBasis;
                        ord->RealizedPnl = 0.0;
                    }
                    else
                    {
                        // Reduce or flip opposite-side position with isolated-margin loss cap & pro-rata fee split
                        const f64 closeQty = Min64(p.Quantity, qty);
                        if (closeQty <= 1e-9) return;

                        if (ord->ReduceOnly && closeQty + 1e-9 < qty)
                        {
                            ord->FeeUsdt *= (closeQty / qty);
                            ord->Quantity = closeQty;
                        }

                        const f64 effOrderQty = ord->Quantity;
                        const f64 posCloseFrac = closeQty / Max64(1e-12, p.Quantity);
                        const f64 ordCloseFrac = closeQty / Max64(1e-12, effOrderQty);
                        const f64 releasedMargin = p.MarginUsed * posCloseFrac;
                        const f64 entryFeeShare = p.UnamortizedOpenFee * posCloseFrac;
                        const f64 rawCloseExitFee = Max64(0.0, ord->FeeUsdt * ordCloseFrac);
                        const f64 flipOpenFee = ord->ReduceOnly ? 0.0 : Max64(0.0, ord->FeeUsdt - rawCloseExitFee);
                        const f64 rawPnl = (p.Side == PosSide::Long) ? (fillPx - p.AvgEntry) * closeQty : (p.AvgEntry - fillPx) * closeQty;

                        const f64 remAfterPnl = Max64(0.0, releasedMargin + rawPnl);
                        const f64 effCloseFee = Min64(remAfterPnl, rawCloseExitFee);
                        const f64 payout = Max64(0.0, remAfterPnl - effCloseFee);
                        const f64 netClosePnl = payout - releasedMargin - entryFeeShare;

                        ledger->CashUsdt += payout;
                        ledger->RealizedPnlUsdt += netClosePnl;
                        AccumulateGrossTradePnl(ledger, netClosePnl);
                        ord->RealizedPnl = netClosePnl;
                        ord->FeeUsdt = effCloseFee;
                        ledger->ClosedTrades++;
                        if (netClosePnl > 0.0) ledger->WinningTrades++;

                        p.Quantity -= closeQty;
                        p.MarginUsed = Max64(0.0, p.MarginUsed - releasedMargin);
                        p.UnamortizedOpenFee = Max64(0.0, p.UnamortizedOpenFee - entryFeeShare);

                        const f64 remFlip = ord->ReduceOnly ? 0.0 : Max64(0.0, effOrderQty - closeQty);
                        if (p.Quantity <= 1e-7)
                        {
                            if (remFlip > 1e-7)
                            {
                                const f64 flipMargin = (fillPx * remFlip) / effLev;
                                if (flipMargin + flipOpenFee <= ledger->CashUsdt + 1e-4)
                                {
                                    ledger->CashUsdt = Max64(0.0, ledger->CashUsdt - (flipMargin + flipOpenFee));
                                    ord->FeeUsdt = effCloseFee + flipOpenFee;
                                    p.Id = ledger->NextPositionId++;
                                    p.Side = orderDir;
                                    p.Quantity = remFlip;
                                    p.AvgEntry = fillPx;
                                    p.MarkPrice = fillPx;
                                    p.Leverage = effLev;
                                    p.MarginUsed = flipMargin;
                                    p.TpPrice = ord->TpPrice > 0.0 ? ord->TpPrice : 0.0;
                                    p.SlPrice = ord->SlPrice > 0.0 ? ord->SlPrice : 0.0;
                                    p.TpSlBasis = (ord->TpPrice > 0.0 || ord->SlPrice > 0.0) ? ord->TpSlBasis : TriggerPriceBasis::Last;
                                    p.UnamortizedOpenFee = flipOpenFee;
                                }
                                else
                                {
                                    ord->Quantity = closeQty;
                                    for (u32 k = (u32)existingIdx + 1; k < ledger->PositionCount; k++)
                                        ledger->Positions[k - 1] = ledger->Positions[k];
                                    ledger->PositionCount--;
                                }
                            }
                            else
                            {
                                for (u32 k = (u32)existingIdx + 1; k < ledger->PositionCount; k++)
                                    ledger->Positions[k - 1] = ledger->Positions[k];
                                ledger->PositionCount--;
                            }
                        }
                        ReconcileOpenOrdersForInstrument(eng, ledger, ord->InstId, InstType::Swap);
                    }
                }
            }

            if (ledger->CashUsdt < 0.0 && ledger->CashUsdt > -1e-3) ledger->CashUsdt = 0.0;
            ledger->TotalFeesUsdt += ord->FeeUsdt;
            ledger->TableRevision++;
            RefreshLedgerValuation(eng, ledger);
        }
    } // namespace EngineDetail

    void ResetSimLedger(EngineState* eng, f64 initialUsdt, u64 nowSec)
    {
        (void)nowSec;
        if (!eng) return;
        f64 clamped = std::isfinite(initialUsdt) ? initialUsdt : 100000.0;
        if (clamped < 1.0) clamped = 1.0;
        if (clamped > 1000000000000.0) clamped = 1000000000000.0;

        eng->Prefs.SimInitialUsdt = clamped;
        eng->Confirm = {};

        PaperLedger& sim = eng->SimLedger;
        const u64 nextOrd = sim.NextOrderId > 5001 ? sim.NextOrderId : 5001;
        memset(&sim, 0, sizeof(PaperLedger));
        SStr_Copy(sim.Name, SimLedgerDisplayName(eng->Language));
        sim.InitialEquityUsdt = clamped;
        sim.CashUsdt = clamped;
        sim.PeakEquityUsdt = clamped;
        sim.NextOrderId = nextOrd;
        sim.NextPositionId = 1;
        sim.TableRevision = 1;
        for (u32 k = 0; k < 24; k++)
            EngineDetail::PushEquityPoint(&sim, clamped, clamped);
        EngineDetail::RefreshLedgerValuation(eng, &sim);
        SaveEngineState(eng);

        SChar msg[140];
        if (eng->Language == UiLang::EnUS)
            SStr_Format(msg, S("Simulation account reset to %.2f USDT."), clamped);
        else
            SStr_Format(msg, S("模拟盘已按 %.2f USDT 初始本金重置。"), clamped);
        EngineDetail::PushToast(eng, 2, EngineDetail::PickLang(eng, S("模拟盘资金已更新"), S("SIM CAPITAL UPDATED")), msg);
    }
} // namespace Trade
