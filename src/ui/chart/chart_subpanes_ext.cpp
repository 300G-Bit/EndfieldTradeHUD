#include "ui/chart/chart_internal.h"

namespace Trade::Charts::Internal
{
    void RenderExtSubIndicatorBody(SArena* scratch, SubPaneKind kind, Rect32 bodyRect, Rect32 hdrRect, const f32* xs, u32 drawStart,
                                   u32 drawEnd, u32 sStart, u32 sEnd, u32 inspectIdx, f32 stepX, bool subpixelHoriz, bool darkWell,
                                   bool useChinese, const InstrumentSpec& spec, const CandleBar* bars, const IndicatorBank& ind,
                                   Color bullCol, Color bearCol, Color gridCol, SubPaneScaleLatch* scaleLatch, f64* outPaneMin,
                                   f64* outPaneMax)
    {
        (void)spec;
        (void)bars;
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

        if (kind == SubPaneKind::Obv)
        {
            f64 lo = MinF(ind.Obv[sStart], ind.ObvMa20[sStart]);
            f64 hi = MaxF(ind.Obv[sStart], ind.ObvMa20[sStart]);
            for (u32 i = sStart; i < sEnd; i++)
            {
                lo = MinF(lo, MinF(ind.Obv[i], ind.ObvMa20[i]));
                hi = MaxF(hi, MaxF(ind.Obv[i], ind.ObvMa20[i]));
            }
            const f64 pad = MaxF(1.0, (hi - lo) * 0.14);
            ApplySubPaneScaleDeadband(scaleLatch, kind, ind.InstIdx, ind.BarIdx, ind.CandleResetRev, sStart, sEnd, subpixelHoriz, lo, hi,
                                      lo - pad, hi + pad, &paneMin, &paneMax);
            const f64 span = MaxF(1e-9, paneMax - paneMin);
            auto mapO = [&](f64 val) -> f32 { return (f32)bodyTop + (f32)bodyH * (1.0f - (f32)((val - paneMin) / span)); };

            const i32 midY = (i32)roundf(mapO(0.5 * (paneMin + paneMax)));
            DrawDashedHorizRule(bodyRect.Left, bodyRect.Right, midY, gridCol, 3, 2);

            f32* yObv = SArena_PushArray<f32>(scratch, dCount);
            f32* yMa = SArena_PushArray<f32>(scratch, dCount);
            for (u32 k = 0; k < dCount; k++)
            {
                const u32 idx = drawStart + k;
                yObv[k] = mapO(ind.Obv[idx]);
                yMa[k] = mapO(ind.ObvMa20[idx]);
            }

            const Color obvCol = WellMintText(darkWell);
            const Color maCol = WellAccentText(darkWell);
            DrawSmoothSeriesLine(scratch, xs, yMa, dCount, maCol.WithOpacity(0.88f), 1.15f);
            DrawSmoothSeriesLine(scratch, xs, yObv, dCount, obvCol, 1.35f);

            SChar oS[24], mS[24], sMa[32];
            FormatCompactVolume(oS, 24, ind.Obv[inspectIdx]);
            FormatCompactVolume(mS, 24, ind.ObvMa20[inspectIdx]);
            SStr_Format(sMa, S("MA20 %s"), mS);
            ColoredTextBuf hBuf = {};
            hBuf.Append(useChinese ? S("⠿ 能量潮 OBV ") : S("⠿ OBV "));
            hBuf.Append(oS, obvCol, true);
            hBuf.Append(S("   "));
            hBuf.Append(sMa, maCol);
            DrawColoredSpans(hBuf, hdrRect, Color(0x9AA29E), TabularFont(hdrFont, 10));
        }
        else if (kind == SubPaneKind::Cci)
        {
            f64 lo = -120.0;
            f64 hi = 120.0;
            for (u32 i = sStart; i < sEnd; i++)
            {
                if (ind.Cci20[i] < lo) lo = ind.Cci20[i];
                if (ind.Cci20[i] > hi) hi = ind.Cci20[i];
            }
            const f64 pad = MaxF(12.0, (hi - lo) * 0.10);
            ApplySubPaneScaleDeadband(scaleLatch, kind, ind.InstIdx, ind.BarIdx, ind.CandleResetRev, sStart, sEnd, subpixelHoriz, lo, hi,
                                      lo - pad, hi + pad, &paneMin, &paneMax);
            const f64 span = MaxF(1.0, paneMax - paneMin);
            auto mapC = [&](f64 val) -> f32 { return (f32)bodyTop + (f32)bodyH * (1.0f - (f32)((val - paneMin) / span)); };

            const i32 yP100 = (i32)roundf(mapC(100.0));
            const i32 yZero = (i32)roundf(mapC(0.0));
            const i32 yM100 = (i32)roundf(mapC(-100.0));
            Renderer::FillRect({bodyRect.Left, yP100, bodyRect.Right, yM100}, WellCyanText(darkWell).WithOpacity(0.045f));
            Renderer::FillRect({bodyRect.Left, yZero, bodyRect.Right, yZero + 1}, gridCol.WithOpacity(0.6f));
            DrawDashedHorizRule(bodyRect.Left, bodyRect.Right, yP100, gridCol, 3, 2);
            DrawDashedHorizRule(bodyRect.Left, bodyRect.Right, yM100, gridCol, 3, 2);

            f32* yCci = SArena_PushArray<f32>(scratch, dCount);
            for (u32 k = 0; k < dCount; k++)
                yCci[k] = mapC(ind.Cci20[drawStart + k]);

            const Color cciCol = WellCyanText(darkWell);
            DrawSmoothSeriesLine(scratch, xs, yCci, dCount, cciCol, 1.30f);

            SChar cVal[24];
            SStr_Format(cVal, 24, S("%.1f"), ind.Cci20[inspectIdx]);
            ColoredTextBuf hBuf = {};
            hBuf.Append(useChinese ? S("⠿ 顺势 CCI(20)   ") : S("⠿ CCI(20)   "));
            hBuf.Append(cVal, cciCol, true);
            hBuf.Append(S("   [+100 / -100]"));
            DrawColoredSpans(hBuf, hdrRect, Color(0x9AA29E), TabularFont(hdrFont, 10));
        }
        else if (kind == SubPaneKind::Wr)
        {
            paneMin = -100.0;
            paneMax = 0.0;
            auto mapW = [&](f64 val) -> f32 { return (f32)bodyTop + (f32)bodyH * (f32)((-val) * 0.01); };

            const i32 y20 = (i32)roundf(mapW(-20.0));
            const i32 y50 = (i32)roundf(mapW(-50.0));
            const i32 y80 = (i32)roundf(mapW(-80.0));
            Renderer::FillRect({bodyRect.Left, y20, bodyRect.Right, y80}, WellAccentText(darkWell).WithOpacity(0.04f));
            Renderer::FillRect({bodyRect.Left, y50, bodyRect.Right, y50 + 1}, gridCol.WithOpacity(0.55f));
            DrawDashedHorizRule(bodyRect.Left, bodyRect.Right, y20, gridCol, 3, 2);
            DrawDashedHorizRule(bodyRect.Left, bodyRect.Right, y80, gridCol, 3, 2);

            f32* yWr = SArena_PushArray<f32>(scratch, dCount);
            for (u32 k = 0; k < dCount; k++)
                yWr[k] = mapW(ind.Wr14[drawStart + k]);

            const Color wrCol = WellAccentText(darkWell);
            DrawSmoothSeriesLine(scratch, xs, yWr, dCount, wrCol, 1.30f);

            SChar wVal[24];
            SStr_Format(wVal, 24, S("%.1f"), ind.Wr14[inspectIdx]);
            ColoredTextBuf hBuf = {};
            hBuf.Append(useChinese ? S("⠿ 威廉 WR(14)   ") : S("⠿ WR(14)   "));
            hBuf.Append(wVal, wrCol, true);
            hBuf.Append(S("   [-20 / -80]"));
            DrawColoredSpans(hBuf, hdrRect, Color(0x9AA29E), TabularFont(hdrFont, 10));
        }
        else if (kind == SubPaneKind::Cvd)
        {
            f64 maxDelta = 1e-6;
            f64 cvdLo = MinF(ind.Cvd[sStart], ind.CvdMa14[sStart]);
            f64 cvdHi = MaxF(ind.Cvd[sStart], ind.CvdMa14[sStart]);
            for (u32 i = sStart; i < sEnd; i++)
            {
                maxDelta = MaxF(maxDelta, fabs(ind.CvdDelta[i]));
                cvdLo = MinF(cvdLo, MinF(ind.Cvd[i], ind.CvdMa14[i]));
                cvdHi = MaxF(cvdHi, MaxF(ind.Cvd[i], ind.CvdMa14[i]));
            }
            const f64 rawMaxDelta = maxDelta;
            const f64 pad = MaxF(1.0, (cvdHi - cvdLo) * 0.14);
            const bool hadMatchingLatch = scaleLatch && scaleLatch->Valid && !subpixelHoriz && scaleLatch->InstIdx == ind.InstIdx &&
                                          scaleLatch->BarIdx == ind.BarIdx && scaleLatch->ResetRev == ind.CandleResetRev &&
                                          scaleLatch->Start == sStart && scaleLatch->End == sEnd && scaleLatch->AuxMax > 1e-8;
            ApplySubPaneScaleDeadband(scaleLatch, kind, ind.InstIdx, ind.BarIdx, ind.CandleResetRev, sStart, sEnd, subpixelHoriz, cvdLo,
                                      cvdHi, cvdLo - pad, cvdHi + pad, &paneMin, &paneMax);
            if (scaleLatch)
            {
                if (!hadMatchingLatch || rawMaxDelta > scaleLatch->AuxMax * 0.96 || rawMaxDelta < scaleLatch->AuxMax * 0.78)
                    scaleLatch->AuxMax = rawMaxDelta * 1.20;
                maxDelta = scaleLatch->AuxMax;
            }
            else
            {
                maxDelta = rawMaxDelta * 1.20;
            }
            const f64 cvdSpan = MaxF(1e-9, paneMax - paneMin);
            auto mapCvd = [&](f64 val) -> f32 { return (f32)bodyTop + (f32)bodyH * (1.0f - (f32)((val - paneMin) / cvdSpan)); };

            const i32 zeroY = bodyTop + bodyH / 2;
            const AdaptiveBarMetrics bm = ComputeAdaptiveBarMetrics(stepX);
            f32* yCvd = SArena_PushArray<f32>(scratch, dCount);
            f32* yMa14 = SArena_PushArray<f32>(scratch, dCount);

            for (u32 k = 0; k < dCount; k++)
            {
                const u32 idx = drawStart + k;
                const BarHorizontalSpan bSpan = ComputeBarHorizontalSpanFromCenter(xs[k], stepX, bm.HalfWidth, subpixelHoriz);
                if (bSpan.Left >= (f32)bodyRect.Left + 1.0f && bSpan.Right <= (f32)bodyRect.Right - 1.0f)
                {
                    const f64 dv = ind.CvdDelta[idx];
                    const i32 hh = MaxI32(2, (i32)roundf((f32)((fabs(dv) / maxDelta) * (f64)(bodyH * 0.45f))));
                    if (dv >= 0.0)
                    {
                        DrawGhostTrackBarColumn(bSpan.IntLeft, bSpan.IntWidth, bodyTop, bodyBot, zeroY - hh, zeroY,
                                                bullCol.WithOpacity(0.58f), capBull, ghostCol, true);
                    }
                    else
                    {
                        DrawGhostTrackBarColumn(bSpan.IntLeft, bSpan.IntWidth, bodyTop, bodyBot, zeroY + 1, zeroY + 1 + hh,
                                                bearCol.WithOpacity(0.58f), capBear, ghostCol, false);
                    }
                }
                yCvd[k] = mapCvd(ind.Cvd[idx]);
                yMa14[k] = mapCvd(ind.CvdMa14[idx]);
            }

            Renderer::FillRect({bodyRect.Left, zeroY, bodyRect.Right, zeroY + 1}, gridCol);
            const Color cvdCol = WellMintText(darkWell);
            const Color maCol = WellAccentText(darkWell);
            DrawSmoothSeriesLine(scratch, xs, yMa14, dCount, maCol.WithOpacity(0.88f), 1.15f);
            DrawSmoothSeriesLine(scratch, xs, yCvd, dCount, cvdCol, 1.35f);

            SChar cS[24], mS[24], dS[24], sMa[32], sDel[32];
            FormatCompactVolume(cS, 24, ind.Cvd[inspectIdx]);
            FormatCompactVolume(mS, 24, ind.CvdMa14[inspectIdx]);
            FormatCompactVolume(dS, 24, ind.CvdDelta[inspectIdx]);
            SStr_Format(sMa, S("MA14 %s"), mS);
            SStr_Format(sDel, S("Δ %s"), dS);
            ColoredTextBuf hBuf = {};
            hBuf.Append(useChinese ? S("⠿ 累计成交差 CVD ") : S("⠿ CVD "));
            hBuf.Append(cS, cvdCol, true);
            hBuf.Append(S("   "));
            hBuf.Append(sMa, maCol);
            hBuf.Append(S("   "));
            hBuf.Append(sDel, ind.CvdDelta[inspectIdx] >= 0.0 ? WellPositiveText(darkWell) : WellNegativeText(darkWell));
            DrawColoredSpans(hBuf, hdrRect, Color(0x9AA29E), TabularFont(hdrFont, 10));
        }
        else if (kind == SubPaneKind::Roc)
        {
            f64 maxAbs = 0.05;
            for (u32 i = sStart; i < sEnd; i++)
                maxAbs = MaxF(maxAbs, fabs(ind.Roc12[i]));
            ApplySubPaneScaleDeadband(scaleLatch, kind, ind.InstIdx, ind.BarIdx, ind.CandleResetRev, sStart, sEnd, subpixelHoriz, -maxAbs,
                                      maxAbs, -maxAbs * 1.18, maxAbs * 1.18, &paneMin, &paneMax);
            const f64 span = MaxF(1e-6, paneMax - paneMin);
            auto mapRoc = [&](f64 val) -> f32 { return (f32)bodyTop + (f32)bodyH * (1.0f - (f32)((val - paneMin) / span)); };

            const i32 zeroY = (i32)roundf(mapRoc(0.0));
            const AdaptiveBarMetrics bm = ComputeAdaptiveBarMetrics(stepX);
            f32* yRoc = SArena_PushArray<f32>(scratch, dCount);

            for (u32 k = 0; k < dCount; k++)
            {
                const u32 idx = drawStart + k;
                const f64 rv = ind.Roc12[idx];
                yRoc[k] = mapRoc(rv);
                const BarHorizontalSpan bSpan = ComputeBarHorizontalSpanFromCenter(xs[k], stepX, bm.HalfWidth, subpixelHoriz);
                if (bSpan.Left >= (f32)bodyRect.Left + 1.0f && bSpan.Right <= (f32)bodyRect.Right - 1.0f)
                {
                    const i32 yr = (i32)roundf(yRoc[k]);
                    if (rv >= 0.0)
                    {
                        DrawGhostTrackBarColumn(bSpan.IntLeft, bSpan.IntWidth, bodyTop, bodyBot, MinI32(zeroY - 1, yr), zeroY,
                                                bullCol.WithOpacity(0.62f), capBull, ghostCol, true);
                    }
                    else
                    {
                        DrawGhostTrackBarColumn(bSpan.IntLeft, bSpan.IntWidth, bodyTop, bodyBot, zeroY + 1, MaxI32(zeroY + 2, yr),
                                                bearCol.WithOpacity(0.62f), capBear, ghostCol, false);
                    }
                }
            }

            Renderer::FillRect({bodyRect.Left, zeroY, bodyRect.Right, zeroY + 1}, gridCol);
            const Color rocCol = WellCyanText(darkWell);
            DrawSmoothSeriesLine(scratch, xs, yRoc, dCount, rocCol, 1.25f);

            SChar rS[24];
            SStr_Format(rS, 24, S("%s%.2f%%"), ind.Roc12[inspectIdx] >= 0.0 ? S("+") : S(""), ind.Roc12[inspectIdx]);
            ColoredTextBuf hBuf = {};
            hBuf.Append(useChinese ? S("⠿ 变动率 ROC(12)   ") : S("⠿ ROC(12)   "));
            hBuf.Append(rS, ind.Roc12[inspectIdx] >= 0.0 ? WellPositiveText(darkWell) : WellNegativeText(darkWell), true);
            DrawColoredSpans(hBuf, hdrRect, Color(0x9AA29E), TabularFont(hdrFont, 10));
        }

        if (outPaneMin) *outPaneMin = paneMin;
        if (outPaneMax) *outPaneMax = paneMax;
    }
} // namespace Trade::Charts::Internal

namespace Trade::Charts
{
    namespace
    {
        struct DetachedCanvasRuntime
        {
            const InstrumentSpec* Spec = nullptr;
            const CandleBar* Bars = nullptr;
            ViewState* Vs = nullptr;
            u32 CandleCount = 0;
            u32 BarIntervalIdx = 2;
            u32 CandleResetRev = 0;
            u32 BoundBarIntervalIdx = 0xFFFFFFFFu;
            u32 BoundCandleResetRev = 0xFFFFFFFFu;
            SChar BoundInstId[32] = {};
            u8 IndicatorIdx = 0;
            bool MouseOver = false;
            bool HorizMoving = false;
            bool LocalHoverActive = false;
            u32 LocalHoverIdx = 0;
            Internal::SubPaneScaleLatch ScaleLatch = {};
            Internal::IndicatorBank IndCache = {};
        };
        static_assert(std::is_trivially_destructible_v<DetachedCanvasRuntime>, "DetachedCanvasRuntime must remain trivially destructible");

        DetachedCanvasRuntime g_detRt = {};

        void RenderDetachedIndicatorCanvasBg(UI::Element* el)
        {
            using namespace Internal;
            if (!g_detRt.Spec || !g_detRt.Vs) return;

            const Rect32 box = el->Geometry.BorderRect;
            const i32 w = box.Right - box.Left;
            const i32 h = box.Bottom - box.Top;
            if (w < 80 || h < 60) return;

            ScratchScope scratch(UI::GetArena());

            ViewState* vs = g_detRt.Vs;
            const InstrumentSpec& spec = *g_detRt.Spec;
            const CandleBar* bars = g_detRt.Bars;
            const u32 totalBars = g_detRt.CandleCount;

            const bool darkWell = Obsidian::IsChartWellDark();
            const Color bg = darkWell ? Obsidian::Tokens::ChartWellDark : Obsidian::Tokens::ChartWellPaper;
            const Color gridCol = darkWell ? Color(155, 164, 160, 29) : Color(72, 78, 76, 42);
            const Color minorGridCol = darkWell ? Color(155, 164, 160, 14) : Color(72, 78, 76, 20);
            const Color sepCol = darkWell ? Color(0x262B29) : Color(0xAEB4B2);
            const Color axisTextCol = darkWell ? Color(0x8E9591) : Color(0x484D4A);
            const Color bullCol = darkWell ? Obsidian::Tokens::Green : Obsidian::Tokens::GreenInkLight;
            const Color bearCol = darkWell ? Obsidian::Tokens::Red : Obsidian::Tokens::RedInkLight;

            Renderer::FillRect(box, bg);
            Renderer::DrawRect(box, sepCol, 1);
            Obsidian::DrawLCorner({box.Left + 2, box.Top + 2, box.Right - 2, box.Bottom - 2}, Color(0x5A625E), 7, true);

            const i32 axisRightW = 72;
            const i32 headerH = 18;
            const i32 timeAxisH = 18;
            const Rect32 fullPlot = {box.Left + 6, box.Top + headerH, box.Right - axisRightW, box.Bottom - 4 - timeAxisH};
            const Rect32 timeGutter = {fullPlot.Left, fullPlot.Bottom, fullPlot.Right, fullPlot.Bottom + timeAxisH};
            const i32 plotW = fullPlot.Right - fullPlot.Left;
            const i32 plotH = fullPlot.Bottom - fullPlot.Top;
            if (plotW < 40 || plotH < 24) return;

            vs->LastKnownPlotLeft = fullPlot.Left;
            vs->LastKnownPlotTop = fullPlot.Top;
            vs->LastKnownPlotWidth = plotW;
            vs->LastKnownPriceH = plotH;

            Renderer::FillRect({box.Left + 1, box.Top + 1, box.Right - 1, box.Top + headerH}, Obsidian::Tokens::ObsidianBezel);
            Renderer::FillRect({box.Left + 1, box.Top + headerH, box.Right - 1, box.Top + headerH + 1}, Obsidian::Tokens::NearBlack);

            if (!bars || totalBars < 2)
            {
                g_detRt.LocalHoverActive = false;
                DrawSyncingCandlesStatusPlate(box, fullPlot, gridCol, darkWell, vs->UseChinese);
                return;
            }

            const u8 indIdx = g_detRt.IndicatorIdx < MaxSubIndicators ? g_detRt.IndicatorIdx : 0u;
            const SubPaneKind kind = (SubPaneKind)indIdx;
            const u32 activeMask = IndMaskForSubIndex(indIdx);
            EnsureIndicatorsCached(&g_detRt.IndCache, 0u, g_detRt.BarIntervalIdx, g_detRt.CandleResetRev, activeMask, bars, totalBars);
            const IndicatorBank& ind = g_detRt.IndCache;

            const f32 barOriginX = PlotBarOriginX(fullPlot.Left);
            const f32 innerW = PlotInnerWidth(plotW);
            const f32 minVisF = MinZoomBarsForCount(totalBars);
            const f32 maxVisF = MaxZoomBarsForCount(totalBars);
            const f32 visF = ClampF32(vs->VisibleBarsF, minVisF, maxVisF);
            const f32 maxPanF = MaxF32(0.0f, (f32)totalBars - visF);
            const f32 panF = ClampF32(vs->PanBarsF, 0.0f, maxPanF);
            const f32 endF = (f32)totalBars - panF;
            const f32 startF = MaxF32(0.0f, endF - visF);
            const f32 stepX = innerW / MaxF32(1.0f, visF);

            const u32 visStart = (u32)ClampI32((i32)floorf(startF), 0, (i32)totalBars - 1);
            const u32 visEnd = (u32)ClampI32((i32)ceilf(endF), (i32)visStart + 1, (i32)totalBars);
            const u32 drawStart = visStart > 0 ? (visStart - 1u) : 0u;
            const u32 drawEnd = visEnd < totalBars ? (visEnd + 1u) : totalBars;

            // Instant zero-lag crosshair (local mouse hover takes priority, else remote Master hover)
            const Point32 mouse = UI::GetMousePosition();
            const bool insideLocal = vs->ShowCrosshair && g_detRt.MouseOver && PointInRect32(mouse, fullPlot);
            u32 inspectIdx = visEnd > 0 ? (visEnd - 1u) : (totalBars - 1u);
            if (insideLocal)
            {
                const f32 relFrac = ClampF32(((f32)mouse.X - barOriginX) / innerW, 0.0f, 0.9999f);
                const i32 rawBar = (i32)floorf(startF + relFrac * visF);
                inspectIdx = (u32)ClampI32(rawBar, (i32)visStart, (i32)(visEnd - 1u));
                vs->AnimCrossX = barOriginX + (((f32)inspectIdx + 0.5f) - startF) * stepX;
                vs->AnimCrossY = (f32)mouse.Y;
                vs->CrosshairAlpha = 1.0f;
                vs->HoverInitialized = true;
                g_detRt.LocalHoverActive = true;
                g_detRt.LocalHoverIdx = inspectIdx;
            }
            else if (vs->ShowCrosshair && vs->RemoteHoverActive)
            {
                inspectIdx = (u32)ClampI32((i32)vs->RemoteHoverInspectIdx, 0, (i32)totalBars - 1);
                vs->AnimCrossX = barOriginX + (((f32)inspectIdx + 0.5f) - startF) * stepX;
                vs->AnimCrossY = -1000.0f;
                vs->CrosshairAlpha = 1.0f;
                vs->HoverInitialized = true;
                g_detRt.LocalHoverActive = false;
            }
            else
            {
                vs->CrosshairAlpha = 0.0f;
                g_detRt.LocalHoverActive = false;
            }

            const bool hoverVisible = (vs->CrosshairAlpha > 0.01f);

            ChartPlotFrame frame = {};
            frame.Scratch = scratch.Arena();
            frame.Eng = nullptr;
            frame.Vs = vs;
            frame.Spec = &spec;
            frame.Bars = bars;
            frame.Ind = &ind;
            frame.InstIdx = 0;
            frame.BarIntervalIdx = g_detRt.BarIntervalIdx;
            frame.TotalBars = totalBars;
            frame.Box = box;
            frame.FullPlot = fullPlot;
            frame.PricePlot = fullPlot;
            frame.TimeGutter = timeGutter;
            frame.TopInfoH = headerH;
            frame.PlotW = plotW;
            frame.PriceH = plotH;
            frame.BarOriginX = barOriginX;
            frame.InnerW = innerW;
            frame.StartF = startF;
            frame.StepX = stepX;
            frame.WholeStart = visStart;
            frame.WholeEnd = visEnd;
            frame.VisStart = visStart;
            frame.VisEnd = visEnd;
            frame.DrawStart = drawStart;
            frame.DrawEnd = drawEnd;
            frame.InspectIdx = inspectIdx;
            frame.BgCol = bg;
            frame.GridCol = gridCol;
            frame.MinorGridCol = minorGridCol;
            frame.SepCol = sepCol;
            frame.AxisTextCol = axisTextCol;
            frame.BullCol = bullCol;
            frame.BearCol = bearCol;
            frame.Dark = darkWell;
            frame.SubpixelHoriz = g_detRt.HorizMoving;
            frame.HoverVisible = hoverVisible;

            DrawBarLockedTimeGridAndAxis(frame);

            // Dense horizontal sub-grid rows across full-bleed detached indicator plot
            const i32 hRows = ClampI32(plotH / 34, 3, 8);
            for (i32 g = 1; g < hRows; g++)
            {
                const i32 gy = fullPlot.Top + (plotH * g) / hRows;
                Renderer::FillRect({fullPlot.Left, gy, fullPlot.Right, gy + 1}, (g % 2 == 0) ? gridCol : minorGridCol);
            }

            const u32 dCount = drawEnd - drawStart;
            f32* xs = SArena_PushArray<f32>(scratch.Arena(), dCount);
            for (u32 k = 0; k < dCount; k++)
            {
                const u32 idx = drawStart + k;
                xs[k] = barOriginX + (((f32)idx + 0.5f) - startF) * stepX;
            }

            const Rect32 hdrRect = {box.Left + 8, box.Top + 1, box.Right - 10, box.Top + headerH};
            const Rect32 bodyRect = {fullPlot.Left, fullPlot.Top + 4, fullPlot.Right, fullPlot.Bottom - 3};
            f64 paneMin = 0.0;
            f64 paneMax = 1.0;

            Renderer::PushClipRect(fullPlot);
            if ((u8)kind <= (u8)SubPaneKind::Atr)
            {
                RenderBaseSubIndicatorBody(scratch.Arena(), kind, bodyRect, hdrRect, xs, drawStart, drawEnd, visStart, visEnd, inspectIdx,
                                           stepX, g_detRt.HorizMoving, darkWell, vs->UseChinese, spec, bars, ind, bullCol, bearCol, gridCol,
                                           &g_detRt.ScaleLatch, &paneMin, &paneMax);
            }
            else
            {
                RenderExtSubIndicatorBody(scratch.Arena(), kind, bodyRect, hdrRect, xs, drawStart, drawEnd, visStart, visEnd, inspectIdx,
                                          stepX, g_detRt.HorizMoving, darkWell, vs->UseChinese, spec, bars, ind, bullCol, bearCol, gridCol,
                                          &g_detRt.ScaleLatch, &paneMin, &paneMax);
            }
            Renderer::PopClipRect();

            DrawOpticalAxisRulers(fullPlot, timeGutter, darkWell);

            // Multi-level right Y-axis labels for standalone indicator window
            const i32 yLevels = ClampI32(plotH / 38, 3, 6);
            for (i32 g = 0; g <= yLevels; g++)
            {
                const i32 gy = bodyRect.Top + ((bodyRect.Bottom - bodyRect.Top) * g) / yLevels;
                if (insideLocal && abs(gy - mouse.Y) < 15) continue;
                const f64 lvlVal = paneMax - ((paneMax - paneMin) * (f64)g) / (f64)yLevels;
                SChar vLbl[24];
                FormatSubPaneAxisValue(vLbl, 24, kind, lvlVal, spec.TickSize, false);
                const i32 ly = ClampI32(gy, fullPlot.Top + 8, fullPlot.Bottom - 8);
                Renderer::DrawString(FrameText(vLbl), {fullPlot.Right + 8, ly - 7, box.Right - 3, ly + 7}, axisTextCol,
                                     TabularFont(Obsidian::MonoFontFamily(), 10), Renderer::TextAlign::MiddleLeft,
                                     Renderer::TextOverflow::Hidden);
            }

            if (hoverVisible)
            {
                const i32 hcx = (i32)roundf(vs->AnimCrossX);
                const Color chCol = darkWell ? Color(220, 228, 224, 96) : Color(20, 24, 22, 108);
                Renderer::PushClipRect(fullPlot);
                if (hcx >= fullPlot.Left && hcx <= fullPlot.Right) DrawDashedVertRule(hcx, fullPlot.Top, fullPlot.Bottom, chCol, 3, 2);
                if (insideLocal) DrawDashedHorizRule(fullPlot.Left, fullPlot.Right, mouse.Y, chCol, 3, 2);
                Renderer::PopClipRect();

                if (insideLocal)
                {
                    const f64 norm = ClampF64((f64)(mouse.Y - bodyRect.Top) / (f64)MaxI32(1, bodyRect.Bottom - bodyRect.Top), 0.0, 1.0);
                    const f64 hVal = paneMax - norm * (paneMax - paneMin);
                    SChar hStr[24];
                    FormatSubPaneAxisValue(hStr, 24, kind, hVal, spec.TickSize, false);
                    const i32 by = ClampI32(mouse.Y, fullPlot.Top + 9, fullPlot.Bottom - 9);
                    const Rect32 bRect = {fullPlot.Right + 2, by - 8, box.Right - 3, by + 8};
                    Obsidian::DrawClosedChamferTag(bRect, 4.0f, 1, Obsidian::Tokens::ObsidianBezel, Obsidian::Tokens::Cyan);
                    Renderer::DrawString(FrameText(hStr), bRect, Obsidian::Tokens::Cyan, TabularFont(Obsidian::MonoFontFamily(), 10),
                                         Renderer::TextAlign::Center, Renderer::TextOverflow::Hidden);
                }

                DrawCrosshairTimePill(frame);
            }
        }
    } // namespace

    void BuildDetachedIndicatorCanvas(const SChar* id, u8 indicatorIdx, const InstrumentSpec& spec, const CandleBar* bars, u32 candleCount,
                                      u32 barIntervalIdx, u32 candleResetRev, ViewState* vs, u32* outLocalHoverIdx,
                                      bool* outLocalHoverActive)
    {
        if (!vs) return;

        if (vs->VisibleBarsF < 4.0f || vs->TargetVisibleBarsF < 4.0f)
        {
            const f32 initVis = vs->VisibleBars >= 16u ? (f32)vs->VisibleBars : 64.0f;
            vs->VisibleBarsF = initVis;
            vs->TargetVisibleBarsF = initVis;
        }

        const f32 minVisF = Internal::MinZoomBarsForCount(candleCount);
        const f32 maxVisF = Internal::MaxZoomBarsForCount(candleCount);

        const bool instChanged = (SStr_Compare(spec.InstId, g_detRt.BoundInstId) != 0);
        const bool barChanged = (barIntervalIdx != g_detRt.BoundBarIntervalIdx);
        const bool revChanged = (candleResetRev != g_detRt.BoundCandleResetRev);
        if (instChanged || barChanged || revChanged)
        {
            const bool wasBound = (g_detRt.BoundBarIntervalIdx != 0xFFFFFFFFu);
            SStr_Copy(g_detRt.BoundInstId, 32, spec.InstId);
            g_detRt.BoundBarIntervalIdx = barIntervalIdx;
            g_detRt.BoundCandleResetRev = candleResetRev;
            g_detRt.ScaleLatch = {};
            vs->PanVelocityF = 0.0f;
            if (wasBound && (barChanged || instChanged))
            {
                vs->PanBars = 0;
                vs->PanBarsF = 0.0f;
                vs->TargetPanBarsF = 0.0f;
            }
            vs->TargetVisibleBarsF = Internal::ClampF32(vs->TargetVisibleBarsF, minVisF, maxVisF);
            vs->VisibleBarsF = vs->TargetVisibleBarsF;
            const f32 maxPan = Internal::MaxF32(0.0f, (f32)candleCount - vs->VisibleBarsF);
            vs->TargetPanBarsF = Internal::ClampF32(vs->TargetPanBarsF, 0.0f, maxPan);
            vs->PanBarsF = vs->TargetPanBarsF;
        }

        g_detRt.Spec = &spec;
        g_detRt.Bars = bars;
        g_detRt.Vs = vs;
        g_detRt.CandleCount = candleCount;
        g_detRt.BarIntervalIdx = barIntervalIdx;
        g_detRt.CandleResetRev = candleResetRev;
        g_detRt.IndicatorIdx = indicatorIdx;

        bool needAnim = false;

        UI::Element& canvas = UI::MakeElement(id, UI::ElementOptions{}
                                                      .Width(UI::SizeFill())
                                                      .FlexGrow(1)
                                                      .MinHeight(UI::SizePixels(96))
                                                      .Overflow(UI::Overflow::Scroll)
                                                      .HideScrollbar(true)
                                                      .Hoverable()
                                                      .Clickable()
                                                      .Draggable(UI::DragMode::Threshold)
                                                      .SuppressInteractionOverlays()
                                                      .TouchAction(UI::TouchAction::None)
                                                      .SetCursor(vs->WasDragging ? UI::Cursor::SizeWE : UI::Cursor::Arrow)
                                                      .RenderBackground(RenderDetachedIndicatorCanvasBg));
        UI::ReportScrollEnds(&canvas, false, false, false, false);

        const i32 plotLeft = vs->LastKnownPlotWidth > 40 ? vs->LastKnownPlotLeft : (canvas.Geometry.BorderRect.Left + 6);
        const i32 plotW =
            vs->LastKnownPlotWidth > 40 ? vs->LastKnownPlotWidth : Internal::MaxI32(80, (canvas.Geometry.BorderRect.Right - plotLeft) - 72);
        const f32 innerW = Internal::PlotInnerWidth(plotW);
        const f32 barOriginX = Internal::PlotBarOriginX(plotLeft);

        auto applyAnchoredZoom = [&](f32 zoomFactor, i32 anchorMouseX)
        {
            if (candleCount < 2) return;
            const f32 u = (anchorMouseX >= plotLeft && anchorMouseX <= plotLeft + plotW)
                              ? Internal::ClampF32(((f32)anchorMouseX - barOriginX) / innerW, 0.0f, 1.0f)
                              : 0.75f;
            const f32 oldVis = Internal::ClampF32(vs->TargetVisibleBarsF, minVisF, maxVisF);
            const f32 newVis = Internal::ClampF32(oldVis * zoomFactor, minVisF, maxVisF);
            const f32 maxPanNew = Internal::MaxF32(0.0f, (f32)candleCount - newVis);
            const f32 newPan = Internal::ClampF32(vs->TargetPanBarsF + (1.0f - u) * (oldVis - newVis), 0.0f, maxPanNew);
            if (fabsf(newVis - vs->VisibleBarsF) > 0.003f || fabsf(newPan - vs->PanBarsF) > 0.003f) needAnim = true;
            vs->TargetVisibleBarsF = newVis;
            vs->TargetPanBarsF = newPan;
            vs->PanVelocityF = 0.0f;
        };

        for (UI::Event* evt = nullptr; UI::NextEvent(&evt);)
        {
            if (evt->Kind != UI::EventKind::Magnify || evt->TargetID != canvas.ID) continue;
            const f32 mag = Internal::ClampF32(evt->MagnifyDelta, -1.2f, 1.2f);
            if (fabsf(mag) > 1e-4f) applyAnchoredZoom(expf(-mag * 1.35f), evt->Position.X);
            UI::ConsumeEvent(evt);
        }

        UI::ConsumeScrollEvents(canvas.ID, UI::ScrollAxes::Both,
                                [&](const UI::Event& evt, UI::WheelDelta delta)
                                {
                                    if (candleCount < 2) return;
                                    if (evt.ScrollUnit == ::Input::ScrollUnit::Pixel && fabsf(delta.X) > fabsf(delta.Y) * 1.15f)
                                    {
                                        const f32 stepX = innerW / Internal::MaxF32(1.0f, vs->VisibleBarsF);
                                        const f32 maxPan = Internal::MaxF32(0.0f, (f32)candleCount - vs->TargetVisibleBarsF);
                                        const f32 nextPan =
                                            Internal::ClampF32(vs->TargetPanBarsF + delta.X / Internal::MaxF32(1.0f, stepX), 0.0f, maxPan);
                                        if (fabsf(nextPan - vs->PanBarsF) > 0.003f) needAnim = true;
                                        vs->TargetPanBarsF = nextPan;
                                        vs->PanVelocityF = 0.0f;
                                        return;
                                    }
                                    if (fabsf(delta.Y) > 1e-4f)
                                    {
                                        const f32 clampedDeltaY = Internal::ClampF32(delta.Y, -480.0f, 480.0f);
                                        applyAnchoredZoom(powf(2.0f, clampedDeltaY / 240.0f), evt.Position.X);
                                    }
                                });

        const UI::ElementResult canvasRes = UI::ResultFromElement(&canvas);
        g_detRt.MouseOver = canvasRes.MouseOver();

        if (candleCount >= 2 && canvasRes.MouseDoubleClicked(::Input::PointerButton::Left))
        {
            if (vs->PanBarsF > 0.003f) needAnim = true;
            vs->TargetPanBarsF = 0.0f;
            vs->PanVelocityF = 0.0f;
        }

        const f32 dt = Internal::SampleFrameDt();
        const bool reduced = Internal::IsMotionReduced();
        const f32 stepXForDrag = innerW / Internal::MaxF32(1.0f, vs->VisibleBarsF);

        const UI::DragState drag = UI::GetDragState(canvas.ID);
        const bool activeDrag = (candleCount >= 2) && (drag.DragID == canvas.ID && !drag.Released && !drag.Cancelled);
        if (candleCount >= 2 && drag.Started && drag.DragID == canvas.ID)
        {
            UI::SetDragStartValue(canvas.ID, vs->PanBarsF);
            vs->PanVelocityF = 0.0f;
            vs->LastDragMouseX = drag.Position.X;
            vs->WasDragging = true;
        }
        if (activeDrag)
        {
            const i32 totalDx = drag.Position.X - drag.PressPosition.X;
            vs->LastDragMouseX = drag.Position.X;
            const f32 maxPan = Internal::MaxF32(0.0f, (f32)candleCount - vs->TargetVisibleBarsF);
            const f32 nextPan = Internal::ClampF32(drag.DragStartValue + (f32)totalDx / Internal::MaxF32(1.0f, stepXForDrag), 0.0f, maxPan);
            vs->TargetPanBarsF = nextPan;
            vs->PanBarsF = nextPan;
            vs->WasDragging = true;
        }
        else if (vs->WasDragging)
        {
            vs->WasDragging = false;
        }

        vs->TargetVisibleBarsF = Internal::ClampF32(vs->TargetVisibleBarsF, minVisF, maxVisF);
        const f32 maxPanTarget = Internal::MaxF32(0.0f, (f32)candleCount - vs->TargetVisibleBarsF);
        vs->TargetPanBarsF = Internal::ClampF32(vs->TargetPanBarsF, 0.0f, maxPanTarget);

        bool gliding = false;
        Internal::DampF32(vs->VisibleBarsF, vs->TargetVisibleBarsF, 24.0f, dt, 0.003f, reduced, gliding);
        Internal::DampF32(vs->PanBarsF, vs->TargetPanBarsF, 24.0f, dt, 0.003f, reduced, gliding);
        if (gliding) needAnim = true;
        g_detRt.HorizMoving = activeDrag || gliding;

        vs->VisibleBars = (u32)Internal::ClampI32((i32)roundf(vs->VisibleBarsF), (i32)roundf(minVisF), (i32)roundf(maxVisF));
        vs->PanBars = Internal::ClampI32((i32)roundf(vs->PanBarsF), 0, Internal::MaxI32(0, (i32)candleCount - (i32)vs->VisibleBars));

        if (outLocalHoverActive) *outLocalHoverActive = g_detRt.LocalHoverActive;
        if (outLocalHoverIdx) *outLocalHoverIdx = g_detRt.LocalHoverIdx;

        if (needAnim) UI::RequestNextFrame(UI::FrameReason::Animation);
    }
} // namespace Trade::Charts
