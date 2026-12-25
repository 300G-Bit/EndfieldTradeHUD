#include "ui/chart/chart_internal.h"

namespace Trade::Charts::Internal
{
    namespace
    {
        void ComputeRsiPeriod(const CandleBar* bars, u32 n, u32 period, f64* outRsi, f64* outPrevGain, f64* outPrevLoss)
        {
            f64 avgGain = 0.0;
            f64 avgLoss = 0.0;
            outRsi[0] = 50.0;
            const f64 pF = (f64)period;
            for (u32 i = 1; i < n; i++)
            {
                if (i == n - 1u)
                {
                    if (outPrevGain) *outPrevGain = avgGain;
                    if (outPrevLoss) *outPrevLoss = avgLoss;
                }
                const f64 diff = bars[i].Close - bars[i - 1].Close;
                const f64 gain = diff > 0.0 ? diff : 0.0;
                const f64 loss = diff < 0.0 ? -diff : 0.0;
                if (i <= period)
                {
                    avgGain = (avgGain * (f64)(i - 1u) + gain) / (f64)i;
                    avgLoss = (avgLoss * (f64)(i - 1u) + loss) / (f64)i;
                }
                else
                {
                    avgGain = (avgGain * (pF - 1.0) + gain) / pF;
                    avgLoss = (avgLoss * (pF - 1.0) + loss) / pF;
                }
                outRsi[i] = avgLoss <= 1e-12 ? (avgGain <= 1e-12 ? 50.0 : 100.0) : (100.0 - (100.0 / (1.0 + avgGain / avgLoss)));
            }
            if (n <= 1u)
            {
                if (outPrevGain) *outPrevGain = 0.0;
                if (outPrevLoss) *outPrevLoss = 0.0;
            }
        }

        f64 UpdateRsiTip(const CandleBar* bars, u32 i, u32 period, f64 prevGain, f64 prevLoss)
        {
            const f64 pF = (f64)period;
            const f64 diff = bars[i].Close - bars[i - 1u].Close;
            const f64 gain = diff > 0.0 ? diff : 0.0;
            const f64 loss = diff < 0.0 ? -diff : 0.0;
            const f64 avgGain = i <= period ? ((prevGain * (f64)(i - 1u) + gain) / (f64)i) : ((prevGain * (pF - 1.0) + gain) / pF);
            const f64 avgLoss = i <= period ? ((prevLoss * (f64)(i - 1u) + loss) / (f64)i) : ((prevLoss * (pF - 1.0) + loss) / pF);
            return avgLoss <= 1e-12 ? (avgGain <= 1e-12 ? 50.0 : 100.0) : (100.0 - (100.0 / (1.0 + avgGain / avgLoss)));
        }

        f64 WindowMeanClose(const CandleBar* bars, u32 i, u32 period)
        {
            const u32 win = (i + 1u) < period ? (i + 1u) : period;
            const u32 start = i + 1u - win;
            f64 sum = 0.0;
            for (u32 k = start; k <= i; k++)
                sum += bars[k].Close;
            return sum / (f64)win;
        }

        f64 WindowMeanVol(const CandleBar* bars, u32 i, u32 period)
        {
            const u32 win = (i + 1u) < period ? (i + 1u) : period;
            const u32 start = i + 1u - win;
            f64 sum = 0.0;
            for (u32 k = start; k <= i; k++)
                sum += MaxF(0.0, bars[k].Volume);
            return sum / (f64)win;
        }

        f64 WindowMeanSeries(const f64* arr, u32 i, u32 period)
        {
            const u32 win = (i + 1u) < period ? (i + 1u) : period;
            const u32 start = i + 1u - win;
            f64 sum = 0.0;
            for (u32 k = start; k <= i; k++)
                sum += arr[k];
            return sum / (f64)win;
        }

        void UpdateTipOnlyIndicators(IndicatorBank* out, const CandleBar* bars, u32 n, u32 tipMask)
        {
            const u32 i = n - 1u;
            const CandleBar& b = bars[i];
            const f64 c = b.Close;
            const f64 v = MaxF(0.0, b.Volume);

            if (tipMask & IndMask_Ema)
            {
                out->Ema9[i] = c * (2.0 / 10.0) + out->Ema9[i - 1u] * (1.0 - 2.0 / 10.0);
                out->Ema21[i] = c * (2.0 / 22.0) + out->Ema21[i - 1u] * (1.0 - 2.0 / 22.0);
                out->Ema55[i] = c * (2.0 / 56.0) + out->Ema55[i - 1u] * (1.0 - 2.0 / 56.0);
            }
            if (tipMask & IndMask_Ma)
            {
                out->Ma20[i] = WindowMeanClose(bars, i, 20u);
                out->Ma60[i] = WindowMeanClose(bars, i, 60u);
                out->Ma120[i] = WindowMeanClose(bars, i, 120u);
            }
            if (tipMask & IndMask_Vol)
            {
                out->VolMa5[i] = WindowMeanVol(bars, i, 5u);
                out->VolMa20[i] = WindowMeanVol(bars, i, 20u);
            }
            if (tipMask & IndMask_Boll)
            {
                const u32 bWin = (i + 1u) < 20u ? (i + 1u) : 20u;
                const u32 bStart = i + 1u - bWin;
                const f64 bMean = WindowMeanClose(bars, i, 20u);
                f64 varSum = 0.0;
                for (u32 k = bStart; k <= i; k++)
                {
                    const f64 d = bars[k].Close - bMean;
                    varSum += d * d;
                }
                const f64 sigma = sqrt(varSum / (f64)bWin);
                out->BollMid[i] = bMean;
                out->BollUpper[i] = bMean + 2.0 * sigma;
                out->BollLower[i] = bMean - 2.0 * sigma;
            }
            if (tipMask & IndMask_Vwap)
            {
                const u32 vWin = (i + 1u) < 48u ? (i + 1u) : 48u;
                const u32 vStart = i + 1u - vWin;
                f64 sumV = 0.0, sumPV = 0.0;
                for (u32 k = vStart; k <= i; k++)
                {
                    const f64 kv = MaxF(0.0, bars[k].Volume);
                    const f64 typ = (bars[k].High + bars[k].Low + bars[k].Close) / 3.0;
                    sumV += kv;
                    sumPV += typ * kv;
                }
                out->Vwap[i] = sumV > 1e-12 ? (sumPV / sumV) : ((b.High + b.Low + c) / 3.0);
            }
            if (tipMask & IndMask_Ha)
            {
                out->HaClose[i] = 0.25 * (b.Open + b.High + b.Low + c);
                out->HaOpen[i] = 0.5 * (out->HaOpen[i - 1u] + out->HaClose[i - 1u]);
                out->HaHigh[i] = MaxF(b.High, MaxF(out->HaOpen[i], out->HaClose[i]));
                out->HaLow[i] = MinF(b.Low, MinF(out->HaOpen[i], out->HaClose[i]));
            }
            if (tipMask & IndMask_Macd)
            {
                const f64 ema12 = c * (2.0 / 13.0) + out->PrevMacdEma12 * (1.0 - 2.0 / 13.0);
                const f64 ema26 = c * (2.0 / 27.0) + out->PrevMacdEma26 * (1.0 - 2.0 / 27.0);
                out->MacdDif[i] = ema12 - ema26;
                out->MacdDea[i] = out->MacdDif[i] * (2.0 / 10.0) + out->MacdDea[i - 1u] * (1.0 - 2.0 / 10.0);
                out->MacdHist[i] = 2.0 * (out->MacdDif[i] - out->MacdDea[i]);
            }
            if (tipMask & IndMask_Rsi)
            {
                out->Rsi6[i] = UpdateRsiTip(bars, i, 6u, out->PrevRsiGain6, out->PrevRsiLoss6);
                out->Rsi14[i] = UpdateRsiTip(bars, i, 14u, out->PrevRsiGain14, out->PrevRsiLoss14);
                out->Rsi24[i] = UpdateRsiTip(bars, i, 24u, out->PrevRsiGain24, out->PrevRsiLoss24);
            }
            if (tipMask & IndMask_Atr)
            {
                const f64 prevC = bars[i - 1u].Close;
                const f64 tr = MaxF(b.High - b.Low, MaxF(fabs(b.High - prevC), fabs(b.Low - prevC)));
                out->Atr14[i] = i < 14u ? ((out->Atr14[i - 1u] * (f64)i + tr) / (f64)(i + 1u)) : ((out->Atr14[i - 1u] * 13.0 + tr) / 14.0);
            }
            if (tipMask & IndMask_Kdj)
            {
                const u32 kStart = i >= 8u ? (i - 8u) : 0u;
                f64 lo9 = bars[kStart].Low, hi9 = bars[kStart].High;
                for (u32 k = kStart + 1u; k <= i; k++)
                {
                    if (bars[k].Low < lo9) lo9 = bars[k].Low;
                    if (bars[k].High > hi9) hi9 = bars[k].High;
                }
                const f64 rsv = (hi9 - lo9) > 1e-12 ? (((c - lo9) / (hi9 - lo9)) * 100.0) : 50.0;
                out->KdjK[i] = (2.0 / 3.0) * out->KdjK[i - 1u] + (1.0 / 3.0) * rsv;
                out->KdjD[i] = (2.0 / 3.0) * out->KdjD[i - 1u] + (1.0 / 3.0) * out->KdjK[i];
                out->KdjJ[i] = 3.0 * out->KdjK[i] - 2.0 * out->KdjD[i];
            }
            if (tipMask & IndMask_Obv)
            {
                const f64 diff = c - bars[i - 1u].Close;
                out->Obv[i] = out->Obv[i - 1u] + (diff > 0.0 ? v : (diff < 0.0 ? -v : 0.0));
                out->ObvMa20[i] = WindowMeanSeries(out->Obv, i, 20u);
            }
            if (tipMask & IndMask_Cci)
            {
                const u32 win = (i + 1u) < 20u ? (i + 1u) : 20u;
                const u32 start = i + 1u - win;
                f64 sum = 0.0;
                for (u32 k = start; k <= i; k++)
                    sum += (bars[k].High + bars[k].Low + bars[k].Close) / 3.0;
                const f64 sma = sum / (f64)win;
                f64 devSum = 0.0;
                for (u32 k = start; k <= i; k++)
                    devSum += fabs((bars[k].High + bars[k].Low + bars[k].Close) / 3.0 - sma);
                const f64 meanDev = devSum / (f64)win;
                const f64 tpTip = (b.High + b.Low + c) / 3.0;
                out->Cci20[i] = meanDev > 1e-12 ? ((tpTip - sma) / (0.015 * meanDev)) : 0.0;
            }
            if (tipMask & IndMask_Wr)
            {
                const u32 start = i >= 13u ? (i - 13u) : 0u;
                f64 hh = bars[start].High, ll = bars[start].Low;
                for (u32 k = start + 1u; k <= i; k++)
                {
                    if (bars[k].High > hh) hh = bars[k].High;
                    if (bars[k].Low < ll) ll = bars[k].Low;
                }
                out->Wr14[i] = (hh - ll) > 1e-12 ? (-100.0 * (hh - c) / (hh - ll)) : -50.0;
            }
            if (tipMask & IndMask_Cvd)
            {
                const f64 range = b.High - b.Low;
                const f64 pressure = range > 1e-12 ? (((2.0 * (c - b.Low)) / range) - 1.0) : (c >= b.Open ? 0.5 : -0.5);
                const f64 delta = v * ClampF64(pressure, -1.0, 1.0);
                out->CvdDelta[i] = delta;
                out->Cvd[i] = out->Cvd[i - 1u] + delta;
                out->CvdMa14[i] = WindowMeanSeries(out->Cvd, i, 14u);
            }
            if (tipMask & IndMask_Roc)
            {
                const u32 refIdx = i >= 12u ? (i - 12u) : 0u;
                const f64 refPx = bars[refIdx].Close;
                out->Roc12[i] = refPx > 1e-12 ? (((c - refPx) / refPx) * 100.0) : 0.0;
            }
            if (tipMask & IndMask_Sar)
            {
                bool sarBull = out->PrevSarBull != 0u;
                f64 sarCur = out->PrevSarCur;
                f64 sarEp = out->PrevSarEp;
                f64 sarAf = out->PrevSarAf;
                f64 nextSar = sarCur + sarAf * (sarEp - sarCur);
                if (sarBull)
                {
                    if (nextSar > bars[i - 1u].Low) nextSar = bars[i - 1u].Low;
                    if (i >= 2u && nextSar > bars[i - 2u].Low) nextSar = bars[i - 2u].Low;
                    if (b.Low < nextSar)
                    {
                        sarBull = false;
                        nextSar = sarEp;
                    }
                }
                else
                {
                    if (nextSar < bars[i - 1u].High) nextSar = bars[i - 1u].High;
                    if (i >= 2u && nextSar < bars[i - 2u].High) nextSar = bars[i - 2u].High;
                    if (b.High > nextSar)
                    {
                        sarBull = true;
                        nextSar = sarEp;
                    }
                }
                out->SarVal[i] = nextSar;
                out->SarBull[i] = sarBull ? 1u : 0u;
            }
        }
    } // namespace

    void EnsureIndicatorsCached(IndicatorBank* out, u32 instIdx, u32 barIdx, u32 candleResetRev, u32 activeMask, const CandleBar* bars,
                                u32 totalBars)
    {
        if (!out) return;
        const u32 n = totalBars <= MaxCandles ? totalBars : MaxCandles;
        if (!bars || n == 0)
        {
            out->TotalBars = 0;
            out->ActiveMask = activeMask;
            out->ComputedMask = 0;
            return;
        }

        const u64 firstTs = bars[0].TimestampMs;
        const CandleBar& last = bars[n - 1u];
        const bool sameMeta = (out->InstIdx == instIdx && out->BarIdx == barIdx && out->TotalBars == n &&
                               out->CandleResetRev == candleResetRev && out->FirstBarTs == firstTs && out->LastBarTs == last.TimestampMs);
        const bool sameData = sameMeta && (out->LastOpen == last.Open && out->LastHigh == last.High && out->LastLow == last.Low &&
                                           out->LastClose == last.Close && out->LastVolume == last.Volume);
        const bool tipOnlyChanged = sameMeta && !sameData && (n >= 2u);

        if (!sameMeta)
        {
            out->InstIdx = instIdx;
            out->BarIdx = barIdx;
            out->TotalBars = n;
            out->CandleResetRev = candleResetRev;
            out->FirstBarTs = firstTs;
            out->LastBarTs = last.TimestampMs;
            out->ComputedMask = 0;
        }
        out->LastOpen = last.Open;
        out->LastHigh = last.High;
        out->LastLow = last.Low;
        out->LastClose = last.Close;
        out->LastVolume = last.Volume;
        out->ActiveMask = activeMask;

        if (tipOnlyChanged)
        {
            const u32 cachedActive = activeMask & out->ComputedMask;
            if (cachedActive != 0u) UpdateTipOnlyIndicators(out, bars, n, cachedActive);
        }

        const u32 todo = activeMask & ~out->ComputedMask;
        if (todo == 0u) return;

        const bool doEma = (todo & IndMask_Ema) != 0u;
        const bool doMa = (todo & IndMask_Ma) != 0u;
        const bool doBoll = (todo & IndMask_Boll) != 0u;
        const bool doVwap = (todo & IndMask_Vwap) != 0u;
        const bool doSar = (todo & IndMask_Sar) != 0u;
        const bool doHa = (todo & IndMask_Ha) != 0u;
        const bool doVol = (todo & IndMask_Vol) != 0u;
        const bool doMacd = (todo & IndMask_Macd) != 0u;
        const bool doRsi = (todo & IndMask_Rsi) != 0u;
        const bool doKdj = (todo & IndMask_Kdj) != 0u;
        const bool doAtr = (todo & IndMask_Atr) != 0u;
        const bool doObv = (todo & IndMask_Obv) != 0u;
        const bool doCci = (todo & IndMask_Cci) != 0u;
        const bool doWr = (todo & IndMask_Wr) != 0u;
        const bool doCvd = (todo & IndMask_Cvd) != 0u;
        const bool doRoc = (todo & IndMask_Roc) != 0u;

        ScratchScope scratch(UI::GetArena());

        if (doMa || doBoll || doVwap || doVol)
        {
            f64* prefClose = (doMa || doBoll) ? SArena_PushArrayRaw<f64>(scratch.Arena(), n + 1u) : nullptr;
            f64* prefVol = (doVol || doVwap) ? SArena_PushArrayRaw<f64>(scratch.Arena(), n + 1u) : nullptr;
            f64* prefTypVol = doVwap ? SArena_PushArrayRaw<f64>(scratch.Arena(), n + 1u) : nullptr;
            if (prefClose) prefClose[0] = 0.0;
            if (prefVol) prefVol[0] = 0.0;
            if (prefTypVol) prefTypVol[0] = 0.0;

            for (u32 i = 0; i < n; i++)
            {
                const f64 c = bars[i].Close;
                const f64 v = MaxF(0.0, bars[i].Volume);
                const f64 typ = (bars[i].High + bars[i].Low + c) / 3.0;
                if (prefClose) prefClose[i + 1u] = prefClose[i] + c;
                if (prefVol) prefVol[i + 1u] = prefVol[i] + v;
                if (prefTypVol) prefTypVol[i + 1u] = prefTypVol[i] + typ * v;

                auto windowMean = [&](const f64* pref, u32 period) -> f64
                {
                    const u32 win = (i + 1u) < period ? (i + 1u) : period;
                    return (pref[i + 1u] - pref[i + 1u - win]) / (f64)win;
                };

                if (doMa)
                {
                    out->Ma20[i] = windowMean(prefClose, 20u);
                    out->Ma60[i] = windowMean(prefClose, 60u);
                    out->Ma120[i] = windowMean(prefClose, 120u);
                }
                if (doVol)
                {
                    out->VolMa5[i] = windowMean(prefVol, 5u);
                    out->VolMa20[i] = windowMean(prefVol, 20u);
                }
                if (doBoll)
                {
                    const u32 bWin = (i + 1u) < 20u ? (i + 1u) : 20u;
                    const u32 bStart = i + 1u - bWin;
                    const f64 bMean = (prefClose[i + 1u] - prefClose[bStart]) / (f64)bWin;
                    f64 varSum = 0.0;
                    for (u32 k = bStart; k <= i; k++)
                    {
                        const f64 d = bars[k].Close - bMean;
                        varSum += d * d;
                    }
                    const f64 sigma = sqrt(varSum / (f64)bWin);
                    out->BollMid[i] = bMean;
                    out->BollUpper[i] = bMean + 2.0 * sigma;
                    out->BollLower[i] = bMean - 2.0 * sigma;
                }
                if (doVwap)
                {
                    const u32 vWin = (i + 1u) < 48u ? (i + 1u) : 48u;
                    const f64 sumV = prefVol[i + 1u] - prefVol[i + 1u - vWin];
                    const f64 sumPV = prefTypVol[i + 1u] - prefTypVol[i + 1u - vWin];
                    out->Vwap[i] = sumV > 1e-12 ? (sumPV / sumV) : typ;
                }
            }
        }

        if (doEma)
        {
            out->Ema9[0] = bars[0].Close;
            out->Ema21[0] = bars[0].Close;
            out->Ema55[0] = bars[0].Close;
            for (u32 i = 1; i < n; i++)
            {
                const f64 c = bars[i].Close;
                out->Ema9[i] = c * (2.0 / 10.0) + out->Ema9[i - 1u] * (1.0 - 2.0 / 10.0);
                out->Ema21[i] = c * (2.0 / 22.0) + out->Ema21[i - 1u] * (1.0 - 2.0 / 22.0);
                out->Ema55[i] = c * (2.0 / 56.0) + out->Ema55[i - 1u] * (1.0 - 2.0 / 56.0);
            }
        }

        if (doHa)
        {
            out->HaClose[0] = 0.25 * (bars[0].Open + bars[0].High + bars[0].Low + bars[0].Close);
            out->HaOpen[0] = 0.5 * (bars[0].Open + bars[0].Close);
            out->HaHigh[0] = MaxF(bars[0].High, MaxF(out->HaOpen[0], out->HaClose[0]));
            out->HaLow[0] = MinF(bars[0].Low, MinF(out->HaOpen[0], out->HaClose[0]));
            for (u32 i = 1; i < n; i++)
            {
                out->HaClose[i] = 0.25 * (bars[i].Open + bars[i].High + bars[i].Low + bars[i].Close);
                out->HaOpen[i] = 0.5 * (out->HaOpen[i - 1u] + out->HaClose[i - 1u]);
                out->HaHigh[i] = MaxF(bars[i].High, MaxF(out->HaOpen[i], out->HaClose[i]));
                out->HaLow[i] = MinF(bars[i].Low, MinF(out->HaOpen[i], out->HaClose[i]));
            }
        }

        if (doMacd)
        {
            f64 ema12 = bars[0].Close;
            f64 ema26 = bars[0].Close;
            out->MacdDif[0] = out->MacdDea[0] = out->MacdHist[0] = 0.0;
            out->PrevMacdEma12 = ema12;
            out->PrevMacdEma26 = ema26;
            for (u32 i = 1; i < n; i++)
            {
                if (i == n - 1u)
                {
                    out->PrevMacdEma12 = ema12;
                    out->PrevMacdEma26 = ema26;
                }
                const f64 c = bars[i].Close;
                ema12 = c * (2.0 / 13.0) + ema12 * (1.0 - 2.0 / 13.0);
                ema26 = c * (2.0 / 27.0) + ema26 * (1.0 - 2.0 / 27.0);
                out->MacdDif[i] = ema12 - ema26;
                out->MacdDea[i] = out->MacdDif[i] * (2.0 / 10.0) + out->MacdDea[i - 1u] * (1.0 - 2.0 / 10.0);
                out->MacdHist[i] = 2.0 * (out->MacdDif[i] - out->MacdDea[i]);
            }
        }

        if (doRsi)
        {
            ComputeRsiPeriod(bars, n, 6u, out->Rsi6, &out->PrevRsiGain6, &out->PrevRsiLoss6);
            ComputeRsiPeriod(bars, n, 14u, out->Rsi14, &out->PrevRsiGain14, &out->PrevRsiLoss14);
            ComputeRsiPeriod(bars, n, 24u, out->Rsi24, &out->PrevRsiGain24, &out->PrevRsiLoss24);
        }

        if (doAtr)
        {
            out->Atr14[0] = MaxF(0.0, bars[0].High - bars[0].Low);
            for (u32 i = 1; i < n; i++)
            {
                const f64 prevC = bars[i - 1u].Close;
                const f64 tr = MaxF(bars[i].High - bars[i].Low, MaxF(fabs(bars[i].High - prevC), fabs(bars[i].Low - prevC)));
                out->Atr14[i] = i < 14u ? ((out->Atr14[i - 1u] * (f64)i + tr) / (f64)(i + 1u)) : ((out->Atr14[i - 1u] * 13.0 + tr) / 14.0);
            }
        }

        if (doKdj)
        {
            for (u32 i = 0; i < n; i++)
            {
                const u32 kStart = i >= 8u ? (i - 8u) : 0u;
                f64 lo9 = bars[kStart].Low, hi9 = bars[kStart].High;
                for (u32 k = kStart + 1u; k <= i; k++)
                {
                    if (bars[k].Low < lo9) lo9 = bars[k].Low;
                    if (bars[k].High > hi9) hi9 = bars[k].High;
                }
                const f64 rsv = (hi9 - lo9) > 1e-12 ? (((bars[i].Close - lo9) / (hi9 - lo9)) * 100.0) : 50.0;
                if (i == 0)
                {
                    out->KdjK[0] = (2.0 / 3.0) * 50.0 + (1.0 / 3.0) * rsv;
                    out->KdjD[0] = (2.0 / 3.0) * 50.0 + (1.0 / 3.0) * out->KdjK[0];
                }
                else
                {
                    out->KdjK[i] = (2.0 / 3.0) * out->KdjK[i - 1u] + (1.0 / 3.0) * rsv;
                    out->KdjD[i] = (2.0 / 3.0) * out->KdjD[i - 1u] + (1.0 / 3.0) * out->KdjK[i];
                }
                out->KdjJ[i] = 3.0 * out->KdjK[i] - 2.0 * out->KdjD[i];
            }
        }

        if (doObv)
        {
            f64* prefObv = SArena_PushArrayRaw<f64>(scratch.Arena(), n + 1u);
            prefObv[0] = 0.0;
            out->Obv[0] = bars[0].Close >= bars[0].Open ? bars[0].Volume : -bars[0].Volume;
            prefObv[1] = out->Obv[0];
            out->ObvMa20[0] = out->Obv[0];
            for (u32 i = 1; i < n; i++)
            {
                const f64 v = MaxF(0.0, bars[i].Volume);
                const f64 diff = bars[i].Close - bars[i - 1u].Close;
                out->Obv[i] = out->Obv[i - 1u] + (diff > 0.0 ? v : (diff < 0.0 ? -v : 0.0));
                prefObv[i + 1u] = prefObv[i] + out->Obv[i];
                const u32 win = (i + 1u) < 20u ? (i + 1u) : 20u;
                out->ObvMa20[i] = (prefObv[i + 1u] - prefObv[i + 1u - win]) / (f64)win;
            }
        }

        if (doCci)
        {
            f64* tp = SArena_PushArrayRaw<f64>(scratch.Arena(), n);
            for (u32 i = 0; i < n; i++)
            {
                tp[i] = (bars[i].High + bars[i].Low + bars[i].Close) / 3.0;
                const u32 win = (i + 1u) < 20u ? (i + 1u) : 20u;
                const u32 start = i + 1u - win;
                f64 sum = 0.0;
                for (u32 k = start; k <= i; k++)
                    sum += tp[k];
                const f64 sma = sum / (f64)win;
                f64 devSum = 0.0;
                for (u32 k = start; k <= i; k++)
                    devSum += fabs(tp[k] - sma);
                const f64 meanDev = devSum / (f64)win;
                out->Cci20[i] = meanDev > 1e-12 ? ((tp[i] - sma) / (0.015 * meanDev)) : 0.0;
            }
        }

        if (doWr)
        {
            for (u32 i = 0; i < n; i++)
            {
                const u32 start = i >= 13u ? (i - 13u) : 0u;
                f64 hh = bars[start].High, ll = bars[start].Low;
                for (u32 k = start + 1u; k <= i; k++)
                {
                    if (bars[k].High > hh) hh = bars[k].High;
                    if (bars[k].Low < ll) ll = bars[k].Low;
                }
                out->Wr14[i] = (hh - ll) > 1e-12 ? (-100.0 * (hh - bars[i].Close) / (hh - ll)) : -50.0;
            }
        }

        if (doCvd)
        {
            f64* prefCvd = SArena_PushArrayRaw<f64>(scratch.Arena(), n + 1u);
            prefCvd[0] = 0.0;
            f64 cum = 0.0;
            for (u32 i = 0; i < n; i++)
            {
                const f64 v = MaxF(0.0, bars[i].Volume);
                const f64 range = bars[i].High - bars[i].Low;
                const f64 pressure =
                    range > 1e-12 ? (((2.0 * (bars[i].Close - bars[i].Low)) / range) - 1.0) : (bars[i].Close >= bars[i].Open ? 0.5 : -0.5);
                const f64 delta = v * ClampF64(pressure, -1.0, 1.0);
                cum += delta;
                out->CvdDelta[i] = delta;
                out->Cvd[i] = cum;
                prefCvd[i + 1u] = prefCvd[i] + cum;
                const u32 win = (i + 1u) < 14u ? (i + 1u) : 14u;
                out->CvdMa14[i] = (prefCvd[i + 1u] - prefCvd[i + 1u - win]) / (f64)win;
            }
        }

        if (doRoc)
        {
            for (u32 i = 0; i < n; i++)
            {
                const u32 refIdx = i >= 12u ? (i - 12u) : 0u;
                const f64 refPx = bars[refIdx].Close;
                out->Roc12[i] = refPx > 1e-12 ? (((bars[i].Close - refPx) / refPx) * 100.0) : 0.0;
            }
        }

        if (doSar)
        {
            bool sarBull = n >= 2u ? (bars[1].Close >= bars[0].Close) : true;
            f64 sarAf = 0.02;
            f64 sarEp = sarBull ? bars[0].High : bars[0].Low;
            f64 sarCur = sarBull ? bars[0].Low : bars[0].High;
            out->SarVal[0] = sarCur;
            out->SarBull[0] = sarBull ? 1u : 0u;
            out->PrevSarCur = sarCur;
            out->PrevSarEp = sarEp;
            out->PrevSarAf = sarAf;
            out->PrevSarBull = sarBull ? 1u : 0u;
            for (u32 i = 1; i < n; i++)
            {
                if (i == n - 1u)
                {
                    out->PrevSarCur = sarCur;
                    out->PrevSarEp = sarEp;
                    out->PrevSarAf = sarAf;
                    out->PrevSarBull = sarBull ? 1u : 0u;
                }
                f64 nextSar = sarCur + sarAf * (sarEp - sarCur);
                if (sarBull)
                {
                    if (nextSar > bars[i - 1u].Low) nextSar = bars[i - 1u].Low;
                    if (i >= 2u && nextSar > bars[i - 2u].Low) nextSar = bars[i - 2u].Low;
                    if (bars[i].Low < nextSar)
                    {
                        sarBull = false;
                        nextSar = sarEp;
                        sarEp = bars[i].Low;
                        sarAf = 0.02;
                    }
                    else if (bars[i].High > sarEp)
                    {
                        sarEp = bars[i].High;
                        sarAf = MinF(0.20, sarAf + 0.02);
                    }
                }
                else
                {
                    if (nextSar < bars[i - 1u].High) nextSar = bars[i - 1u].High;
                    if (i >= 2u && nextSar < bars[i - 2u].High) nextSar = bars[i - 2u].High;
                    if (bars[i].High > nextSar)
                    {
                        sarBull = true;
                        nextSar = sarEp;
                        sarEp = bars[i].High;
                        sarAf = 0.02;
                    }
                    else if (bars[i].Low < sarEp)
                    {
                        sarEp = bars[i].Low;
                        sarAf = MinF(0.20, sarAf + 0.02);
                    }
                }
                sarCur = nextSar;
                out->SarVal[i] = sarCur;
                out->SarBull[i] = sarBull ? 1u : 0u;
            }
        }

        out->ComputedMask |= todo;
    }
} // namespace Trade::Charts::Internal
