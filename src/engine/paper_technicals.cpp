#include "engine/engine_internal.h"
#include <cmath>
#include <time.h>

namespace Trade
{
    namespace
    {
        f64 RoundToStep(f64 val, f64 step)
        {
            if (step < 1.0)
            {
                const f64 inv = std::round(1.0 / step);
                if (std::isfinite(inv) && inv > 0.0 && EngineDetail::Abs64(inv * step - 1.0) < 1e-6)
                {
                    return std::round(val * inv) / inv;
                }
            }
            return std::round(val / step) * step;
        }
    } // namespace

    namespace EngineDetail
    {
        u64 SeedAnchorEpochMs(const EngineState* eng)
        {
            constexpr u64 c_deterministicHarnessMs = 1796894400000ull;
            if (eng && eng->AutomationMode) return c_deterministicHarnessMs;
            const time_t nowSec = ::time(nullptr);
            if (nowSec > 1700000000) return (u64)nowSec * 1000ull;
            return c_deterministicHarnessMs;
        }

        void PopulateSeedTelemetry(const EngineState* eng, InstrumentSpec& s, f64 fundingHint)
        {
            if (!std::isfinite(s.LastPrice) || s.LastPrice <= 0.0) s.LastPrice = 100.0;
            const u64 anchorMs = SeedAnchorEpochMs(eng);
            constexpr u64 c_eightHoursMs = 8ull * 3600ull * 1000ull;
            s.Open24h = s.LastPrice / Max64(0.1, 1.0 + s.Change24hPct / 100.0);
            s.High24h = Max64(s.LastPrice, s.Open24h) * 1.024;
            s.Low24h = Min64(s.LastPrice, s.Open24h) * 0.968;
            s.MarkPrice = s.Type == InstType::Swap ? (s.LastPrice * 0.99992) : s.LastPrice;
            s.IndexPrice = s.Type == InstType::Swap ? (s.LastPrice * 0.99975) : s.LastPrice;
            s.VolBase24h = s.VolUsd24h / s.LastPrice;
            s.FundingRate = s.Type == InstType::Swap ? fundingHint : 0.0;
            s.NextFundingRate = s.Type == InstType::Swap ? (fundingHint * 0.90 + 0.000018) : 0.0;
            s.NextFundingTimeMs = s.Type == InstType::Swap ? (((anchorMs / c_eightHoursMs) + 1ull) * c_eightHoursMs) : 0ull;
            s.OpenInterestUsd = s.Type == InstType::Swap ? (s.VolUsd24h * 0.42) : 0.0;
            s.OpenInterestBase = s.Type == InstType::Swap ? (s.OpenInterestUsd / s.LastPrice) : 0.0;
        }

        void SeedCandlesForInstrument(EngineState* eng, u32 idx, f64 anchorPrice)
        {
            constexpr u32 count = 360;
            eng->CandleCounts[idx] = count;
            eng->CandleHistoryLoading[idx] = false;
            eng->CandleHistoryExhausted[idx] = false;

            u32 rng = 0x9E3779B9u ^ (idx * 2654435761u + 17u);
            auto nextRand = [&]() -> f64
            {
                rng ^= rng << 13;
                rng ^= rng >> 17;
                rng ^= rng << 5;
                return (f64)(rng & 0xFFFFu) / 65535.0;
            };

            SArenaTemp scratch = SArena_BeginScratch();
            f64* closes = SArena_PushArrayRaw<f64>(scratch.Arena, count);

            // Generate 360 bars backwards so bar[count - 1].Close lands near anchorPrice
            closes[count - 1] = anchorPrice;
            const f64 volStep = anchorPrice * 0.0036;
            for (i32 i = (i32)count - 2; i >= 0; i--)
            {
                const f64 drift = (nextRand() - 0.493) * volStep;
                const f64 fastWave = std::sin((f64)i * 0.16 + (f64)idx) * (volStep * 0.34);
                const f64 macroWave = std::cos((f64)i * 0.042 + (f64)(idx * 2)) * (volStep * 0.28);
                closes[i] = Max64(anchorPrice * 0.38, closes[i + 1] - drift - fastWave - macroWave);
            }

            const u64 nowMs = SeedAnchorEpochMs(eng);
            const u64 barMs = BarDurationMs((i32)eng->SelectedBarIndex);
            const f64 unitVolScale = 1000.0 / Max64(1e-6, anchorPrice * 0.01);
            for (u32 i = 0; i < count; i++)
            {
                CandleBar& b = eng->Candles[idx][i];
                b.TimestampMs = nowMs - (u64)(count - 1 - i) * barMs;
                b.Open = i == 0 ? closes[0] * 0.998 : closes[i - 1];
                b.Close = closes[i];
                const f64 hiBase = Max64(b.Open, b.Close);
                const f64 loBase = Min64(b.Open, b.Close);
                const f64 wickUp = nextRand() * volStep * 0.78;
                const f64 wickDn = nextRand() * volStep * 0.78;
                b.High = hiBase + wickUp;
                b.Low = Max64(anchorPrice * 0.25, loBase - wickDn);
                const f64 impulse = 1.0 + Min64(2.2, Abs64(b.Close - b.Open) / Max64(1e-12, volStep));
                b.Volume = (45.0 + nextRand() * 240.0) * impulse * unitVolScale;
            }

            SArena_EndScratch(scratch);
            RecomputeTechnicals(eng, idx);
            SynthesizeOrderBookFromPrice(eng, idx);

            // Seed 12 realistic initial public tape trades (oldest -> newest so RecentTrades[idx][0] is newest)
            eng->RecentTradeCounts[idx] = 0;
            const InstrumentSpec& spec = eng->Instruments[idx];
            const OrderBookSnapshot& book = eng->Books[idx];
            const f64 tick = (std::isfinite(spec.TickSize) && spec.TickSize > 0.0) ? spec.TickSize : 0.01;
            const f64 lot = (std::isfinite(spec.LotSize) && spec.LotSize > 0.0) ? spec.LotSize : 0.001;
            const f64 minQty = Max64(lot, std::isfinite(spec.MinOrderQty) && spec.MinOrderQty > 0.0 ? spec.MinOrderQty : lot);
            const f64 baseUnit = Max64(minQty, 950.0 / Max64(1e-8, anchorPrice));
            for (u32 k = 0; k < 12; k++)
            {
                const OrderSide tSide = (nextRand() >= 0.46) ? OrderSide::Buy : OrderSide::Sell;
                const f64 refQuote = (tSide == OrderSide::Buy && book.AskCount > 0)
                                         ? book.Asks[0].Price
                                         : ((tSide == OrderSide::Sell && book.BidCount > 0) ? book.Bids[0].Price : anchorPrice);
                const f64 jitter = (nextRand() - 0.5) * 2.0 * Max64(tick, anchorPrice * 0.00022);
                const f64 px = SnapPriceToTick(Max64(tick, refQuote + jitter), tick);
                const f64 sz = Max64(minQty, SnapQtyToLot(baseUnit * (0.35 + nextRand() * 1.95), lot));
                const u64 ts = nowMs > (u64)(11 - k) * 2000ull ? (nowMs - (u64)(11 - k) * 2000ull) : nowMs;
                PushRecentMarketTrade(eng, idx, px, sz, tSide, ts);
            }
        }
    } // namespace EngineDetail

    void PushRecentMarketTrade(EngineState* eng, u32 instIdx, f64 price, f64 sizeBase, OrderSide side, u64 tsMs)
    {
        if (!eng || instIdx >= eng->InstrumentCount) return;
        if (!std::isfinite(price) || price <= 0.0 || !std::isfinite(sizeBase) || sizeBase <= 0.0) return;

        const u32 count = eng->RecentTradeCounts[instIdx];
        const u32 moveCount = count < MaxRecentTrades ? count : (MaxRecentTrades - 1);
        for (u32 i = moveCount; i > 0; i--)
        {
            eng->RecentTrades[instIdx][i] = eng->RecentTrades[instIdx][i - 1];
        }
        MarketTradeItem& head = eng->RecentTrades[instIdx][0];
        head.Price = price;
        head.Size = sizeBase;
        head.Side = side;
        head.TimestampMs = tsMs;
        if (count < MaxRecentTrades) eng->RecentTradeCounts[instIdx] = count + 1;
    }

    void RecomputeTechnicals(EngineState* eng, u32 instIdx)
    {
        if (instIdx >= eng->InstrumentCount) return;
        const u32 n = eng->CandleCounts[instIdx];
        TechnicalSnapshot& t = eng->Technicals[instIdx];
        if (n == 0)
        {
            const f64 p = eng->Instruments[instIdx].LastPrice;
            t = {p, p, 50.0, p * 0.008, p, p, p};
            return;
        }

        const CandleBar* bars = eng->Candles[instIdx];
        f64 ema9 = bars[0].Close;
        f64 ema21 = bars[0].Close;
        const f64 k9 = 2.0 / 10.0;
        const f64 k21 = 2.0 / 22.0;

        constexpr u32 c_rsiPeriod = 14;
        f64 gainSum = 0.0, lossSum = 0.0, trSum = 0.0;
        f64 avgGain = 0.0, avgLoss = 0.0, wilderAtr = 0.0;
        u32 diffCount = 0;

        const u32 lookbackStart = n > 40 ? (n - 40) : 0;
        f64 pvSum = 0.0, volSum = 0.0;
        f64 pHigh = bars[lookbackStart].High;
        f64 pLow = bars[lookbackStart].Low;

        for (u32 i = 0; i < n; i++)
        {
            const f64 c = bars[i].Close;
            if (i > 0)
            {
                ema9 = c * k9 + ema9 * (1.0 - k9);
                ema21 = c * k21 + ema21 * (1.0 - k21);

                const f64 diff = c - bars[i - 1].Close;
                const f64 gain = diff > 0.0 ? diff : 0.0;
                const f64 loss = diff < 0.0 ? -diff : 0.0;

                const f64 hl = bars[i].High - bars[i].Low;
                const f64 hc = EngineDetail::Abs64(bars[i].High - bars[i - 1].Close);
                const f64 lc = EngineDetail::Abs64(bars[i].Low - bars[i - 1].Close);
                const f64 tr = EngineDetail::Max64(hl, EngineDetail::Max64(hc, lc));

                diffCount++;
                if (diffCount <= c_rsiPeriod)
                {
                    gainSum += gain;
                    lossSum += loss;
                    trSum += tr;
                    if (diffCount == c_rsiPeriod)
                    {
                        avgGain = gainSum / (f64)c_rsiPeriod;
                        avgLoss = lossSum / (f64)c_rsiPeriod;
                        wilderAtr = trSum / (f64)c_rsiPeriod;
                    }
                }
                else
                {
                    avgGain = (avgGain * (f64)(c_rsiPeriod - 1) + gain) / (f64)c_rsiPeriod;
                    avgLoss = (avgLoss * (f64)(c_rsiPeriod - 1) + loss) / (f64)c_rsiPeriod;
                    wilderAtr = (wilderAtr * (f64)(c_rsiPeriod - 1) + tr) / (f64)c_rsiPeriod;
                }
            }
            if (i >= lookbackStart)
            {
                if (bars[i].High > pHigh) pHigh = bars[i].High;
                if (bars[i].Low < pLow) pLow = bars[i].Low;
                const f64 typ = (bars[i].High + bars[i].Low + c) / 3.0;
                pvSum += typ * bars[i].Volume;
                volSum += bars[i].Volume;
            }
        }

        if (diffCount > 0 && diffCount < c_rsiPeriod)
        {
            avgGain = gainSum / (f64)diffCount;
            avgLoss = lossSum / (f64)diffCount;
            wilderAtr = trSum / (f64)diffCount;
        }

        t.Ema9 = ema9;
        t.Ema21 = ema21;
        if (diffCount == 0 || (avgGain + avgLoss) < 1e-12)
            t.Rsi14 = 50.0;
        else
            t.Rsi14 = 100.0 * (avgGain / (avgGain + avgLoss));
        t.Atr14 = diffCount > 0 ? wilderAtr : EngineDetail::Max64(bars[n - 1].High - bars[n - 1].Low, bars[n - 1].Close * 0.006);
        t.Vwap = volSum > 1e-9 ? (pvSum / volSum) : bars[n - 1].Close;
        t.PeriodHigh = pHigh;
        t.PeriodLow = pLow;
    }

    void SynthesizeOrderBookFromPrice(EngineState* eng, u32 instIdx)
    {
        if (instIdx >= eng->InstrumentCount) return;
        const InstrumentSpec& s = eng->Instruments[instIdx];
        OrderBookSnapshot& b = eng->Books[instIdx];
        SStr_Copy(b.InstId, s.InstId);
        const f64 mid = (std::isfinite(s.LastPrice) && s.LastPrice > 0.0) ? s.LastPrice : 100.0;
        const f64 tick = (std::isfinite(s.TickSize) && s.TickSize > 0.0) ? s.TickSize : 0.01;
        const f64 lot = (std::isfinite(s.LotSize) && s.LotSize > 0.0) ? s.LotSize : 0.0;
        const f64 step = EngineDetail::Max64(tick, mid * 0.00018);

        b.AskCount = 10;
        b.BidCount = 0;
        f64 cumAsk = 0.0, cumBid = 0.0;
        const f64 unitBase = EngineDetail::Max64(0.05, 8500.0 / mid);

        for (u32 i = 0; i < 10; i++)
        {
            const f64 waveA = 0.65 + 0.55 * std::sin((f64)(i * 3 + instIdx) * 1.1);
            f64 askPx = SnapPriceToTick(mid + step * (0.5 + (f64)i), tick);
            if (i == 0 && askPx <= mid) askPx = SnapPriceToTick(mid + tick, tick);
            if (i > 0 && askPx < b.Asks[i - 1].Price + tick) askPx = SnapPriceToTick(b.Asks[i - 1].Price + tick, tick);

            f64 askSz = unitBase * EngineDetail::Max64(0.2, waveA) * (1.0 + (f64)i * 0.16);
            if (lot > 0.0) askSz = SnapQtyToLot(askSz, lot);

            b.Asks[i].Price = askPx;
            b.Asks[i].Size = askSz;
            cumAsk += askSz;
            b.Asks[i].CumSize = cumAsk;
        }

        for (u32 i = 0; i < 10; i++)
        {
            const f64 waveB = 0.72 + 0.58 * std::cos((f64)(i * 2 + instIdx) * 1.3);
            const f64 rawBid = mid - step * (0.5 + (f64)i);
            if (rawBid < tick * 0.5 && i > 0) break;

            f64 bidPx = SnapPriceToTick(EngineDetail::Max64(tick, rawBid), tick);
            if (i == 0 && bidPx >= b.Asks[0].Price) bidPx = EngineDetail::Max64(tick, SnapPriceToTick(b.Asks[0].Price - tick, tick));
            if (i > 0)
            {
                if (b.Bids[i - 1].Price <= tick) break;
                if (bidPx > b.Bids[i - 1].Price - tick) bidPx = SnapPriceToTick(b.Bids[i - 1].Price - tick, tick);
            }
            if (bidPx <= 0.0) break;

            f64 bidSz = unitBase * EngineDetail::Max64(0.2, waveB) * (1.0 + (f64)i * 0.16);
            if (lot > 0.0) bidSz = SnapQtyToLot(bidSz, lot);

            b.Bids[b.BidCount].Price = bidPx;
            b.Bids[b.BidCount].Size = bidSz;
            cumBid += bidSz;
            b.Bids[b.BidCount].CumSize = cumBid;
            b.BidCount++;
        }

        const f64 topBid = b.BidCount > 0 ? b.Bids[0].Price : mid;
        b.Spread = EngineDetail::Max64(0.0, b.Asks[0].Price - topBid);
        b.SpreadBps = mid > 0.0 ? (b.Spread / mid) * 10000.0 : 0.0;
        b.ImbalancePct = (cumBid + cumAsk) > 1e-9 ? ((cumBid - cumAsk) / (cumBid + cumAsk)) * 100.0 : 0.0;
        const u32 cc = eng->CandleCounts[instIdx];
        const u64 tipTs = cc > 0 ? eng->Candles[instIdx][cc - 1].TimestampMs : 0ull;
        b.UpdatedMs =
            eng->LiveServerEpochMs > 0
                ? eng->LiveServerEpochMs
                : (eng->LastMarketUpdateMs > 0 ? eng->LastMarketUpdateMs : (tipTs > 0 ? tipTs : EngineDetail::SeedAnchorEpochMs(eng)));
    }

    f64 SnapPriceToTick(f64 price, f64 tickSize)
    {
        if (!std::isfinite(price) || price <= 0.0) return 0.0;
        if (!std::isfinite(tickSize) || tickSize <= 0.0) return price;
        const f64 snapped = RoundToStep(price, tickSize);
        return snapped >= tickSize ? snapped : tickSize;
    }

    f64 SnapQtyToLot(f64 qty, f64 lotSize)
    {
        if (!std::isfinite(qty) || qty <= 0.0) return 0.0;
        if (!std::isfinite(lotSize) || lotSize <= 0.0) return qty;
        const f64 snapped = RoundToStep(qty, lotSize);
        return snapped >= lotSize ? snapped : lotSize;
    }

    namespace EngineDetail
    {
        f64 ContraTopPrice(const EngineState* eng, u32 instIdx, OrderSide side)
        {
            const InstrumentSpec& spec = eng->Instruments[instIdx];
            const OrderBookSnapshot& book = eng->Books[instIdx];
            if (side == OrderSide::Buy)
            {
                for (u32 i = 0; i < book.AskCount; i++)
                {
                    if (book.Asks[i].Price > 0.0 && book.Asks[i].Size > 0.0) return book.Asks[i].Price;
                }
                if (book.AskCount > 0 && book.Asks[0].Price > 0.0) return book.Asks[0].Price;
            }
            else
            {
                for (u32 i = 0; i < book.BidCount; i++)
                {
                    if (book.Bids[i].Price > 0.0 && book.Bids[i].Size > 0.0) return book.Bids[i].Price;
                }
                if (book.BidCount > 0 && book.Bids[0].Price > 0.0) return book.Bids[0].Price;
            }
            return spec.LastPrice;
        }

        bool IsMarketableLimit(const EngineState* eng, u32 instIdx, OrderSide side, f64 limitPrice)
        {
            if (!std::isfinite(limitPrice) || limitPrice <= 0.0) return false;
            const f64 contra = ContraTopPrice(eng, instIdx, side);
            if (!std::isfinite(contra) || contra <= 0.0) return false;
            return (side == OrderSide::Buy) ? (limitPrice >= contra - 1e-12) : (limitPrice <= contra + 1e-12);
        }

        f64 ComputeBookWalkFillPrice(const EngineState* eng, u32 instIdx, OrderSide side, f64 qty, f64 limitCapPx)
        {
            const InstrumentSpec& spec = eng->Instruments[instIdx];
            const OrderBookSnapshot& book = eng->Books[instIdx];
            const BookLevel* levels = (side == OrderSide::Buy) ? book.Asks : book.Bids;
            const u32 count = (side == OrderSide::Buy) ? book.AskCount : book.BidCount;

            auto applyCap = [&](f64 px) -> f64
            {
                if (limitCapPx > 0.0)
                {
                    return (side == OrderSide::Buy) ? Min64(px, limitCapPx) : Max64(px, limitCapPx);
                }
                return px;
            };

            const f64 contraFallback = ContraTopPrice(eng, instIdx, side);
            if (count == 0 || contraFallback <= 0.0) return applyCap(spec.LastPrice > 0.0 ? spec.LastPrice : limitCapPx);

            f64 remaining = qty;
            f64 cost = 0.0;
            f64 lastLvlPx = 0.0;
            u32 usedLevels = 0;

            for (u32 i = 0; i < count && remaining > 1e-9; i++)
            {
                if (levels[i].Price <= 0.0 || levels[i].Size <= 0.0) continue;
                if (limitCapPx > 0.0)
                {
                    if (side == OrderSide::Buy && levels[i].Price > limitCapPx + 1e-12) break;
                    if (side == OrderSide::Sell && levels[i].Price < limitCapPx - 1e-12) break;
                }
                const f64 take = Min64(remaining, levels[i].Size);
                cost += take * levels[i].Price;
                remaining -= take;
                lastLvlPx = levels[i].Price;
                usedLevels++;
            }

            if (usedLevels == 0) return applyCap(contraFallback);

            if (remaining > 1e-9)
            {
                const f64 slip = side == OrderSide::Buy ? 1.0005 : 0.9995;
                cost += remaining * applyCap(lastLvlPx * slip);
            }
            return qty > 1e-9 ? applyCap(cost / qty) : applyCap(lastLvlPx);
        }

        f64 FloorQtyToLot(f64 qty, f64 lotSize)
        {
            if (!std::isfinite(qty) || qty <= 0.0) return 0.0;
            if (!std::isfinite(lotSize) || lotSize <= 0.0) return qty;
            if (lotSize < 1.0)
            {
                const f64 inv = std::round(1.0 / lotSize);
                if (std::isfinite(inv) && inv > 0.0 && Abs64(inv * lotSize - 1.0) < 1e-6)
                {
                    const f64 floored = std::floor(qty * inv + 1e-9) / inv;
                    return floored >= lotSize ? floored : 0.0;
                }
            }
            const f64 floored = std::floor(qty / lotSize + 1e-9) * lotSize;
            return floored >= lotSize ? floored : 0.0;
        }

        bool ValidateTpSlDirectional(EngineState* eng, InstType instType, bool isLongDir, bool isSpotSell, bool reduceOnly, f64 minRefPx,
                                     f64 maxRefPx, f64 tpPrice, f64 slPrice)
        {
            if (!std::isfinite(tpPrice) || !std::isfinite(slPrice) || tpPrice < 0.0 || slPrice < 0.0)
            {
                PushToast(eng, 4, PickLang(eng, S("止盈止损无效"), S("INVALID TP/SL")),
                          PickLang(eng, S("止盈或止损价格必须为非负有效数值。"),
                                   S("Take-profit and stop-loss prices must be non-negative numbers.")));
                return false;
            }
            if (tpPrice <= 0.0 && slPrice <= 0.0) return true;

            if (isSpotSell)
            {
                PushToast(eng, 4, PickLang(eng, S("现货卖出不支持止盈止损"), S("TP/SL DISALLOWED ON SPOT SELL")),
                          PickLang(eng, S("卖出现货仅平减持仓，不可附带新仓止盈止损。"),
                                   S("Spot sell reduces holdings and cannot attach position TP/SL.")));
                return false;
            }
            if (reduceOnly)
            {
                PushToast(eng, 4, PickLang(eng, S("只减仓不支持止盈止损"), S("TP/SL DISALLOWED ON REDUCE-ONLY")),
                          PickLang(eng, S("只减仓委托仅用于平减仓位，不可附带新止盈止损。"),
                                   S("Reduce-only orders cannot attach new position TP/SL.")));
                return false;
            }
            (void)instType;

            if (isLongDir)
            {
                if (tpPrice > 0.0 && tpPrice <= maxRefPx + 1e-9)
                {
                    PushToast(eng, 4, PickLang(eng, S("止盈价方向无效"), S("INVALID TAKE-PROFIT")),
                              PickLang(eng, S("买入/做多止盈价必须高于委托与当前基准价格。"),
                                       S("Buy/Long take-profit must be strictly above reference price.")));
                    return false;
                }
                if (slPrice > 0.0 && slPrice >= minRefPx - 1e-9)
                {
                    PushToast(eng, 4, PickLang(eng, S("止损价方向无效"), S("INVALID STOP-LOSS")),
                              PickLang(eng, S("买入/做多止损价必须低于委托与当前基准价格。"),
                                       S("Buy/Long stop-loss must be strictly below reference price.")));
                    return false;
                }
            }
            else
            {
                if (tpPrice > 0.0 && tpPrice >= minRefPx - 1e-9)
                {
                    PushToast(eng, 4, PickLang(eng, S("止盈价方向无效"), S("INVALID TAKE-PROFIT")),
                              PickLang(eng, S("做空止盈价必须低于委托与当前基准价格。"),
                                       S("Short take-profit must be strictly below reference price.")));
                    return false;
                }
                if (slPrice > 0.0 && slPrice <= maxRefPx + 1e-9)
                {
                    PushToast(eng, 4, PickLang(eng, S("止损价方向无效"), S("INVALID STOP-LOSS")),
                              PickLang(eng, S("做空止损价必须高于委托与当前基准价格。"),
                                       S("Short stop-loss must be strictly above reference price.")));
                    return false;
                }
            }
            return true;
        }

        bool ValidateReduceOnlyAndHoldings(EngineState* eng, const PaperLedger& ledger, const InstrumentSpec& spec, OrderSide side,
                                           OrderType ordType, f64 quantity, bool reduceOnly, u64 excludeOrderId)
        {
            if (spec.Type == InstType::Spot)
            {
                if (side == OrderSide::Buy && reduceOnly)
                {
                    PushToast(eng, 4, PickLang(eng, S("委托被拒绝"), S("ORDER REJECTED")),
                              PickLang(eng, S("现货买入不支持只减仓。"), S("Spot buy orders cannot be marked reduce-only.")));
                    return false;
                }
                if (side == OrderSide::Sell)
                {
                    const f64 held = HeldSpotQty(ledger, spec.InstId);
                    const f64 reserved =
                        (ordType == OrderType::Market && reduceOnly) ? 0.0 : ReservedSpotSellQty(ledger, spec.InstId, excludeOrderId);
                    if (Max64(0.0, held - reserved) + 1e-7 < quantity)
                    {
                        PushToast(eng, 4, PickLang(eng, S("现货可用余额不足"), S("INSUFFICIENT SPOT ASSET")),
                                  PickLang(eng, S("可用现货持仓（扣除已挂卖单）低于卖出委托量。"),
                                           S("Available spot holdings (minus open sell orders) are below sell size.")));
                        return false;
                    }
                }
                return true;
            }

            if (reduceOnly)
            {
                const i32 posIdx = FindLedgerPositionIndex(ledger, spec.InstId, InstType::Swap);
                const PosSide reqExistingSide = (side == OrderSide::Buy) ? PosSide::Short : PosSide::Long;
                if (posIdx < 0 || ledger.Positions[posIdx].Side != reqExistingSide)
                {
                    PushToast(eng, 4, PickLang(eng, S("无可减仓位"), S("NO REDUCIBLE POSITION")),
                              PickLang(eng, S("当前无反向永续持仓可供只减仓委托平减。"),
                                       S("No opposite swap position exists for a reduce-only order.")));
                    return false;
                }
                const f64 posQty = ledger.Positions[posIdx].Quantity;
                const f64 reservedRo =
                    (ordType == OrderType::Market) ? 0.0 : ReservedSwapReduceOnlyQty(ledger, spec.InstId, side, excludeOrderId);
                if ((ordType == OrderType::Limit && Max64(0.0, posQty - reservedRo) + 1e-7 < quantity) ||
                    (ordType == OrderType::Market && posQty <= 1e-7))
                {
                    PushToast(eng, 4, PickLang(eng, S("只减仓数量超限"), S("REDUCE-ONLY SIZE EXCEEDED")),
                              PickLang(eng, S("只减仓委托数量超过当前可平持仓余额（已扣除同向只减仓挂单）。"),
                                       S("Reduce-only quantity exceeds remaining reducible position size.")));
                    return false;
                }
            }
            return true;
        }

        bool ValidateMinOrderSize(EngineState* eng, const PaperLedger& ledger, const InstrumentSpec& spec, OrderSide side, f64 snappedQty,
                                  bool reduceOnly)
        {
            const f64 lot = (std::isfinite(spec.LotSize) && spec.LotSize > 0.0) ? spec.LotSize : 0.0;
            const f64 minOrd = (std::isfinite(spec.MinOrderQty) && spec.MinOrderQty > 0.0) ? spec.MinOrderQty : 0.0;
            const f64 minReq = Max64(lot, minOrd);
            if (minReq <= 0.0 || snappedQty + 1e-12 >= minReq) return true;

            // Allow closing/reducing positions even when remaining position size is below MinOrderQty
            if (reduceOnly) return true;
            if (spec.Type == InstType::Spot && side == OrderSide::Sell)
            {
                const f64 held = HeldSpotQty(ledger, spec.InstId);
                if (held > 0.0 && (held + 1e-12 < minReq || snappedQty + 1e-9 >= held)) return true;
            }
            else if (spec.Type == InstType::Swap)
            {
                const i32 posIdx = FindLedgerPositionIndex(ledger, spec.InstId, InstType::Swap);
                const PosSide orderDir = (side == OrderSide::Buy) ? PosSide::Long : PosSide::Short;
                if (posIdx >= 0 && ledger.Positions[posIdx].Side != orderDir)
                {
                    const f64 posQty = ledger.Positions[posIdx].Quantity;
                    if (snappedQty <= posQty + 1e-9 && (posQty + 1e-12 < minReq || snappedQty + 1e-9 >= posQty)) return true;
                }
            }

            SChar minBuf[32], msg[160];
            FormatQty(minBuf, 32, minReq);
            if (eng && eng->Language == UiLang::EnUS)
                SStr_Format(msg, S("Minimum order quantity for %s is %s %s."), spec.InstId, minBuf, spec.BaseCcy);
            else
                SStr_Format(msg, S("%s 最小委托数量为 %s %s。"), spec.InstId, minBuf, spec.BaseCcy);
            PushToast(eng, 4, PickLang(eng, S("委托数量低于最小限制"), S("BELOW MIN ORDER SIZE")), msg);
            return false;
        }
    } // namespace EngineDetail
} // namespace Trade
