#include "engine/engine_internal.h"

namespace Trade
{
    namespace
    {
        f64 ComputeBookWalkFillPrice(const EngineState* eng, u32 instIdx, OrderSide side, f64 qty)
        {
            const InstrumentSpec& spec = eng->Instruments[instIdx];
            const OrderBookSnapshot& book = eng->Books[instIdx];
            const BookLevel* levels = (side == OrderSide::Buy) ? book.Asks : book.Bids;
            const u32 count = (side == OrderSide::Buy) ? book.AskCount : book.BidCount;

            if (count == 0 || spec.LastPrice <= 0.0) return spec.LastPrice;

            f64 remaining = qty;
            f64 cost = 0.0;
            f64 lastLvlPx = levels[0].Price;
            for (u32 i = 0; i < count && remaining > 1e-9; i++)
            {
                if (levels[i].Price <= 0.0 || levels[i].Size <= 0.0) continue;
                const f64 take = EngineDetail::Min64(remaining, levels[i].Size);
                cost += take * levels[i].Price;
                remaining -= take;
                lastLvlPx = levels[i].Price;
            }
            if (remaining > 1e-9)
            {
                const f64 slip = side == OrderSide::Buy ? 1.0005 : 0.9995;
                cost += remaining * (lastLvlPx * slip);
            }
            return qty > 1e-9 ? (cost / qty) : levels[0].Price;
        }
    } // namespace

    bool StageOrSubmitOrder(EngineState* eng, u32 instIdx, OrderSide side, OrderType ordType, f64 limitPrice, f64 quantity, f64 leverage,
                            f64 tpPrice, f64 slPrice, bool reduceOnly, OrderSource source, bool requireConfirm, u64 nowSec)
    {
        if (eng->Mode == TradingMode::Live)
        {
            EngineDetail::PushToast(
                eng, 3, EngineDetail::PickLang(eng, S("实盘下单尚未开放"), S("LIVE EXECUTION PENDING")),
                EngineDetail::PickLang(eng, S("当前版本实盘模式仅提供账户只读视图；请切换回「模拟盘」或等待后续实盘风控接入。"),
                                       S("Live mode is currently read-only; switch to SIM mode or wait for live order routing phase.")));
            return false;
        }
        if (instIdx >= eng->InstrumentCount || quantity <= 0.0)
        {
            EngineDetail::PushToast(eng, 4, EngineDetail::PickLang(eng, S("委托被拒绝"), S("ORDER REJECTED")),
                                    EngineDetail::PickLang(eng, S("委托数量必须大于 0。"), S("Quantity must be greater than zero.")));
            return false;
        }
        const InstrumentSpec& spec = eng->Instruments[instIdx];
        const f64 refPx = (ordType == OrderType::Limit && limitPrice > 0.0) ? limitPrice : spec.LastPrice;
        if (refPx <= 0.0)
        {
            EngineDetail::PushToast(eng, 4, EngineDetail::PickLang(eng, S("委托被拒绝"), S("ORDER REJECTED")),
                                    EngineDetail::PickLang(eng, S("参考价格不可用。"), S("Reference price unavailable.")));
            return false;
        }

        const f64 lev = (spec.Type == InstType::Spot) ? 1.0 : EngineDetail::Max64(1.0, leverage);
        const f64 notional = refPx * quantity;
        const f64 estMargin = notional / lev;
        const f64 feeRate = EngineDetail::LookupFeeRate(eng, spec.Type, ordType == OrderType::Limit);
        const f64 estFee = notional * feeRate;

        const PaperLedger& ledger = ActiveLedger(eng);
        if (!reduceOnly)
        {
            if (spec.Type == InstType::Spot && side == OrderSide::Sell)
            {
                f64 held = 0.0;
                for (u32 i = 0; i < ledger.PositionCount; i++)
                {
                    if (ledger.Positions[i].Type == InstType::Spot && SStr_Compare(ledger.Positions[i].InstId, spec.InstId) == 0)
                        held += ledger.Positions[i].Quantity;
                }
                if (held + 1e-7 < quantity)
                {
                    EngineDetail::PushToast(eng, 4, EngineDetail::PickLang(eng, S("现货持仓不足"), S("INSUFFICIENT SPOT ASSET")),
                                            EngineDetail::PickLang(eng, S("当前模拟账本可用现货数量低于卖出委托量。"),
                                                                   S("Simulated spot holdings are lower than sell size.")));
                    return false;
                }
            }
            else if (ledger.CashUsdt + 1e-4 < (estMargin + estFee))
            {
                EngineDetail::PushToast(eng, 4, EngineDetail::PickLang(eng, S("模拟保证金不足"), S("INSUFFICIENT SIM MARGIN")),
                                        EngineDetail::PickLang(eng, S("可用模拟 USDT 低于所需保证金与手续费之和。"),
                                                               S("Available simulated USDT is below required margin + fee.")));
                return false;
            }
        }

        if (requireConfirm)
        {
            PendingConfirmOrder& c = eng->Confirm;
            c = {};
            c.Active = true;
            SStr_Copy(c.InstId, spec.InstId);
            c.Type = spec.Type;
            c.Side = side;
            c.OrdType = ordType;
            c.Source = source;
            c.Price = refPx;
            c.Quantity = quantity;
            c.Leverage = lev;
            c.TpPrice = tpPrice;
            c.SlPrice = slPrice;
            c.ReduceOnly = reduceOnly;
            c.EstNotional = notional;
            c.EstMargin = estMargin;
            c.EstFee = estFee;
            return true;
        }

        return ExecuteOrderNow(eng, instIdx, side, ordType, refPx, quantity, lev, tpPrice, slPrice, reduceOnly, source, nowSec);
    }

    bool ExecuteOrderNow(EngineState* eng, u32 instIdx, OrderSide side, OrderType ordType, f64 limitPrice, f64 quantity, f64 leverage,
                         f64 tpPrice, f64 slPrice, bool reduceOnly, OrderSource source, u64 nowSec)
    {
        if (eng->Mode == TradingMode::Live)
        {
            EngineDetail::PushToast(
                eng, 3, EngineDetail::PickLang(eng, S("实盘下单尚未开放"), S("LIVE EXECUTION PENDING")),
                EngineDetail::PickLang(eng, S("当前版本实盘模式仅提供账户只读视图；请切换回「模拟盘」进行委托操作。"),
                                       S("Live mode is currently read-only; switch to SIM mode to place simulated orders.")));
            return false;
        }
        if (instIdx >= eng->InstrumentCount || quantity <= 0.0) return false;
        const InstrumentSpec& spec = eng->Instruments[instIdx];
        const OrderBookSnapshot& book = eng->Books[instIdx];
        PaperLedger& ledger = ActiveLedger(eng);

        const f64 lev = (spec.Type == InstType::Spot) ? 1.0 : EngineDetail::Max64(1.0, leverage);
        const f64 bestAsk = (book.AskCount > 0 && book.Asks[0].Price > 0.0) ? book.Asks[0].Price : spec.LastPrice;
        const f64 bestBid = (book.BidCount > 0 && book.Bids[0].Price > 0.0) ? book.Bids[0].Price : spec.LastPrice;

        const bool marketableLimit = (ordType == OrderType::Limit) && ((side == OrderSide::Buy && limitPrice >= bestAsk) ||
                                                                       (side == OrderSide::Sell && limitPrice <= bestBid));

        PaperOrder ord = {};
        ord.OrderId = ledger.NextOrderId++;
        SStr_Copy(ord.InstId, spec.InstId);
        ord.Type = spec.Type;
        ord.Side = side;
        ord.OrdType = ordType;
        ord.Source = source;
        ord.Price = limitPrice > 0.0 ? limitPrice : spec.LastPrice;
        ord.Quantity = quantity;
        ord.Leverage = lev;
        ord.TpPrice = tpPrice;
        ord.SlPrice = slPrice;
        ord.ReduceOnly = reduceOnly;
        ord.CreatedSec = nowSec;

        if (ordType == OrderType::Market || marketableLimit)
        {
            const f64 fillPx = ComputeBookWalkFillPrice(eng, instIdx, side, quantity);
            const f64 feeRate = EngineDetail::LookupFeeRate(eng, spec.Type, false);
            ord.FilledPrice = fillPx;
            ord.FeeUsdt = fillPx * quantity * feeRate;
            ord.Status = OrderStatus::Filled;

            EngineDetail::ApplyFillToPositions(eng, &ledger, &ord);
            EngineDetail::RecordFill(&ledger, ord);
            EngineDetail::PushEquityPoint(&ledger, ledger.TotalEquityUsdt, ledger.InitialEquityUsdt);
            SaveEngineState(eng);

            SChar msg[160];
            SChar pxBuf[32], qtyBuf[32];
            FormatPrice(pxBuf, 32, fillPx, spec.TickSize);
            FormatQty(qtyBuf, 32, quantity);
            if (eng->Language == UiLang::EnUS)
            {
                SStr_Format(msg, S("[SIM FILLED] %s %s %s @ %s USDT"), side == OrderSide::Buy ? S("BUY") : S("SELL"), qtyBuf, spec.InstId,
                            pxBuf);
            }
            else
            {
                SStr_Format(msg, S("[模拟成交] %s %s %s @ %s USDT"), side == OrderSide::Buy ? S("买入") : S("卖出"), qtyBuf, spec.InstId,
                            pxBuf);
            }
            EngineDetail::PushToast(eng, 2, EngineDetail::PickLang(eng, S("模拟撮合成交"), S("SIMULATED EXECUTION")), msg);
            return true;
        }

        // Queue resting limit order and lock its margin/cash out of free CashUsdt
        if (ledger.OpenOrderCount >= MaxOrders)
        {
            EngineDetail::PushToast(
                eng, 4, EngineDetail::PickLang(eng, S("挂单队列已满"), S("ORDER QUEUE FULL")),
                EngineDetail::PickLang(eng, S("请先撤销部分历史模拟挂单。"), S("Cancel old open simulated orders first.")));
            return false;
        }
        const f64 lockAmt = EngineDetail::OrderLockedCash(ord);
        if (lockAmt > ledger.CashUsdt + 1e-4)
        {
            EngineDetail::PushToast(eng, 4, EngineDetail::PickLang(eng, S("可用资金不足"), S("INSUFFICIENT FREE CASH")),
                                    EngineDetail::PickLang(eng, S("请先撤销占资挂单或下调限价委托数量。"),
                                                           S("Cancel existing open orders or reduce limit size.")));
            return false;
        }
        ledger.CashUsdt -= lockAmt;
        ord.Status = OrderStatus::Open;
        ledger.OpenOrders[ledger.OpenOrderCount++] = ord;
        ledger.TableRevision++;
        EngineDetail::RefreshLedgerValuation(eng, &ledger);
        EngineDetail::PushEquityPoint(&ledger, ledger.TotalEquityUsdt, ledger.InitialEquityUsdt);
        SaveEngineState(eng);

        SChar msg[160];
        SChar pxBuf[32], qtyBuf[32];
        FormatPrice(pxBuf, 32, ord.Price, spec.TickSize);
        FormatQty(qtyBuf, 32, quantity);
        if (eng->Language == UiLang::EnUS)
        {
            SStr_Format(msg, S("[SIM RESTING] LIMIT %s %s %s @ %s"), side == OrderSide::Buy ? S("BUY") : S("SELL"), qtyBuf, spec.InstId,
                        pxBuf);
        }
        else
        {
            SStr_Format(msg, S("[模拟挂单] 限价%s %s %s @ %s"), side == OrderSide::Buy ? S("买入") : S("卖出"), qtyBuf, spec.InstId, pxBuf);
        }
        EngineDetail::PushToast(eng, 1, EngineDetail::PickLang(eng, S("限价委托已挂单"), S("LIMIT ORDER QUEUED")), msg);
        return true;
    }

    bool AmendSimOrder(EngineState* eng, u64 orderId, f64 newLimitPrice, f64 newTpPrice, f64 newSlPrice, u64 nowSec)
    {
        if (!eng || newLimitPrice <= 0.0) return false;
        PaperLedger& ledger = ActiveLedger(eng);

        for (u32 i = 0; i < ledger.OpenOrderCount; i++)
        {
            PaperOrder ord = ledger.OpenOrders[i];
            if (ord.OrderId != orderId) continue;

            const i32 instIdx = FindInstrumentIndex(eng, ord.InstId);
            const f64 tick = (instIdx >= 0 && eng->Instruments[instIdx].TickSize > 0.0) ? eng->Instruments[instIdx].TickSize : 0.01;
            const f64 snappedPx = SnapPriceToTick(newLimitPrice, tick);
            const f64 snappedTp = newTpPrice > 0.0 ? SnapPriceToTick(newTpPrice, tick) : 0.0;
            const f64 snappedSl = newSlPrice > 0.0 ? SnapPriceToTick(newSlPrice, tick) : 0.0;

            const f64 oldLocked = EngineDetail::OrderLockedCash(ord);
            PaperOrder updated = ord;
            updated.Price = snappedPx;
            updated.TpPrice = snappedTp;
            updated.SlPrice = snappedSl;
            const f64 newLocked = EngineDetail::OrderLockedCash(updated);

            const f64 availAfterUnlock = ledger.CashUsdt + oldLocked;
            if (newLocked > availAfterUnlock + 1e-4)
            {
                EngineDetail::PushToast(eng, 4, EngineDetail::PickLang(eng, S("改单保证金不足"), S("AMEND MARGIN INSUFFICIENT")),
                                        EngineDetail::PickLang(eng, S("可用模拟 USDT 不足以覆盖修改后的委托价格。"),
                                                               S("Available simulated USDT is insufficient for amended limit price.")));
                return false;
            }

            // Check whether amended limit price crosses LastPrice / best contra book quote -> immediate fill
            bool crossesMarket = false;
            if (instIdx >= 0)
            {
                const InstrumentSpec& spec = eng->Instruments[instIdx];
                const OrderBookSnapshot& book = eng->Books[instIdx];
                const f64 bestAsk = (book.AskCount > 0 && book.Asks[0].Price > 0.0) ? book.Asks[0].Price : spec.LastPrice;
                const f64 bestBid = (book.BidCount > 0 && book.Bids[0].Price > 0.0) ? book.Bids[0].Price : spec.LastPrice;
                if (updated.Side == OrderSide::Buy)
                    crossesMarket = (spec.LastPrice > 0.0 && snappedPx >= spec.LastPrice) || (bestAsk > 0.0 && snappedPx >= bestAsk);
                else
                    crossesMarket = (spec.LastPrice > 0.0 && snappedPx <= spec.LastPrice) || (bestBid > 0.0 && snappedPx <= bestBid);

                if (crossesMarket)
                {
                    const f64 fillPx = ComputeBookWalkFillPrice(eng, (u32)instIdx, updated.Side, updated.Quantity);
                    const f64 feeRate = EngineDetail::LookupFeeRate(eng, updated.Type, false);
                    const f64 feeUsdt = fillPx * updated.Quantity * feeRate;
                    const f64 lev = updated.Type == InstType::Spot ? 1.0 : EngineDetail::Max64(1.0, updated.Leverage);
                    const f64 reqCash = updated.ReduceOnly ? 0.0
                                                           : ((updated.Type == InstType::Spot && updated.Side == OrderSide::Sell)
                                                                  ? 0.0
                                                                  : ((fillPx * updated.Quantity) / lev + feeUsdt));

                    if (reqCash <= availAfterUnlock + 1e-4)
                    {
                        ledger.CashUsdt = availAfterUnlock;
                        for (u32 k = i + 1; k < ledger.OpenOrderCount; k++)
                            ledger.OpenOrders[k - 1] = ledger.OpenOrders[k];
                        ledger.OpenOrderCount--;

                        updated.FilledPrice = fillPx;
                        updated.FeeUsdt = feeUsdt;
                        updated.Status = OrderStatus::Filled;
                        updated.CreatedSec = nowSec;
                        EngineDetail::ApplyFillToPositions(eng, &ledger, &updated);
                        EngineDetail::RecordFill(&ledger, updated);
                        EngineDetail::PushEquityPoint(&ledger, ledger.TotalEquityUsdt, ledger.InitialEquityUsdt);
                        SaveEngineState(eng);

                        SChar msg[160], pxBuf[32], qtyBuf[32];
                        FormatPrice(pxBuf, 32, fillPx, tick);
                        FormatQty(qtyBuf, 32, updated.Quantity);
                        if (eng->Language == UiLang::EnUS)
                        {
                            SStr_Format(msg, S("[AMEND FILLED] #%llu %s %s %s @ %s USDT"), (unsigned long long)updated.OrderId,
                                        updated.Side == OrderSide::Buy ? S("BUY") : S("SELL"), qtyBuf, updated.InstId, pxBuf);
                        }
                        else
                        {
                            SStr_Format(msg, S("[改单即时成交] #%llu %s %s %s @ %s USDT"), (unsigned long long)updated.OrderId,
                                        updated.Side == OrderSide::Buy ? S("买入") : S("卖出"), qtyBuf, updated.InstId, pxBuf);
                        }
                        EngineDetail::PushToast(eng, 2, EngineDetail::PickLang(eng, S("改单撮合成交"), S("AMENDED ORDER FILLED")), msg);
                        return true;
                    }
                }
            }

            // Update resting limit order in-place, strictly conserving CashUsdt + lockedOpenOrders
            ledger.CashUsdt = availAfterUnlock - newLocked;
            ledger.OpenOrders[i] = updated;
            ledger.TableRevision++;
            EngineDetail::RefreshLedgerValuation(eng, &ledger);
            EngineDetail::PushEquityPoint(&ledger, ledger.TotalEquityUsdt, ledger.InitialEquityUsdt);
            SaveEngineState(eng);

            SChar msg[160], pxBuf[32];
            FormatPrice(pxBuf, 32, updated.Price, tick);
            if (eng->Language == UiLang::EnUS)
            {
                SStr_Format(msg, S("#%llu %s -> %s USDT"), (unsigned long long)updated.OrderId, updated.InstId, pxBuf);
            }
            else
            {
                SStr_Format(msg, S("#%llu %s 新限价 -> %s USDT"), (unsigned long long)updated.OrderId, updated.InstId, pxBuf);
            }
            EngineDetail::PushToast(eng, 1, EngineDetail::PickLang(eng, S("限价挂单已修改"), S("LIMIT ORDER AMENDED")), msg);
            return true;
        }
        return false;
    }

    bool UpdatePositionTpSl(EngineState* eng, u64 posId, f64 newTpPrice, f64 newSlPrice)
    {
        if (!eng) return false;
        PaperLedger& ledger = ActiveLedger(eng);
        for (u32 i = 0; i < ledger.PositionCount; i++)
        {
            PaperPosition& p = ledger.Positions[i];
            if (p.Id != posId) continue;

            const i32 instIdx = FindInstrumentIndex(eng, p.InstId);
            const f64 tick = (instIdx >= 0 && eng->Instruments[instIdx].TickSize > 0.0) ? eng->Instruments[instIdx].TickSize : 0.01;
            p.TpPrice = newTpPrice > 0.0 ? SnapPriceToTick(newTpPrice, tick) : 0.0;
            p.SlPrice = newSlPrice > 0.0 ? SnapPriceToTick(newSlPrice, tick) : 0.0;
            ledger.TableRevision++;
            SaveEngineState(eng);

            SChar tpBuf[32], slBuf[32], msg[160];
            if (p.TpPrice > 0.0)
                FormatPrice(tpBuf, 32, p.TpPrice, tick);
            else
                SStr_Copy(tpBuf, S("--"));
            if (p.SlPrice > 0.0)
                FormatPrice(slBuf, 32, p.SlPrice, tick);
            else
                SStr_Copy(slBuf, S("--"));

            if (eng->Language == UiLang::EnUS)
                SStr_Format(msg, S("%s  TP: %s  |  SL: %s"), p.InstId, tpBuf, slBuf);
            else
                SStr_Format(msg, S("%s  止盈: %s  |  止损: %s"), p.InstId, tpBuf, slBuf);
            EngineDetail::PushToast(eng, 2, EngineDetail::PickLang(eng, S("持仓止盈止损已更新"), S("POSITION TP/SL UPDATED")), msg);
            return true;
        }
        return false;
    }

    bool CancelSimOrder(EngineState* eng, u64 orderId)
    {
        PaperLedger& ledger = ActiveLedger(eng);
        for (u32 i = 0; i < ledger.OpenOrderCount; i++)
        {
            if (ledger.OpenOrders[i].OrderId == orderId)
            {
                ledger.CashUsdt += EngineDetail::OrderLockedCash(ledger.OpenOrders[i]);
                for (u32 k = i + 1; k < ledger.OpenOrderCount; k++)
                    ledger.OpenOrders[k - 1] = ledger.OpenOrders[k];
                ledger.OpenOrderCount--;
                ledger.TableRevision++;
                EngineDetail::RefreshLedgerValuation(eng, &ledger);
                SaveEngineState(eng);
                EngineDetail::PushToast(
                    eng, 1, EngineDetail::PickLang(eng, S("委托已撤销"), S("ORDER CANCELLED")),
                    EngineDetail::PickLang(eng, S("模拟限价挂单已移除并释放占用资金。"), S("Resting simulated limit order removed.")));
                return true;
            }
        }
        return false;
    }

    bool CloseSimPositionMarket(EngineState* eng, u64 posId, u64 nowSec)
    {
        PaperLedger& ledger = ActiveLedger(eng);
        for (u32 i = 0; i < ledger.PositionCount; i++)
        {
            const PaperPosition& p = ledger.Positions[i];
            if (p.Id == posId)
            {
                const i32 instIdx = FindInstrumentIndex(eng, p.InstId);
                if (instIdx < 0) return false;
                const OrderSide closeSide = (p.Type == InstType::Spot || p.Side == PosSide::Long) ? OrderSide::Sell : OrderSide::Buy;
                return ExecuteOrderNow(eng, (u32)instIdx, closeSide, OrderType::Market, p.MarkPrice, p.Quantity, p.Leverage, 0.0, 0.0, true,
                                       OrderSource::Manual, nowSec);
            }
        }
        return false;
    }

    void StepMarketAndMatching(EngineState* eng, u64 nowSec)
    {
        bool changed = false;
        PaperLedger& ledger = eng->SimLedger;

        // 1. Check resting open limit orders
        for (i32 i = (i32)ledger.OpenOrderCount - 1; i >= 0; i--)
        {
            PaperOrder ord = ledger.OpenOrders[i];
            const i32 instIdx = FindInstrumentIndex(eng, ord.InstId);
            if (instIdx < 0) continue;

            const InstrumentSpec& spec = eng->Instruments[instIdx];
            const OrderBookSnapshot& book = eng->Books[instIdx];
            const f64 ask = (book.AskCount > 0 && book.Asks[0].Price > 0.0) ? book.Asks[0].Price : spec.LastPrice;
            const f64 bid = (book.BidCount > 0 && book.Bids[0].Price > 0.0) ? book.Bids[0].Price : spec.LastPrice;

            const bool hit = (ord.Side == OrderSide::Buy && ask > 0.0 && ask <= ord.Price) ||
                             (ord.Side == OrderSide::Sell && bid > 0.0 && bid >= ord.Price);
            if (!hit) continue;

            // Remove from open orders and unlock reserved cash before applying fill
            ledger.CashUsdt += EngineDetail::OrderLockedCash(ord);
            for (u32 k = (u32)i + 1; k < ledger.OpenOrderCount; k++)
                ledger.OpenOrders[k - 1] = ledger.OpenOrders[k];
            ledger.OpenOrderCount--;

            ord.FilledPrice = ord.Price;
            ord.FeeUsdt = ord.Price * ord.Quantity * EngineDetail::LookupFeeRate(eng, ord.Type, true);
            ord.Status = OrderStatus::Filled;
            ord.CreatedSec = nowSec;
            EngineDetail::ApplyFillToPositions(eng, &ledger, &ord);
            EngineDetail::RecordFill(&ledger, ord);
            changed = true;

            if (eng->Mode == TradingMode::Sim)
                EngineDetail::PushToast(eng, 2, EngineDetail::PickLang(eng, S("限价挂单已成交"), S("LIMIT ORDER FILLED")), ord.InstId);
        }

        // 2. Check TP / SL triggers on open positions
        for (i32 i = (i32)ledger.PositionCount - 1; i >= 0; i--)
        {
            const PaperPosition p = ledger.Positions[i];
            const i32 instIdx = FindInstrumentIndex(eng, p.InstId);
            if (instIdx < 0) continue;
            const f64 px = eng->Instruments[instIdx].LastPrice;
            if (px <= 0.0) continue;

            bool tpHit = false;
            bool slHit = false;
            if (p.Type == InstType::Spot || p.Side == PosSide::Long)
            {
                if (p.TpPrice > 0.0 && px >= p.TpPrice) tpHit = true;
                if (p.SlPrice > 0.0 && px <= p.SlPrice) slHit = true;
            }
            else
            {
                if (p.TpPrice > 0.0 && px <= p.TpPrice) tpHit = true;
                if (p.SlPrice > 0.0 && px >= p.SlPrice) slHit = true;
            }

            if (tpHit || slHit)
            {
                PaperOrder closeOrd = {};
                closeOrd.OrderId = ledger.NextOrderId++;
                SStr_Copy(closeOrd.InstId, p.InstId);
                closeOrd.Type = p.Type;
                closeOrd.Side = (p.Type == InstType::Spot || p.Side == PosSide::Long) ? OrderSide::Sell : OrderSide::Buy;
                closeOrd.OrdType = OrderType::Market;
                closeOrd.Source = OrderSource::TpSl;
                closeOrd.Price = px;
                closeOrd.FilledPrice = px;
                closeOrd.Quantity = p.Quantity;
                closeOrd.Leverage = p.Leverage;
                closeOrd.ReduceOnly = true;
                closeOrd.FeeUsdt = px * p.Quantity * EngineDetail::LookupFeeRate(eng, p.Type, false);
                closeOrd.Status = OrderStatus::Filled;
                closeOrd.CreatedSec = nowSec;

                EngineDetail::ApplyFillToPositions(eng, &ledger, &closeOrd);
                EngineDetail::RecordFill(&ledger, closeOrd);
                changed = true;

                if (eng->Mode == TradingMode::Sim)
                {
                    EngineDetail::PushToast(eng, tpHit ? 2 : 3,
                                            tpHit ? EngineDetail::PickLang(eng, S("止盈已触发"), S("TAKE-PROFIT TRIGGERED"))
                                                  : EngineDetail::PickLang(eng, S("止损已触发"), S("STOP-LOSS TRIGGERED")),
                                            p.InstId);
                }
            }
        }

        EngineDetail::RefreshLedgerValuation(eng, &ledger);
        EngineDetail::PushEquityPoint(&ledger, ledger.TotalEquityUsdt, ledger.InitialEquityUsdt);

        if (changed) SaveEngineState(eng);
    }
} // namespace Trade
