#include "engine/engine_internal.h"
#include <cmath>
#include <string.h>

namespace Trade
{
    namespace EngineDetail
    {
        void LiquidateSwapPositionAt(EngineState* eng, PaperLedger* ledger, u32 posIdx, f64 execPx, f64 tickSize, u64 nowSec)
        {
            if (!eng || !ledger || posIdx >= ledger->PositionCount) return;
            const PaperPosition p = ledger->Positions[posIdx];
            const f64 rawLoss = (p.Side == PosSide::Long) ? (p.AvgEntry - execPx) * p.Quantity : (execPx - p.AvgEntry) * p.Quantity;
            const f64 maxRemMargin = Max64(0.0, p.MarginUsed - Max64(0.0, rawLoss));
            const f64 takerRate = Max64(0.0, LookupFeeRate(eng, InstType::Swap, false));
            const f64 liqFee = Min64(maxRemMargin, execPx * p.Quantity * takerRate);
            const f64 refundMargin = Max64(0.0, maxRemMargin - liqFee);
            const f64 netLiqPnl = refundMargin - p.MarginUsed - p.UnamortizedOpenFee;

            ledger->CashUsdt += refundMargin;
            if (ledger->CashUsdt < 0.0) ledger->CashUsdt = 0.0;
            ledger->RealizedPnlUsdt += netLiqPnl;
            AccumulateGrossTradePnl(ledger, netLiqPnl);
            ledger->TotalFeesUsdt += liqFee;
            ledger->ClosedTrades++;

            for (u32 k = posIdx + 1; k < ledger->PositionCount; k++)
                ledger->Positions[k - 1] = ledger->Positions[k];
            ledger->PositionCount--;

            ReconcileOpenOrdersForInstrument(eng, ledger, p.InstId, InstType::Swap);

            const i32 instIdx = FindInstrumentIndex(eng, p.InstId);
            PaperOrder liqOrd = {};
            liqOrd.OrderId = ledger->NextOrderId++;
            SStr_Copy(liqOrd.InstId, p.InstId);
            liqOrd.Type = InstType::Swap;
            liqOrd.Side = (p.Side == PosSide::Long) ? OrderSide::Sell : OrderSide::Buy;
            liqOrd.OrdType = OrderType::Market;
            liqOrd.Source = OrderSource::Liquidation;
            liqOrd.Price = execPx;
            liqOrd.FilledPrice = execPx;
            liqOrd.Quantity = p.Quantity;
            liqOrd.Leverage = p.Leverage;
            liqOrd.ReduceOnly = true;
            liqOrd.FeeUsdt = liqFee;
            liqOrd.RealizedPnl = netLiqPnl;
            liqOrd.Status = OrderStatus::Filled;
            liqOrd.FilledTsMs = ResolveExecutionTsMs(eng, instIdx, nowSec);
            liqOrd.CreatedSec = (nowSec >= 1700000000ull) ? nowSec : (liqOrd.FilledTsMs / 1000ull);
            RecordFill(ledger, liqOrd);

            if (eng->Mode == TradingMode::Sim)
            {
                SChar msg[160], pxBuf[32];
                FormatPrice(pxBuf, 32, execPx, tickSize);
                if (eng->Language == UiLang::EnUS)
                    SStr_Format(msg, S("%s %s %.0fx liquidated @ %s USDT (isolated margin capped)"), p.InstId,
                                p.Side == PosSide::Long ? S("LONG") : S("SHORT"), p.Leverage, pxBuf);
                else
                    SStr_Format(msg, S("%s %s %.0fx 于标记价 %s USDT 触发强制平仓（损失上限已锁定为仓位保证金）"), p.InstId,
                                p.Side == PosSide::Long ? S("多单") : S("空单"), p.Leverage, pxBuf);
                PushToast(eng, 4, PickLang(eng, S("触发强制平仓"), S("POSITION LIQUIDATED")), msg);
            }
        }

        bool SettleSwapFundingIfDue(EngineState* eng, PaperLedger* ledger, u64 nowSec)
        {
            if (!eng || !ledger || eng->AutomationMode || nowSec < 1700000000ull) return false;

            const u64 nowMs = nowSec * 1000ull;
            constexpr u64 c_eightHoursMs = 8ull * 3600ull * 1000ull;
            bool settledAny = false;

            for (u32 i = 0; i < ledger->PositionCount; i++)
            {
                PaperPosition& p = ledger->Positions[i];
                if (p.Type != InstType::Swap || p.Quantity <= 1e-9) continue;

                const i32 instIdx = FindInstrumentIndex(eng, p.InstId);
                if (instIdx < 0) continue;

                InstrumentSpec& spec = eng->Instruments[instIdx];
                if (spec.NextFundingTimeMs == 0 || nowMs < spec.NextFundingTimeMs) continue;

                spec.NextFundingTimeMs += c_eightHoursMs;
                if (spec.NextFundingTimeMs <= nowMs)
                {
                    spec.NextFundingTimeMs = ((nowMs / c_eightHoursMs) + 1ull) * c_eightHoursMs;
                }

                if (!std::isfinite(spec.FundingRate) || Abs64(spec.FundingRate) <= 0.0) continue;

                const f64 markPx = spec.MarkPrice > 0.0 ? spec.MarkPrice : (spec.LastPrice > 0.0 ? spec.LastPrice : p.AvgEntry);
                if (!std::isfinite(markPx) || markPx <= 0.0) continue;

                const f64 posNotional = p.Quantity * markPx;
                const f64 fundingDelta = (p.Side == PosSide::Long) ? -(posNotional * spec.FundingRate) : (posNotional * spec.FundingRate);
                if (!std::isfinite(fundingDelta) || Abs64(fundingDelta) <= 1e-12) continue;

                f64 appliedDelta = fundingDelta;
                if (fundingDelta >= 0.0)
                {
                    ledger->CashUsdt += fundingDelta;
                }
                else
                {
                    const f64 charge = -fundingDelta;
                    if (ledger->CashUsdt >= charge)
                    {
                        ledger->CashUsdt -= charge;
                    }
                    else
                    {
                        const f64 fromCash = Max64(0.0, ledger->CashUsdt);
                        ledger->CashUsdt = 0.0;
                        const f64 shortfall = charge - fromCash;
                        const f64 fromMargin = Min64(Max64(0.0, p.MarginUsed), shortfall);
                        p.MarginUsed = Max64(0.0, p.MarginUsed - fromMargin);
                        appliedDelta = -(fromCash + fromMargin);
                    }
                }
                if (Abs64(appliedDelta) <= 1e-12) continue;

                ledger->RealizedPnlUsdt += appliedDelta;
                ledger->CumulativeFundingUsdt += appliedDelta;

                PaperOrder fundOrd = {};
                fundOrd.OrderId = ledger->NextOrderId++;
                SStr_Copy(fundOrd.InstId, p.InstId);
                fundOrd.Type = InstType::Swap;
                fundOrd.Side = (p.Side == PosSide::Long) ? OrderSide::Buy : OrderSide::Sell;
                fundOrd.OrdType = OrderType::Market;
                fundOrd.Source = OrderSource::Funding;
                fundOrd.Price = markPx;
                fundOrd.FilledPrice = markPx;
                fundOrd.Quantity = p.Quantity;
                fundOrd.Leverage = p.Leverage;
                fundOrd.ReduceOnly = true;
                fundOrd.FeeUsdt = 0.0;
                fundOrd.RealizedPnl = appliedDelta;
                fundOrd.Status = OrderStatus::Filled;
                fundOrd.CreatedSec = nowSec;
                fundOrd.FilledTsMs = ResolveExecutionTsMs(eng, instIdx, nowSec);
                RecordFill(ledger, fundOrd);
                settledAny = true;

                if (eng->Mode == TradingMode::Sim)
                {
                    SChar deltaBuf[32], msg[160];
                    FormatSignedUsdt(deltaBuf, 32, appliedDelta);
                    const f64 ratePct = spec.FundingRate * 100.0;
                    if (eng->Language == UiLang::EnUS)
                        SStr_Format(msg, S("%s 8h funding settled: %s USDT (rate %+.4f%%)"), p.InstId, deltaBuf, ratePct);
                    else
                        SStr_Format(msg, S("%s 8h 资金费结算: %s USDT (费率 %+.4f%%)"), p.InstId, deltaBuf, ratePct);
                    PushToast(eng, 1, PickLang(eng, S("永续资金费已结算"), S("SWAP FUNDING SETTLED")), msg);
                }
            }

            // Advance stale funding clocks across missed 8h intervals even on flat SWAP instruments
            for (u32 instIdx = 0; instIdx < eng->InstrumentCount; instIdx++)
            {
                InstrumentSpec& spec = eng->Instruments[instIdx];
                if (spec.Type != InstType::Swap || spec.NextFundingTimeMs == 0 || nowMs < spec.NextFundingTimeMs) continue;
                spec.NextFundingTimeMs += c_eightHoursMs;
                if (spec.NextFundingTimeMs <= nowMs)
                {
                    spec.NextFundingTimeMs = ((nowMs / c_eightHoursMs) + 1ull) * c_eightHoursMs;
                }
            }

            if (settledAny) RefreshLedgerValuation(eng, ledger);
            return settledAny;
        }

        bool StepPositionTriggersAndLiquidation(EngineState* eng, PaperLedger* ledger, u64 nowSec)
        {
            if (!eng || !ledger) return false;
            bool changed = false;

            for (i32 i = (i32)ledger->PositionCount - 1; i >= 0; i--)
            {
                if ((u32)i >= ledger->PositionCount) continue;
                const PaperPosition p = ledger->Positions[i];
                const i32 instIdx = FindInstrumentIndex(eng, p.InstId);
                if (instIdx < 0) continue;

                const InstrumentSpec& spec = eng->Instruments[instIdx];
                const IntraBatchEnvelope& env = eng->BatchEnvelope[instIdx];
                const f64 lastPx = spec.LastPrice;
                const f64 markPx = spec.MarkPrice > 0.0 ? spec.MarkPrice : lastPx;
                const f64 markLo = env.HasMark ? (markPx > 0.0 ? Min64(markPx, env.MinMarkPx) : env.MinMarkPx) : markPx;
                const f64 markHi = env.HasMark ? Max64(markPx, env.MaxMarkPx) : markPx;
                const f64 lastLo = env.HasPrice ? (lastPx > 0.0 ? Min64(lastPx, env.MinLastPx) : env.MinLastPx) : lastPx;
                const f64 lastHi = env.HasPrice ? Max64(lastPx, env.MaxLastPx) : lastPx;

                const f64 liqCheckPx = (p.Side == PosSide::Long) ? markLo : markHi;
                bool liqHit = false;
                if (p.Type == InstType::Swap && p.EstLiqPrice > 0.0 && liqCheckPx > 0.0)
                {
                    if (p.Side == PosSide::Long && liqCheckPx <= p.EstLiqPrice) liqHit = true;
                    if (p.Side == PosSide::Short && liqCheckPx >= p.EstLiqPrice) liqHit = true;
                }

                const bool useMarkForTpSl = (p.Type == InstType::Swap && p.TpSlBasis == TriggerPriceBasis::Mark);
                const f64 tpSlLo = useMarkForTpSl ? markLo : lastLo;
                const f64 tpSlHi = useMarkForTpSl ? markHi : lastHi;

                bool tpHit = false;
                bool slHit = false;
                if (tpSlLo > 0.0 || tpSlHi > 0.0)
                {
                    if (p.Type == InstType::Spot || p.Side == PosSide::Long)
                    {
                        if (p.TpPrice > 0.0 && tpSlHi >= p.TpPrice) tpHit = true;
                        if (p.SlPrice > 0.0 && tpSlLo > 0.0 && tpSlLo <= p.SlPrice) slHit = true;
                    }
                    else
                    {
                        if (p.TpPrice > 0.0 && tpSlLo > 0.0 && tpSlLo <= p.TpPrice) tpHit = true;
                        if (p.SlPrice > 0.0 && tpSlHi >= p.SlPrice) slHit = true;
                    }
                }

                // If user placed a protective SL strictly ahead of EstLiqPrice, honor SL before liquidation on coarse tick jumps
                const bool slProtectsAheadOfLiq =
                    slHit && (p.Type == InstType::Swap) &&
                    ((p.Side == PosSide::Long && p.SlPrice > p.EstLiqPrice) || (p.Side == PosSide::Short && p.SlPrice < p.EstLiqPrice));

                if (liqHit && !slProtectsAheadOfLiq)
                {
                    LiquidateSwapPositionAt(eng, ledger, (u32)i, markPx, spec.TickSize, nowSec);
                    changed = true;
                    continue;
                }

                if (tpHit || slHit)
                {
                    const OrderSide closeSide = (p.Type == InstType::Spot || p.Side == PosSide::Long) ? OrderSide::Sell : OrderSide::Buy;
                    const u64 fillTsMs = ResolveExecutionTsMs(eng, instIdx, nowSec);
                    BookWalkResult walk = {};
                    WalkOrderBookLiquidity(eng, (u32)instIdx, closeSide, p.Quantity, 0.0, fillTsMs, true, &walk);
                    f64 execPx = (walk.FilledQty > 1e-12 && walk.AvgFillPx > 0.0) ? walk.AvgFillPx : lastPx;
                    if (!std::isfinite(execPx) || execPx <= 0.0) execPx = markPx;

                    PaperOrder closeOrd = {};
                    closeOrd.OrderId = ledger->NextOrderId++;
                    SStr_Copy(closeOrd.InstId, p.InstId);
                    closeOrd.Type = p.Type;
                    closeOrd.Side = closeSide;
                    closeOrd.OrdType = OrderType::Market;
                    closeOrd.Source = OrderSource::TpSl;
                    closeOrd.Price = execPx;
                    closeOrd.FilledPrice = execPx;
                    closeOrd.Quantity = p.Quantity;
                    closeOrd.InitialQuantity = p.Quantity;
                    closeOrd.FilledQuantity = p.Quantity;
                    closeOrd.Leverage = p.Leverage;
                    closeOrd.ReduceOnly = true;
                    closeOrd.TpSlBasis = p.TpSlBasis;
                    closeOrd.FeeUsdt = execPx * p.Quantity * LookupFeeRate(eng, p.Type, false);
                    closeOrd.Status = OrderStatus::Filled;
                    closeOrd.FilledTsMs = fillTsMs;
                    closeOrd.CreatedSec = (nowSec >= 1700000000ull) ? nowSec : (closeOrd.FilledTsMs / 1000ull);

                    ApplyFillToPositions(eng, ledger, &closeOrd);
                    RecordFill(ledger, closeOrd);
                    changed = true;

                    if (eng->Mode == TradingMode::Sim)
                    {
                        PushToast(eng, tpHit ? 2 : 3,
                                  tpHit ? PickLang(eng, S("止盈已触发"), S("TAKE-PROFIT TRIGGERED"))
                                        : PickLang(eng, S("止损已触发"), S("STOP-LOSS TRIGGERED")),
                                  p.InstId);
                    }
                }
            }
            return changed;
        }
    } // namespace EngineDetail

    bool UpdatePositionTpSl(EngineState* eng, u64 posId, f64 newTpPrice, f64 newSlPrice, TriggerPriceBasis basis)
    {
        if (!eng || eng->Mode == TradingMode::Live) return false;
        PaperLedger& ledger = ActiveLedger(eng);
        for (u32 i = 0; i < ledger.PositionCount; i++)
        {
            PaperPosition& p = ledger.Positions[i];
            if (p.Id != posId) continue;

            const i32 instIdx = FindInstrumentIndex(eng, p.InstId);
            const f64 tick = (instIdx >= 0 && eng->Instruments[instIdx].TickSize > 0.0) ? eng->Instruments[instIdx].TickSize : 0.01;
            const TriggerPriceBasis effBasis = (p.Type == InstType::Swap) ? basis : TriggerPriceBasis::Last;
            const f64 lastPx = (instIdx >= 0 && eng->Instruments[instIdx].LastPrice > 0.0) ? eng->Instruments[instIdx].LastPrice
                                                                                           : (p.MarkPrice > 0.0 ? p.MarkPrice : p.AvgEntry);
            const f64 curPx = (effBasis == TriggerPriceBasis::Mark && p.MarkPrice > 0.0) ? p.MarkPrice : lastPx;

            if (!std::isfinite(newTpPrice) || !std::isfinite(newSlPrice) || newTpPrice < 0.0 || newSlPrice < 0.0)
            {
                return EngineDetail::ValidateTpSlDirectional(eng, p.Type, p.Type == InstType::Spot || p.Side == PosSide::Long, false, false,
                                                             curPx, curPx, newTpPrice, newSlPrice);
            }

            const f64 snappedTp = newTpPrice > 0.0 ? SnapPriceToTick(newTpPrice, tick) : 0.0;
            const f64 snappedSl = newSlPrice > 0.0 ? SnapPriceToTick(newSlPrice, tick) : 0.0;
            if (!EngineDetail::ValidateTpSlDirectional(eng, p.Type, p.Type == InstType::Spot || p.Side == PosSide::Long, false, false,
                                                       curPx, curPx, snappedTp, snappedSl))
            {
                return false;
            }

            p.TpPrice = snappedTp;
            p.SlPrice = snappedSl;
            p.TpSlBasis = effBasis;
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
                SStr_Format(msg, S("%s (%s)  TP: %s  |  SL: %s"), p.InstId, effBasis == TriggerPriceBasis::Mark ? S("MARK") : S("LAST"),
                            tpBuf, slBuf);
            else
                SStr_Format(msg, S("%s (%s)  止盈: %s  |  止损: %s"), p.InstId, effBasis == TriggerPriceBasis::Mark ? S("标记") : S("最新"),
                            tpBuf, slBuf);
            EngineDetail::PushToast(eng, 2, EngineDetail::PickLang(eng, S("持仓止盈止损已更新"), S("POSITION TP/SL UPDATED")), msg);
            return true;
        }
        return false;
    }

    f64 ComputeMaxRemovablePositionMargin(const EngineState* eng, u64 posId)
    {
        if (!eng) return 0.0;
        const PaperLedger& ledger = ActiveLedger(eng);
        for (u32 i = 0; i < ledger.PositionCount; i++)
        {
            const PaperPosition& p = ledger.Positions[i];
            if (p.Id != posId || p.Type != InstType::Swap || p.Quantity <= 1e-9) continue;
            const i32 instIdx = FindInstrumentIndex(eng, p.InstId);
            const f64 maxInstLev =
                (instIdx >= 0 && std::isfinite(eng->Instruments[instIdx].MaxLeverage) && eng->Instruments[instIdx].MaxLeverage >= 1.0)
                    ? EngineDetail::Min64(100.0, eng->Instruments[instIdx].MaxLeverage)
                    : EngineDetail::Max64(20.0, p.Leverage);
            const f64 markPx = p.MarkPrice > 0.0 ? p.MarkPrice : p.AvgEntry;
            const f64 entryNotional = p.Quantity * p.AvgEntry;
            const f64 curNotional = p.Quantity * markPx;
            const f64 curUpnl = (p.Side == PosSide::Long) ? (curNotional - entryNotional) : (entryNotional - curNotional);
            const f64 mmr = EngineDetail::LookupSwapTierMmr(EngineDetail::Max64(entryNotional, curNotional), maxInstLev);
            const f64 takerFee = EngineDetail::Max64(0.0, EngineDetail::LookupFeeRate(eng, InstType::Swap, false));
            const f64 minInit = EngineDetail::Max64(entryNotional, curNotional) / maxInstLev;
            const f64 minMaint = curNotional * (2.0 * mmr + takerFee) - EngineDetail::Min64(0.0, curUpnl);
            const f64 minReq = EngineDetail::Max64(minInit, minMaint);
            return EngineDetail::Max64(0.0, p.MarginUsed - minReq);
        }
        return 0.0;
    }

    bool AdjustIsolatedPositionMargin(EngineState* eng, u64 posId, f64 signedDeltaUsdt)
    {
        if (!eng || eng->Mode == TradingMode::Live || !std::isfinite(signedDeltaUsdt) || EngineDetail::Abs64(signedDeltaUsdt) < 1e-6)
            return false;
        PaperLedger& ledger = ActiveLedger(eng);
        for (u32 i = 0; i < ledger.PositionCount; i++)
        {
            PaperPosition& p = ledger.Positions[i];
            if (p.Id != posId || p.Type != InstType::Swap) continue;

            if (signedDeltaUsdt > 0.0)
            {
                if (signedDeltaUsdt > ledger.CashUsdt + 1e-4)
                {
                    EngineDetail::PushToast(eng, 4, EngineDetail::PickLang(eng, S("可用保证金不足"), S("INSUFFICIENT FREE CASH")),
                                            EngineDetail::PickLang(eng, S("追加逐仓保证金超过当前可用模拟 USDT 余额。"),
                                                                   S("Added margin exceeds available simulated USDT balance.")));
                    return false;
                }
                const f64 addAmt = EngineDetail::Min64(signedDeltaUsdt, ledger.CashUsdt);
                ledger.CashUsdt = EngineDetail::Max64(0.0, ledger.CashUsdt - addAmt);
                p.MarginUsed += addAmt;
            }
            else
            {
                const f64 withdraw = -signedDeltaUsdt;
                const f64 maxRemovable = ComputeMaxRemovablePositionMargin(eng, posId);
                if (withdraw > maxRemovable + 1e-4)
                {
                    EngineDetail::PushToast(eng, 4, EngineDetail::PickLang(eng, S("保证金提取超限"), S("MARGIN REDUCTION EXCEEDED")),
                                            EngineDetail::PickLang(eng, S("提取后将低于该合约维持保证金或最高杠杆约束。"),
                                                                   S("Withdrawal would breach maintenance margin or max leverage limit.")));
                    return false;
                }
                const f64 take = EngineDetail::Min64(withdraw, maxRemovable);
                p.MarginUsed = EngineDetail::Max64(0.0, p.MarginUsed - take);
                ledger.CashUsdt += take;
            }

            const f64 entryNotional = p.Quantity * p.AvgEntry;
            if (p.MarginUsed > 1e-9 && entryNotional > 1e-9)
            {
                p.Leverage = EngineDetail::Min64(100.0, EngineDetail::Max64(1.0, entryNotional / p.MarginUsed));
            }
            ledger.TableRevision++;
            EngineDetail::RefreshLedgerValuation(eng, &ledger);
            SaveEngineState(eng);

            SChar dBuf[32], msg[160];
            FormatSignedUsdt(dBuf, 32, signedDeltaUsdt);
            if (eng->Language == UiLang::EnUS)
                SStr_Format(msg, S("%s isolated margin %s USDT (new lev %.2fx)"), p.InstId, dBuf, p.Leverage);
            else
                SStr_Format(msg, S("%s 逐仓保证金调整 %s USDT（等效杠杆 %.2fx）"), p.InstId, dBuf, p.Leverage);
            EngineDetail::PushToast(eng, 2, EngineDetail::PickLang(eng, S("逐仓保证金已更新"), S("ISOLATED MARGIN UPDATED")), msg);
            return true;
        }
        return false;
    }

    bool CancelSimOrder(EngineState* eng, u64 orderId)
    {
        if (!eng || eng->Mode == TradingMode::Live) return false;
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

    u32 CancelAllSimOrders(EngineState* eng, i32 filterInstIdx)
    {
        if (!eng) return 0;
        if (eng->Mode == TradingMode::Live)
        {
            EngineDetail::PushToast(eng, 3, EngineDetail::PickLang(eng, S("实盘撤单尚未开放"), S("LIVE CANCEL DISABLED")),
                                    EngineDetail::PickLang(eng, S("当前版本实盘模式仅支持只读账户浏览，请切回模拟盘。"),
                                                           S("Live mode is strictly read-only; switch back to SIM mode.")));
            return 0;
        }

        const SChar* filterInstId = nullptr;
        if (filterInstIdx >= 0)
        {
            if ((u32)filterInstIdx >= eng->InstrumentCount) return 0;
            filterInstId = eng->Instruments[filterInstIdx].InstId;
        }

        PaperLedger& ledger = ActiveLedger(eng);
        u32 cancelled = 0;
        for (i32 i = (i32)ledger.OpenOrderCount - 1; i >= 0; i--)
        {
            const PaperOrder& ord = ledger.OpenOrders[i];
            if (filterInstId && SStr_CompareIgnoreCaseAscii(ord.InstId, filterInstId) != 0) continue;

            ledger.CashUsdt += EngineDetail::OrderLockedCash(ord);
            for (u32 k = (u32)i + 1; k < ledger.OpenOrderCount; k++)
                ledger.OpenOrders[k - 1] = ledger.OpenOrders[k];
            ledger.OpenOrderCount--;
            cancelled++;
        }

        if (cancelled > 0)
        {
            ledger.TableRevision++;
            EngineDetail::RefreshLedgerValuation(eng, &ledger);
            SaveEngineState(eng);

            SChar msg[160];
            if (eng->Language == UiLang::EnUS)
                SStr_Format(msg, S("Cancelled %u resting simulated limit order(s) and unlocked reserved cash."), cancelled);
            else
                SStr_Format(msg, S("已撤销 %u 笔模拟限价挂单并释放占用资金。"), cancelled);
            EngineDetail::PushToast(eng, 1, EngineDetail::PickLang(eng, S("批量撤单完成"), S("ALL ORDERS CANCELLED")), msg);
        }
        return cancelled;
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
                                       OrderSource::Manual, nowSec, false);
            }
        }
        return false;
    }

    bool CloseSimPositionPartial(EngineState* eng, u64 posId, f64 fraction, u64 nowSec)
    {
        if (!eng || !std::isfinite(fraction) || fraction <= 0.0) return false;
        if (fraction > 1.0) fraction = 1.0;
        if (fraction >= 0.999) return CloseSimPositionMarket(eng, posId, nowSec);

        PaperLedger& ledger = ActiveLedger(eng);
        for (u32 i = 0; i < ledger.PositionCount; i++)
        {
            const PaperPosition& p = ledger.Positions[i];
            if (p.Id != posId) continue;

            const i32 instIdx = FindInstrumentIndex(eng, p.InstId);
            if (instIdx < 0) return false;
            const InstrumentSpec& spec = eng->Instruments[instIdx];
            const f64 lot = (std::isfinite(spec.LotSize) && spec.LotSize > 0.0) ? spec.LotSize : 0.0;
            f64 closeQty = lot > 0.0 ? SnapQtyToLot(p.Quantity * fraction, lot) : (p.Quantity * fraction);
            if (closeQty <= 0.0 || closeQty >= p.Quantity || (lot > 0.0 && (p.Quantity - closeQty) < lot - 1e-12))
            {
                closeQty = p.Quantity;
            }

            const OrderSide closeSide = (p.Type == InstType::Spot || p.Side == PosSide::Long) ? OrderSide::Sell : OrderSide::Buy;
            return ExecuteOrderNow(eng, (u32)instIdx, closeSide, OrderType::Market, p.MarkPrice, closeQty, p.Leverage, 0.0, 0.0, true,
                                   OrderSource::Manual, nowSec, false);
        }
        return false;
    }

    void ComputeLedgerAnalytics(const EngineState* eng, LedgerAnalytics* outAnalytics)
    {
        if (!outAnalytics) return;
        memset(outAnalytics, 0, sizeof(LedgerAnalytics));
        if (!eng) return;

        const PaperLedger& pl = eng->SimLedger;
        outAnalytics->NetRealizedPnlUsdt = std::isfinite(pl.RealizedPnlUsdt) ? pl.RealizedPnlUsdt : 0.0;
        outAnalytics->TotalReturnPct = (pl.InitialEquityUsdt > 0.0 && std::isfinite(pl.TotalEquityUsdt))
                                           ? (((pl.TotalEquityUsdt - pl.InitialEquityUsdt) / pl.InitialEquityUsdt) * 100.0)
                                           : 0.0;
        outAnalytics->ClosedTrades = pl.ClosedTrades;
        outAnalytics->WinningTrades = pl.WinningTrades <= pl.ClosedTrades ? pl.WinningTrades : pl.ClosedTrades;
        outAnalytics->LosingTrades = outAnalytics->ClosedTrades - outAnalytics->WinningTrades;
        outAnalytics->WinRatePct =
            outAnalytics->ClosedTrades > 0 ? (((f64)outAnalytics->WinningTrades / (f64)outAnalytics->ClosedTrades) * 100.0) : 0.0;

        const f64 gp = (std::isfinite(pl.GrossProfitUsdt) && pl.GrossProfitUsdt > 0.0) ? pl.GrossProfitUsdt : 0.0;
        const f64 gl = (std::isfinite(pl.GrossLossUsdt) && pl.GrossLossUsdt > 0.0) ? pl.GrossLossUsdt : 0.0;
        outAnalytics->ProfitFactor = gl > 1e-9 ? (gp / gl) : (gp > 1e-9 ? 99.99 : 0.0);
        outAnalytics->MaxDrawdownPct = (std::isfinite(pl.MaxDrawdownPct) && pl.MaxDrawdownPct > 0.0) ? pl.MaxDrawdownPct : 0.0;
        outAnalytics->AvgWinUsdt = outAnalytics->WinningTrades > 0 ? (gp / (f64)outAnalytics->WinningTrades) : 0.0;
        outAnalytics->AvgLossUsdt = outAnalytics->LosingTrades > 0 ? (gl / (f64)outAnalytics->LosingTrades) : 0.0;
        outAnalytics->TotalFeesUsdt = (std::isfinite(pl.TotalFeesUsdt) && pl.TotalFeesUsdt >= 0.0) ? pl.TotalFeesUsdt : 0.0;
        outAnalytics->CumulativeFundingUsdt = std::isfinite(pl.CumulativeFundingUsdt) ? pl.CumulativeFundingUsdt : 0.0;

        SymbolPnlStat symStats[MaxLedgerSymbolStats] = {};
        u32 symCount = 0;
        if (pl.SymbolStatCount > 0)
        {
            symCount = pl.SymbolStatCount < MaxLedgerSymbolStats ? pl.SymbolStatCount : MaxLedgerSymbolStats;
            for (u32 i = 0; i < symCount; i++)
                symStats[i] = pl.SymbolStats[i];
        }
        else if (pl.FillCount > 0)
        {
            for (u32 i = 0; i < pl.FillCount && i < MaxFills; i++)
            {
                const PaperOrder& f = pl.FillHistory[i];
                if (!f.InstId[0]) continue;
                i32 found = -1;
                for (u32 s = 0; s < symCount; s++)
                {
                    if (SStr_CompareIgnoreCaseAscii(symStats[s].InstId, f.InstId) == 0)
                    {
                        found = (i32)s;
                        break;
                    }
                }
                if (found < 0)
                {
                    if (symCount >= MaxLedgerSymbolStats) continue;
                    found = (i32)symCount++;
                    SStr_Copy(symStats[found].InstId, f.InstId);
                }
                SymbolPnlStat& st = symStats[found];
                if (std::isfinite(f.FeeUsdt)) st.FeesUsdt += f.FeeUsdt;
                if (std::isfinite(f.RealizedPnl)) st.RealizedPnlUsdt += f.RealizedPnl;
                const bool isCloseTrade =
                    f.Source != OrderSource::Funding && (EngineDetail::Abs64(f.RealizedPnl) > 1e-9 || f.ReduceOnly ||
                                                         f.Source == OrderSource::TpSl || f.Source == OrderSource::Liquidation);
                if (isCloseTrade)
                {
                    st.TradeCount++;
                    if (f.RealizedPnl > 0.0) st.WinCount++;
                }
            }
        }

        // Sort descending by |RealizedPnlUsdt|, tie-break by TradeCount then FeesUsdt
        for (u32 i = 1; i < symCount; i++)
        {
            const SymbolPnlStat key = symStats[i];
            const f64 keyMag = EngineDetail::Abs64(key.RealizedPnlUsdt);
            u32 j = i;
            while (j > 0)
            {
                const SymbolPnlStat& prev = symStats[j - 1];
                const f64 prevMag = EngineDetail::Abs64(prev.RealizedPnlUsdt);
                const bool swapPrev =
                    (keyMag > prevMag + 1e-12) ||
                    (EngineDetail::Abs64(keyMag - prevMag) <= 1e-12 &&
                     (key.TradeCount > prev.TradeCount || (key.TradeCount == prev.TradeCount && key.FeesUsdt > prev.FeesUsdt)));
                if (!swapPrev) break;
                symStats[j] = prev;
                j--;
            }
            symStats[j] = key;
        }

        const u32 outCount = symCount < MaxAnalyticsSymbols ? symCount : MaxAnalyticsSymbols;
        outAnalytics->SymbolCount = outCount;
        for (u32 i = 0; i < outCount; i++)
        {
            outAnalytics->BySymbol[i] = symStats[i];
        }
    }
} // namespace Trade
