#include "engine/engine_internal.h"
#include <cmath>

namespace Trade
{
    using EngineDetail::BookWalkResult;
    using EngineDetail::ContraTopPrice;
    using EngineDetail::FloorQtyToLot;
    using EngineDetail::IsMarketableLimit;
    using EngineDetail::ValidateMinOrderSize;
    using EngineDetail::ValidateReduceOnlyAndHoldings;
    using EngineDetail::ValidateTpSlDirectional;

    namespace
    {
        PaperOrder InitPaperOrder(u64 orderId, const SChar* instId, InstType type, OrderSide side, OrderType ordType, TimeInForce tif,
                                  OrderSource source, f64 price, f64 qty, f64 lev, f64 tp, f64 sl, TriggerPriceBasis tpSlBasis,
                                  bool reduceOnly, bool postOnly, bool isTrigger, f64 triggerPx, TriggerPriceBasis trigBasis,
                                  bool trigAbove, u64 nowSec)
        {
            PaperOrder ord = {};
            ord.OrderId = orderId;
            SStr_Copy(ord.InstId, instId);
            ord.Type = type;
            ord.Side = side;
            ord.OrdType = ordType;
            ord.Source = source;
            ord.Tif = (ordType == OrderType::Limit && !postOnly) ? tif : TimeInForce::GTC;
            ord.TriggerBasis = (type == InstType::Swap) ? trigBasis : TriggerPriceBasis::Last;
            ord.TpSlBasis = (type == InstType::Swap) ? tpSlBasis : TriggerPriceBasis::Last;
            ord.Price = price;
            ord.Quantity = qty;
            ord.InitialQuantity = qty;
            ord.TriggerPrice = isTrigger ? triggerPx : 0.0;
            ord.IsTriggerOrder = isTrigger;
            ord.TriggerAbove = trigAbove;
            ord.Leverage = lev;
            ord.TpPrice = tp;
            ord.SlPrice = sl;
            ord.ReduceOnly = reduceOnly;
            ord.PostOnly = (!isTrigger && ordType == OrderType::Limit) && postOnly;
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

        f64 BasisPriceFor(const InstrumentSpec& spec, TriggerPriceBasis basis)
        {
            return EngineDetail::MatchingBasisPriceFor(spec, basis);
        }

        bool ValidateSwapTierLeverage(EngineState* eng, const PaperLedger& ledger, const InstrumentSpec& spec, OrderSide side, f64 refPx,
                                      f64 qty, f64 lev, bool reduceOnly)
        {
            if (spec.Type != InstType::Swap || reduceOnly || refPx <= 0.0 || qty <= 0.0) return true;
            f64 totalNotional = refPx * qty;
            const i32 posIdx = EngineDetail::FindLedgerPositionIndex(ledger, spec.InstId, InstType::Swap);
            if (posIdx >= 0)
            {
                const PaperPosition& p = ledger.Positions[posIdx];
                const PosSide orderDir = (side == OrderSide::Buy) ? PosSide::Long : PosSide::Short;
                if (p.Side == orderDir) totalNotional += p.Quantity * (p.MarkPrice > 0.0 ? p.MarkPrice : p.AvgEntry);
            }
            const f64 maxInstLev = ClampInstrumentLeverage(spec, spec.MaxLeverage);
            const f64 tierMmr = EngineDetail::LookupSwapTierMmr(totalNotional, maxInstLev);
            const f64 tierMaxLev = EngineDetail::Min64(maxInstLev, 1.0 / EngineDetail::Max64(0.01, 2.0 * tierMmr));
            if (lev > tierMaxLev + 1e-6)
            {
                SChar msg[160];
                if (eng->Language == UiLang::EnUS)
                    SStr_Format(msg, S("Position notional exceeds tier limit for %.0fx (max %.1fx at this MMR tier)."), lev, tierMaxLev);
                else
                    SStr_Format(msg, S("名义仓位超出 %.0fx 分档风控上限（当前档位最高 %.1fx）。"), lev, tierMaxLev);
                EngineDetail::PushToast(eng, 4, EngineDetail::PickLang(eng, S("超出分档杠杆限制"), S("TIER LEVERAGE LIMIT")), msg);
                return false;
            }
            return true;
        }

        void PushPostOnlyRejectToast(EngineState* eng)
        {
            EngineDetail::MatchingPostOnlyRejectToast(eng);
        }

        bool CommitTakerFillSlice(EngineState* eng, PaperLedger* ledger, u32 instIdx, const PaperOrder& templateOrd, f64 sliceQty,
                                  f64 fillPx, f64 initQty, u64 nowSec, u64 filledTsMs, f64* outFeeUsdt)
        {
            return EngineDetail::MatchingCommitTakerFillSlice(eng, ledger, instIdx, templateOrd, sliceQty, fillPx, initQty, nowSec,
                                                              filledTsMs, outFeeUsdt);
        }

        void NotifyFillToast(EngineState* eng, const InstrumentSpec& spec, OrderSide side, f64 qty, f64 fillPx, const SChar* zhTag,
                             const SChar* enTag)
        {
            EngineDetail::MatchingNotifyFillToast(eng, spec, side, qty, fillPx, zhTag, enTag);
        }
    } // namespace

    namespace EngineDetail
    {
        f64 MatchingBasisPriceFor(const InstrumentSpec& spec, TriggerPriceBasis basis)
        {
            if (spec.Type == InstType::Swap && basis == TriggerPriceBasis::Mark && spec.MarkPrice > 0.0) return spec.MarkPrice;
            return spec.LastPrice > 0.0 ? spec.LastPrice : spec.MarkPrice;
        }

        void MatchingPostOnlyRejectToast(EngineState* eng)
        {
            PushToast(eng, 3, PickLang(eng, S("只做 Maker 委托被拒：价格穿过对手盘"), S("POST-ONLY REJECTED: CROSSES SPREAD")),
                      PickLang(eng, S("Post-Only 限价单不能立即吃单成交，请将委托限价移至对手盘外侧。"),
                               S("Post-Only limit order cannot take liquidity; move limit price outside the contra book quote.")));
        }

        void MatchingRemoveOpenOrderAt(PaperLedger* ledger, u32 idx)
        {
            for (u32 k = idx + 1; k < ledger->OpenOrderCount; k++)
                ledger->OpenOrders[k - 1] = ledger->OpenOrders[k];
            ledger->OpenOrderCount--;
        }

        i32 MatchingFindOpenOrderIndexById(const PaperLedger& ledger, u64 orderId)
        {
            for (u32 i = 0; i < ledger.OpenOrderCount; i++)
            {
                if (ledger.OpenOrders[i].OrderId == orderId) return (i32)i;
            }
            return -1;
        }

        bool MatchingCommitTakerFillSlice(EngineState* eng, PaperLedger* ledger, u32 instIdx, const PaperOrder& templateOrd, f64 sliceQty,
                                          f64 fillPx, f64 initQty, u64 nowSec, u64 filledTsMs, f64* outFeeUsdt)
        {
            const InstrumentSpec& spec = eng->Instruments[instIdx];
            const f64 feeRate = LookupFeeRate(eng, spec.Type, false);
            const f64 feeUsdt = fillPx * sliceQty * feeRate;
            PaperOrder slice = templateOrd;
            slice.Quantity = sliceQty;
            slice.InitialQuantity = initQty > 0.0 ? initQty : sliceQty;
            slice.FilledQuantity = sliceQty;
            slice.FilledPrice = fillPx;
            slice.FeeUsdt = feeUsdt;
            slice.LockedCash = 0.0;
            slice.Status = OrderStatus::Filled;
            slice.IsTriggerOrder = false;
            slice.FilledTsMs = filledTsMs;
            if (slice.CreatedSec < 1700000000ull) slice.CreatedSec = (nowSec >= 1700000000ull) ? nowSec : (filledTsMs / 1000ull);
            ApplyFillToPositions(eng, ledger, &slice);
            RecordFill(ledger, slice);
            if (outFeeUsdt) *outFeeUsdt = slice.FeeUsdt;
            return true;
        }

        void MatchingNotifyFillToast(EngineState* eng, const InstrumentSpec& spec, OrderSide side, f64 qty, f64 fillPx, const SChar* zhTag,
                                     const SChar* enTag)
        {
            SChar msg[160], pxBuf[32], qtyBuf[32];
            FormatPrice(pxBuf, 32, fillPx, spec.TickSize);
            FormatQty(qtyBuf, 32, qty);
            if (eng->Language == UiLang::EnUS)
                SStr_Format(msg, S("[%s] %s %s %s @ %s USDT"), enTag, side == OrderSide::Buy ? S("BUY") : S("SELL"), qtyBuf, spec.InstId,
                            pxBuf);
            else
                SStr_Format(msg, S("[%s] %s %s %s @ %s USDT"), zhTag, side == OrderSide::Buy ? S("买入") : S("卖出"), qtyBuf, spec.InstId,
                            pxBuf);
            PushToast(eng, 2, PickLang(eng, S("模拟撮合成交"), S("SIMULATED EXECUTION")), msg);
        }
    } // namespace EngineDetail

    bool StageOrSubmitOrderEx(EngineState* eng, const OrderSubmitParams& p)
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
        if (p.InstIdx >= eng->InstrumentCount || !std::isfinite(p.Quantity) || p.Quantity <= 0.0)
        {
            EngineDetail::PushToast(eng, 4, EngineDetail::PickLang(eng, S("委托被拒绝"), S("ORDER REJECTED")),
                                    EngineDetail::PickLang(eng, S("委托数量必须大于 0。"), S("Quantity must be greater than zero.")));
            return false;
        }
        if (p.OrdType == OrderType::Limit && (!std::isfinite(p.LimitPrice) || p.LimitPrice <= 0.0))
        {
            EngineDetail::PushToast(
                eng, 4, EngineDetail::PickLang(eng, S("委托被拒绝"), S("ORDER REJECTED")),
                EngineDetail::PickLang(eng, S("限价委托价格必须大于 0。"), S("Limit price must be greater than zero.")));
            return false;
        }
        if (!std::isfinite(p.TriggerPrice) || p.TriggerPrice < 0.0)
        {
            EngineDetail::PushToast(eng, 4, EngineDetail::PickLang(eng, S("触发价无效"), S("INVALID TRIGGER PRICE")),
                                    EngineDetail::PickLang(eng, S("计划委托触发价必须为非负有效数值。"),
                                                           S("Trigger price must be a non-negative finite value.")));
            return false;
        }

        const InstrumentSpec& spec = eng->Instruments[p.InstIdx];
        const f64 tick = spec.TickSize > 0.0 ? spec.TickSize : 0.01;
        const f64 lot = spec.LotSize > 0.0 ? spec.LotSize : 0.0;
        const f64 snappedQty = lot > 0.0 ? SnapQtyToLot(p.Quantity, lot) : p.Quantity;
        const f64 cleanTrigPx = p.TriggerPrice > 0.0 ? SnapPriceToTick(p.TriggerPrice, tick) : 0.0;
        const bool isTrigger = (cleanTrigPx > 0.0);
        const f64 refPx =
            (p.OrdType == OrderType::Limit) ? SnapPriceToTick(p.LimitPrice, tick) : (isTrigger ? cleanTrigPx : spec.LastPrice);
        if (!std::isfinite(refPx) || refPx <= 0.0 || snappedQty <= 0.0)
        {
            EngineDetail::PushToast(eng, 4, EngineDetail::PickLang(eng, S("委托被拒绝"), S("ORDER REJECTED")),
                                    EngineDetail::PickLang(eng, S("参考价格不可用。"), S("Reference price unavailable.")));
            return false;
        }
        if (!std::isfinite(p.TpPrice) || !std::isfinite(p.SlPrice) || p.TpPrice < 0.0 || p.SlPrice < 0.0)
        {
            return ValidateTpSlDirectional(eng, spec.Type, p.Side == OrderSide::Buy,
                                           spec.Type == InstType::Spot && p.Side == OrderSide::Sell, p.ReduceOnly, refPx, refPx, p.TpPrice,
                                           p.SlPrice);
        }

        const f64 cleanTp = p.TpPrice > 0.0 ? SnapPriceToTick(p.TpPrice, tick) : 0.0;
        const f64 cleanSl = p.SlPrice > 0.0 ? SnapPriceToTick(p.SlPrice, tick) : 0.0;
        const bool effPostOnly = !isTrigger && (p.OrdType == OrderType::Limit) && p.PostOnly;
        const TimeInForce effTif = (p.OrdType == OrderType::Limit && !effPostOnly) ? p.Tif : TimeInForce::GTC;
        const TriggerPriceBasis effTpSlBasis = (spec.Type == InstType::Swap) ? p.TpSlBasis : TriggerPriceBasis::Last;
        const TriggerPriceBasis effTrigBasis = (spec.Type == InstType::Swap) ? p.TriggerBasis : TriggerPriceBasis::Last;
        const bool marketableLimit = !isTrigger && (p.OrdType == OrderType::Limit) && IsMarketableLimit(eng, p.InstIdx, p.Side, refPx);
        if (effPostOnly && marketableLimit)
        {
            PushPostOnlyRejectToast(eng);
            return false;
        }

        const PaperLedger& ledger = ActiveLedger(eng);
        f64 effQty = snappedQty;
        if (!isTrigger && spec.Type == InstType::Swap && p.ReduceOnly && p.OrdType == OrderType::Market)
        {
            const i32 posIdx = EngineDetail::FindLedgerPositionIndex(ledger, spec.InstId, InstType::Swap);
            const PosSide reqSide = (p.Side == OrderSide::Buy) ? PosSide::Short : PosSide::Long;
            if (posIdx >= 0 && ledger.Positions[posIdx].Side == reqSide && ledger.Positions[posIdx].Quantity > 1e-7)
                effQty = EngineDetail::Min64(effQty, ledger.Positions[posIdx].Quantity);
        }

        const f64 lev = ClampInstrumentLeverage(spec, p.Leverage);
        if (!ValidateSwapTierLeverage(eng, ledger, spec, p.Side, refPx, effQty, lev, p.ReduceOnly)) return false;

        const bool immediateExec = !isTrigger && ((p.OrdType == OrderType::Market) || marketableLimit);
        f64 minRef = refPx, maxRef = refPx, estExecPx = refPx;
        if (immediateExec)
        {
            BookWalkResult probe = {};
            const u64 probeTs = EngineDetail::ResolveExecutionTsMs(eng, (i32)p.InstIdx, p.NowSec);
            EngineDetail::WalkOrderBookLiquidity(eng, p.InstIdx, p.Side, effQty, p.OrdType == OrderType::Limit ? refPx : 0.0, probeTs,
                                                 false, &probe);
            if (probe.FilledQty > 1e-12 && probe.AvgFillPx > 0.0) estExecPx = probe.AvgFillPx;
            const f64 mktPx = spec.LastPrice > 0.0 ? spec.LastPrice : estExecPx;
            minRef = EngineDetail::Min64(estExecPx, mktPx);
            maxRef = EngineDetail::Max64(estExecPx, mktPx);
        }
        if (!ValidateTpSlDirectional(eng, spec.Type, p.Side == OrderSide::Buy, spec.Type == InstType::Spot && p.Side == OrderSide::Sell,
                                     p.ReduceOnly, minRef, maxRef, cleanTp, cleanSl))
            return false;
        if (!ValidateMinOrderSize(eng, ledger, spec, p.Side, effQty, p.ReduceOnly)) return false;
        if (!ValidateReduceOnlyAndHoldings(eng, ledger, spec, p.Side, p.OrdType, effQty, p.ReduceOnly)) return false;

        if (!isTrigger && !EngineDetail::HasPositionSlotForOrder(ledger, spec.InstId, spec.Type, p.Side, p.ReduceOnly, true))
        {
            EngineDetail::PushToast(
                eng, 4, EngineDetail::PickLang(eng, S("持仓数量已达上限"), S("POSITION LIMIT REACHED")),
                EngineDetail::PickLang(eng, S("最多同时持有 24 个模拟仓位，请先平仓或撤销其他新标的挂单。"),
                                       S("Maximum 24 concurrent positions reached; close a position or cancel orders first.")));
            return false;
        }

        const f64 notional = estExecPx * effQty;
        const f64 estMargin = p.ReduceOnly ? 0.0 : (notional / lev);
        const f64 estFee = notional * EngineDetail::LookupFeeRate(eng, spec.Type, !immediateExec);

        if (!isTrigger)
        {
            f64 reqCash = 0.0;
            if (immediateExec)
                reqCash = EngineDetail::ComputeImmediateCashNeeded(ledger, spec.Type, spec.InstId, p.Side, estExecPx, effQty, lev, estFee,
                                                                   p.ReduceOnly);
            else
            {
                const PaperOrder probe =
                    InitPaperOrder(0, spec.InstId, spec.Type, p.Side, p.OrdType, effTif, p.Source, refPx, effQty, lev, cleanTp, cleanSl,
                                   effTpSlBasis, p.ReduceOnly, effPostOnly, false, 0.0, effTrigBasis, false, 0);
                reqCash = EngineDetail::ComputeRestingOrderLock(eng, ledger, probe);
            }
            if (reqCash > ledger.CashUsdt + 1e-4)
            {
                EngineDetail::PushToast(eng, 4, EngineDetail::PickLang(eng, S("模拟保证金不足"), S("INSUFFICIENT SIM MARGIN")),
                                        EngineDetail::PickLang(eng, S("可用模拟 USDT 低于所需保证金与手续费之和。"),
                                                               S("Available simulated USDT is below required margin + fee.")));
                return false;
            }
        }

        if (p.RequireConfirm)
        {
            PendingConfirmOrder& c = eng->Confirm;
            c = {};
            c.Active = true;
            SStr_Copy(c.InstId, spec.InstId);
            c.Type = spec.Type;
            c.Side = p.Side;
            c.OrdType = p.OrdType;
            c.Source = p.Source;
            c.Tif = effTif;
            c.TriggerBasis = effTrigBasis;
            c.TpSlBasis = effTpSlBasis;
            c.Price = (p.OrdType == OrderType::Limit) ? refPx : estExecPx;
            c.TriggerPrice = cleanTrigPx;
            c.IsTriggerOrder = isTrigger;
            c.Quantity = effQty;
            c.Leverage = lev;
            c.TpPrice = cleanTp;
            c.SlPrice = cleanSl;
            c.ReduceOnly = p.ReduceOnly;
            c.PostOnly = effPostOnly;
            c.EstNotional = notional;
            c.EstMargin = estMargin;
            c.EstFee = estFee;
            return true;
        }

        return ExecuteOrderNowEx(eng, p);
    }

    bool StageOrSubmitOrder(EngineState* eng, u32 instIdx, OrderSide side, OrderType ordType, f64 limitPrice, f64 quantity, f64 leverage,
                            f64 tpPrice, f64 slPrice, bool reduceOnly, OrderSource source, bool requireConfirm, u64 nowSec, bool postOnly)
    {
        if (!eng) return false;
        OrderSubmitParams p = {};
        p.InstIdx = instIdx;
        p.Side = side;
        p.OrdType = ordType;
        p.Tif = TimeInForce::GTC;
        p.LimitPrice = limitPrice;
        p.Quantity = quantity;
        p.Leverage = leverage;
        p.TpPrice = tpPrice;
        p.SlPrice = slPrice;
        p.TpSlBasis = eng->Prefs.DefaultTpSlBasis;
        p.ReduceOnly = reduceOnly;
        p.PostOnly = postOnly;
        p.Source = source;
        p.RequireConfirm = requireConfirm;
        p.NowSec = nowSec;
        return StageOrSubmitOrderEx(eng, p);
    }

    bool ExecuteOrderNowEx(EngineState* eng, const OrderSubmitParams& p)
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
        if (p.InstIdx >= eng->InstrumentCount || !std::isfinite(p.Quantity) || p.Quantity <= 0.0) return false;
        if (p.OrdType == OrderType::Limit && (!std::isfinite(p.LimitPrice) || p.LimitPrice <= 0.0)) return false;
        if (!std::isfinite(p.TriggerPrice) || p.TriggerPrice < 0.0) return false;

        const InstrumentSpec& spec = eng->Instruments[p.InstIdx];
        PaperLedger& ledger = ActiveLedger(eng);
        const f64 tick = spec.TickSize > 0.0 ? spec.TickSize : 0.01;
        const f64 lot = spec.LotSize > 0.0 ? spec.LotSize : 0.0;
        f64 execQty = lot > 0.0 ? SnapQtyToLot(p.Quantity, lot) : p.Quantity;
        if (execQty <= 0.0) return false;

        const f64 cleanTrigPx = p.TriggerPrice > 0.0 ? SnapPriceToTick(p.TriggerPrice, tick) : 0.0;
        const bool isTrigger = (cleanTrigPx > 0.0);
        const f64 cleanLimitPx = (p.OrdType == OrderType::Limit) ? SnapPriceToTick(p.LimitPrice, tick) : spec.LastPrice;
        if (!isTrigger && (!std::isfinite(cleanLimitPx) || cleanLimitPx <= 0.0)) return false;
        if (!std::isfinite(p.TpPrice) || !std::isfinite(p.SlPrice) || p.TpPrice < 0.0 || p.SlPrice < 0.0) return false;
        const f64 cleanTp = p.TpPrice > 0.0 ? SnapPriceToTick(p.TpPrice, tick) : 0.0;
        const f64 cleanSl = p.SlPrice > 0.0 ? SnapPriceToTick(p.SlPrice, tick) : 0.0;

        const f64 lev = ClampInstrumentLeverage(spec, p.Leverage);
        const bool effPostOnly = !isTrigger && (p.OrdType == OrderType::Limit) && p.PostOnly;
        const TimeInForce effTif = (p.OrdType == OrderType::Limit && !effPostOnly) ? p.Tif : TimeInForce::GTC;
        const TriggerPriceBasis effTpSlBasis = (spec.Type == InstType::Swap) ? p.TpSlBasis : TriggerPriceBasis::Last;
        const TriggerPriceBasis effTrigBasis = (spec.Type == InstType::Swap) ? p.TriggerBasis : TriggerPriceBasis::Last;
        const f64 refPx = (p.OrdType == OrderType::Limit) ? cleanLimitPx : (isTrigger ? cleanTrigPx : spec.LastPrice);

        if (!ValidateSwapTierLeverage(eng, ledger, spec, p.Side, refPx, execQty, lev, p.ReduceOnly)) return false;
        if (!ValidateMinOrderSize(eng, ledger, spec, p.Side, execQty, p.ReduceOnly)) return false;
        if (!ValidateReduceOnlyAndHoldings(eng, ledger, spec, p.Side, p.OrdType, execQty, p.ReduceOnly)) return false;

        const u64 execTsMs = EngineDetail::ResolveExecutionTsMs(eng, (i32)p.InstIdx, p.NowSec);
        const u64 depNowMs = EngineDetail::ResolveDepletionNowMs(eng, (i32)p.InstIdx, p.NowSec);
        const u64 effCreatedSec = (p.NowSec >= 1700000000ull) ? p.NowSec : (execTsMs / 1000ull);

        // Conditional Stop-Market / Stop-Limit order (queued untriggered with zero cash locked)
        if (isTrigger)
        {
            if (!ValidateTpSlDirectional(eng, spec.Type, p.Side == OrderSide::Buy, spec.Type == InstType::Spot && p.Side == OrderSide::Sell,
                                         p.ReduceOnly, refPx, refPx, cleanTp, cleanSl))
                return false;
            if (ledger.OpenOrderCount >= MaxOrders)
            {
                EngineDetail::PushToast(
                    eng, 4, EngineDetail::PickLang(eng, S("挂单队列已满"), S("ORDER QUEUE FULL")),
                    EngineDetail::PickLang(eng, S("请先撤销部分历史模拟挂单。"), S("Cancel old open simulated orders first.")));
                return false;
            }
            const f64 basisPx = BasisPriceFor(spec, effTrigBasis);
            const bool trigAbove = (cleanTrigPx >= basisPx);
            PaperOrder ord = InitPaperOrder(ledger.NextOrderId++, spec.InstId, spec.Type, p.Side, p.OrdType, effTif, p.Source,
                                            (p.OrdType == OrderType::Limit) ? cleanLimitPx : cleanTrigPx, execQty, lev, cleanTp, cleanSl,
                                            effTpSlBasis, p.ReduceOnly, false, true, cleanTrigPx, effTrigBasis, trigAbove, effCreatedSec);
            ord.Status = OrderStatus::Open;
            ledger.OpenOrders[ledger.OpenOrderCount++] = ord;
            ledger.TableRevision++;
            SaveEngineState(eng);

            SChar msg[160], trigBuf[32], qtyBuf[32];
            FormatPrice(trigBuf, 32, cleanTrigPx, tick);
            FormatQty(qtyBuf, 32, execQty);
            if (eng->Language == UiLang::EnUS)
                SStr_Format(msg, S("[STOP] %s %s %s @ %s%s (%s)"), p.Side == OrderSide::Buy ? S("BUY") : S("SELL"), qtyBuf, spec.InstId,
                            trigAbove ? S(">=") : S("<="), trigBuf, effTrigBasis == TriggerPriceBasis::Mark ? S("MARK") : S("LAST"));
            else
                SStr_Format(msg, S("[计划委托] %s %s %s 触发 %s%s (%s)"), p.Side == OrderSide::Buy ? S("买入") : S("卖出"), qtyBuf,
                            spec.InstId, trigAbove ? S("≥") : S("≤"), trigBuf,
                            effTrigBasis == TriggerPriceBasis::Mark ? S("标记") : S("最新"));
            EngineDetail::PushToast(eng, 1, EngineDetail::PickLang(eng, S("条件计划委托已挂单"), S("STOP ORDER QUEUED")), msg);
            return true;
        }

        // Pure Market Order (walks full contra book + realistic tail impact + commits depletion)
        if (p.OrdType == OrderType::Market)
        {
            if (!EngineDetail::HasPositionSlotForOrder(ledger, spec.InstId, spec.Type, p.Side, p.ReduceOnly, false))
            {
                EngineDetail::PushToast(
                    eng, 4, EngineDetail::PickLang(eng, S("持仓数量已达上限"), S("POSITION LIMIT REACHED")),
                    EngineDetail::PickLang(eng, S("最多同时持有 24 个模拟仓位，请先平仓或撤销其他新标的挂单。"),
                                           S("Maximum 24 concurrent positions reached; close a position or cancel orders first.")));
                return false;
            }
            if (spec.Type == InstType::Swap && p.ReduceOnly)
            {
                const i32 posIdx = EngineDetail::FindLedgerPositionIndex(ledger, spec.InstId, InstType::Swap);
                const PosSide reqSide = (p.Side == OrderSide::Buy) ? PosSide::Short : PosSide::Long;
                if (posIdx >= 0 && ledger.Positions[posIdx].Side == reqSide && ledger.Positions[posIdx].Quantity > 1e-7)
                    execQty = EngineDetail::Min64(execQty, ledger.Positions[posIdx].Quantity);
            }

            BookWalkResult probe = {};
            EngineDetail::WalkOrderBookLiquidity(eng, p.InstIdx, p.Side, execQty, 0.0, depNowMs, false, &probe);
            if (probe.FilledQty <= 1e-12 || !std::isfinite(probe.AvgFillPx) || probe.AvgFillPx <= 0.0) return false;
            f64 fillPx = probe.AvgFillPx;
            const f64 mktPx = spec.LastPrice > 0.0 ? spec.LastPrice : fillPx;
            if (!ValidateTpSlDirectional(eng, spec.Type, p.Side == OrderSide::Buy, spec.Type == InstType::Spot && p.Side == OrderSide::Sell,
                                         p.ReduceOnly, EngineDetail::Min64(fillPx, mktPx), EngineDetail::Max64(fillPx, mktPx), cleanTp,
                                         cleanSl))
                return false;

            const f64 feeRate = EngineDetail::LookupFeeRate(eng, spec.Type, false);
            f64 feeUsdt = fillPx * execQty * feeRate;
            f64 reqCash = EngineDetail::ComputeImmediateCashNeeded(ledger, spec.Type, spec.InstId, p.Side, fillPx, execQty, lev, feeUsdt,
                                                                   p.ReduceOnly);
            if (reqCash > ledger.CashUsdt + 1e-4)
            {
                bool trimmedOk = false;
                if (ledger.CashUsdt > 0.0 && mktPx > 0.0)
                {
                    const f64 refReq = EngineDetail::ComputeImmediateCashNeeded(ledger, spec.Type, spec.InstId, p.Side, mktPx, execQty, lev,
                                                                                mktPx * execQty * feeRate, p.ReduceOnly);
                    if (refReq <= ledger.CashUsdt * 1.05 + 1e-2)
                    {
                        const f64 candQty = FloorQtyToLot(execQty * (ledger.CashUsdt / EngineDetail::Max64(1e-9, reqCash)) * 0.999999, lot);
                        const f64 minReq =
                            EngineDetail::Max64(lot, std::isfinite(spec.MinOrderQty) && spec.MinOrderQty > 0.0 ? spec.MinOrderQty : 0.0);
                        if (candQty > 0.0 && (p.ReduceOnly || minReq <= 0.0 || candQty + 1e-12 >= minReq))
                        {
                            BookWalkResult candWalk = {};
                            EngineDetail::WalkOrderBookLiquidity(eng, p.InstIdx, p.Side, candQty, 0.0, depNowMs, false, &candWalk);
                            const f64 candPx = candWalk.AvgFillPx;
                            const f64 candReq = EngineDetail::ComputeImmediateCashNeeded(
                                ledger, spec.Type, spec.InstId, p.Side, candPx, candQty, lev, candPx * candQty * feeRate, p.ReduceOnly);
                            if (candPx > 0.0 && candReq <= ledger.CashUsdt + 1e-4)
                            {
                                execQty = candQty;
                                fillPx = candPx;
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

            BookWalkResult committed = {};
            EngineDetail::WalkOrderBookLiquidity(eng, p.InstIdx, p.Side, execQty, 0.0, depNowMs, true, &committed);
            if (committed.FilledQty > 1e-12 && committed.AvgFillPx > 0.0) fillPx = committed.AvgFillPx;

            PaperOrder ord = InitPaperOrder(ledger.NextOrderId++, spec.InstId, spec.Type, p.Side, p.OrdType, TimeInForce::GTC, p.Source,
                                            cleanLimitPx, execQty, lev, cleanTp, cleanSl, effTpSlBasis, p.ReduceOnly, false, false, 0.0,
                                            effTrigBasis, false, effCreatedSec);
            CommitTakerFillSlice(eng, &ledger, p.InstIdx, ord, execQty, fillPx, execQty, p.NowSec, execTsMs, nullptr);
            EngineDetail::PushEquityPoint(&ledger, ledger.TotalEquityUsdt, ledger.InitialEquityUsdt);
            SaveEngineState(eng);
            NotifyFillToast(eng, spec, p.Side, execQty, fillPx, S("模拟成交"), S("SIM FILLED"));
            return true;
        }

        // Limit Order (GTC / IOC / FOK / PostOnly) with real marketable-limit split & zero fabricated tail liquidity
        const bool crossesSpread = IsMarketableLimit(eng, p.InstIdx, p.Side, cleanLimitPx);
        if (effPostOnly && crossesSpread)
        {
            PushPostOnlyRejectToast(eng);
            return false;
        }

        BookWalkResult probe = {};
        if (!effPostOnly)
        {
            EngineDetail::WalkOrderBookLiquidity(eng, p.InstIdx, p.Side, execQty, cleanLimitPx, depNowMs, false, &probe);
        }
        f64 takerQty = (probe.FilledQty + 1e-9 >= execQty) ? execQty : FloorQtyToLot(probe.FilledQty, lot);
        if (takerQty < 1e-9) takerQty = 0.0;
        f64 remQty = (effTif == TimeInForce::GTC) ? EngineDetail::Max64(0.0, execQty - takerQty) : 0.0;
        if (lot > 0.0 && remQty < lot - 1e-12) remQty = 0.0;
        if (takerQty + remQty < execQty && takerQty == execQty) remQty = 0.0;

        if (effTif == TimeInForce::FOK && takerQty + 1e-9 < execQty)
        {
            EngineDetail::PushToast(eng, 3, EngineDetail::PickLang(eng, S("FOK 全部成交或取消已撤单"), S("FOK ORDER KILLED")),
                                    EngineDetail::PickLang(eng, S("对手盘限价内可立即成交深度不足，整笔委托已取消。"),
                                                           S("Insufficient contra liquidity within limit price; FOK order killed.")));
            return false;
        }
        if (effTif == TimeInForce::IOC && takerQty <= 1e-9)
        {
            EngineDetail::PushToast(eng, 3, EngineDetail::PickLang(eng, S("IOC 委托已自动过期"), S("IOC EXPIRED: NO LIQUIDITY")),
                                    EngineDetail::PickLang(eng, S("限价内无可立即成交深度，IOC 委托未成交已撤销。"),
                                                           S("No immediate contra liquidity within limit price; IOC order cancelled.")));
            return false;
        }
        if (!EngineDetail::HasPositionSlotForOrder(ledger, spec.InstId, spec.Type, p.Side, p.ReduceOnly, takerQty <= 1e-9))
        {
            EngineDetail::PushToast(
                eng, 4, EngineDetail::PickLang(eng, S("持仓数量已达上限"), S("POSITION LIMIT REACHED")),
                EngineDetail::PickLang(eng, S("最多同时持有 24 个模拟仓位，请先平仓或撤销其他新标的挂单。"),
                                       S("Maximum 24 concurrent positions reached; close a position or cancel orders first.")));
            return false;
        }

        const f64 refMin = (takerQty > 1e-9) ? EngineDetail::Min64(probe.AvgFillPx, spec.LastPrice) : cleanLimitPx;
        const f64 refMax = (takerQty > 1e-9) ? EngineDetail::Max64(probe.AvgFillPx, spec.LastPrice) : cleanLimitPx;
        if (!ValidateTpSlDirectional(eng, spec.Type, p.Side == OrderSide::Buy, spec.Type == InstType::Spot && p.Side == OrderSide::Sell,
                                     p.ReduceOnly, refMin, refMax, cleanTp, cleanSl))
            return false;

        if (takerQty > 1e-9)
        {
            const f64 takerFeeRate = EngineDetail::LookupFeeRate(eng, spec.Type, false);
            const f64 takerReq = EngineDetail::ComputeImmediateCashNeeded(ledger, spec.Type, spec.InstId, p.Side, probe.AvgFillPx, takerQty,
                                                                          lev, probe.AvgFillPx * takerQty * takerFeeRate, p.ReduceOnly);
            if (takerReq > ledger.CashUsdt + 1e-4)
            {
                EngineDetail::PushToast(eng, 4, EngineDetail::PickLang(eng, S("模拟保证金不足"), S("INSUFFICIENT SIM MARGIN")),
                                        EngineDetail::PickLang(eng, S("按实时盘口成交价计算的所需资金超过当前可用余额。"),
                                                               S("Required margin + fee at live book execution price exceeds free cash.")));
                return false;
            }
        }

        const u64 ordId = ledger.NextOrderId++;
        f64 avgTakerPx = 0.0;
        if (takerQty > 1e-9)
        {
            BookWalkResult committed = {};
            EngineDetail::WalkOrderBookLiquidity(eng, p.InstIdx, p.Side, takerQty, cleanLimitPx, depNowMs, true, &committed);
            avgTakerPx = (committed.AvgFillPx > 0.0) ? committed.AvgFillPx : probe.AvgFillPx;
            PaperOrder tmpl =
                InitPaperOrder(ordId, spec.InstId, spec.Type, p.Side, p.OrdType, effTif, p.Source, cleanLimitPx, takerQty, lev, cleanTp,
                               cleanSl, effTpSlBasis, p.ReduceOnly, false, false, 0.0, effTrigBasis, false, effCreatedSec);
            CommitTakerFillSlice(eng, &ledger, p.InstIdx, tmpl, takerQty, avgTakerPx, execQty, p.NowSec, execTsMs, nullptr);
        }

        if (remQty > 1e-9 && effTif == TimeInForce::GTC)
        {
            if (ledger.OpenOrderCount >= MaxOrders)
            {
                if (takerQty > 1e-9)
                {
                    EngineDetail::PushEquityPoint(&ledger, ledger.TotalEquityUsdt, ledger.InitialEquityUsdt);
                    SaveEngineState(eng);
                    return true;
                }
                ledger.NextOrderId--;
                EngineDetail::PushToast(
                    eng, 4, EngineDetail::PickLang(eng, S("挂单队列已满"), S("ORDER QUEUE FULL")),
                    EngineDetail::PickLang(eng, S("请先撤销部分历史模拟挂单。"), S("Cancel old open simulated orders first.")));
                return false;
            }

            f64 lvlQty = 0.0;
            const f64 qAhead = EngineDetail::EstimateInitialQueueAhead(eng, p.InstIdx, p.Side, cleanLimitPx, depNowMs, &lvlQty);
            PaperOrder rest =
                InitPaperOrder(ordId, spec.InstId, spec.Type, p.Side, p.OrdType, TimeInForce::GTC, p.Source, cleanLimitPx, remQty, lev,
                               cleanTp, cleanSl, effTpSlBasis, p.ReduceOnly, effPostOnly, false, 0.0, effTrigBasis, false, effCreatedSec);
            rest.InitialQuantity = execQty;
            rest.FilledQuantity = takerQty;
            rest.FilledPrice = (takerQty > 1e-9) ? avgTakerPx : 0.0;
            rest.QueueAheadQty = qAhead;
            rest.LastObservedLevelQty = lvlQty;

            const f64 lockAmt = EngineDetail::ComputeRestingOrderLock(eng, ledger, rest);
            if (lockAmt > ledger.CashUsdt + 1e-4)
            {
                if (takerQty <= 1e-9)
                {
                    ledger.NextOrderId--;
                    EngineDetail::PushToast(eng, 4, EngineDetail::PickLang(eng, S("可用资金不足"), S("INSUFFICIENT FREE CASH")),
                                            EngineDetail::PickLang(eng, S("请先撤销占资挂单或下调限价委托数量。"),
                                                                   S("Cancel existing open orders or reduce limit size.")));
                    return false;
                }
                EngineDetail::PushToast(eng, 3, EngineDetail::PickLang(eng, S("部分成交后剩余已撤"), S("REMAINDER CANCELLED: LOW CASH")),
                                        spec.InstId);
            }
            else
            {
                ledger.CashUsdt = EngineDetail::Max64(0.0, ledger.CashUsdt - lockAmt);
                rest.LockedCash = lockAmt;
                rest.Status = OrderStatus::Open;
                ledger.OpenOrders[ledger.OpenOrderCount++] = rest;
                ledger.TableRevision++;
                if (takerQty <= 1e-9)
                {
                    SChar msg[160], pxBuf[32], qtyBuf[32];
                    FormatPrice(pxBuf, 32, rest.Price, tick);
                    FormatQty(qtyBuf, 32, rest.Quantity);
                    if (eng->Language == UiLang::EnUS)
                        SStr_Format(msg, S("[SIM RESTING] LIMIT %s %s %s @ %s"), p.Side == OrderSide::Buy ? S("BUY") : S("SELL"), qtyBuf,
                                    spec.InstId, pxBuf);
                    else
                        SStr_Format(msg, S("[模拟挂单] 限价%s %s %s @ %s"), p.Side == OrderSide::Buy ? S("买入") : S("卖出"), qtyBuf,
                                    spec.InstId, pxBuf);
                    EngineDetail::PushToast(eng, 1, EngineDetail::PickLang(eng, S("限价委托已挂单"), S("LIMIT ORDER QUEUED")), msg);
                }
                else
                {
                    NotifyFillToast(eng, spec, p.Side, takerQty, avgTakerPx, S("部分吃单·余量挂单"), S("PARTIAL TAKER · RESTING"));
                }
            }
        }
        else if (takerQty > 1e-9)
        {
            const bool iocPartial = (effTif == TimeInForce::IOC && takerQty + 1e-9 < execQty);
            NotifyFillToast(eng, spec, p.Side, takerQty, avgTakerPx, iocPartial ? S("IOC部分成交·余撤") : S("模拟成交"),
                            iocPartial ? S("IOC PARTIAL · EXPIRED") : S("SIM FILLED"));
        }

        EngineDetail::RefreshLedgerValuation(eng, &ledger);
        EngineDetail::PushEquityPoint(&ledger, ledger.TotalEquityUsdt, ledger.InitialEquityUsdt);
        SaveEngineState(eng);
        return true;
    }

    bool ExecuteOrderNow(EngineState* eng, u32 instIdx, OrderSide side, OrderType ordType, f64 limitPrice, f64 quantity, f64 leverage,
                         f64 tpPrice, f64 slPrice, bool reduceOnly, OrderSource source, u64 nowSec, bool postOnly)
    {
        if (!eng) return false;
        OrderSubmitParams p = {};
        p.InstIdx = instIdx;
        p.Side = side;
        p.OrdType = ordType;
        p.Tif = TimeInForce::GTC;
        p.LimitPrice = limitPrice;
        p.Quantity = quantity;
        p.Leverage = leverage;
        p.TpPrice = tpPrice;
        p.SlPrice = slPrice;
        p.TpSlBasis = eng->Prefs.DefaultTpSlBasis;
        p.ReduceOnly = reduceOnly;
        p.PostOnly = postOnly;
        p.Source = source;
        p.NowSec = nowSec;
        return ExecuteOrderNowEx(eng, p);
    }
} // namespace Trade
