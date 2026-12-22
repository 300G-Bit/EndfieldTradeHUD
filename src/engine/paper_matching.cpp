#include "engine/engine_internal.h"
#include <cmath>

namespace Trade
{
    using EngineDetail::ComputeBookWalkFillPrice;
    using EngineDetail::ContraTopPrice;
    using EngineDetail::FloorQtyToLot;
    using EngineDetail::IsMarketableLimit;
    using EngineDetail::ValidateMinOrderSize;
    using EngineDetail::ValidateReduceOnlyAndHoldings;
    using EngineDetail::ValidateTpSlDirectional;

    namespace
    {
        PaperOrder InitPaperOrder(u64 orderId, const SChar* instId, InstType type, OrderSide side, OrderType ordType, OrderSource source,
                                  f64 price, f64 qty, f64 lev, f64 tp, f64 sl, bool reduceOnly, bool postOnly, u64 nowSec)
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
            ord.PostOnly = (ordType == OrderType::Limit) && postOnly;
            ord.CreatedSec = nowSec;
            return ord;
        }

        f64 ClampInstrumentLeverage(const InstrumentSpec& spec, f64 leverage)
        {
            if (spec.Type == InstType::Spot) return 1.0;
            const f64 maxLev =
                (std::isfinite(spec.MaxLeverage) && spec.MaxLeverage >= 1.0) ? EngineDetail::Min64(100.0, spec.MaxLeverage) : 20.0;
            if (!std::isfinite(leverage) || leverage < 1.0) return 1.0;
            return EngineDetail::Min64(maxLev, leverage);
        }

        void PushPostOnlyRejectToast(EngineState* eng)
        {
            EngineDetail::PushToast(
                eng, 3, EngineDetail::PickLang(eng, S("只做 Maker 委托被拒：价格穿过对手盘"), S("POST-ONLY REJECTED: CROSSES SPREAD")),
                EngineDetail::PickLang(eng, S("Post-Only 限价单不能立即吃单成交，请将委托限价移至对手盘外侧。"),
                                       S("Post-Only limit order cannot take liquidity; move limit price outside the contra book quote.")));
        }
    } // namespace

    bool StageOrSubmitOrder(EngineState* eng, u32 instIdx, OrderSide side, OrderType ordType, f64 limitPrice, f64 quantity, f64 leverage,
                            f64 tpPrice, f64 slPrice, bool reduceOnly, OrderSource source, bool requireConfirm, u64 nowSec, bool postOnly)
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

        const bool effPostOnly = (ordType == OrderType::Limit) && postOnly;
        const bool marketableLimit = (ordType == OrderType::Limit) && IsMarketableLimit(eng, instIdx, side, refPx);
        if (effPostOnly && marketableLimit)
        {
            PushPostOnlyRejectToast(eng);
            return false;
        }

        const PaperLedger& ledger = ActiveLedger(eng);
        f64 effQty = snappedQty;
        if (spec.Type == InstType::Swap && reduceOnly && ordType == OrderType::Market)
        {
            const i32 posIdx = EngineDetail::FindLedgerPositionIndex(ledger, spec.InstId, InstType::Swap);
            const PosSide reqSide = (side == OrderSide::Buy) ? PosSide::Short : PosSide::Long;
            if (posIdx >= 0 && ledger.Positions[posIdx].Side == reqSide && ledger.Positions[posIdx].Quantity > 1e-7)
            {
                effQty = EngineDetail::Min64(effQty, ledger.Positions[posIdx].Quantity);
            }
        }

        const bool immediateExec = (ordType == OrderType::Market) || marketableLimit;
        f64 estFillPx = 0.0;
        f64 minRef = refPx;
        f64 maxRef = refPx;
        if (immediateExec)
        {
            estFillPx = ComputeBookWalkFillPrice(eng, instIdx, side, effQty, ordType == OrderType::Limit ? refPx : 0.0);
            const f64 mktPx = spec.LastPrice > 0.0 ? spec.LastPrice : estFillPx;
            if (std::isfinite(estFillPx) && estFillPx > 0.0)
            {
                minRef = EngineDetail::Min64(estFillPx, mktPx);
                maxRef = EngineDetail::Max64(estFillPx, mktPx);
            }
        }
        if (!ValidateTpSlDirectional(eng, spec.Type, side == OrderSide::Buy, spec.Type == InstType::Spot && side == OrderSide::Sell,
                                     reduceOnly, minRef, maxRef, cleanTp, cleanSl))
        {
            return false;
        }

        if (!ValidateMinOrderSize(eng, ledger, spec, side, effQty, reduceOnly)) return false;
        if (!ValidateReduceOnlyAndHoldings(eng, ledger, spec, side, ordType, effQty, reduceOnly)) return false;

        if (!EngineDetail::HasPositionSlotForOrder(ledger, spec.InstId, spec.Type, side, reduceOnly, true))
        {
            EngineDetail::PushToast(
                eng, 4, EngineDetail::PickLang(eng, S("持仓数量已达上限"), S("POSITION LIMIT REACHED")),
                EngineDetail::PickLang(eng, S("最多同时持有 24 个模拟仓位，请先平仓或撤销其他新标的挂单。"),
                                       S("Maximum 24 concurrent positions reached; close a position or cancel orders first.")));
            return false;
        }

        const f64 lev = ClampInstrumentLeverage(spec, leverage);
        const f64 estExecPx = (immediateExec && std::isfinite(estFillPx) && estFillPx > 0.0) ? estFillPx : refPx;
        const f64 notional = estExecPx * effQty;
        const f64 estMargin = reduceOnly ? 0.0 : (notional / lev);
        const f64 feeRate = EngineDetail::LookupFeeRate(eng, spec.Type, !immediateExec);
        const f64 estFee = notional * feeRate;

        f64 reqCash = 0.0;
        if (immediateExec)
        {
            reqCash =
                EngineDetail::ComputeImmediateCashNeeded(ledger, spec.Type, spec.InstId, side, estExecPx, effQty, lev, estFee, reduceOnly);
        }
        else
        {
            PaperOrder probe = InitPaperOrder(0, spec.InstId, spec.Type, side, ordType, source, refPx, effQty, lev, cleanTp, cleanSl,
                                              reduceOnly, effPostOnly, 0);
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
            c.Price = (ordType == OrderType::Limit) ? refPx : estExecPx;
            c.Quantity = effQty;
            c.Leverage = lev;
            c.TpPrice = cleanTp;
            c.SlPrice = cleanSl;
            c.ReduceOnly = reduceOnly;
            c.PostOnly = effPostOnly;
            c.EstNotional = notional;
            c.EstMargin = estMargin;
            c.EstFee = estFee;
            return true;
        }

        return ExecuteOrderNow(eng, instIdx, side, ordType, refPx, effQty, lev, cleanTp, cleanSl, reduceOnly, source, nowSec, effPostOnly);
    }

    bool ExecuteOrderNow(EngineState* eng, u32 instIdx, OrderSide side, OrderType ordType, f64 limitPrice, f64 quantity, f64 leverage,
                         f64 tpPrice, f64 slPrice, bool reduceOnly, OrderSource source, u64 nowSec, bool postOnly)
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

        const f64 lev = ClampInstrumentLeverage(spec, leverage);
        const bool effPostOnly = (ordType == OrderType::Limit) && postOnly;
        const bool marketableLimit = (ordType == OrderType::Limit) && IsMarketableLimit(eng, instIdx, side, cleanLimitPx);
        if (effPostOnly && marketableLimit)
        {
            PushPostOnlyRejectToast(eng);
            return false;
        }

        if (!ValidateMinOrderSize(eng, ledger, spec, side, execQty, reduceOnly)) return false;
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
            if (spec.Type == InstType::Swap && reduceOnly && ordType == OrderType::Market)
            {
                const i32 posIdx = EngineDetail::FindLedgerPositionIndex(ledger, spec.InstId, InstType::Swap);
                const PosSide reqSide = (side == OrderSide::Buy) ? PosSide::Short : PosSide::Long;
                if (posIdx >= 0 && ledger.Positions[posIdx].Side == reqSide && ledger.Positions[posIdx].Quantity > 1e-7)
                {
                    execQty = EngineDetail::Min64(execQty, ledger.Positions[posIdx].Quantity);
                }
            }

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
                        const f64 minReq =
                            EngineDetail::Max64(lot, std::isfinite(spec.MinOrderQty) && spec.MinOrderQty > 0.0 ? spec.MinOrderQty : 0.0);
                        if (candidateQty > 0.0 && (reduceOnly || minReq <= 0.0 || candidateQty + 1e-12 >= minReq))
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

            const u64 filledTsMs = EngineDetail::ResolveExecutionTsMs(eng, (i32)instIdx, nowSec);
            const u64 effCreatedSec = (nowSec >= 1700000000ull) ? nowSec : (filledTsMs / 1000ull);
            PaperOrder ord = InitPaperOrder(ledger.NextOrderId++, spec.InstId, spec.Type, side, ordType, source, cleanLimitPx, execQty, lev,
                                            cleanTp, cleanSl, reduceOnly, false, effCreatedSec);
            ord.FilledPrice = fillPx;
            ord.FeeUsdt = feeUsdt;
            ord.Status = OrderStatus::Filled;
            ord.FilledTsMs = filledTsMs;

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

        const u64 restCreatedSec =
            (nowSec >= 1700000000ull) ? nowSec : (EngineDetail::ResolveExecutionTsMs(eng, (i32)instIdx, nowSec) / 1000ull);
        PaperOrder ord = InitPaperOrder(ledger.NextOrderId++, spec.InstId, spec.Type, side, ordType, source, cleanLimitPx, execQty, lev,
                                        cleanTp, cleanSl, reduceOnly, effPostOnly, restCreatedSec);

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
        if (!eng || eng->Mode == TradingMode::Live) return false;
        if (!std::isfinite(newLimitPrice) || newLimitPrice <= 0.0) return false;
        if (!std::isfinite(newTpPrice) || !std::isfinite(newSlPrice) || newTpPrice < 0.0 || newSlPrice < 0.0) return false;
        PaperLedger& ledger = ActiveLedger(eng);

        for (u32 i = 0; i < ledger.OpenOrderCount; i++)
        {
            PaperOrder ord = ledger.OpenOrders[i];
            if (ord.OrderId != orderId) continue;

            const i32 instIdx = FindInstrumentIndex(eng, ord.InstId);
            const u64 resolvedTsMs = EngineDetail::ResolveExecutionTsMs(eng, instIdx, nowSec);
            const u64 effNowSec = (nowSec >= 1700000000ull) ? nowSec : (resolvedTsMs / 1000ull);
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

            // Check whether amended limit price crosses best contra book quote -> PostOnly reject or immediate marketable limit fill
            if (instIdx >= 0 && IsMarketableLimit(eng, (u32)instIdx, updated.Side, snappedPx))
            {
                if (updated.PostOnly)
                {
                    PushPostOnlyRejectToast(eng);
                    return false;
                }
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
                updated.CreatedSec = effNowSec;
                updated.FilledTsMs = resolvedTsMs;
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
            if (updated.CreatedSec < 1700000000ull) updated.CreatedSec = effNowSec;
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
            ord.FilledTsMs = EngineDetail::ResolveExecutionTsMs(eng, instIdx, nowSec);
            if (ord.CreatedSec < 1700000000ull)
            {
                ord.CreatedSec = (nowSec >= 1700000000ull) ? nowSec : (ord.FilledTsMs / 1000ull);
            }
            EngineDetail::ApplyFillToPositions(eng, &ledger, &ord);
            EngineDetail::RecordFill(&ledger, ord);
            changed = true;

            if (eng->Mode == TradingMode::Sim)
                EngineDetail::PushToast(eng, 2, EngineDetail::PickLang(eng, S("限价挂单已成交"), S("LIMIT ORDER FILLED")), ord.InstId);
        }

        // Refresh MarkPrice & EstLiqPrice before 8h funding settlement, TP/SL, and forced liquidation
        EngineDetail::RefreshLedgerValuation(eng, &ledger);
        if (EngineDetail::SettleSwapFundingIfDue(eng, &ledger, nowSec)) changed = true;
        if (EngineDetail::StepPositionTriggersAndLiquidation(eng, &ledger, nowSec)) changed = true;

        EngineDetail::RefreshLedgerValuation(eng, &ledger);
        const f64 lastSample = ledger.CurveCount > 0 ? ledger.EquityCurve[ledger.CurveCount - 1] : -1.0;
        if (changed || ledger.CurveCount == 0 || EngineDetail::Abs64(ledger.TotalEquityUsdt - lastSample) >= 0.01)
        {
            EngineDetail::PushEquityPoint(&ledger, ledger.TotalEquityUsdt, ledger.InitialEquityUsdt);
        }

        if (changed) SaveEngineState(eng);
    }
} // namespace Trade
