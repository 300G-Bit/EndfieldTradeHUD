#include "engine/engine_internal.h"
#include <cmath>

namespace Trade
{
    using EngineDetail::ComputeBookWalkFillPrice;
    using EngineDetail::ContraTopPrice;
    using EngineDetail::FloorQtyToLot;
    using EngineDetail::IsMarketableLimit;
    using EngineDetail::ValidateReduceOnlyAndHoldings;
    using EngineDetail::ValidateTpSlDirectional;

    namespace
    {
        PaperOrder InitPaperOrder(u64 orderId, const SChar* instId, InstType type, OrderSide side, OrderType ordType, OrderSource source,
                                  f64 price, f64 qty, f64 lev, f64 tp, f64 sl, bool reduceOnly, u64 nowSec)
        {
            PaperOrder ord = {};
            ord.OrderId = orderId;
            SStr_Copy(ord.InstId, instId);
            ord.Type = type;
            ord.Side = side;
            ord.OrdType = ordType;
            ord.Source = source;
            ord.Price = price;
            ord.Quantity = qty;
            ord.Leverage = lev;
            ord.TpPrice = tp;
            ord.SlPrice = sl;
            ord.ReduceOnly = reduceOnly;
            ord.CreatedSec = nowSec;
            return ord;
        }
    } // namespace

    bool StageOrSubmitOrder(EngineState* eng, u32 instIdx, OrderSide side, OrderType ordType, f64 limitPrice, f64 quantity, f64 leverage,
                            f64 tpPrice, f64 slPrice, bool reduceOnly, OrderSource source, bool requireConfirm, u64 nowSec)
    {
        if (!eng) return false;
        if (eng->Mode == TradingMode::Live)
        {
            EngineDetail::PushToast(
                eng, 3, EngineDetail::PickLang(eng, S("实盘下单尚未开放"), S("LIVE EXECUTION PENDING")),
                EngineDetail::PickLang(eng, S("当前版本实盘模式仅提供账户只读视图；请切换回「模拟盘」或等待后续实盘风控接入。"),
                                       S("Live mode is currently read-only; switch to SIM mode or wait for live order routing phase.")));
            return false;
        }
        if (instIdx >= eng->InstrumentCount || !std::isfinite(quantity) || quantity <= 0.0)
        {
            EngineDetail::PushToast(eng, 4, EngineDetail::PickLang(eng, S("委托被拒绝"), S("ORDER REJECTED")),
                                    EngineDetail::PickLang(eng, S("委托数量必须大于 0。"), S("Quantity must be greater than zero.")));
            return false;
        }
        if (ordType == OrderType::Limit && (!std::isfinite(limitPrice) || limitPrice <= 0.0))
        {
            EngineDetail::PushToast(
                eng, 4, EngineDetail::PickLang(eng, S("委托被拒绝"), S("ORDER REJECTED")),
                EngineDetail::PickLang(eng, S("限价委托价格必须大于 0。"), S("Limit price must be greater than zero.")));
            return false;
        }

        const InstrumentSpec& spec = eng->Instruments[instIdx];
        const f64 tick = spec.TickSize > 0.0 ? spec.TickSize : 0.01;
        const f64 lot = spec.LotSize > 0.0 ? spec.LotSize : 0.0;
        const f64 snappedQty = lot > 0.0 ? SnapQtyToLot(quantity, lot) : quantity;
        const f64 refPx = (ordType == OrderType::Limit) ? SnapPriceToTick(limitPrice, tick) : spec.LastPrice;
        if (!std::isfinite(refPx) || refPx <= 0.0 || snappedQty <= 0.0)
        {
            EngineDetail::PushToast(eng, 4, EngineDetail::PickLang(eng, S("委托被拒绝"), S("ORDER REJECTED")),
                                    EngineDetail::PickLang(eng, S("参考价格不可用。"), S("Reference price unavailable.")));
            return false;
        }

        if (!std::isfinite(tpPrice) || !std::isfinite(slPrice) || tpPrice < 0.0 || slPrice < 0.0)
        {
            return ValidateTpSlDirectional(eng, spec.Type, side == OrderSide::Buy, spec.Type == InstType::Spot && side == OrderSide::Sell,
                                           reduceOnly, refPx, refPx, tpPrice, slPrice);
        }
        const f64 cleanTp = tpPrice > 0.0 ? SnapPriceToTick(tpPrice, tick) : 0.0;
        const f64 cleanSl = slPrice > 0.0 ? SnapPriceToTick(slPrice, tick) : 0.0;

        const bool marketableLimit = (ordType == OrderType::Limit) && IsMarketableLimit(eng, instIdx, side, refPx);
        const bool immediateExec = (ordType == OrderType::Market) || marketableLimit;
        f64 minRef = refPx;
        f64 maxRef = refPx;
        if (immediateExec)
        {
            const f64 estFillPx = ComputeBookWalkFillPrice(eng, instIdx, side, snappedQty, ordType == OrderType::Limit ? refPx : 0.0);
            const f64 mktPx = spec.LastPrice > 0.0 ? spec.LastPrice : estFillPx;
            minRef = EngineDetail::Min64(estFillPx, mktPx);
            maxRef = EngineDetail::Max64(estFillPx, mktPx);
        }
        if (!ValidateTpSlDirectional(eng, spec.Type, side == OrderSide::Buy, spec.Type == InstType::Spot && side == OrderSide::Sell,
                                     reduceOnly, minRef, maxRef, cleanTp, cleanSl))
        {
            return false;
        }

        const PaperLedger& ledger = ActiveLedger(eng);
        if (!ValidateReduceOnlyAndHoldings(eng, ledger, spec, side, ordType, snappedQty, reduceOnly)) return false;

        if (!EngineDetail::HasPositionSlotForOrder(ledger, spec.InstId, spec.Type, side, reduceOnly, true))
        {
            EngineDetail::PushToast(
                eng, 4, EngineDetail::PickLang(eng, S("持仓数量已达上限"), S("POSITION LIMIT REACHED")),
                EngineDetail::PickLang(eng, S("最多同时持有 24 个模拟仓位，请先平仓或撤销其他新标的挂单。"),
                                       S("Maximum 24 concurrent positions reached; close a position or cancel orders first.")));
            return false;
        }

        const f64 lev = (spec.Type == InstType::Spot || !std::isfinite(leverage)) ? 1.0 : EngineDetail::Max64(1.0, leverage);
        const f64 notional = refPx * snappedQty;
        const f64 estMargin = notional / lev;
        const f64 feeRate = EngineDetail::LookupFeeRate(eng, spec.Type, !immediateExec);
        const f64 estFee = notional * feeRate;

        f64 reqCash = 0.0;
        if (immediateExec)
        {
            reqCash =
                EngineDetail::ComputeImmediateCashNeeded(ledger, spec.Type, spec.InstId, side, refPx, snappedQty, lev, estFee, reduceOnly);
        }
        else
        {
            PaperOrder probe =
                InitPaperOrder(0, spec.InstId, spec.Type, side, ordType, source, refPx, snappedQty, lev, cleanTp, cleanSl, reduceOnly, 0);
            reqCash = EngineDetail::ComputeRestingOrderLock(eng, ledger, probe);
        }

        if (reqCash > ledger.CashUsdt + 1e-4)
        {
            EngineDetail::PushToast(eng, 4, EngineDetail::PickLang(eng, S("模拟保证金不足"), S("INSUFFICIENT SIM MARGIN")),
                                    EngineDetail::PickLang(eng, S("可用模拟 USDT 低于所需保证金与手续费之和。"),
                                                           S("Available simulated USDT is below required margin + fee.")));
            return false;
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
            c.Quantity = snappedQty;
            c.Leverage = lev;
            c.TpPrice = cleanTp;
            c.SlPrice = cleanSl;
            c.ReduceOnly = reduceOnly;
            c.EstNotional = notional;
            c.EstMargin = estMargin;
            c.EstFee = estFee;
            return true;
        }

        return ExecuteOrderNow(eng, instIdx, side, ordType, refPx, snappedQty, lev, cleanTp, cleanSl, reduceOnly, source, nowSec);
    }

    bool ExecuteOrderNow(EngineState* eng, u32 instIdx, OrderSide side, OrderType ordType, f64 limitPrice, f64 quantity, f64 leverage,
                         f64 tpPrice, f64 slPrice, bool reduceOnly, OrderSource source, u64 nowSec)
    {
        if (!eng) return false;
        if (eng->Mode == TradingMode::Live)
        {
            EngineDetail::PushToast(
                eng, 3, EngineDetail::PickLang(eng, S("实盘下单尚未开放"), S("LIVE EXECUTION PENDING")),
                EngineDetail::PickLang(eng, S("当前版本实盘模式仅提供账户只读视图；请切换回「模拟盘」进行委托操作。"),
                                       S("Live mode is currently read-only; switch to SIM mode to place simulated orders.")));
            return false;
        }
        if (instIdx >= eng->InstrumentCount || !std::isfinite(quantity) || quantity <= 0.0) return false;
        if (ordType == OrderType::Limit && (!std::isfinite(limitPrice) || limitPrice <= 0.0)) return false;

        const InstrumentSpec& spec = eng->Instruments[instIdx];
        PaperLedger& ledger = ActiveLedger(eng);
        const f64 tick = spec.TickSize > 0.0 ? spec.TickSize : 0.01;
        const f64 lot = spec.LotSize > 0.0 ? spec.LotSize : 0.0;
        f64 execQty = lot > 0.0 ? SnapQtyToLot(quantity, lot) : quantity;
        if (execQty <= 0.0) return false;

        const f64 cleanLimitPx = (ordType == OrderType::Limit) ? SnapPriceToTick(limitPrice, tick) : spec.LastPrice;
        if (!std::isfinite(cleanLimitPx) || cleanLimitPx <= 0.0) return false;

        if (!std::isfinite(tpPrice) || !std::isfinite(slPrice) || tpPrice < 0.0 || slPrice < 0.0) return false;
        const f64 cleanTp = tpPrice > 0.0 ? SnapPriceToTick(tpPrice, tick) : 0.0;
        const f64 cleanSl = slPrice > 0.0 ? SnapPriceToTick(slPrice, tick) : 0.0;

        const f64 lev = (spec.Type == InstType::Spot || !std::isfinite(leverage)) ? 1.0 : EngineDetail::Max64(1.0, leverage);
        const bool marketableLimit = (ordType == OrderType::Limit) && IsMarketableLimit(eng, instIdx, side, cleanLimitPx);

        if (!ValidateReduceOnlyAndHoldings(eng, ledger, spec, side, ordType, execQty, reduceOnly)) return false;
        if (!EngineDetail::HasPositionSlotForOrder(ledger, spec.InstId, spec.Type, side, reduceOnly,
                                                   !(ordType == OrderType::Market || marketableLimit)))
        {
            EngineDetail::PushToast(
                eng, 4, EngineDetail::PickLang(eng, S("持仓数量已达上限"), S("POSITION LIMIT REACHED")),
                EngineDetail::PickLang(eng, S("最多同时持有 24 个模拟仓位，请先平仓或撤销其他新标的挂单。"),
                                       S("Maximum 24 concurrent positions reached; close a position or cancel orders first.")));
            return false;
        }

        if (ordType == OrderType::Market || marketableLimit)
        {
            const f64 limitCap = (ordType == OrderType::Limit) ? cleanLimitPx : 0.0;
            f64 fillPx = ComputeBookWalkFillPrice(eng, instIdx, side, execQty, limitCap);
            if (!std::isfinite(fillPx) || fillPx <= 0.0) return false;

            const f64 mktPx = spec.LastPrice > 0.0 ? spec.LastPrice : fillPx;
            if (!ValidateTpSlDirectional(eng, spec.Type, side == OrderSide::Buy, spec.Type == InstType::Spot && side == OrderSide::Sell,
                                         reduceOnly, EngineDetail::Min64(fillPx, mktPx), EngineDetail::Max64(fillPx, mktPx), cleanTp,
                                         cleanSl))
            {
                return false;
            }

            const f64 feeRate = EngineDetail::LookupFeeRate(eng, spec.Type, false);
            f64 feeUsdt = fillPx * execQty * feeRate;
            f64 reqCash =
                EngineDetail::ComputeImmediateCashNeeded(ledger, spec.Type, spec.InstId, side, fillPx, execQty, lev, feeUsdt, reduceOnly);

            if (reqCash > ledger.CashUsdt + 1e-4)
            {
                // For 100% MAX Market orders where book-walk spread/slippage nudged fillPx slightly above LastPrice, trim to exact affordable lot
                bool trimmedOk = false;
                if (ordType == OrderType::Market && ledger.CashUsdt > 0.0 && mktPx > 0.0)
                {
                    const f64 refFee = mktPx * execQty * feeRate;
                    const f64 refReq = EngineDetail::ComputeImmediateCashNeeded(ledger, spec.Type, spec.InstId, side, mktPx, execQty, lev,
                                                                                refFee, reduceOnly);
                    if (refReq <= ledger.CashUsdt * 1.05 + 1e-2)
                    {
                        const f64 scale = ledger.CashUsdt / EngineDetail::Max64(1e-9, reqCash);
                        const f64 candidateQty = FloorQtyToLot(execQty * scale * 0.999999, lot);
                        if (candidateQty > 0.0)
                        {
                            const f64 candPx = ComputeBookWalkFillPrice(eng, instIdx, side, candidateQty, 0.0);
                            const f64 candFee = candPx * candidateQty * feeRate;
                            const f64 candReq = EngineDetail::ComputeImmediateCashNeeded(ledger, spec.Type, spec.InstId, side, candPx,
                                                                                         candidateQty, lev, candFee, reduceOnly);
                            if (candReq <= ledger.CashUsdt + 1e-4)
                            {
                                execQty = candidateQty;
                                fillPx = candPx;
                                feeUsdt = candFee;
                                reqCash = candReq;
                                trimmedOk = true;
                            }
                        }
                    }
                }
                if (!trimmedOk)
                {
                    EngineDetail::PushToast(
                        eng, 4, EngineDetail::PickLang(eng, S("模拟保证金不足"), S("INSUFFICIENT SIM MARGIN")),
                        EngineDetail::PickLang(eng, S("按实时盘口成交价计算的所需资金超过当前可用余额。"),
                                               S("Required margin + fee at live book execution price exceeds free cash.")));
                    return false;
                }
            }

            PaperOrder ord = InitPaperOrder(ledger.NextOrderId++, spec.InstId, spec.Type, side, ordType, source, cleanLimitPx, execQty, lev,
                                            cleanTp, cleanSl, reduceOnly, nowSec);
            ord.FilledPrice = fillPx;
            ord.FeeUsdt = feeUsdt;
            ord.Status = OrderStatus::Filled;

            EngineDetail::ApplyFillToPositions(eng, &ledger, &ord);
            EngineDetail::RecordFill(&ledger, ord);
            EngineDetail::PushEquityPoint(&ledger, ledger.TotalEquityUsdt, ledger.InitialEquityUsdt);
            SaveEngineState(eng);

            SChar msg[160];
            SChar pxBuf[32], qtyBuf[32];
            FormatPrice(pxBuf, 32, fillPx, spec.TickSize);
            FormatQty(qtyBuf, 32, ord.Quantity);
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

        if (!ValidateTpSlDirectional(eng, spec.Type, side == OrderSide::Buy, spec.Type == InstType::Spot && side == OrderSide::Sell,
                                     reduceOnly, cleanLimitPx, cleanLimitPx, cleanTp, cleanSl))
        {
            return false;
        }

        // Queue resting limit order and lock its margin + maker fee out of free CashUsdt
        if (ledger.OpenOrderCount >= MaxOrders)
        {
            EngineDetail::PushToast(
                eng, 4, EngineDetail::PickLang(eng, S("挂单队列已满"), S("ORDER QUEUE FULL")),
                EngineDetail::PickLang(eng, S("请先撤销部分历史模拟挂单。"), S("Cancel old open simulated orders first.")));
            return false;
        }

        PaperOrder ord = InitPaperOrder(ledger.NextOrderId++, spec.InstId, spec.Type, side, ordType, source, cleanLimitPx, execQty, lev,
                                        cleanTp, cleanSl, reduceOnly, nowSec);

        const f64 lockAmt = EngineDetail::ComputeRestingOrderLock(eng, ledger, ord);
        if (lockAmt > ledger.CashUsdt + 1e-4)
        {
            ledger.NextOrderId--;
            EngineDetail::PushToast(eng, 4, EngineDetail::PickLang(eng, S("可用资金不足"), S("INSUFFICIENT FREE CASH")),
                                    EngineDetail::PickLang(eng, S("请先撤销占资挂单或下调限价委托数量。"),
                                                           S("Cancel existing open orders or reduce limit size.")));
            return false;
        }
        ledger.CashUsdt = EngineDetail::Max64(0.0, ledger.CashUsdt - lockAmt);
        ord.LockedCash = lockAmt;
        ord.Status = OrderStatus::Open;
        ledger.OpenOrders[ledger.OpenOrderCount++] = ord;
        ledger.TableRevision++;
        EngineDetail::RefreshLedgerValuation(eng, &ledger);
        EngineDetail::PushEquityPoint(&ledger, ledger.TotalEquityUsdt, ledger.InitialEquityUsdt);
        SaveEngineState(eng);

        SChar msg[160];
        SChar pxBuf[32], qtyBuf[32];
        FormatPrice(pxBuf, 32, ord.Price, spec.TickSize);
        FormatQty(qtyBuf, 32, ord.Quantity);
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
        if (!eng || !std::isfinite(newLimitPrice) || newLimitPrice <= 0.0) return false;
        if (!std::isfinite(newTpPrice) || !std::isfinite(newSlPrice) || newTpPrice < 0.0 || newSlPrice < 0.0) return false;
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
            if (snappedPx <= 0.0) return false;

            const f64 oldLocked = EngineDetail::OrderLockedCash(ord);
            const f64 availAfterUnlock = ledger.CashUsdt + oldLocked;

            PaperOrder updated = ord;
            updated.Price = snappedPx;
            updated.TpPrice = snappedTp;
            updated.SlPrice = snappedSl;

            // Check whether amended limit price crosses best contra book quote -> immediate marketable limit fill
            if (instIdx >= 0 && IsMarketableLimit(eng, (u32)instIdx, updated.Side, snappedPx))
            {
                const InstrumentSpec& spec = eng->Instruments[instIdx];
                if (!ValidateReduceOnlyAndHoldings(eng, ledger, spec, updated.Side, updated.OrdType, updated.Quantity, updated.ReduceOnly,
                                                   updated.OrderId))
                {
                    return false;
                }
                if (!EngineDetail::HasPositionSlotForOrder(ledger, updated.InstId, updated.Type, updated.Side, updated.ReduceOnly, false,
                                                           updated.OrderId))
                {
                    EngineDetail::PushToast(
                        eng, 4, EngineDetail::PickLang(eng, S("持仓数量已达上限"), S("POSITION LIMIT REACHED")),
                        EngineDetail::PickLang(eng, S("最多同时持有 24 个模拟仓位。"), S("Maximum 24 concurrent positions reached.")));
                    return false;
                }

                const f64 fillPx = ComputeBookWalkFillPrice(eng, (u32)instIdx, updated.Side, updated.Quantity, snappedPx);
                const f64 mktPx = spec.LastPrice > 0.0 ? spec.LastPrice : fillPx;
                if (!ValidateTpSlDirectional(eng, updated.Type, updated.Side == OrderSide::Buy,
                                             updated.Type == InstType::Spot && updated.Side == OrderSide::Sell, updated.ReduceOnly,
                                             EngineDetail::Min64(fillPx, mktPx), EngineDetail::Max64(fillPx, mktPx), snappedTp, snappedSl))
                {
                    return false;
                }

                const f64 feeRate = EngineDetail::LookupFeeRate(eng, updated.Type, false);
                const f64 feeUsdt = fillPx * updated.Quantity * feeRate;
                const f64 reqCash =
                    EngineDetail::ComputeImmediateCashNeeded(ledger, updated.Type, updated.InstId, updated.Side, fillPx, updated.Quantity,
                                                             updated.Leverage, feeUsdt, updated.ReduceOnly);
                if (reqCash > availAfterUnlock + 1e-4)
                {
                    EngineDetail::PushToast(
                        eng, 4, EngineDetail::PickLang(eng, S("改单保证金不足"), S("AMEND MARGIN INSUFFICIENT")),
                        EngineDetail::PickLang(eng, S("可用模拟 USDT 不足以覆盖改单即时成交所需资金与手续费。"),
                                               S("Available simulated USDT is insufficient for immediate amended fill.")));
                    return false;
                }

                ledger.CashUsdt = availAfterUnlock;
                for (u32 k = i + 1; k < ledger.OpenOrderCount; k++)
                    ledger.OpenOrders[k - 1] = ledger.OpenOrders[k];
                ledger.OpenOrderCount--;

                updated.LockedCash = 0.0;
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

            if (!ValidateTpSlDirectional(eng, updated.Type, updated.Side == OrderSide::Buy,
                                         updated.Type == InstType::Spot && updated.Side == OrderSide::Sell, updated.ReduceOnly, snappedPx,
                                         snappedPx, snappedTp, snappedSl))
            {
                return false;
            }

            const f64 newLocked = EngineDetail::ComputeRestingOrderLock(eng, ledger, updated, updated.OrderId);
            if (newLocked > availAfterUnlock + 1e-4)
            {
                EngineDetail::PushToast(
                    eng, 4, EngineDetail::PickLang(eng, S("改单保证金不足"), S("AMEND MARGIN INSUFFICIENT")),
                    EngineDetail::PickLang(eng, S("可用模拟 USDT 不足以覆盖修改后的委托价格与手续费。"),
                                           S("Available simulated USDT is insufficient for amended limit price + fee.")));
                return false;
            }

            // Update resting limit order in-place, strictly conserving CashUsdt + lockedOpenOrders
            ledger.CashUsdt = EngineDetail::Max64(0.0, availAfterUnlock - newLocked);
            updated.LockedCash = newLocked;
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
            const f64 curPx = (instIdx >= 0 && eng->Instruments[instIdx].LastPrice > 0.0) ? eng->Instruments[instIdx].LastPrice
                                                                                          : (p.MarkPrice > 0.0 ? p.MarkPrice : p.AvgEntry);

            if (!std::isfinite(newTpPrice) || !std::isfinite(newSlPrice) || newTpPrice < 0.0 || newSlPrice < 0.0)
            {
                return ValidateTpSlDirectional(eng, p.Type, p.Type == InstType::Spot || p.Side == PosSide::Long, false, false, curPx, curPx,
                                               newTpPrice, newSlPrice);
            }

            const f64 snappedTp = newTpPrice > 0.0 ? SnapPriceToTick(newTpPrice, tick) : 0.0;
            const f64 snappedSl = newSlPrice > 0.0 ? SnapPriceToTick(newSlPrice, tick) : 0.0;
            if (!ValidateTpSlDirectional(eng, p.Type, p.Type == InstType::Spot || p.Side == PosSide::Long, false, false, curPx, curPx,
                                         snappedTp, snappedSl))
            {
                return false;
            }

            p.TpPrice = snappedTp;
            p.SlPrice = snappedSl;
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
        if (!eng) return false;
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
        if (!eng) return false;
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
        if (!eng) return;
        bool changed = false;
        PaperLedger& ledger = eng->SimLedger;

        // 1. Check resting open limit orders
        for (i32 i = (i32)ledger.OpenOrderCount - 1; i >= 0; i--)
        {
            if ((u32)i >= ledger.OpenOrderCount) continue;
            PaperOrder ord = ledger.OpenOrders[i];
            const i32 instIdx = FindInstrumentIndex(eng, ord.InstId);
            if (instIdx < 0) continue;

            const f64 contra = ContraTopPrice(eng, (u32)instIdx, ord.Side);
            if (contra <= 0.0) continue;

            const bool hit =
                (ord.Side == OrderSide::Buy && contra <= ord.Price + 1e-12) || (ord.Side == OrderSide::Sell && contra >= ord.Price - 1e-12);
            if (!hit) continue;

            // Remove from open orders and unlock reserved cash before validating/applying fill
            ledger.CashUsdt += EngineDetail::OrderLockedCash(ord);
            for (u32 k = (u32)i + 1; k < ledger.OpenOrderCount; k++)
                ledger.OpenOrders[k - 1] = ledger.OpenOrders[k];
            ledger.OpenOrderCount--;
            ord.LockedCash = 0.0;

            if (!EngineDetail::HasPositionSlotForOrder(ledger, ord.InstId, ord.Type, ord.Side, ord.ReduceOnly, false))
            {
                ledger.TableRevision++;
                changed = true;
                if (eng->Mode == TradingMode::Sim)
                {
                    EngineDetail::PushToast(eng, 3, EngineDetail::PickLang(eng, S("持仓已满自动撤单"), S("ORDER CANCELLED: MAX POSITIONS")),
                                            ord.InstId);
                }
                continue;
            }
            if (ord.Type == InstType::Spot && ord.Side == OrderSide::Sell && EngineDetail::HeldSpotQty(ledger, ord.InstId) <= 1e-7)
            {
                ledger.TableRevision++;
                changed = true;
                continue;
            }
            if (ord.Type == InstType::Swap && ord.ReduceOnly)
            {
                const i32 pIdx = EngineDetail::FindLedgerPositionIndex(ledger, ord.InstId, InstType::Swap);
                const PosSide reqSide = (ord.Side == OrderSide::Buy) ? PosSide::Short : PosSide::Long;
                if (pIdx < 0 || ledger.Positions[pIdx].Side != reqSide)
                {
                    ledger.TableRevision++;
                    changed = true;
                    continue;
                }
            }

            ord.FilledPrice = ord.Price;
            ord.FeeUsdt = ord.Price * ord.Quantity * EngineDetail::LookupFeeRate(eng, ord.Type, true);
            const f64 reqCash = EngineDetail::ComputeImmediateCashNeeded(ledger, ord.Type, ord.InstId, ord.Side, ord.FilledPrice,
                                                                         ord.Quantity, ord.Leverage, ord.FeeUsdt, ord.ReduceOnly);
            if (reqCash > ledger.CashUsdt + 1e-4)
            {
                ledger.TableRevision++;
                changed = true;
                if (eng->Mode == TradingMode::Sim)
                {
                    EngineDetail::PushToast(eng, 3, EngineDetail::PickLang(eng, S("资金不足挂单已撤"), S("ORDER CANCELLED: LOW MARGIN")),
                                            ord.InstId);
                }
                continue;
            }

            ord.Status = OrderStatus::Filled;
            ord.CreatedSec = nowSec;
            EngineDetail::ApplyFillToPositions(eng, &ledger, &ord);
            EngineDetail::RecordFill(&ledger, ord);
            changed = true;

            if (eng->Mode == TradingMode::Sim)
                EngineDetail::PushToast(eng, 2, EngineDetail::PickLang(eng, S("限价挂单已成交"), S("LIMIT ORDER FILLED")), ord.InstId);
        }

        // Refresh MarkPrice & EstLiqPrice before liquidation and TP/SL checks
        EngineDetail::RefreshLedgerValuation(eng, &ledger);

        // 2. Check protective TP / SL triggers (when SL sits strictly inside liquidation threshold) & Forced SWAP Liquidation
        for (i32 i = (i32)ledger.PositionCount - 1; i >= 0; i--)
        {
            if ((u32)i >= ledger.PositionCount) continue;
            const PaperPosition p = ledger.Positions[i];
            const i32 instIdx = FindInstrumentIndex(eng, p.InstId);
            if (instIdx < 0) continue;

            const InstrumentSpec& spec = eng->Instruments[instIdx];
            const f64 lastPx = spec.LastPrice;
            const f64 markPx = spec.MarkPrice > 0.0 ? spec.MarkPrice : lastPx;

            bool liqHit = false;
            if (p.Type == InstType::Swap && p.EstLiqPrice > 0.0 && markPx > 0.0)
            {
                if (p.Side == PosSide::Long && markPx <= p.EstLiqPrice) liqHit = true;
                if (p.Side == PosSide::Short && markPx >= p.EstLiqPrice) liqHit = true;
            }

            bool tpHit = false;
            bool slHit = false;
            if (lastPx > 0.0)
            {
                if (p.Type == InstType::Spot || p.Side == PosSide::Long)
                {
                    if (p.TpPrice > 0.0 && lastPx >= p.TpPrice) tpHit = true;
                    if (p.SlPrice > 0.0 && lastPx <= p.SlPrice) slHit = true;
                }
                else
                {
                    if (p.TpPrice > 0.0 && lastPx <= p.TpPrice) tpHit = true;
                    if (p.SlPrice > 0.0 && lastPx >= p.SlPrice) slHit = true;
                }
            }

            // If user placed a protective SL strictly ahead of EstLiqPrice, honor SL before liquidation on coarse tick jumps
            const bool slProtectsAheadOfLiq =
                slHit && (p.Type == InstType::Swap) &&
                ((p.Side == PosSide::Long && p.SlPrice > p.EstLiqPrice) || (p.Side == PosSide::Short && p.SlPrice < p.EstLiqPrice));

            if (liqHit && !slProtectsAheadOfLiq)
            {
                EngineDetail::LiquidateSwapPositionAt(eng, &ledger, (u32)i, markPx, spec.TickSize, nowSec);
                changed = true;
                continue;
            }

            if (tpHit || slHit)
            {
                const OrderSide closeSide = (p.Type == InstType::Spot || p.Side == PosSide::Long) ? OrderSide::Sell : OrderSide::Buy;
                f64 execPx = ComputeBookWalkFillPrice(eng, (u32)instIdx, closeSide, p.Quantity, 0.0);
                if (!std::isfinite(execPx) || execPx <= 0.0) execPx = lastPx;

                PaperOrder closeOrd = InitPaperOrder(ledger.NextOrderId++, p.InstId, p.Type, closeSide, OrderType::Market,
                                                     OrderSource::TpSl, execPx, p.Quantity, p.Leverage, 0.0, 0.0, true, nowSec);
                closeOrd.FilledPrice = execPx;
                closeOrd.FeeUsdt = execPx * p.Quantity * EngineDetail::LookupFeeRate(eng, p.Type, false);
                closeOrd.Status = OrderStatus::Filled;

                EngineDetail::ApplyFillToPositions(eng, &ledger, &closeOrd);
                if (ledger.CashUsdt < 0.0) ledger.CashUsdt = 0.0;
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
        const f64 lastSample = ledger.CurveCount > 0 ? ledger.EquityCurve[ledger.CurveCount - 1] : -1.0;
        if (changed || ledger.CurveCount == 0 || EngineDetail::Abs64(ledger.TotalEquityUsdt - lastSample) >= 0.01)
        {
            EngineDetail::PushEquityPoint(&ledger, ledger.TotalEquityUsdt, ledger.InitialEquityUsdt);
        }

        if (changed) SaveEngineState(eng);
    }
} // namespace Trade
