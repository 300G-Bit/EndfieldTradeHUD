#include "ui/chart/chart_internal.h"

namespace Trade::Charts::Internal
{
    u32 LayoutSubPanes(const ViewState* vs, Rect32 fullPlot, i32* outPriceH, SubPaneLayout outPanes[MaxSubIndicators])
    {
        const i32 fullPlotH = fullPlot.Bottom - fullPlot.Top;
        SubPaneKind reqPanes[MaxSubIndicators] = {};
        u32 reqCount = 0;

        if (!vs->ChartMaximized)
        {
            const u32 activeMask =
                (vs->SubActiveMask != 0u || vs->ComputeBoolSubMask() == 0u) ? vs->SubActiveMask : vs->ComputeBoolSubMask();
            const u32 dockedMask = activeMask & ~vs->DetachedSubMask;
            for (u32 i = 0; i < MaxSubIndicators; i++)
            {
                if ((dockedMask & (1u << i)) != 0u)
                {
                    reqPanes[reqCount++] = (SubPaneKind)i;
                }
            }
        }

        i32 priceH = fullPlotH;
        u32 subCount = 0;
        if (reqCount > 0)
        {
            const i32 minPaneH = reqCount >= 5u ? 28 : (reqCount >= 3u ? 31 : 34);
            const i32 minMainH = fullPlotH >= 240 ? 156 : MaxI32(84, (fullPlotH * 50) / 100);
            const i32 maxSubTotal = MaxI32(0, fullPlotH - minMainH);
            const i32 fitCount = maxSubTotal >= minPaneH ? MinI32((i32)reqCount, maxSubTotal / minPaneH) : 0;
            if (fitCount > 0)
            {
                subCount = (u32)fitCount;
                i32 baseSubPct = 24;
                if (subCount == 2u)
                    baseSubPct = 34;
                else if (subCount == 3u)
                    baseSubPct = 42;
                else if (subCount == 4u)
                    baseSubPct = 48;
                else if (subCount >= 5u)
                    baseSubPct = 54;

                f32 paneW[MaxSubIndicators] = {};
                f32 sumW = 0.0f;
                for (u32 s = 0; s < subCount; s++)
                {
                    const u8 kindIdx = (u8)reqPanes[s];
                    const f32 rawW = kindIdx < MaxSubIndicators ? vs->SubPaneWeights[kindIdx] : 1.0f;
                    paneW[s] = ClampF32(rawW > 0.05f ? rawW : 1.0f, 0.35f, 3.0f);
                    sumW += paneW[s];
                }
                const f32 avgW = sumW / (f32)subCount;
                const f32 desiredSubPct = (f32)baseSubPct * avgW;
                const i32 minSubTotal = (i32)subCount * minPaneH;
                const i32 totalSubH = ClampI32((i32)roundf((f32)fullPlotH * (desiredSubPct * 0.01f)), minSubTotal, maxSubTotal);
                priceH = fullPlotH - totalSubH;

                const i32 extraTotal = MaxI32(0, totalSubH - minSubTotal);
                f32 cumW = 0.0f;
                i32 curY = fullPlot.Top + priceH;
                for (u32 s = 0; s < subCount; s++)
                {
                    const i32 prevExtra = (i32)roundf((f32)extraTotal * (cumW / MaxF32(0.01f, sumW)));
                    cumW += paneW[s];
                    const i32 nextExtra = (s + 1u == subCount) ? extraTotal : (i32)roundf((f32)extraTotal * (cumW / MaxF32(0.01f, sumW)));
                    const i32 paneH = minPaneH + MaxI32(0, nextExtra - prevExtra);
                    outPanes[s] = {reqPanes[s], {fullPlot.Left, curY, fullPlot.Right, curY + paneH}};
                    curY += paneH;
                }
            }
        }

        if (outPriceH) *outPriceH = priceH;
        return subCount;
    }

    void DrawGhostTrackBarColumn(i32 left, i32 width, i32 trackTop, i32 trackBot, i32 barTop, i32 barBot, Color bodyCol, Color capCol,
                                 Color ghostCol, bool capAbove)
    {
        if (width < 1 || trackBot <= trackTop) return;

        // Crisp solid vertical sunken Ghost-Track channel (zero horizontal stripe moire)
        Renderer::FillRect({left, trackTop, left + width, trackBot}, ghostCol);

        const i32 bTop = ClampI32(barTop, trackTop, trackBot);
        const i32 bBot = ClampI32(MaxI32(bTop + 1, barBot), trackTop, trackBot);
        Renderer::FillRect({left, bTop, left + width, bBot}, bodyCol);

        // Prototype v3 Signature 2px Peak-Hold Cap with 1px air-gap
        if (capAbove)
        {
            const i32 capTop = MaxI32(trackTop, bTop - 3);
            const i32 capBot = MinI32(trackBot, capTop + 2);
            if (capBot > capTop) Renderer::FillRect({left, capTop, left + width, capBot}, capCol);
        }
        else
        {
            const i32 capTop = MinI32(trackBot - 2, bBot + 1);
            const i32 capBot = MinI32(trackBot, capTop + 2);
            if (capBot > capTop) Renderer::FillRect({left, capTop, left + width, capBot}, capCol);
        }
    }

    void FormatSubPaneAxisValue(SChar* out, u32 cap, SubPaneKind kind, f64 val, f64 tickSize, bool headerPeak)
    {
        switch (kind)
        {
        case SubPaneKind::Vol:
        case SubPaneKind::Obv:
        case SubPaneKind::Cvd:
            FormatCompactVolume(out, cap, headerPeak && kind == SubPaneKind::Vol ? MaxF(0.0, val) : val);
            break;
        case SubPaneKind::Rsi:
            if (headerPeak)
                SStr_Copy(out, cap, S("70 / 30"));
            else
                SStr_Format(out, cap, S("%.1f"), val);
            break;
        case SubPaneKind::Kdj:
            if (headerPeak)
                SStr_Copy(out, cap, S("80 / 20"));
            else
                SStr_Format(out, cap, S("%.1f"), val);
            break;
        case SubPaneKind::Cci:
            if (headerPeak)
                SStr_Copy(out, cap, S("+100/-100"));
            else
                SStr_Format(out, cap, S("%.1f"), val);
            break;
        case SubPaneKind::Wr:
            if (headerPeak)
                SStr_Copy(out, cap, S("-20 / -80"));
            else
                SStr_Format(out, cap, S("%.1f"), val);
            break;
        case SubPaneKind::Roc:
            SStr_Format(out, cap, S("%s%.2f%%"), val >= 0.0 ? S("+") : S(""), val);
            break;
        case SubPaneKind::Macd:
        case SubPaneKind::Atr:
        case SubPaneKind::Count:
        default:
            FormatPrice(out, cap, val, tickSize);
            break;
        }
    }

    void RenderBaseSubIndicatorBody(SArena* scratch, SubPaneKind kind, Rect32 bodyRect, Rect32 hdrRect, const f32* xs, u32 drawStart,
                                    u32 drawEnd, u32 sStart, u32 sEnd, u32 inspectIdx, f32 stepX, bool subpixelHoriz, bool darkWell,
                                    bool useChinese, const InstrumentSpec& spec, const CandleBar* bars, const IndicatorBank& ind,
                                    Color bullCol, Color bearCol, Color gridCol, SubPaneScaleLatch* scaleLatch, f64* outPaneMin,
                                    f64* outPaneMax)
    {
        const i32 bodyTop = bodyRect.Top;
        const i32 bodyBot = bodyRect.Bottom;
        const i32 bodyH = MaxI32(10, bodyBot - bodyTop);
        const u32 dCount = drawEnd > drawStart ? (drawEnd - drawStart) : 0u;
        if (dCount == 0) return;

        const Font::Family hdrFont = useChinese ? Obsidian::UiFontFamily() : Obsidian::MonoFontFamily();
        const Color ghostCol = Obsidian::GhostTrackColor(darkWell);
        const Color capBull = darkWell ? Obsidian::Tokens::PeakBullDark : Obsidian::Tokens::PeakBullLight;
        const Color capBear = darkWell ? Obsidian::Tokens::PeakBearDark : Obsidian::Tokens::PeakBearLight;

        f64 paneMin = 0.0;
        f64 paneMax = 1.0;

        if (kind == SubPaneKind::Vol)
        {
            f64 maxVol = 1.0;
            for (u32 i = sStart; i < sEnd; i++)
            {
                if (bars[i].Volume > maxVol) maxVol = bars[i].Volume;
                if (ind.VolMa5[i] > maxVol) maxVol = ind.VolMa5[i];
                if (ind.VolMa20[i] > maxVol) maxVol = ind.VolMa20[i];
            }
            ApplySubPaneScaleDeadband(scaleLatch, kind, ind.InstIdx, ind.BarIdx, ind.CandleResetRev, sStart, sEnd, subpixelHoriz, 0.0,
                                      maxVol, 0.0, maxVol * 1.12, &paneMin, &paneMax);

            const AdaptiveBarMetrics bm = ComputeAdaptiveBarMetrics(stepX);
            f32* yMa5 = SArena_PushArray<f32>(scratch, dCount);
            f32* yMa20 = SArena_PushArray<f32>(scratch, dCount);

            for (u32 k = 0; k < dCount; k++)
            {
                const u32 idx = drawStart + k;
                const BarHorizontalSpan bSpan = ComputeBarHorizontalSpanFromCenter(xs[k], stepX, bm.HalfWidth, subpixelHoriz);
                if (bSpan.Left >= (f32)bodyRect.Left + 1.0f && bSpan.Right <= (f32)bodyRect.Right - 1.0f)
                {
                    const bool bull = bars[idx].Close >= bars[idx].Open;
                    const i32 vh = MaxI32(2, (i32)roundf((f32)((bars[idx].Volume / paneMax) * (f64)bodyH)));
                    DrawGhostTrackBarColumn(bSpan.IntLeft, bSpan.IntWidth, bodyTop, bodyBot, bodyBot - vh, bodyBot,
                                            (bull ? bullCol : bearCol).WithOpacity(0.68f), bull ? capBull : capBear, ghostCol, true);
                }

                yMa5[k] = (f32)bodyBot - (f32)((ind.VolMa5[idx] / paneMax) * (f64)bodyH);
                yMa20[k] = (f32)bodyBot - (f32)((ind.VolMa20[idx] / paneMax) * (f64)bodyH);
            }

            DrawSmoothSeriesLine(scratch, xs, yMa20, dCount, WellCyanText(darkWell).WithOpacity(0.88f), 1.1f);
            DrawSmoothSeriesLine(scratch, xs, yMa5, dCount, WellAccentText(darkWell).WithOpacity(0.92f), 1.15f);

            SChar v0[24], v5[24], v20[24], s5[32], s20[32];
            FormatCompactVolume(v0, 24, bars[inspectIdx].Volume);
            FormatCompactVolume(v5, 24, ind.VolMa5[inspectIdx]);
            FormatCompactVolume(v20, 24, ind.VolMa20[inspectIdx]);
            SStr_Format(s5, S("MA5 %s"), v5);
            SStr_Format(s20, S("MA20 %s"), v20);

            ColoredTextBuf hBuf = {};
            hBuf.Append(useChinese ? S("⠿ 成交量 VOL ") : S("⠿ VOL "));
            hBuf.Append(v0, bars[inspectIdx].Close >= bars[inspectIdx].Open ? WellPositiveText(darkWell) : WellNegativeText(darkWell),
                        true);
            hBuf.Append(S("   "));
            hBuf.Append(s5, WellAccentText(darkWell));
            hBuf.Append(S("   "));
            hBuf.Append(s20, WellCyanText(darkWell));
            DrawColoredSpans(hBuf, hdrRect, Color(0x9AA29E), TabularFont(hdrFont, 10));
        }
        else if (kind == SubPaneKind::Macd)
        {
            f64 maxAbs = 1e-8;
            for (u32 i = sStart; i < sEnd; i++)
            {
                maxAbs = MaxF(maxAbs, fabs(ind.MacdDif[i]));
                maxAbs = MaxF(maxAbs, fabs(ind.MacdDea[i]));
                maxAbs = MaxF(maxAbs, fabs(ind.MacdHist[i]));
            }
            ApplySubPaneScaleDeadband(scaleLatch, kind, ind.InstIdx, ind.BarIdx, ind.CandleResetRev, sStart, sEnd, subpixelHoriz, -maxAbs,
                                      maxAbs, -maxAbs * 1.18, maxAbs * 1.18, &paneMin, &paneMax);
            const f64 span = MaxF(1e-9, paneMax - paneMin);
            auto mapM = [&](f64 val) -> f32 { return (f32)bodyTop + (f32)bodyH * (1.0f - (f32)((val - paneMin) / span)); };

            const i32 zeroY = (i32)roundf(mapM(0.0));
            const AdaptiveBarMetrics bm = ComputeAdaptiveBarMetrics(stepX);
            f32* yDif = SArena_PushArray<f32>(scratch, dCount);
            f32* yDea = SArena_PushArray<f32>(scratch, dCount);

            for (u32 k = 0; k < dCount; k++)
            {
                const u32 idx = drawStart + k;
                const BarHorizontalSpan bSpan = ComputeBarHorizontalSpanFromCenter(xs[k], stepX, bm.HalfWidth, subpixelHoriz);
                if (bSpan.Left >= (f32)bodyRect.Left + 1.0f && bSpan.Right <= (f32)bodyRect.Right - 1.0f)
                {
                    const f64 hv = ind.MacdHist[idx];
                    const i32 yh = (i32)roundf(mapM(hv));
                    if (hv >= 0.0)
                    {
                        const i32 bTop = MinI32(zeroY - 1, yh);
                        DrawGhostTrackBarColumn(bSpan.IntLeft, bSpan.IntWidth, bodyTop, bodyBot, bTop, zeroY, bullCol.WithOpacity(0.68f),
                                                capBull, ghostCol, true);
                    }
                    else
                    {
                        const i32 bBot = MaxI32(zeroY + 2, yh);
                        DrawGhostTrackBarColumn(bSpan.IntLeft, bSpan.IntWidth, bodyTop, bodyBot, zeroY + 1, bBot,
                                                bearCol.WithOpacity(0.68f), capBear, ghostCol, false);
                    }
                }

                yDif[k] = mapM(ind.MacdDif[idx]);
                yDea[k] = mapM(ind.MacdDea[idx]);
            }

            Renderer::FillRect({bodyRect.Left, zeroY, bodyRect.Right, zeroY + 1}, gridCol);
            DrawSmoothSeriesLine(scratch, xs, yDea, dCount, WellCyanText(darkWell), 1.15f);
            DrawSmoothSeriesLine(scratch, xs, yDif, dCount, WellAccentText(darkWell), 1.25f);

            SChar dS[24], eS[24], mS[24], sDif[32], sDea[32], sHist[32];
            FormatPrice(dS, 24, ind.MacdDif[inspectIdx], spec.TickSize);
            FormatPrice(eS, 24, ind.MacdDea[inspectIdx], spec.TickSize);
            FormatPrice(mS, 24, ind.MacdHist[inspectIdx], spec.TickSize);
            SStr_Format(sDif, S("DIF %s"), dS);
            SStr_Format(sDea, S("DEA %s"), eS);
            SStr_Format(sHist, S("HIST %s"), mS);

            ColoredTextBuf hBuf = {};
            hBuf.Append(S("⠿ MACD(12,26,9)   "));
            hBuf.Append(sDif, WellAccentText(darkWell));
            hBuf.Append(S("   "));
            hBuf.Append(sDea, WellCyanText(darkWell));
            hBuf.Append(S("   "));
            hBuf.Append(sHist, ind.MacdHist[inspectIdx] >= 0.0 ? WellPositiveText(darkWell) : WellNegativeText(darkWell));
            DrawColoredSpans(hBuf, hdrRect, Color(0x9AA29E), TabularFont(Obsidian::MonoFontFamily(), 10));
        }
        else if (kind == SubPaneKind::Rsi)
        {
            paneMin = 0.0;
            paneMax = 100.0;
            auto mapR = [&](f64 val) -> f32 { return (f32)bodyTop + (f32)bodyH * (1.0f - (f32)(val * 0.01)); };
            const i32 y70 = (i32)roundf(mapR(70.0));
            const i32 y50 = (i32)roundf(mapR(50.0));
            const i32 y30 = (i32)roundf(mapR(30.0));
            Renderer::FillRect({bodyRect.Left, y70, bodyRect.Right, y30}, WellCyanText(darkWell).WithOpacity(0.05f));
            Renderer::FillRect({bodyRect.Left, y50, bodyRect.Right, y50 + 1}, gridCol.WithOpacity(0.55f));
            DrawDashedHorizRule(bodyRect.Left, bodyRect.Right, y70, gridCol, 3, 2);
            DrawDashedHorizRule(bodyRect.Left, bodyRect.Right, y30, gridCol, 3, 2);

            f32* y6 = SArena_PushArray<f32>(scratch, dCount);
            f32* y14 = SArena_PushArray<f32>(scratch, dCount);
            f32* y24 = SArena_PushArray<f32>(scratch, dCount);
            for (u32 k = 0; k < dCount; k++)
            {
                const u32 idx = drawStart + k;
                y6[k] = mapR(ind.Rsi6[idx]);
                y14[k] = mapR(ind.Rsi14[idx]);
                y24[k] = mapR(ind.Rsi24[idx]);
            }

            const Color r6Col = WellAccentText(darkWell);
            const Color r14Col = darkWell ? Color(0xD58BFF) : Color(0x7B35B8);
            const Color r24Col = WellCyanText(darkWell);
            DrawSmoothSeriesLine(scratch, xs, y24, dCount, r24Col.WithOpacity(0.85f), 1.1f);
            DrawSmoothSeriesLine(scratch, xs, y14, dCount, r14Col, 1.30f);
            DrawSmoothSeriesLine(scratch, xs, y6, dCount, r6Col.WithOpacity(0.92f), 1.15f);

            SChar s6[24], s14[24], s24[24];
            SStr_Format(s6, 24, S("RSI6 %.1f"), ind.Rsi6[inspectIdx]);
            SStr_Format(s14, 24, S("14 %.1f"), ind.Rsi14[inspectIdx]);
            SStr_Format(s24, 24, S("24 %.1f"), ind.Rsi24[inspectIdx]);
            ColoredTextBuf hBuf = {};
            hBuf.Append(S("⠿ RSI   "));
            hBuf.Append(s6, r6Col);
            hBuf.Append(S("   "));
            hBuf.Append(s14, r14Col, true);
            hBuf.Append(S("   "));
            hBuf.Append(s24, r24Col);
            DrawColoredSpans(hBuf, hdrRect, Color(0x9AA29E), TabularFont(Obsidian::MonoFontFamily(), 10));
        }
        else if (kind == SubPaneKind::Kdj)
        {
            f64 lo = 0.0;
            f64 hi = 100.0;
            for (u32 i = sStart; i < sEnd; i++)
            {
                lo = MinF(lo, MinF(ind.KdjK[i], MinF(ind.KdjD[i], ind.KdjJ[i])));
                hi = MaxF(hi, MaxF(ind.KdjK[i], MaxF(ind.KdjD[i], ind.KdjJ[i])));
            }
            ApplySubPaneScaleDeadband(scaleLatch, kind, ind.InstIdx, ind.BarIdx, ind.CandleResetRev, sStart, sEnd, subpixelHoriz, lo, hi,
                                      lo - 4.0, hi + 4.0, &paneMin, &paneMax);
            const f64 span = MaxF(1.0, paneMax - paneMin);
            auto mapK = [&](f64 val) -> f32 { return (f32)bodyTop + (f32)bodyH * (1.0f - (f32)((val - paneMin) / span)); };

            const i32 y80 = (i32)roundf(mapK(80.0));
            const i32 y20 = (i32)roundf(mapK(20.0));
            DrawDashedHorizRule(bodyRect.Left, bodyRect.Right, y80, gridCol, 3, 2);
            DrawDashedHorizRule(bodyRect.Left, bodyRect.Right, y20, gridCol, 3, 2);

            f32* yK = SArena_PushArray<f32>(scratch, dCount);
            f32* yD = SArena_PushArray<f32>(scratch, dCount);
            f32* yJ = SArena_PushArray<f32>(scratch, dCount);
            for (u32 k = 0; k < dCount; k++)
            {
                const u32 idx = drawStart + k;
                yK[k] = mapK(ind.KdjK[idx]);
                yD[k] = mapK(ind.KdjD[idx]);
                yJ[k] = mapK(ind.KdjJ[idx]);
            }

            const Color kLineCol = WellAccentText(darkWell);
            const Color dLineCol = WellCyanText(darkWell);
            const Color jCol = darkWell ? Obsidian::Tokens::TriMagenta : Color(0xA61472);
            DrawSmoothSeriesLine(scratch, xs, yK, dCount, kLineCol, 1.2f);
            DrawSmoothSeriesLine(scratch, xs, yD, dCount, dLineCol, 1.2f);
            DrawSmoothSeriesLine(scratch, xs, yJ, dCount, jCol, 1.15f);

            SChar sK[24], sD[24], sJ[24];
            SStr_Format(sK, 24, S("K %.1f"), ind.KdjK[inspectIdx]);
            SStr_Format(sD, 24, S("D %.1f"), ind.KdjD[inspectIdx]);
            SStr_Format(sJ, 24, S("J %.1f"), ind.KdjJ[inspectIdx]);
            ColoredTextBuf hBuf = {};
            hBuf.Append(S("⠿ KDJ(9,3,3)   "));
            hBuf.Append(sK, kLineCol);
            hBuf.Append(S("   "));
            hBuf.Append(sD, dLineCol);
            hBuf.Append(S("   "));
            hBuf.Append(sJ, jCol);
            DrawColoredSpans(hBuf, hdrRect, Color(0x9AA29E), TabularFont(Obsidian::MonoFontFamily(), 10));
        }
        else if (kind == SubPaneKind::Atr)
        {
            f64 lo = ind.Atr14[sStart];
            f64 hi = ind.Atr14[sStart];
            for (u32 i = sStart; i < sEnd; i++)
            {
                if (ind.Atr14[i] < lo) lo = ind.Atr14[i];
                if (ind.Atr14[i] > hi) hi = ind.Atr14[i];
            }
            const f64 pad = MaxF(spec.TickSize, (hi - lo) * 0.15);
            ApplySubPaneScaleDeadband(scaleLatch, kind, ind.InstIdx, ind.BarIdx, ind.CandleResetRev, sStart, sEnd, subpixelHoriz, lo, hi,
                                      MaxF(0.0, lo - pad), hi + pad, &paneMin, &paneMax);
            const f64 span = MaxF(1e-9, paneMax - paneMin);
            auto mapA = [&](f64 val) -> f32 { return (f32)bodyTop + (f32)bodyH * (1.0f - (f32)((val - paneMin) / span)); };

            f32* yAtr = SArena_PushArray<f32>(scratch, dCount);
            f32* tangents = SArena_PushArray<f32>(scratch, dCount);
            for (u32 k = 0; k < dCount; k++)
            {
                yAtr[k] = mapA(ind.Atr14[drawStart + k]);
            }
            ComputeMonotoneTangents(scratch, xs, yAtr, dCount, tangents);

            const Color atrCol = WellWarningText(darkWell);
            if (dCount >= 2)
            {
                const Renderer::PathView atrPoly = BuildFlattenedMonotoneAreaPoly(UI::GetArena(), xs, yAtr, tangents, dCount, (f32)bodyBot);
                DrawLayeredAreaFill(atrPoly, {bodyRect.Left, bodyTop, bodyRect.Right, bodyBot}, atrCol, 0.22f, 0.02f, true, 8);

                Renderer::PathBuilder pbLine(UI::GetArena(), dCount * 2 + 4);
                AppendMonotoneCubicForward(pbLine, xs, yAtr, tangents, dCount, true);
                Renderer::DrawPath(pbLine.View(), Renderer::PathStyle{}.Stroke(atrCol, 1.35f).Join(Renderer::PathStrokeJoin::Round));
            }

            SChar aStr[24];
            FormatPrice(aStr, 24, ind.Atr14[inspectIdx], spec.TickSize);
            ColoredTextBuf hBuf = {};
            hBuf.Append(S("⠿ ATR(14)   "));
            hBuf.Append(aStr, atrCol, true);
            DrawColoredSpans(hBuf, hdrRect, Color(0x9AA29E), TabularFont(Obsidian::MonoFontFamily(), 10));
        }

        if (outPaneMin) *outPaneMin = paneMin;
        if (outPaneMax) *outPaneMax = paneMax;
    }

    void RenderSubChartPane(const ChartPlotFrame& f, const SubPaneLayout& pane, bool hoverInPane)
    {
        const Rect32 pr = pane.Bounds;
        const i32 ph = pr.Bottom - pr.Top;
        if (ph < 26 || pr.Right <= pr.Left || f.DrawEnd <= f.DrawStart) return;

        ChartRuntimeState& rt = RuntimeState();
        const SubPaneSplitterState& spState = rt.Splitters;
        const Point32 mouse = UI::GetMousePosition();
        const i32 headerH = 15;
        const i32 bodyTop = pr.Top + headerH + 1;
        const i32 bodyBot = pr.Bottom - 2;
        const i32 bodyH = MaxI32(10, bodyBot - bodyTop);
        const u32 dCount = f.DrawEnd - f.DrawStart;

        const bool showCloseBtn = ((pr.Right - pr.Left) >= 120);
        const bool showDetachBtn = showCloseBtn && (f.Eng != nullptr && f.Eng->Prefs.ShowPopoutButtons);
        const i32 btnExcludeW = showDetachBtn ? 38 : (showCloseBtn ? 20 : 0);
        const Rect32 closeRect = {pr.Right - 17, pr.Top + 2, pr.Right - 3, pr.Top + 15};
        const Rect32 detachRect = {pr.Right - 34, pr.Top + 2, pr.Right - 19, pr.Top + 15};
        const bool closeHot = showCloseBtn && rt.CanvasMouseOver && PointInRect32(mouse, closeRect);
        const bool detachHot = showDetachBtn && rt.CanvasMouseOver && PointInRect32(mouse, detachRect);

        // Invariant #181A19 15px micro-bezel header strip for sub-pane (drag handle to undock!)
        Renderer::FillRect({pr.Left, pr.Top + 1, pr.Right, pr.Top + headerH + 1}, Obsidian::Tokens::ObsidianBezel);

        const bool splitterDragging =
            (spState.DragIdx >= 0 && (u32)spState.DragIdx < spState.Count && spState.Kinds[spState.DragIdx] == pane.Kind);
        const bool splitterHovered =
            !splitterDragging && spState.DragIdx < 0 && !closeHot && !detachHot &&
            ((spState.HoverIdx >= 0 && (u32)spState.HoverIdx < spState.Count && spState.Kinds[spState.HoverIdx] == pane.Kind) ||
             (rt.CanvasMouseOver && mouse.X >= pr.Left && mouse.X < pr.Right - btnExcludeW && abs(mouse.Y - pr.Top) <= 3));
        if (splitterDragging)
        {
            Renderer::FillRect({pr.Left, pr.Top, pr.Right, pr.Top + 2}, Obsidian::Tokens::Yellow);
        }
        else if (splitterHovered)
        {
            Renderer::FillRect({pr.Left, pr.Top, pr.Right, pr.Top + 1}, Obsidian::Tokens::Yellow.WithOpacity(0.85f));
            const i32 midX = (pr.Left + pr.Right) / 2;
            Renderer::FillRect({MaxI32(pr.Left, midX - 18), pr.Top, MinI32(pr.Right, midX + 18), pr.Top + 2}, Obsidian::Tokens::Yellow);
        }
        else
        {
            Renderer::FillRect({pr.Left, pr.Top, pr.Right, pr.Top + 1}, f.SepCol);
        }

        const i32 hdrRight = showDetachBtn ? (detachRect.Left - 4) : (showCloseBtn ? (closeRect.Left - 4) : (pr.Right - 6));
        const Rect32 hdrRect = {pr.Left + 5, pr.Top + 1, hdrRight, pr.Top + headerH + 1};
        const Rect32 bodyRect = {pr.Left, bodyTop, pr.Right, bodyBot};

        f32* xs = SArena_PushArray<f32>(f.Scratch, dCount);
        for (u32 k = 0; k < dCount; k++)
        {
            const u32 idx = f.DrawStart + k;
            xs[k] = f.BarOriginX + (((f32)idx + 0.5f) - f.StartF) * f.StepX;
        }

        const u32 sStart = f.WholeEnd > f.WholeStart ? f.WholeStart : f.VisStart;
        const u32 sEnd = f.WholeEnd > f.WholeStart ? f.WholeEnd : f.VisEnd;
        f64 paneMin = 0.0;
        f64 paneMax = 1.0;

        SubPaneScaleLatch* paneLatch = ((u8)pane.Kind < MaxSubIndicators) ? &rt.SubScaleLatches[(u8)pane.Kind] : nullptr;
        Renderer::PushClipRect({pr.Left, pr.Top + 1, pr.Right, pr.Bottom});
        if ((u8)pane.Kind <= (u8)SubPaneKind::Atr)
        {
            RenderBaseSubIndicatorBody(f.Scratch, pane.Kind, bodyRect, hdrRect, xs, f.DrawStart, f.DrawEnd, sStart, sEnd, f.InspectIdx,
                                       f.StepX, f.SubpixelHoriz, f.Dark, f.Vs->UseChinese, *f.Spec, f.Bars, *f.Ind, f.BullCol, f.BearCol,
                                       f.GridCol, paneLatch, &paneMin, &paneMax);
        }
        else
        {
            RenderExtSubIndicatorBody(f.Scratch, pane.Kind, bodyRect, hdrRect, xs, f.DrawStart, f.DrawEnd, sStart, sEnd, f.InspectIdx,
                                      f.StepX, f.SubpixelHoriz, f.Dark, f.Vs->UseChinese, *f.Spec, f.Bars, *f.Ind, f.BullCol, f.BearCol,
                                      f.GridCol, paneLatch, &paneMin, &paneMax);
        }
        Renderer::PopClipRect();

        if (showDetachBtn)
        {
            // Optional [↗] Pop-out to independent native OS indicator window (hidden by default; drag header directly)
            Renderer::FillRect(detachRect, detachHot ? Obsidian::Tokens::Yellow : Obsidian::Tokens::ChartWellDark);
            Renderer::DrawRect(detachRect, detachHot ? Obsidian::Tokens::NearBlack : Color(0x303633), 1);
            Renderer::DrawString(FrameText(S("↗")), detachRect, detachHot ? Obsidian::Tokens::NearBlack : Obsidian::Tokens::Yellow,
                                 TabularFont(Obsidian::UiFontFamily(), 10, Renderer::FontStyle_Bold), Renderer::TextAlign::Center,
                                 Renderer::TextOverflow::Hidden);
            RegisterInlineHitAction(InlineBtnAction::DetachSubPane, (u64)pane.Kind, detachRect);
        }

        if (showCloseBtn)
        {
            // [×] Close sub-pane
            Renderer::FillRect(closeRect, closeHot ? Obsidian::Tokens::Red : Obsidian::Tokens::ChartWellDark);
            Renderer::DrawRect(closeRect, closeHot ? Obsidian::Tokens::NearBlack : Color(0x303633), 1);
            Renderer::DrawString(FrameText(S("×")), closeRect, closeHot ? Color(0xFFFFFF) : Obsidian::Tokens::MicroTagText,
                                 TabularFont(Obsidian::UiFontFamily(), 10, Renderer::FontStyle_Bold), Renderer::TextAlign::Center,
                                 Renderer::TextOverflow::Hidden);
            RegisterInlineHitAction(InlineBtnAction::CloseSubPane, (u64)pane.Kind, closeRect);
        }

        // Right-axis peak / reference label + 45-deg chamfered hover value pill
        SChar hiLbl[24];
        FormatSubPaneAxisValue(hiLbl, 24, pane.Kind, paneMax, f.Spec->TickSize, true);

        const i32 topLblY = pr.Top + 11;
        const i32 hy = (i32)roundf(f.Vs->AnimCrossY);
        if (!hoverInPane || abs(hy - topLblY) >= 14)
        {
            Renderer::DrawString(FrameText(hiLbl), {pr.Right + 8, topLblY - 7, f.Box.Right - 3, topLblY + 7}, f.AxisTextCol,
                                 TabularFont(Obsidian::MonoFontFamily(), 10), Renderer::TextAlign::MiddleLeft,
                                 Renderer::TextOverflow::Hidden);
        }

        if (hoverInPane && f.Vs->CrosshairAlpha > 0.02f)
        {
            const f64 norm = ClampF64((f64)(f.Vs->AnimCrossY - (f32)bodyTop) / (f64)MaxI32(1, bodyH), 0.0, 1.0);
            const f64 hVal = paneMax - norm * (paneMax - paneMin);
            SChar hStr[24];
            FormatSubPaneAxisValue(hStr, 24, pane.Kind, hVal, f.Spec->TickSize, false);

            const i32 badgeY = ClampI32(hy, pr.Top + 9, pr.Bottom - 9);
            const Rect32 bRect = {pr.Right + 2, badgeY - 8, f.Box.Right - 3, badgeY + 8};
            Obsidian::DrawClosedChamferTag(bRect, 4.0f, 1, Obsidian::Tokens::ObsidianBezel, Obsidian::Tokens::Cyan);
            Renderer::DrawString(FrameText(hStr), bRect, Obsidian::Tokens::Cyan, TabularFont(Obsidian::MonoFontFamily(), 10),
                                 Renderer::TextAlign::Center, Renderer::TextOverflow::Hidden);
        }
    }
} // namespace Trade::Charts::Internal
