#include "engine/engine_internal.h"
#include <cmath>

namespace Trade
{
    namespace EngineDetail
    {
        void PopulateSeedTelemetry(InstrumentSpec& s, f64 fundingHint)
        {
            if (s.LastPrice <= 0.0) s.LastPrice = 100.0;
            s.Open24h = s.LastPrice / Max64(0.1, 1.0 + s.Change24hPct / 100.0);
            s.High24h = Max64(s.LastPrice, s.Open24h) * 1.024;
            s.Low24h = Min64(s.LastPrice, s.Open24h) * 0.968;
            s.MarkPrice = s.Type == InstType::Swap ? (s.LastPrice * 0.99992) : s.LastPrice;
            s.IndexPrice = s.Type == InstType::Swap ? (s.LastPrice * 0.99975) : s.LastPrice;
            s.VolBase24h = s.VolUsd24h / s.LastPrice;
            s.FundingRate = s.Type == InstType::Swap ? fundingHint : 0.0;
            s.NextFundingRate = s.Type == InstType::Swap ? (fundingHint * 0.90 + 0.000018) : 0.0;
            s.NextFundingTimeMs = s.Type == InstType::Swap ? 1796923200000ull : 0ull;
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

            const u64 nowMs = 1796894400000ull;
            const f64 unitVolScale = 1000.0 / Max64(1e-6, anchorPrice * 0.01);
            for (u32 i = 0; i < count; i++)
            {
                CandleBar& b = eng->Candles[idx][i];
                b.TimestampMs = nowMs - (u64)(count - 1 - i) * 900000ull;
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
        }
    } // namespace EngineDetail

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

        f64 gainSum = 0.0, lossSum = 0.0;
        f64 trSum = 0.0;
        u32 atrCount = 0;
        f64 pvSum = 0.0, volSum = 0.0;
        f64 pHigh = bars[0].High;
        f64 pLow = bars[0].Low;

        const u32 lookbackStart = n > 40 ? (n - 40) : 0;
        const u32 rsiStart = n > 15 ? (n - 15) : 1;

        for (u32 i = 0; i < n; i++)
        {
            const f64 c = bars[i].Close;
            if (i > 0)
            {
                ema9 = c * k9 + ema9 * (1.0 - k9);
                ema21 = c * k21 + ema21 * (1.0 - k21);
            }
            if (i >= lookbackStart)
            {
                if (bars[i].High > pHigh) pHigh = bars[i].High;
                if (bars[i].Low < pLow) pLow = bars[i].Low;
                const f64 typ = (bars[i].High + bars[i].Low + c) / 3.0;
                pvSum += typ * bars[i].Volume;
                volSum += bars[i].Volume;
            }
            if (i >= rsiStart && i > 0)
            {
                const f64 diff = c - bars[i - 1].Close;
                if (diff >= 0.0)
                    gainSum += diff;
                else
                    lossSum += -diff;

                const f64 hl = bars[i].High - bars[i].Low;
                const f64 hc = EngineDetail::Abs64(bars[i].High - bars[i - 1].Close);
                const f64 lc = EngineDetail::Abs64(bars[i].Low - bars[i - 1].Close);
                trSum += EngineDetail::Max64(hl, EngineDetail::Max64(hc, lc));
                atrCount++;
            }
        }

        t.Ema9 = ema9;
        t.Ema21 = ema21;
        if (gainSum + lossSum < 1e-9)
            t.Rsi14 = 50.0;
        else
            t.Rsi14 = 100.0 * (gainSum / (gainSum + lossSum));
        t.Atr14 = atrCount > 0 ? (trSum / (f64)atrCount) : (bars[n - 1].Close * 0.006);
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
        const f64 mid = s.LastPrice > 0.0 ? s.LastPrice : 100.0;
        const f64 step = EngineDetail::Max64(s.TickSize, mid * 0.00018);

        b.AskCount = 10;
        b.BidCount = 10;
        f64 cumAsk = 0.0, cumBid = 0.0;
        const f64 unitBase = EngineDetail::Max64(0.05, 8500.0 / mid);

        for (u32 i = 0; i < 10; i++)
        {
            const f64 waveA = 0.65 + 0.55 * std::sin((f64)(i * 3 + instIdx) * 1.1);
            const f64 waveB = 0.72 + 0.58 * std::cos((f64)(i * 2 + instIdx) * 1.3);

            b.Asks[i].Price = mid + step * (0.5 + (f64)i);
            b.Asks[i].Size = unitBase * EngineDetail::Max64(0.2, waveA) * (1.0 + (f64)i * 0.16);
            cumAsk += b.Asks[i].Size;
            b.Asks[i].CumSize = cumAsk;

            b.Bids[i].Price = EngineDetail::Max64(s.TickSize, mid - step * (0.5 + (f64)i));
            b.Bids[i].Size = unitBase * EngineDetail::Max64(0.2, waveB) * (1.0 + (f64)i * 0.16);
            cumBid += b.Bids[i].Size;
            b.Bids[i].CumSize = cumBid;
        }
        b.Spread = b.Asks[0].Price - b.Bids[0].Price;
        b.SpreadBps = mid > 0.0 ? (b.Spread / mid) * 10000.0 : 0.0;
        b.ImbalancePct = (cumBid + cumAsk) > 1e-9 ? ((cumBid - cumAsk) / (cumBid + cumAsk)) * 100.0 : 0.0;
    }

    f64 SnapPriceToTick(f64 price, f64 tickSize)
    {
        if (price <= 0.0) return 0.0;
        if (tickSize <= 0.0) return price;
        const f64 snapped = std::round(price / tickSize) * tickSize;
        return snapped >= tickSize ? snapped : tickSize;
    }

    f64 SnapQtyToLot(f64 qty, f64 lotSize)
    {
        if (lotSize <= 0.0) return qty > 0.0 ? qty : 0.0;
        if (qty <= 0.0) return lotSize;
        const f64 snapped = std::round(qty / lotSize) * lotSize;
        return snapped >= lotSize ? snapped : lotSize;
    }
} // namespace Trade
