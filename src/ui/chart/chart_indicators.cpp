#include "ui/chart/chart_internal.h"

namespace Trade::Charts::Internal
{
    namespace
    {
        void ComputeRsiPeriod(const CandleBar* bars, u32 n, u32 period, f64* outRsi)
        {
            f64 avgGain = 0.0;
            f64 avgLoss = 0.0;
            outRsi[0] = 50.0;
            const f64 pF = (f64)period;
            for (u32 i = 1; i < n; i++)
            {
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
        const bool sameData =
            (out->InstIdx == instIdx && out->BarIdx == barIdx && out->TotalBars == n && out->CandleResetRev == candleResetRev &&
             out->FirstBarTs == firstTs && out->LastBarTs == last.TimestampMs && out->LastOpen == last.Open && out->LastHigh == last.High &&
             out->LastLow == last.Low && out->LastClose == last.Close && out->LastVolume == last.Volume);

        if (!sameData)
        {
            out->InstIdx = instIdx;
            out->BarIdx = barIdx;
            out->TotalBars = n;
            out->CandleResetRev = candleResetRev;
            out->FirstBarTs = firstTs;
            out->LastBarTs = last.TimestampMs;
            out->LastOpen = last.Open;
            out->LastHigh = last.High;
            out->LastLow = last.Low;
            out->LastClose = last.Close;
            out->LastVolume = last.Volume;
            out->ComputedMask = 0;
        }

        out->ActiveMask = activeMask;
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

        if (doMa || doBoll || doVwap || doVol)
        {
            f64 prefClose[MaxCandles + 1u];
            f64 prefVol[MaxCandles + 1u];
            f64 prefTypVol[MaxCandles + 1u];
            prefClose[0] = 0.0;
            prefVol[0] = 0.0;
            prefTypVol[0] = 0.0;

            for (u32 i = 0; i < n; i++)
            {
                const f64 c = bars[i].Close;
                const f64 v = MaxF(0.0, bars[i].Volume);
                const f64 typ = (bars[i].High + bars[i].Low + c) / 3.0;
                if (doMa || doBoll) prefClose[i + 1u] = prefClose[i] + c;
                if (doVol || doVwap) prefVol[i + 1u] = prefVol[i] + v;
                if (doVwap) prefTypVol[i + 1u] = prefTypVol[i] + typ * v;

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
                out->Ema9[i] = c * (2.0 / 10.0) + out->Ema9[i - 1] * (1.0 - 2.0 / 10.0);
                out->Ema21[i] = c * (2.0 / 22.0) + out->Ema21[i - 1] * (1.0 - 2.0 / 22.0);
                out->Ema55[i] = c * (2.0 / 56.0) + out->Ema55[i - 1] * (1.0 - 2.0 / 56.0);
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
                out->HaOpen[i] = 0.5 * (out->HaOpen[i - 1] + out->HaClose[i - 1]);
                out->HaHigh[i] = MaxF(bars[i].High, MaxF(out->HaOpen[i], out->HaClose[i]));
                out->HaLow[i] = MinF(bars[i].Low, MinF(out->HaOpen[i], out->HaClose[i]));
            }
        }

        if (doMacd)
        {
            f64 ema12 = bars[0].Close;
            f64 ema26 = bars[0].Close;
            out->MacdDif[0] = 0.0;
            out->MacdDea[0] = 0.0;
            out->MacdHist[0] = 0.0;
            for (u32 i = 1; i < n; i++)
            {
                const f64 c = bars[i].Close;
                ema12 = c * (2.0 / 13.0) + ema12 * (1.0 - 2.0 / 13.0);
                ema26 = c * (2.0 / 27.0) + ema26 * (1.0 - 2.0 / 27.0);
                out->MacdDif[i] = ema12 - ema26;
                out->MacdDea[i] = out->MacdDif[i] * (2.0 / 10.0) + out->MacdDea[i - 1] * (1.0 - 2.0 / 10.0);
                out->MacdHist[i] = 2.0 * (out->MacdDif[i] - out->MacdDea[i]);
            }
        }

        if (doRsi)
        {
            ComputeRsiPeriod(bars, n, 6u, out->Rsi6);
            ComputeRsiPeriod(bars, n, 14u, out->Rsi14);
            ComputeRsiPeriod(bars, n, 24u, out->Rsi24);
        }

        if (doAtr)
        {
            out->Atr14[0] = MaxF(0.0, bars[0].High - bars[0].Low);
            for (u32 i = 1; i < n; i++)
            {
                const f64 prevC = bars[i - 1].Close;
                const f64 tr = MaxF(bars[i].High - bars[i].Low, MaxF(fabs(bars[i].High - prevC), fabs(bars[i].Low - prevC)));
                if (i < 14u)
                    out->Atr14[i] = (out->Atr14[i - 1] * (f64)i + tr) / (f64)(i + 1u);
                else
                    out->Atr14[i] = (out->Atr14[i - 1] * 13.0 + tr) / 14.0;
            }
        }

        if (doKdj)
        {
            for (u32 i = 0; i < n; i++)
            {
                const u32 kStart = i >= 8u ? (i - 8u) : 0u;
                f64 lo9 = bars[kStart].Low;
                f64 hi9 = bars[kStart].High;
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
                    out->KdjK[i] = (2.0 / 3.0) * out->KdjK[i - 1] + (1.0 / 3.0) * rsv;
                    out->KdjD[i] = (2.0 / 3.0) * out->KdjD[i - 1] + (1.0 / 3.0) * out->KdjK[i];
                }
                out->KdjJ[i] = 3.0 * out->KdjK[i] - 2.0 * out->KdjD[i];
            }
        }

        if (doObv)
        {
            f64 prefObv[MaxCandles + 1u];
            prefObv[0] = 0.0;
            out->Obv[0] = bars[0].Close >= bars[0].Open ? bars[0].Volume : -bars[0].Volume;
            prefObv[1] = out->Obv[0];
            out->ObvMa20[0] = out->Obv[0];
            for (u32 i = 1; i < n; i++)
            {
                const f64 v = MaxF(0.0, bars[i].Volume);
                const f64 diff = bars[i].Close - bars[i - 1].Close;
                out->Obv[i] = out->Obv[i - 1] + (diff > 0.0 ? v : (diff < 0.0 ? -v : 0.0));
                prefObv[i + 1u] = prefObv[i] + out->Obv[i];
                const u32 win = (i + 1u) < 20u ? (i + 1u) : 20u;
                out->ObvMa20[i] = (prefObv[i + 1u] - prefObv[i + 1u - win]) / (f64)win;
            }
        }

        if (doCci)
        {
            f64 tp[MaxCandles];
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
                f64 hh = bars[start].High;
                f64 ll = bars[start].Low;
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
            f64 prefCvd[MaxCandles + 1u];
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
            for (u32 i = 1; i < n; i++)
            {
                f64 nextSar = sarCur + sarAf * (sarEp - sarCur);
                if (sarBull)
                {
                    if (nextSar > bars[i - 1].Low) nextSar = bars[i - 1].Low;
                    if (i >= 2u && nextSar > bars[i - 2].Low) nextSar = bars[i - 2].Low;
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
                    if (nextSar < bars[i - 1].High) nextSar = bars[i - 1].High;
                    if (i >= 2u && nextSar < bars[i - 2].High) nextSar = bars[i - 2].High;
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

    void DrawBollingerOverlay(const ChartPlotFrame& f, const f32* dxs, u32 dCount)
    {
        if (!f.Vs->ShowBollinger || dCount < 2) return;

        f32* byUp = SArena_PushArray<f32>(f.Scratch, dCount);
        f32* byMid = SArena_PushArray<f32>(f.Scratch, dCount);
        f32* byLo = SArena_PushArray<f32>(f.Scratch, dCount);
        f32* tUp = SArena_PushArray<f32>(f.Scratch, dCount);
        f32* tMid = SArena_PushArray<f32>(f.Scratch, dCount);
        f32* tLo = SArena_PushArray<f32>(f.Scratch, dCount);

        for (u32 k = 0; k < dCount; k++)
        {
            const u32 idx = f.DrawStart + k;
            byUp[k] = PriceToY(f, f.Ind->BollUpper[idx]);
            byMid[k] = PriceToY(f, f.Ind->BollMid[idx]);
            byLo[k] = PriceToY(f, f.Ind->BollLower[idx]);
        }
        ComputeMonotoneTangents(f.Scratch, dxs, byUp, dCount, tUp);
        ComputeMonotoneTangents(f.Scratch, dxs, byMid, dCount, tMid);
        ComputeMonotoneTangents(f.Scratch, dxs, byLo, dCount, tLo);

        Renderer::PathBuilder pbBand(UI::GetArena(), dCount * 4 + 8);
        AppendMonotoneCubicForward(pbBand, dxs, byUp, tUp, dCount, true);
        AppendMonotoneCubicReverse(pbBand, dxs, byLo, tLo, dCount);
        pbBand.Close();

        Renderer::PathBuilder pbUp(UI::GetArena(), dCount * 2 + 4);
        Renderer::PathBuilder pbMid(UI::GetArena(), dCount * 2 + 4);
        Renderer::PathBuilder pbLo(UI::GetArena(), dCount * 2 + 4);
        AppendMonotoneCubicForward(pbUp, dxs, byUp, tUp, dCount, true);
        AppendMonotoneCubicForward(pbMid, dxs, byMid, tMid, dCount, true);
        AppendMonotoneCubicForward(pbLo, dxs, byLo, tLo, dCount, true);

        const Color bollEdge = WellCyanText(f.Dark);
        const Color bollMid = WellWarningText(f.Dark);
        Renderer::DrawPath(pbBand.View(), Renderer::PathStyle{}.Fill(bollEdge.WithOpacity(0.07f)));
        Renderer::DrawPath(pbUp.View(),
                           Renderer::PathStyle{}.Stroke(bollEdge.WithOpacity(0.66f), 1.15f).Join(Renderer::PathStrokeJoin::Round));
        Renderer::DrawPath(pbLo.View(),
                           Renderer::PathStyle{}.Stroke(bollEdge.WithOpacity(0.66f), 1.15f).Join(Renderer::PathStrokeJoin::Round));
        Renderer::DrawPath(pbMid.View(),
                           Renderer::PathStyle{}.Stroke(bollMid.WithOpacity(0.58f), 1.05f).Join(Renderer::PathStrokeJoin::Round));
    }

    void DrawMainIndicatorOverlays(const ChartPlotFrame& f, const f32* dxs, u32 dCount)
    {
        if (f.Vs->ShowEma && dCount >= 2)
        {
            f32* ey9 = SArena_PushArray<f32>(f.Scratch, dCount);
            f32* ey21 = SArena_PushArray<f32>(f.Scratch, dCount);
            f32* ey55 = SArena_PushArray<f32>(f.Scratch, dCount);
            for (u32 k = 0; k < dCount; k++)
            {
                const u32 idx = f.DrawStart + k;
                ey9[k] = PriceToY(f, f.Ind->Ema9[idx]);
                ey21[k] = PriceToY(f, f.Ind->Ema21[idx]);
                ey55[k] = PriceToY(f, f.Ind->Ema55[idx]);
            }
            DrawSmoothSeriesLine(f.Scratch, dxs, ey55, dCount, WellWarningText(f.Dark).WithOpacity(0.84f), 1.20f);
            DrawSmoothSeriesLine(f.Scratch, dxs, ey21, dCount, WellCyanText(f.Dark), 1.30f);
            DrawSmoothSeriesLine(f.Scratch, dxs, ey9, dCount, WellAccentText(f.Dark), 1.45f);
        }

        if (f.Vs->ShowMa && dCount >= 2)
        {
            f32* my20 = SArena_PushArray<f32>(f.Scratch, dCount);
            f32* my60 = SArena_PushArray<f32>(f.Scratch, dCount);
            f32* my120 = SArena_PushArray<f32>(f.Scratch, dCount);
            for (u32 k = 0; k < dCount; k++)
            {
                const u32 idx = f.DrawStart + k;
                my20[k] = PriceToY(f, f.Ind->Ma20[idx]);
                my60[k] = PriceToY(f, f.Ind->Ma60[idx]);
                my120[k] = PriceToY(f, f.Ind->Ma120[idx]);
            }
            DrawSmoothSeriesLine(f.Scratch, dxs, my120, dCount, f.Dark ? Color(0xC57BFF) : Color(0x7B35B8), 1.25f);
            DrawSmoothSeriesLine(f.Scratch, dxs, my60, dCount, WellMintText(f.Dark), 1.25f);
            DrawSmoothSeriesLine(f.Scratch, dxs, my20, dCount, f.Dark ? Color(0xF6C844) : Color(0x886A00), 1.25f);
        }

        if (f.Vs->ShowVwap && dCount >= 2)
        {
            f32* vy = SArena_PushArray<f32>(f.Scratch, dCount);
            for (u32 k = 0; k < dCount; k++)
                vy[k] = PriceToY(f, f.Ind->Vwap[f.DrawStart + k]);
            DrawSmoothSeriesLine(f.Scratch, dxs, vy, dCount, WellMintText(f.Dark).WithOpacity(0.92f), 1.35f);
        }

        if (f.Vs->ShowSar && dCount >= 1)
        {
            const f32 dotR = ClampF32(f.StepX * 0.16f, 1.3f, 2.7f);
            for (u32 k = 0; k < dCount; k++)
            {
                if (!IsBarGlyphIntact(dxs[k], dotR + 0.5f, f.PricePlot.Left, f.PricePlot.Right)) continue;
                const u32 idx = f.DrawStart + k;
                const f32 sy = PriceToY(f, f.Ind->SarVal[idx]);
                const Color sCol = f.Ind->SarBull[idx] != 0 ? f.BullCol : f.BearCol;
                Renderer::FillEllipse(dxs[k], sy, dotR, dotR, sCol.WithOpacity(0.88f));
            }
        }
    }

    void BuildOverlayReadoutSpans(const ChartPlotFrame& f, ColoredTextBuf* outBuf)
    {
        if (!outBuf) return;
        *outBuf = {};
        if (!f.HasOverlayStrip) return;

        // Top 18px telemetry strip always sits on invariant #0D0F0E TapeWellDark, so use dark-well ink tokens
        constexpr bool kDarkBar = true;
        auto beginGroup = [&]()
        {
            if (outBuf->Len > 0) outBuf->Append(S("  │  "), Color(0x4E5652));
        };

        if (f.Vs->ShowEma)
        {
            beginGroup();
            SChar a[24], b[24], c[24], s9[28], s21[28], s55[28];
            FormatPrice(a, 24, f.Ind->Ema9[f.InspectIdx], f.Spec->TickSize);
            FormatPrice(b, 24, f.Ind->Ema21[f.InspectIdx], f.Spec->TickSize);
            FormatPrice(c, 24, f.Ind->Ema55[f.InspectIdx], f.Spec->TickSize);
            SStr_Format(s9, S("EMA9 %s"), a);
            SStr_Format(s21, S("21 %s"), b);
            SStr_Format(s55, S("55 %s"), c);
            outBuf->Append(s9, WellAccentText(kDarkBar), true);
            outBuf->Append(S("/"));
            outBuf->Append(s21, WellCyanText(kDarkBar), true);
            outBuf->Append(S("/"));
            outBuf->Append(s55, WellWarningText(kDarkBar));
        }
        if (f.Vs->ShowMa)
        {
            beginGroup();
            SChar a[24], b[24], c[24], s20[28], s60[28], s120[32];
            FormatPrice(a, 24, f.Ind->Ma20[f.InspectIdx], f.Spec->TickSize);
            FormatPrice(b, 24, f.Ind->Ma60[f.InspectIdx], f.Spec->TickSize);
            FormatPrice(c, 24, f.Ind->Ma120[f.InspectIdx], f.Spec->TickSize);
            SStr_Format(s20, S("MA20 %s"), a);
            SStr_Format(s60, S("60 %s"), b);
            SStr_Format(s120, S("120 %s"), c);
            outBuf->Append(s20, Color(0xF6C844));
            outBuf->Append(S("/"));
            outBuf->Append(s60, WellMintText(kDarkBar));
            outBuf->Append(S("/"));
            outBuf->Append(s120, Color(0xC57BFF));
        }
        if (f.Vs->ShowBollinger)
        {
            beginGroup();
            SChar m[20], u[20], l[20], sMid[28], sBand[52];
            FormatPrice(m, 20, f.Ind->BollMid[f.InspectIdx], f.Spec->TickSize);
            FormatPrice(u, 20, f.Ind->BollUpper[f.InspectIdx], f.Spec->TickSize);
            FormatPrice(l, 20, f.Ind->BollLower[f.InspectIdx], f.Spec->TickSize);
            SStr_Format(sMid, S("BOLL %s"), m);
            SStr_Format(sBand, S("[%s..%s]"), l, u);
            outBuf->Append(sMid, WellWarningText(kDarkBar));
            outBuf->Append(S(" "));
            outBuf->Append(sBand, WellCyanText(kDarkBar));
        }
        if (f.Vs->ShowVwap)
        {
            beginGroup();
            SChar v[20], seg[36];
            FormatPrice(v, 20, f.Ind->Vwap[f.InspectIdx], f.Spec->TickSize);
            SStr_Format(seg, S("VWAP %s"), v);
            outBuf->Append(seg, WellMintText(kDarkBar), true);
        }
        if (f.Vs->ShowSar)
        {
            beginGroup();
            SChar s[20], seg[36];
            FormatPrice(s, 20, f.Ind->SarVal[f.InspectIdx], f.Spec->TickSize);
            SStr_Format(seg, S("SAR %s"), s);
            outBuf->Append(seg, f.Ind->SarBull[f.InspectIdx] != 0 ? WellPositiveText(kDarkBar) : WellNegativeText(kDarkBar));
        }
    }

    void DrawOverlayReadoutStrip(const ChartPlotFrame& f)
    {
        if (!f.HistoryLoading) return;

        const SChar* loadTxt = f.Vs->UseChinese ? S(" ◄ 加载历史K线... ") : S(" ◄ LOADING HISTORY... ");
        const Font::Family lFont = f.Vs->UseChinese ? Endfield::UiFontFamily() : Endfield::MonoFontFamily();
        const SString sLoad = FrameText(loadTxt);
        const Renderer::FontSpec loadFontSpec = TabularFont(lFont, 9, Renderer::FontStyle_Bold);
        const Size16 lsz = Renderer::MeasureString(sLoad, loadFontSpec);
        const i32 topY = f.PricePlot.Top + 4;
        const Rect32 lRect = {f.PricePlot.Left + 6, topY, f.PricePlot.Left + 12 + (i32)lsz.Width, topY + 15};
        Endfield::DrawClosedChamferTag(lRect, 4.0f, 0, Endfield::Tokens::ObsidianBezel, Endfield::Tokens::Cyan);
        Renderer::FillRect({lRect.Left, lRect.Top, lRect.Left + 2, lRect.Bottom}, Endfield::Tokens::Cyan);
        Renderer::DrawString(sLoad, lRect, Endfield::Tokens::Cyan, loadFontSpec, Renderer::TextAlign::Center,
                             Renderer::TextOverflow::Hidden);
    }
} // namespace Trade::Charts::Internal
